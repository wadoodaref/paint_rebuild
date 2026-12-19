#include "paint_import.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <fstream>
#include <map>
#include <utility>

namespace pr {
namespace {

// Same untrusted-input caps as project.cpp's loader.
constexpr std::uint64_t kMaxPixels = 100000000ULL;   // 100 Mpx
constexpr std::uint64_t kMaxLayers = 1024;

bool TypeIs(const char type[5], const char* fourcc) {
    return std::memcmp(type, fourcc, 4) == 0;
}

std::uint16_t U16At(const std::vector<std::uint8_t>& b, std::size_t off) {
    return static_cast<std::uint16_t>((b[off] << 8) | b[off + 1]);
}
std::uint32_t U32At(const std::vector<std::uint8_t>& b, std::size_t off) {
    return (static_cast<std::uint32_t>(b[off]) << 24) | (static_cast<std::uint32_t>(b[off + 1]) << 16) |
           (static_cast<std::uint32_t>(b[off + 2]) << 8) | b[off + 3];
}

// Bounds-checked big-endian cursor over one box body.
struct Cursor {
    const std::uint8_t* p = nullptr;
    const std::uint8_t* end = nullptr;
    std::size_t Left() const { return static_cast<std::size_t>(end - p); }
    bool U8(std::uint32_t& v) {
        if (Left() < 1) return false;
        v = *p++;
        return true;
    }
    bool U16(std::uint32_t& v) {
        if (Left() < 2) return false;
        v = (static_cast<std::uint32_t>(p[0]) << 8) | p[1];
        p += 2;
        return true;
    }
    bool U32(std::uint32_t& v) {
        if (Left() < 4) return false;
        v = (static_cast<std::uint32_t>(p[0]) << 24) | (static_cast<std::uint32_t>(p[1]) << 16) |
            (static_cast<std::uint32_t>(p[2]) << 8) | p[3];
        p += 4;
        return true;
    }
    bool Skip(std::size_t n) {
        if (Left() < n) return false;
        p += n;
        return true;
    }
    // Reads `bytes` big-endian bytes (bytes <= 8) as an integer.
    bool Int(int bytes, std::uint64_t& v) {
        if (bytes < 0 || bytes > 8 || Left() < static_cast<std::size_t>(bytes)) return false;
        v = 0;
        for (int i = 0; i < bytes; ++i) v = (v << 8) | *p++;
        return true;
    }
};

struct Box {
    char type[5] = {};
    std::size_t body = 0;   // offset of the box body (after size+type[+largesize])
    std::size_t end = 0;    // offset one past the box
};

// Reads the next box at `pos` within [0, limit). Handles 64-bit large size
// and size 0 ("to the end of the enclosing box", top-level mdat/free).
bool NextBox(const std::vector<std::uint8_t>& b, std::size_t pos, std::size_t limit, Box& box) {
    if (pos + 8 > limit || pos + 8 > b.size()) return false;
    const std::uint32_t size32 = U32At(b, pos);
    std::memcpy(box.type, b.data() + pos + 4, 4);
    box.type[4] = '\0';
    std::size_t header = 8;
    std::uint64_t size = size32;
    if (size32 == 1) {
        if (pos + 16 > limit) return false;
        size = 0;
        for (int i = 0; i < 8; ++i) size = (size << 8) | b[pos + 8 + i];
        header = 16;
    } else if (size32 == 0) {
        size = limit - pos;
    }
    if (size < header || size > limit - pos) return false;
    box.body = pos + header;
    box.end = pos + static_cast<std::size_t>(size);
    return true;
}

// ---- inflate (RFC 1951, puff-style canonical Huffman decoding) -------------
struct BitReader {
    const std::uint8_t* p = nullptr;
    const std::uint8_t* end = nullptr;
    std::uint32_t hold = 0;
    int bits = 0;
    bool Failed = false;

    int Bits(int need) {
        while (bits < need) {
            if (p >= end) { Failed = true; return -1; }
            hold |= static_cast<std::uint32_t>(*p++) << bits;
            bits += 8;
        }
        const int value = static_cast<int>(hold & ((need == 32) ? 0xFFFFFFFFu : ((1u << need) - 1u)));
        hold >>= need;
        bits -= need;
        return value;
    }
    void AlignToByte() {
        const int drop = bits % 8;
        hold >>= drop;
        bits -= drop;
    }
};

struct Huffman {
    std::uint16_t counts[16] = {};
    std::uint16_t symbols[320] = {};
};

// Builds decoding tables from code lengths. Over-subscribed codes are
// rejected; incomplete codes are kept (a lone distance code is legal in
// deflate streams and simply cannot be matched by other values).
bool BuildHuffman(Huffman& h, const std::uint8_t* lengths, int n) {
    std::memset(h.counts, 0, sizeof(h.counts));
    for (int i = 0; i < n; ++i) {
        if (lengths[i] > 15) return false;
        ++h.counts[lengths[i]];
    }
    if (h.counts[0] == n) return false;   // no codes at all
    int left = 1;
    for (int len = 1; len <= 15; ++len) {
        left <<= 1;
        left -= h.counts[len];
        if (left < 0) return false;
    }
    std::uint16_t offs[16] = {};
    for (int len = 1; len < 15; ++len) offs[len + 1] = static_cast<std::uint16_t>(offs[len] + h.counts[len]);
    for (int sym = 0; sym < n; ++sym)
        if (lengths[sym] != 0) h.symbols[offs[lengths[sym]]++] = static_cast<std::uint16_t>(sym);
    return true;
}

int DecodeSymbol(BitReader& br, const Huffman& h) {
    int code = 0;
    int first = 0;
    int index = 0;
    for (int len = 1; len <= 15; ++len) {
        const int bit = br.Bits(1);
        if (bit < 0) return -1;
        code |= bit;
        const int count = h.counts[len];
        if (code - first < count) return h.symbols[index + (code - first)];
        index += count;
        first = (first + count) << 1;
        code <<= 1;
    }
    return -1;
}

constexpr std::uint16_t kLengthBase[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
                                           35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
constexpr int kLengthExtra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
                                  3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
constexpr std::uint16_t kDistBase[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
                                        257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145,
                                        8193, 12289, 16385, 24577};
constexpr int kDistExtra[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
                                7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

// Inflates one raw deflate stream (no zlib wrapper) to exactly `expected`
// bytes. Returns false on any malformed input, overrun of `expected`, or a
// stream that ends short / without a final block.
bool InflateRaw(const std::uint8_t* src, std::size_t srcLen, std::size_t expected,
                std::vector<std::uint8_t>& out) {
    out.clear();
    if (expected > 0) out.reserve(expected);
    BitReader br{src, src + srcLen, 0, 0, false};
    bool finalBlock = false;
    while (!finalBlock) {
        const int bfinal = br.Bits(1);
        const int btype = br.Bits(2);
        if (bfinal < 0 || btype < 0) return false;
        finalBlock = bfinal != 0;
        if (btype == 0) {
            br.AlignToByte();
            const int len = br.Bits(16);
            const int nlen = br.Bits(16);
            if (len < 0 || nlen < 0 || len != ((~nlen) & 0xFFFF)) return false;
            for (int i = 0; i < len; ++i) {
                const int byte = br.Bits(8);
                if (byte < 0 || out.size() >= expected) return false;
                out.push_back(static_cast<std::uint8_t>(byte));
            }
            continue;
        }
        if (btype != 1 && btype != 2) return false;
        Huffman lit, dist;
        if (btype == 1) {
            std::uint8_t lengths[288] = {};
            for (int i = 0; i < 144; ++i) lengths[i] = 8;
            for (int i = 144; i < 256; ++i) lengths[i] = 9;
            for (int i = 256; i < 280; ++i) lengths[i] = 7;
            for (int i = 280; i < 288; ++i) lengths[i] = 8;
            if (!BuildHuffman(lit, lengths, 288)) return false;
            std::uint8_t distLengths[32];
            std::memset(distLengths, 5, sizeof(distLengths));
            if (!BuildHuffman(dist, distLengths, 32)) return false;
        } else {
            const int hlit = br.Bits(5);
            const int hdist = br.Bits(5);
            const int hclen = br.Bits(4);
            if (hlit < 0 || hdist < 0 || hclen < 0) return false;
            const int nLit = hlit + 257;
            const int nDist = hdist + 1;
            if (nLit > 286 || nDist > 32) return false;
            static constexpr int kOrder[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
            std::uint8_t clLengths[19] = {};
            for (int i = 0; i < hclen + 4; ++i) {
                const int v = br.Bits(3);
                if (v < 0) return false;
                clLengths[kOrder[i]] = static_cast<std::uint8_t>(v);
            }
            Huffman cl;
            if (!BuildHuffman(cl, clLengths, 19)) return false;
            std::uint8_t lengths[286 + 32] = {};
            const int total = nLit + nDist;
            int at = 0;
            while (at < total) {
                const int sym = DecodeSymbol(br, cl);
                if (sym < 0) return false;
                if (sym < 16) {
                    lengths[at++] = static_cast<std::uint8_t>(sym);
                } else if (sym == 16) {
                    if (at == 0) return false;
                    const int rep = br.Bits(2);
                    if (rep < 0 || at + 3 + rep > total) return false;
                    const std::uint8_t prev = lengths[at - 1];
                    for (int i = 0; i < 3 + rep; ++i) lengths[at++] = prev;
                } else if (sym == 17) {
                    const int rep = br.Bits(3);
                    if (rep < 0 || at + 3 + rep > total) return false;
                    for (int i = 0; i < 3 + rep; ++i) lengths[at++] = 0;
                } else {
                    const int rep = br.Bits(7);
                    if (rep < 0 || at + 11 + rep > total) return false;
                    for (int i = 0; i < 11 + rep; ++i) lengths[at++] = 0;
                }
            }
            if (lengths[256] == 0) return false;   // no end-of-block code
            if (!BuildHuffman(lit, lengths, nLit)) return false;
            if (!BuildHuffman(dist, lengths + nLit, nDist)) return false;
        }
        for (;;) {
            const int sym = DecodeSymbol(br, lit);
            if (sym < 0) return false;
            if (sym < 256) {
                if (out.size() >= expected) return false;
                out.push_back(static_cast<std::uint8_t>(sym));
            } else if (sym == 256) {
                break;
            } else {
                const int idx = sym - 257;
                if (idx >= 29) return false;
                int length = kLengthBase[idx];
                if (kLengthExtra[idx] > 0) {
                    const int extra = br.Bits(kLengthExtra[idx]);
                    if (extra < 0) return false;
                    length += extra;
                }
                const int dsym = DecodeSymbol(br, dist);
                if (dsym < 0 || dsym >= 30) return false;
                int distance = kDistBase[dsym];
                if (kDistExtra[dsym] > 0) {
                    const int extra = br.Bits(kDistExtra[dsym]);
                    if (extra < 0) return false;
                    distance += extra;
                }
                if (static_cast<std::size_t>(distance) > out.size()) return false;
                if (length < 0 || out.size() + static_cast<std::size_t>(length) > expected) return false;
                std::size_t from = out.size() - static_cast<std::size_t>(distance);
                for (int i = 0; i < length; ++i) out.push_back(out[from + static_cast<std::size_t>(i)]);
            }
        }
    }
    return !br.Failed && out.size() == expected;
}

// ---- HEIF structure ---------------------------------------------------------
struct Extent {
    std::uint64_t off = 0;
    std::uint64_t len = 0;
};
struct ItemLoc {
    std::uint32_t dref = 0;
    std::vector<Extent> extents;
};
struct Prop {
    char type[5] = {};
    std::size_t body = 0;
    std::size_t end = 0;
};
struct ItemInfo {
    char type[5] = {};
    std::string name;
};

// Parses one `iloc` body. `extraU16` selects Paint's empirical layout (one
// extra u16 per item before the extent count); the caller tries the plain
// layout first and this one second, accepting only a parse that lands
// exactly on the box end with sane extents.
bool ParseIloc(const std::vector<std::uint8_t>& b, const Box& iloc, bool extraU16,
               std::size_t idatSize, std::map<std::uint32_t, ItemLoc>& out) {
    Cursor c{b.data() + iloc.body, b.data() + iloc.end};
    std::uint32_t version = 0, sizing1 = 0, sizing2 = 0, count = 0;
    if (!c.U8(version) || !c.Skip(3) || !c.U8(sizing1) || !c.U8(sizing2)) return false;
    if (version > 2) return false;
    const int offsetSize = static_cast<int>(sizing1 >> 4);
    const int lengthSize = static_cast<int>(sizing1 & 15);
    const int baseSize = static_cast<int>(sizing2 >> 4);
    const int indexSize = (version == 1 || version == 2) ? static_cast<int>(sizing2 & 15) : 0;
    if (offsetSize > 8 || lengthSize > 8 || baseSize > 8 || indexSize > 8) return false;
    bool ok = false;
    if (version < 2) {
        ok = c.U16(count);
    } else {
        ok = c.U32(count);
    }
    if (!ok || count == 0 || count > 100000) return false;
    out.clear();
    for (std::uint32_t i = 0; i < count; ++i) {
        std::uint32_t id = 0;
        bool read = version < 2 ? c.U16(id) : c.U32(id);
        std::uint32_t dref = 0;
        if (read && (version == 1 || version == 2)) read = c.U16(dref);
        if (read && extraU16) read = c.Skip(2);
        std::uint64_t base = 0;
        if (read) read = c.Int(baseSize, base);
        std::uint32_t extentCount = 0;
        if (read) read = c.U16(extentCount);
        if (!read || extentCount == 0 || extentCount > 4096) return false;
        if (out.count(id) != 0) return false;
        ItemLoc loc;
        loc.dref = dref;
        if (dref > 1) return false;   // only file (0) and idat (1) are supported
        for (std::uint32_t e = 0; e < extentCount; ++e) {
            std::uint64_t eoff = 0, elen = 0;
            if (indexSize > 0 && !c.Skip(static_cast<std::size_t>(indexSize))) return false;
            if (!c.Int(offsetSize, eoff) || !c.Int(lengthSize, elen)) return false;
            if (eoff > UINT64_MAX - base) return false;
            const std::uint64_t start = base + eoff;
            const std::uint64_t limit = dref == 0 ? b.size() : idatSize;
            if (start > limit || elen > limit - start) return false;
            loc.extents.push_back(Extent{start, elen});
        }
        out[id] = std::move(loc);
    }
    return c.p == c.end;
}

// Concatenates one item's extents (file offsets for dref 0, idat offsets
// for dref 1). Bounds were validated during iloc parsing.
bool ItemBytes(const std::vector<std::uint8_t>& b, std::size_t idatBody, std::size_t idatEnd,
               const ItemLoc& loc, std::vector<std::uint8_t>& out) {
    out.clear();
    for (const Extent& e : loc.extents) {
        const std::size_t from = loc.dref == 0 ? static_cast<std::size_t>(e.off)
                                               : idatBody + static_cast<std::size_t>(e.off);
        const std::size_t to = from + static_cast<std::size_t>(e.len);
        if (to > b.size() || (loc.dref == 1 && to > idatEnd)) return false;
        out.insert(out.end(), b.begin() + static_cast<std::ptrdiff_t>(from),
                   b.begin() + static_cast<std::ptrdiff_t>(to));
    }
    return true;
}

bool BrandIsHeif(const std::uint8_t* brand) {
    const char* kBrands[] = {"mif1", "miaf", "msf1", "heic", "heis", "heix", "heim", "hevm", "avif", "avis"};
    for (const char* k : kBrands)
        if (std::memcmp(brand, k, 4) == 0) return true;
    return false;
}

std::unique_ptr<Image> DecodeUnciLayer(const std::vector<std::uint8_t>& b, std::size_t idatBody,
                                       std::size_t idatEnd, const std::map<std::uint32_t, ItemLoc>& locs,
                                       const std::map<std::uint32_t, std::vector<int>>& ipma,
                                       const std::vector<Prop>& props, std::uint32_t itemId, Size& layerSize) {
    const auto lit = locs.find(itemId);
    const auto ait = ipma.find(itemId);
    if (lit == locs.end() || ait == ipma.end()) return nullptr;
    const Prop* ispe = nullptr;
    const Prop* pixi = nullptr;
    const Prop* cmpc = nullptr;
    const Prop* colr = nullptr;
    const Prop* cmpd = nullptr;
    for (int index : ait->second) {
        if (index < 1 || static_cast<std::size_t>(index) > props.size()) return nullptr;
        const Prop& p = props[static_cast<std::size_t>(index) - 1];
        if (TypeIs(p.type, "ispe")) ispe = &p;
        else if (TypeIs(p.type, "pixi")) pixi = &p;
        else if (TypeIs(p.type, "cmpC")) cmpc = &p;
        else if (TypeIs(p.type, "colr")) colr = &p;
        else if (TypeIs(p.type, "cmpd")) cmpd = &p;
    }
    if (!ispe || !pixi) return nullptr;
    if (ispe->end - ispe->body < 12) return nullptr;
    const std::uint32_t width = U32At(b, ispe->body + 4);
    const std::uint32_t height = U32At(b, ispe->body + 8);
    if (width == 0 || height == 0 || width > 65536 || height > 65536) return nullptr;
    if (static_cast<std::uint64_t>(width) * height > kMaxPixels) return nullptr;
    // pixi: version/flags, channel count, bits per channel. Paint profile: 4 x 8.
    if (pixi->end - pixi->body < 5) return nullptr;
    const std::uint32_t channels = b[pixi->body + 4];
    if (channels != 4) return nullptr;
    for (std::uint32_t i = 0; i < channels; ++i) {
        if (pixi->body + 5 + i >= pixi->end || b[pixi->body + 5 + i] != 8) return nullptr;
    }
    if (colr) {
        // Only nclx with identity (RGB) matrix coefficients needs no conversion.
        if (colr->end - colr->body < 11 || std::memcmp(b.data() + colr->body, "nclx", 4) != 0) return nullptr;
        if (U16At(b, colr->body + 8) != 0) return nullptr;
    }
    // Channel order per stream position: 0=R, 1=G, 2=B, 3=A. Paint writes
    // BGRA; `cmpd` component ids map 4=B, 5=G, 6=R, 7=A (verified against
    // samples) and may be listed in any order.
    std::array<int, 4> order = {2, 1, 0, 3};   // B, G, R, A
    if (cmpd) {
        // Paint writes: u16 reserved, u16 count, u16 ids[]. A FullBox-style
        // layout (4-byte version/flags, count, ids) is accepted too; the
        // permutation check below decides which reading is real.
        const std::size_t cmpdSize = cmpd->end - cmpd->body;
        std::uint16_t ids[4] = {};
        bool parsed = false;
        const std::size_t bases[2] = {2, 4};
        for (std::size_t base : bases) {
            if (cmpdSize < base + 2) continue;
            const std::uint32_t count = U16At(b, cmpd->body + base);
            if (count != 4 || cmpdSize != base + 2 + 2 * count) continue;
            for (std::uint32_t i = 0; i < 4; ++i)
                ids[i] = U16At(b, cmpd->body + base + 2 + 2 * i);
            parsed = true;
            break;
        }
        if (!parsed) return nullptr;
        bool seen[8] = {};
        for (std::uint32_t i = 0; i < 4; ++i) {
            const std::uint32_t id = ids[i];
            int channel = -1;
            if (id == 4) channel = 2;
            else if (id == 5) channel = 1;
            else if (id == 6) channel = 0;
            else if (id == 7) channel = 3;
            if (channel < 0 || seen[channel]) return nullptr;
            seen[channel] = true;
            order[i] = channel;
        }
    }
    enum class Compression { Raw, Deflate };
    Compression compression = Compression::Raw;
    if (cmpc) {
        if (cmpc->end - cmpc->body < 8) return nullptr;
        if (std::memcmp(b.data() + cmpc->body + 4, "defl", 4) == 0) compression = Compression::Deflate;
        else if (std::memcmp(b.data() + cmpc->body + 4, "none", 4) != 0) return nullptr;
    }
    std::vector<std::uint8_t> blob;
    if (!ItemBytes(b, idatBody, idatEnd, lit->second, blob)) return nullptr;
    const std::size_t expected = static_cast<std::size_t>(width) * height * 4;
    std::vector<std::uint8_t> raw;
    if (compression == Compression::Deflate) {
        if (!InflateRaw(blob.data(), blob.size(), expected, raw)) return nullptr;
    } else {
        if (blob.size() != expected) return nullptr;
        raw = std::move(blob);
    }
    auto image = Image::Create(Size{static_cast<int>(width), static_cast<int>(height)});
    if (!image) return nullptr;
    std::uint32_t* px = image->Bitmap();
    const std::size_t count = static_cast<std::size_t>(width) * height;
    for (std::size_t i = 0; i < count; ++i) {
        std::uint8_t ch[4] = {};
        for (int s = 0; s < 4; ++s) ch[order[s]] = raw[i * 4 + static_cast<std::size_t>(s)];
        px[i] = MakeColor(ch[0], ch[1], ch[2], ch[3]).argb;
    }
    image->RefreshTransparency();
    layerSize = image->size();
    return image;
}

}  // namespace

PaintFileKind DetectPaintFileKind(const std::uint8_t* data, std::size_t size) {
    if (data == nullptr || size < 4) return PaintFileKind::Unknown;
    if (data[0] == 'P' && data[1] == 'K' && data[2] == 0x03 && data[3] == 0x04)
        return PaintFileKind::ZipBundle;
    if (size >= 12 && std::memcmp(data + 4, "ftyp", 4) == 0 && BrandIsHeif(data + 8))
        return PaintFileKind::HeifProject;
    return PaintFileKind::Unknown;
}

bool LooksLikePaintProject(const std::vector<std::uint8_t>& bytes) {
    return DetectPaintFileKind(bytes.data(), bytes.size()) == PaintFileKind::HeifProject;
}

std::unique_ptr<LayerStack> DecodePaintProject(const std::vector<std::uint8_t>& b) {
    if (!LooksLikePaintProject(b)) return nullptr;

    // Top level: ftyp (brand check, incl. compatible brands), meta, idat.
    std::size_t idatBody = 0, idatEnd = 0;
    bool haveIdat = false;
    Box meta{};
    bool haveMeta = false;
    bool first = true;
    for (std::size_t pos = 0; pos < b.size();) {
        Box box{};
        if (!NextBox(b, pos, b.size(), box)) return nullptr;
        if (first) {
            first = false;
            if (!TypeIs(box.type, "ftyp")) return nullptr;
            bool heif = box.end - box.body >= 8 && BrandIsHeif(b.data() + box.body);
            for (std::size_t off = box.body + 8; off + 4 <= box.end && !heif; off += 4)
                heif = BrandIsHeif(b.data() + off);
            if (!heif) return nullptr;
        } else if (TypeIs(box.type, "meta")) {
            meta = box;
            haveMeta = true;
        } else if (TypeIs(box.type, "idat")) {
            idatBody = box.body;
            idatEnd = box.end;
            haveIdat = true;
        }
        pos = box.end;
    }
    if (!haveMeta || meta.end - meta.body < 4) return nullptr;

    std::uint32_t primary = 0;
    bool havePrimary = false;
    std::map<std::uint32_t, ItemInfo> items;
    std::map<std::uint32_t, std::vector<std::uint32_t>> dimg;
    std::vector<Prop> props;
    std::map<std::uint32_t, std::vector<int>> ipma;
    Box ilocBox{};
    bool haveIloc = false;

    for (std::size_t pos = meta.body + 4; pos < meta.end;) {
        Box box{};
        if (!NextBox(b, pos, meta.end, box)) return nullptr;
        Cursor c{b.data() + box.body, b.data() + box.end};
        if (TypeIs(box.type, "pitm")) {
            std::uint32_t version = 0, id = 0;
            if (!c.U8(version) || !c.Skip(3)) return nullptr;
            const bool ok = version == 0 ? c.U16(id) : c.U32(id);
            if (!ok) return nullptr;
            primary = id;
            havePrimary = true;
        } else if (TypeIs(box.type, "iinf")) {
            std::uint32_t version = 0, count = 0;
            if (!c.U8(version) || !c.Skip(3)) return nullptr;
            if (!(version == 0 ? c.U16(count) : c.U32(count)) || count > 100000) return nullptr;
            for (std::uint32_t i = 0; i < count; ++i) {
                Box infe{};
                if (!NextBox(b, static_cast<std::size_t>(c.p - b.data()), box.end, infe)) return nullptr;
                if (!TypeIs(infe.type, "infe")) return nullptr;
                Cursor ic{b.data() + infe.body, b.data() + infe.end};
                std::uint32_t iver = 0, id = 0;
                if (!ic.U8(iver) || !ic.Skip(3)) return nullptr;
                const bool ok = iver == 3 ? ic.U32(id) : ic.U16(id);
                if (!ok) return nullptr;
                std::uint32_t prot = 0;
                if (!ic.U16(prot)) return nullptr;
                if (ic.Left() < 4) return nullptr;
                ItemInfo info;
                std::memcpy(info.type, ic.p, 4);
                ic.p += 4;
                while (ic.p < ic.end && *ic.p != 0) info.name.push_back(static_cast<char>(*ic.p++));
                if (items.count(id) != 0) return nullptr;
                items[id] = std::move(info);
                c.p = b.data() + infe.end;
            }
        } else if (TypeIs(box.type, "iloc")) {
            ilocBox = box;
            haveIloc = true;
        } else if (TypeIs(box.type, "idat")) {
            idatBody = box.body;
            idatEnd = box.end;
            haveIdat = true;
        } else if (TypeIs(box.type, "iprp")) {
            for (std::size_t ppos = box.body; ppos < box.end;) {
                Box inner{};
                if (!NextBox(b, ppos, box.end, inner)) return nullptr;
                if (TypeIs(inner.type, "ipco")) {
                    for (std::size_t qpos = inner.body; qpos < inner.end;) {
                        Box prop{};
                        if (!NextBox(b, qpos, inner.end, prop)) return nullptr;
                        Prop record;
                        std::memcpy(record.type, prop.type, 5);
                        record.body = prop.body;
                        record.end = prop.end;
                        props.push_back(record);
                        qpos = prop.end;
                    }
                } else if (TypeIs(inner.type, "ipma")) {
                    Cursor mc{b.data() + inner.body, b.data() + inner.end};
                    std::uint32_t version = 0, flags24 = 0, count = 0;
                    if (!mc.U8(version) || !mc.U8(flags24)) return nullptr;
                    flags24 <<= 16;
                    std::uint32_t flagByte = 0;
                    if (!mc.U8(flagByte)) return nullptr;
                    flags24 |= flagByte << 8;
                    if (!mc.U8(flagByte)) return nullptr;
                    flags24 |= flagByte;
                    if (!mc.U32(count)) return nullptr;
                    if (count > 100000) return nullptr;
                    const bool wideIndex = (flags24 & 1) != 0;
                    for (std::uint32_t i = 0; i < count; ++i) {
                        std::uint32_t id = 0, assocCount = 0;
                        const bool ok = version < 1 ? mc.U16(id) : mc.U32(id);
                        if (!ok || !mc.U8(assocCount)) return nullptr;
                        std::vector<int> assocs;
                        for (std::uint32_t a = 0; a < assocCount; ++a) {
                            std::uint32_t v = 0;
                            if (!(wideIndex ? mc.U16(v) : mc.U8(v))) return nullptr;
                            const std::uint32_t index = wideIndex ? (v & 0x7FFFu) : (v & 0x7Fu);
                            if (index == 0 || index > props.size()) return nullptr;
                            assocs.push_back(static_cast<int>(index));
                        }
                        ipma[id] = std::move(assocs);
                    }
                    if (mc.p != mc.end) return nullptr;
                }
                ppos = inner.end;
            }
        } else if (TypeIs(box.type, "iref")) {
            std::uint32_t version = 0;
            if (!c.U8(version) || !c.Skip(3)) return nullptr;
            for (std::size_t rpos = static_cast<std::size_t>(c.p - b.data()); rpos < box.end;) {
                Box ref{};
                if (!NextBox(b, rpos, box.end, ref)) return nullptr;
                Cursor rc{b.data() + ref.body, b.data() + ref.end};
                std::uint32_t from = 0, refCount = 0;
                const bool ok = version == 0 ? (rc.U16(from) && rc.U16(refCount))
                                             : (rc.U32(from) && rc.U32(refCount));
                if (!ok || refCount > 100000) return nullptr;
                std::vector<std::uint32_t> refs;
                for (std::uint32_t i = 0; i < refCount; ++i) {
                    std::uint32_t to = 0;
                    if (!(version == 0 ? rc.U16(to) : rc.U32(to))) return nullptr;
                    refs.push_back(to);
                }
                if (TypeIs(ref.type, "dimg")) dimg[from] = std::move(refs);
                rpos = ref.end;
            }
        }
        pos = box.end;
    }
    if (!haveIloc) return nullptr;
    const std::size_t idatSize = haveIdat ? idatEnd - idatBody : 0;
    std::map<std::uint32_t, ItemLoc> locs;
    if (!ParseIloc(b, ilocBox, false, idatSize, locs) &&
        !ParseIloc(b, ilocBox, true, idatSize, locs))
        return nullptr;

    if (!havePrimary) {
        for (const auto& [id, info] : items) {
            if (TypeIs(info.type, "iovl")) {
                primary = id;
                havePrimary = true;
                break;
            }
        }
    }
    if (!havePrimary || items.count(primary) == 0) return nullptr;

    std::vector<std::uint32_t> layerIds;
    std::vector<std::pair<int, int>> offsets;
    Size canvas{0, 0};
    Color background = palette::White();
    bool haveBackground = false;
    if (TypeIs(items[primary].type, "iovl")) {
        const auto dit = dimg.find(primary);
        if (dit == dimg.end() || dit->second.empty() || dit->second.size() > kMaxLayers) return nullptr;
        layerIds = dit->second;
        offsets.assign(layerIds.size(), {0, 0});
        const auto lit = locs.find(primary);
        if (lit == locs.end()) return nullptr;
        std::vector<std::uint8_t> blob;
        if (!ItemBytes(b, idatBody, idatEnd, lit->second, blob)) return nullptr;
        if (blob.size() >= 14) {
            canvas = Size{static_cast<int>(U16At(blob, 10)), static_cast<int>(U16At(blob, 12))};
            if (blob.size() == 14 + 4 * layerIds.size()) {
                auto s16 = [&blob](std::size_t off) {
                    const std::uint32_t v = U16At(blob, off);
                    return v >= 0x8000 ? static_cast<int>(v) - 0x10000 : static_cast<int>(v);
                };
                for (std::size_t i = 0; i < layerIds.size(); ++i)
                    offsets[i] = {s16(14 + 4 * i), s16(16 + 4 * i)};
            }
        }
        if (blob.size() >= 6) {
            background = MakeColor(blob[2], blob[3], blob[4], blob[5]);
            haveBackground = blob[5] != 0;
        }
    } else if (TypeIs(items[primary].type, "unci")) {
        layerIds = {primary};
        offsets = {{0, 0}};
    } else {
        return nullptr;
    }
    if (layerIds.empty() || layerIds.size() > kMaxLayers) return nullptr;

    std::vector<std::unique_ptr<Image>> decoded;
    for (std::uint32_t id : layerIds) {
        const auto iit = items.find(id);
        if (iit == items.end() || !TypeIs(iit->second.type, "unci")) return nullptr;
        Size layerSize{0, 0};
        auto image = DecodeUnciLayer(b, idatBody, idatEnd, locs, ipma, props, id, layerSize);
        if (!image) return nullptr;
        if (decoded.empty() && (canvas.w == 0 || canvas.h == 0)) canvas = layerSize;
        decoded.push_back(std::move(image));
    }
    if (canvas.w <= 0 || canvas.h <= 0 || canvas.w > 65536 || canvas.h > 65536) return nullptr;
    if (static_cast<std::uint64_t>(canvas.w) * canvas.h > kMaxPixels) return nullptr;

    auto stack = std::make_unique<LayerStack>(canvas);
    if (haveBackground) {
        stack->GetBackground().color = background;
        stack->GetBackground().visible = true;
    }
    for (std::size_t i = 0; i < decoded.size(); ++i) {
        std::unique_ptr<Image> image = std::move(decoded[i]);
        if (image->size().w != canvas.w || image->size().h != canvas.h ||
            offsets[i].first != 0 || offsets[i].second != 0) {
            auto placed = Image::Create(canvas, Color{0});
            if (!placed) return nullptr;
            const int ox = offsets[i].first;
            const int oy = offsets[i].second;
            for (int y = 0; y < image->height(); ++y) {
                const int ty = oy + y;
                if (ty < 0 || ty >= canvas.h) continue;
                for (int x = 0; x < image->width(); ++x) {
                    const int tx = ox + x;
                    if (tx < 0 || tx >= canvas.w) continue;
                    placed->SetPixel(Point{tx, ty}, image->GetPixel(Point{x, y}));
                }
            }
            placed->RefreshTransparency();
            image = std::move(placed);
        }
        std::string name = items[layerIds[i]].name;
        if (name.empty()) name = "Layer " + std::to_string(i + 1);
        stack->InsertLayer(std::move(image), name);
    }
    return stack;
}

std::unique_ptr<LayerStack> LoadPaintProject(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return nullptr;
    std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(file)),
                                    std::istreambuf_iterator<char>());
    if (!LooksLikePaintProject(bytes)) return nullptr;
    return DecodePaintProject(bytes);
}

bool InflateRawDeflate(const std::uint8_t* src, std::size_t srcLen, std::size_t expected,
                       std::vector<std::uint8_t>& out) {
    return InflateRaw(src, srcLen, expected, out);
}

namespace {

// ---- .paint writer ----------------------------------------------------------
// Emits exactly the layout the importer (and the Session 258 samples) use:
// ftyp(mif1), meta(hdlr, pitm, iinf, iloc in Paint's layout, iprp, iref,
// idat with the iovl payload), mdat with one raw-deflate BGRA stream per
// layer. Deflate uses stored blocks: larger than Paint's own output, but a
// plain RFC 1951 stream any inflater reads.
struct BoxWriter {
    std::vector<std::uint8_t> b;
    void U8(std::uint32_t v) { b.push_back(static_cast<std::uint8_t>(v)); }
    void U16(std::uint32_t v) { U8(v >> 8); U8(v); }
    void U32(std::uint32_t v) { U16(v >> 16); U16(v & 0xFFFF); }
    void FourCC(const char* s) { for (int i = 0; i < 4; ++i) U8(static_cast<std::uint8_t>(s[i])); }
    void Bytes(const std::uint8_t* p, std::size_t n) { b.insert(b.end(), p, p + n); }
    void Zeros(std::size_t n) { b.insert(b.end(), n, 0); }
    std::size_t BoxBegin(const char* type) {
        const std::size_t at = b.size();
        U32(0);
        FourCC(type);
        return at;
    }
    void BoxEnd(std::size_t at) {
        const std::uint32_t size = static_cast<std::uint32_t>(b.size() - at);
        b[at] = static_cast<std::uint8_t>(size >> 24);
        b[at + 1] = static_cast<std::uint8_t>(size >> 16);
        b[at + 2] = static_cast<std::uint8_t>(size >> 8);
        b[at + 3] = static_cast<std::uint8_t>(size);
    }
};

std::vector<std::uint8_t> DeflateStoredBlocks(const std::uint8_t* data, std::size_t size) {
    std::vector<std::uint8_t> out;
    out.reserve(size + size / 65535 * 5 + 5);
    std::size_t at = 0;
    do {
        const std::size_t chunk = std::min<std::size_t>(size - at, 65535);
        const bool finalBlock = at + chunk == size;
        out.push_back(finalBlock ? 1 : 0);   // BFINAL, BTYPE=00, then padding to the byte
        const auto len = static_cast<std::uint16_t>(chunk);
        const auto nlen = static_cast<std::uint16_t>(~len);
        out.push_back(static_cast<std::uint8_t>(len));
        out.push_back(static_cast<std::uint8_t>(len >> 8));
        out.push_back(static_cast<std::uint8_t>(nlen));
        out.push_back(static_cast<std::uint8_t>(nlen >> 8));
        out.insert(out.end(), data + at, data + at + chunk);
        at += chunk;
    } while (at < size);
    return out;
}

}  // namespace

std::vector<std::uint8_t> EncodePaintProject(const LayerStack& stack) {
    const int w = stack.size().w;
    const int h = stack.size().h;
    const std::size_t n = stack.Layers().size();
    if (w <= 0 || h <= 0 || w > 65535 || h > 65535) return {};
    if (static_cast<std::uint64_t>(w) * h > kMaxPixels) return {};
    if (n == 0 || n > kMaxLayers) return {};
    if (!stack.Groups().empty() || !stack.GetGuides().Empty()) return {};
    for (const ImageLayer& layer : stack.Layers()) {
        const LayerMetadata& m = layer.Metadata();
        if (layer.Bitmap().width() != w || layer.Bitmap().height() != h) return {};
        // No proven place in the format for any of these: refuse rather
        // than write a file that silently loses them.
        if (!m.visible || m.blend != 0 || m.opacity != 100 || layer.mask || m.style.Any() ||
            m.adjust != 0 || m.group != 0 || !m.text.empty())
            return {};
    }

    // One BGRA deflate stream per layer, bottom first.
    std::vector<std::vector<std::uint8_t>> streams;
    streams.reserve(n);
    for (const ImageLayer& layer : stack.Layers()) {
        std::vector<std::uint8_t> bgra(static_cast<std::size_t>(w) * h * 4);
        const std::uint32_t* px = layer.Bitmap().Bitmap();
        for (std::size_t i = 0; i < static_cast<std::size_t>(w) * h; ++i) {
            bgra[i * 4] = static_cast<std::uint8_t>(px[i]);
            bgra[i * 4 + 1] = static_cast<std::uint8_t>(px[i] >> 8);
            bgra[i * 4 + 2] = static_cast<std::uint8_t>(px[i] >> 16);
            bgra[i * 4 + 3] = static_cast<std::uint8_t>(px[i] >> 24);
        }
        streams.push_back(DeflateStoredBlocks(bgra.data(), bgra.size()));
    }

    const std::uint32_t iovlId = static_cast<std::uint32_t>(n) + 1;
    // iovl payload: version, background colour, canvas size, (0,0) per layer.
    BoxWriter iovl;
    iovl.U16(0);
    const Color bg = stack.GetBackground().color;
    iovl.U8(Red(bg));
    iovl.U8(Green(bg));
    iovl.U8(Blue(bg));
    iovl.U8(stack.GetBackground().visible ? Alpha(bg) : 0);
    iovl.Zeros(4);
    iovl.U16(static_cast<std::uint32_t>(w));
    iovl.U16(static_cast<std::uint32_t>(h));
    iovl.Zeros(4 * n);

    // Properties in emission order (1-based ipma indices).
    struct PropBody { const char* type; std::vector<std::uint8_t> body; };
    std::vector<PropBody> props;
    {
        BoxWriter p; p.U32(0); p.FourCC("defl"); p.U8(0);
        props.push_back({"cmpC", p.b});
    }
    const int cmpCIndex = 1;
    std::vector<int> ispeIndex(n), pixiIndex(n);
    for (std::size_t i = 0; i < n; ++i) {
        BoxWriter p; p.U32(0); p.U32(static_cast<std::uint32_t>(w)); p.U32(static_cast<std::uint32_t>(h));
        props.push_back({"ispe", p.b});
        ispeIndex[i] = static_cast<int>(props.size());
        BoxWriter q; q.U32(0); q.U8(4); q.U8(8); q.U8(8); q.U8(8); q.U8(8);
        props.push_back({"pixi", q.b});
        pixiIndex[i] = static_cast<int>(props.size());
    }
    int colrIndex = 0, cmpdIndex = 0, uncCIndex = 0;
    {
        BoxWriter p; p.FourCC("nclx"); p.U16(1); p.U16(13); p.U16(0); p.U8(0x80);
        props.push_back({"colr", p.b});
        colrIndex = static_cast<int>(props.size());
        BoxWriter d; d.U16(0); d.U16(4); d.U16(4); d.U16(5); d.U16(6); d.U16(7);   // B,G,R,A
        props.push_back({"cmpd", d.b});
        cmpdIndex = static_cast<int>(props.size());
        BoxWriter u; u.U32(0); u.FourCC("gene"); u.Zeros(16);
        props.push_back({"uncC", u.b});
        uncCIndex = static_cast<int>(props.size());
    }
    // ipma association indices fit a byte (7 bits + essential flag) only
    // while the property count stays small; beyond that use the wide form.
    const bool wideIpma = props.size() > 127;

    BoxWriter meta;
    meta.U32(0);   // meta FullBox version/flags
    {
        const std::size_t at = meta.BoxBegin("hdlr");
        meta.U32(0); meta.U32(0); meta.FourCC("pict"); meta.Zeros(12); meta.U8(0);
        meta.BoxEnd(at);
    }
    {
        const std::size_t at = meta.BoxBegin("pitm");
        meta.U32(0);
        meta.U16(iovlId);
        meta.BoxEnd(at);
    }
    {
        const std::size_t at = meta.BoxBegin("iinf");
        meta.U32(0);
        meta.U16(static_cast<std::uint32_t>(n) + 1);
        for (std::uint32_t i = 1; i <= n + 1; ++i) {
            const std::size_t iat = meta.BoxBegin("infe");
            meta.U32(0x02000000);
            meta.U16(i);
            meta.U16(0);
            meta.FourCC(i == iovlId ? "iovl" : "unci");
            meta.U8(0);   // empty item name, like Paint
            meta.BoxEnd(iat);
        }
        meta.BoxEnd(at);
    }
    std::vector<std::size_t> ilocPatch;
    {
        const std::size_t at = meta.BoxBegin("iloc");
        meta.U32(0x01000000);   // version 1
        meta.U8(0x44);          // offset_size = length_size = 4
        meta.U8(0);             // base_offset_size = index_size = 0
        meta.U16(static_cast<std::uint32_t>(n) + 1);
        for (std::uint32_t i = 1; i <= n + 1; ++i) {
            const bool isIovl = i == iovlId;
            meta.U16(i);
            meta.U16(isIovl ? 1 : 0);   // data_reference_index (1 = idat)
            meta.U16(0);                // Paint's extra u16
            meta.U16(1);                // extent_count
            ilocPatch.push_back(meta.b.size());
            meta.U32(0);                // offset, patched for mdat items below
            meta.U32(static_cast<std::uint32_t>(isIovl ? iovl.b.size()
                                                       : streams[i - 1].size()));
        }
        meta.BoxEnd(at);
    }
    {
        const std::size_t at = meta.BoxBegin("iprp");
        const std::size_t cat = meta.BoxBegin("ipco");
        for (const PropBody& prop : props) {
            const std::size_t pat = meta.BoxBegin(prop.type);
            meta.Bytes(prop.body.data(), prop.body.size());
            meta.BoxEnd(pat);
        }
        meta.BoxEnd(cat);
        const std::size_t iat = meta.BoxBegin("ipma");
        meta.U32(wideIpma ? 1 : 0);   // flags bit 0: 15-bit association indices
        meta.U32(static_cast<std::uint32_t>(n));
        for (std::size_t i = 0; i < n; ++i) {
            meta.U16(static_cast<std::uint32_t>(i) + 1);
            const int assocs[6] = {cmpCIndex | 0x8000, ispeIndex[i], colrIndex,
                                   cmpdIndex | 0x8000, uncCIndex | 0x8000, pixiIndex[i]};
            meta.U8(6);
            for (int assoc : assocs) {
                if (wideIpma) meta.U16(static_cast<std::uint32_t>(assoc));
                else meta.U8(static_cast<std::uint32_t>(assoc & 0x80 ? (assoc & 0x7F) | 0x80
                                                                      : assoc));
            }
        }
        meta.BoxEnd(iat);
        meta.BoxEnd(at);
    }
    {
        const std::size_t rat = meta.BoxBegin("iref");
        meta.U32(0);
        const std::size_t dat = meta.BoxBegin("dimg");
        meta.U16(iovlId);
        meta.U16(static_cast<std::uint32_t>(n));
        for (std::uint32_t i = 1; i <= n; ++i) meta.U16(i);
        meta.BoxEnd(dat);
        meta.BoxEnd(rat);
        const std::size_t idat = meta.BoxBegin("idat");
        meta.Bytes(iovl.b.data(), iovl.b.size());
        meta.BoxEnd(idat);
    }

    BoxWriter ftyp;
    {
        const std::size_t at = ftyp.BoxBegin("ftyp");
        ftyp.FourCC("mif1");
        ftyp.U32(0);
        ftyp.FourCC("mif1");
        ftyp.FourCC("miaf");
        ftyp.BoxEnd(at);
    }
    // Patch iloc offsets: absolute file offsets of the mdat payloads.
    std::uint64_t running = ftyp.b.size() + 8 + meta.b.size() + 8;   // meta + mdat headers
    for (std::size_t i = 0; i < n; ++i) {
        if (running > 0xFFFFFFFFULL) return {};
        const std::size_t patchAt = ilocPatch[i];
        meta.b[patchAt] = static_cast<std::uint8_t>(running >> 24);
        meta.b[patchAt + 1] = static_cast<std::uint8_t>(running >> 16);
        meta.b[patchAt + 2] = static_cast<std::uint8_t>(running >> 8);
        meta.b[patchAt + 3] = static_cast<std::uint8_t>(running);
        running += streams[i].size();
    }
    if (running > 0xFFFFFFFFULL) return {};

    std::vector<std::uint8_t> file = ftyp.b;
    {
        BoxWriter wrapped;
        const std::size_t at = wrapped.BoxBegin("meta");
        wrapped.Bytes(meta.b.data(), meta.b.size());
        wrapped.BoxEnd(at);
        file.insert(file.end(), wrapped.b.begin(), wrapped.b.end());
    }
    {
        BoxWriter mdat;
        const std::size_t at = mdat.BoxBegin("mdat");
        for (const auto& stream : streams) mdat.Bytes(stream.data(), stream.size());
        mdat.BoxEnd(at);
        file.insert(file.end(), mdat.b.begin(), mdat.b.end());
    }
    return file;
}

bool SavePaintProject(const LayerStack& stack, const std::filesystem::path& path) {
    const std::vector<std::uint8_t> bytes = EncodePaintProject(stack);
    if (bytes.empty()) return false;
    std::ofstream file(path, std::ios::binary);
    if (!file) return false;
    file.write(reinterpret_cast<const char*>(bytes.data()),
               static_cast<std::streamsize>(bytes.size()));
    return static_cast<bool>(file);
}

}  // namespace pr
