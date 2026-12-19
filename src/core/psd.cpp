#include "psd.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <map>
#include <utility>

#include "paint_import.h"   // InflateRawDeflate for the ZIP compression modes

namespace pr {
namespace {

// Bounds-checked big-endian reader over the file bytes.
struct Reader {
    const std::uint8_t* p = nullptr;
    const std::uint8_t* end = nullptr;

    std::size_t Left() const { return static_cast<std::size_t>(end - p); }
    bool U8(unsigned& v) {
        if (Left() < 1) return false;
        v = *p++;
        return true;
    }
    bool U16(unsigned& v) {
        if (Left() < 2) return false;
        v = (static_cast<unsigned>(p[0]) << 8) | p[1];
        p += 2;
        return true;
    }
    bool I16(int& v) {
        unsigned u = 0;
        if (!U16(u)) return false;
        v = u >= 0x8000 ? static_cast<int>(u) - 0x10000 : static_cast<int>(u);
        return true;
    }
    bool U32(unsigned& v) {
        if (Left() < 4) return false;
        v = (static_cast<unsigned>(p[0]) << 24) | (static_cast<unsigned>(p[1]) << 16) |
            (static_cast<unsigned>(p[2]) << 8) | p[3];
        p += 4;
        return true;
    }
    bool I32(int& v) {
        unsigned u = 0;
        if (!U32(u)) return false;
        v = static_cast<int>(u);
        return true;
    }
    bool U64(std::uint64_t& v) {
        if (Left() < 8) return false;
        v = 0;
        for (int i = 0; i < 8; ++i) v = (v << 8) | *p++;
        return true;
    }
    // A section length: 4 bytes in PSD, 8 in PSB where the format widens it.
    bool Length(bool wide, std::uint64_t& v) {
        if (wide) return U64(v);
        unsigned u = 0;
        if (!U32(u)) return false;
        v = u;
        return true;
    }
    bool Skip(std::uint64_t n) {
        if (n > Left()) return false;
        p += static_cast<std::size_t>(n);
        return true;
    }
    bool Tag(char out[5]) {
        if (Left() < 4) return false;
        std::memcpy(out, p, 4);
        out[4] = '\0';
        p += 4;
        return true;
    }
};

// PackBits (the RLE Photoshop uses) for one row: expands exactly `n` bytes.
bool UnpackBits(const std::uint8_t*& src, const std::uint8_t* end, std::uint8_t* dst, std::size_t n) {
    std::size_t written = 0;
    while (written < n) {
        if (src >= end) return false;
        const int ctrl = static_cast<signed char>(*src++);
        if (ctrl >= 0) {
            const std::size_t count = static_cast<std::size_t>(ctrl) + 1;
            if (static_cast<std::size_t>(end - src) < count || written + count > n) return false;
            std::memcpy(dst + written, src, count);
            src += count;
            written += count;
        } else if (ctrl != -128) {   // -128 is a no-op
            const std::size_t count = static_cast<std::size_t>(1 - ctrl);
            if (src >= end || written + count > n) return false;
            std::memset(dst + written, *src++, count);
            written += count;
        }
    }
    return true;
}

struct Header {
    bool psb = false;
    unsigned channels = 0;
    unsigned height = 0;
    unsigned width = 0;
    unsigned depth = 0;   // 8, 16 or 32 (float)
    unsigned mode = 0;    // 1 grey, 3 RGB, 4 CMYK
    unsigned colorChannels = 0;
    // Byte ranges of the layer/mask section and the composite image data.
    const std::uint8_t* layerSection = nullptr;
    const std::uint8_t* layerSectionEnd = nullptr;
    const std::uint8_t* imageData = nullptr;
};

// Parses the header and walks the three length-prefixed sections. The
// layer/mask length is the one field PSB widens to 8 bytes here.
bool ParseHeader(const std::vector<std::uint8_t>& bytes, Header& h) {
    Reader r{bytes.data(), bytes.data() + bytes.size()};
    char sig[5] = {};
    unsigned version = 0;
    if (!r.Tag(sig) || std::memcmp(sig, "8BPS", 4) != 0) return false;
    if (!r.U16(version) || (version != 1 && version != 2)) return false;
    h.psb = version == 2;
    if (!r.Skip(6)) return false;   // reserved
    if (!r.U16(h.channels) || !r.U32(h.height) || !r.U32(h.width) || !r.U16(h.depth) ||
        !r.U16(h.mode))
        return false;
    if (h.width == 0 || h.height == 0 || h.channels < 1 || h.channels > 56) return false;
    if (static_cast<std::uint64_t>(h.width) * h.height > 120000000ULL) return false;
    if (h.depth != 8 && h.depth != 16 && h.depth != 32) return false;
    if (h.mode != 1 && h.mode != 3 && h.mode != 4) return false;   // grey, RGB, CMYK
    h.colorChannels = h.mode == 3 ? 3u : h.mode == 4 ? 4u : 1u;
    for (int section = 0; section < 3; ++section) {
        std::uint64_t length = 0;
        if (!r.Length(section == 2 && h.psb, length)) return false;
        if (section == 2) {
            if (length > r.Left()) return false;
            h.layerSection = r.p;
            h.layerSectionEnd = r.p + static_cast<std::size_t>(length);
        }
        if (!r.Skip(length)) return false;
    }
    h.imageData = r.p;
    return true;
}

// Decodes one channel plane of `width` x `height` samples from a bounded
// span into 8-bit values. `compression` is the Photoshop code (0 raw,
// 1 RLE, 2 ZIP, 3 ZIP with prediction); the span for RLE starts with the
// per-row byte counts (u16 in PSD, u32 in PSB). For the composite the
// caller slices each plane's span out of the shared stream itself (see
// DecodeComposite); layer channels arrive as their own spans.
// Undoes the "ZIP with prediction" step for one row of `width` samples.
void UndoPrediction(std::uint8_t* row, unsigned width, unsigned depth) {
    if (depth == 8) {
        for (unsigned x = 1; x < width; ++x) row[x] = static_cast<std::uint8_t>(row[x] + row[x - 1]);
    } else if (depth == 16) {
        for (unsigned x = 1; x < width; ++x) {
            const unsigned prev = (row[2 * (x - 1)] << 8) | row[2 * (x - 1) + 1];
            const unsigned diff = (row[2 * x] << 8) | row[2 * x + 1];
            const unsigned v = (prev + diff) & 0xFFFF;
            row[2 * x] = static_cast<std::uint8_t>(v >> 8);
            row[2 * x + 1] = static_cast<std::uint8_t>(v);
        }
    } else {
        // 32-bit float: the differences run over the bytes of the whole row, and the row holds
        // all first bytes, then all second bytes, and so on; put the samples back together.
        const std::size_t rowBytes = static_cast<std::size_t>(width) * 4;
        for (std::size_t i = 1; i < rowBytes; ++i) row[i] = static_cast<std::uint8_t>(row[i] + row[i - 1]);
        std::vector<std::uint8_t> tmp(rowBytes);
        for (unsigned x = 0; x < width; ++x)
            for (unsigned b = 0; b < 4; ++b) tmp[static_cast<std::size_t>(x) * 4 + b] = row[static_cast<std::size_t>(b) * width + x];
        std::memcpy(row, tmp.data(), rowBytes);
    }
}

// One big-endian float sample (0..1 = black..white, linear light) as an 8-bit display value.
std::uint8_t FloatSampleTo8(const std::uint8_t* p) {
    const std::uint32_t bits = (static_cast<std::uint32_t>(p[0]) << 24) | (static_cast<std::uint32_t>(p[1]) << 16) |
                               (static_cast<std::uint32_t>(p[2]) << 8) | p[3];
    float f;
    std::memcpy(&f, &bits, sizeof f);
    if (!(f > 0.0f)) return 0;   // also catches NaN
    if (f >= 1.0f) return 255;
    const double v = f <= 0.0031308 ? 12.92 * f : 1.055 * std::pow(static_cast<double>(f), 1.0 / 2.4) - 0.055;
    return static_cast<std::uint8_t>(std::lround(v * 255.0));
}

bool DecodePlane(const std::uint8_t* src, const std::uint8_t* end, unsigned compression,
                 bool psb, unsigned width, unsigned height, unsigned depth,
                 std::vector<std::uint8_t>& out) {
    const std::size_t bytesPerSample = depth / 8;
    const std::size_t rowBytes = static_cast<std::size_t>(width) * bytesPerSample;
    const std::size_t planeBytes = rowBytes * height;
    if (width == 0 || height == 0) {   // an empty layer rectangle
        out.clear();
        return true;
    }
    std::vector<std::uint8_t> raw;
    if (compression == 0) {
        if (static_cast<std::size_t>(end - src) < planeBytes) return false;
        raw.assign(src, src + planeBytes);
    } else if (compression == 1) {
        Reader r{src, end};
        std::vector<std::uint64_t> rowCounts(height);
        // The counts must fit in the span before anything is allocated from them.
        if (height > r.Left() / (psb ? 4 : 2)) return false;
        for (unsigned y = 0; y < height; ++y) {
            if (psb) {
                unsigned n = 0;
                if (!r.U32(n)) return false;
                rowCounts[y] = n;
            } else {
                unsigned n = 0;
                if (!r.U16(n)) return false;
                rowCounts[y] = n;
            }
        }
        std::uint64_t need = 0;
        for (std::uint64_t n : rowCounts) need += n;
        if (need > r.Left()) return false;
        raw.resize(planeBytes);
        for (unsigned y = 0; y < height; ++y) {
            const std::uint8_t* rowEnd = r.p + static_cast<std::size_t>(rowCounts[y]);
            const std::uint8_t* rowSrc = r.p;
            if (!UnpackBits(rowSrc, rowEnd, raw.data() + static_cast<std::size_t>(y) * rowBytes,
                            rowBytes))
                return false;
            r.p = rowEnd;
        }
    } else if (compression == 2 || compression == 3) {
        // A zlib stream: 2 header bytes, raw deflate, Adler-32 (not checked;
        // the inflate itself must produce exactly the plane).
        if (static_cast<std::size_t>(end - src) < 2) return false;
        if (!InflateRawDeflate(src + 2, static_cast<std::size_t>(end - src) - 2, planeBytes, raw))
            return false;
        if (compression == 3) {
            // Prediction: each sample was stored as its difference from the previous one in the row.
            for (unsigned y = 0; y < height; ++y)
                UndoPrediction(raw.data() + static_cast<std::size_t>(y) * rowBytes, width, depth);
        }
    } else {
        return false;
    }
    out.resize(static_cast<std::size_t>(width) * height);
    if (depth == 8) {
        std::memcpy(out.data(), raw.data(), out.size());
    } else if (depth == 32) {
        for (std::size_t i = 0; i < out.size(); ++i) out[i] = FloatSampleTo8(raw.data() + 4 * i);
    } else {
        for (std::size_t i = 0; i < out.size(); ++i) {
            const unsigned v = (raw[2 * i] << 8) | raw[2 * i + 1];
            out[i] = static_cast<std::uint8_t>((v * 255 + 32767) / 65535);
        }
    }
    return true;
}

// Builds an ARGB image from decoded 8-bit planes. `planes` holds the colour
// channels in file order and, when present, alpha after them; a missing
// plane reads as `missing` (0 for colour, 255 for alpha).
std::unique_ptr<Image> PlanesToImage(const Header& h, unsigned width, unsigned height,
                                     const std::map<int, std::vector<std::uint8_t>>& planes) {
    auto out = Image::Create(Size{static_cast<int>(width), static_cast<int>(height)});
    if (!out) return nullptr;
    auto sample = [&planes](int id, std::size_t i, int missing) {
        const auto it = planes.find(id);
        return it == planes.end() ? missing : static_cast<int>(it->second[i]);
    };
    std::uint32_t* px = out->Bitmap();
    const std::size_t count = static_cast<std::size_t>(width) * height;
    for (std::size_t i = 0; i < count; ++i) {
        const int c0 = sample(0, i, 0);
        const int a = sample(-1, i, 255);
        if (h.mode == 1) {
            px[i] = (static_cast<std::uint32_t>(a) << 24) | (static_cast<std::uint32_t>(c0) << 16) |
                    (static_cast<std::uint32_t>(c0) << 8) | static_cast<std::uint32_t>(c0);
        } else if (h.mode == 3) {
            const int c1 = sample(1, i, 0), c2 = sample(2, i, 0);
            px[i] = (static_cast<std::uint32_t>(a) << 24) | (static_cast<std::uint32_t>(c0) << 16) |
                    (static_cast<std::uint32_t>(c1) << 8) | static_cast<std::uint32_t>(c2);
        } else {   // CMYK -> RGB; Photoshop stores CMYK inverted
            const int c1 = sample(1, i, 0), c2 = sample(2, i, 0), k = sample(3, i, 0);
            const int rr = (255 - c0) * (255 - k) / 255;
            const int gg = (255 - c1) * (255 - k) / 255;
            const int bb = (255 - c2) * (255 - k) / 255;
            px[i] = (static_cast<std::uint32_t>(a) << 24) | (static_cast<std::uint32_t>(rr) << 16) |
                    (static_cast<std::uint32_t>(gg) << 8) | static_cast<std::uint32_t>(bb);
        }
    }
    out->RefreshTransparency();
    return out;
}

std::unique_ptr<Image> DecodeComposite(const std::vector<std::uint8_t>& bytes, const Header& h) {
    Reader r{h.imageData, bytes.data() + bytes.size()};
    unsigned compression = 0;
    if (!r.U16(compression) || compression > 3) return nullptr;
    const unsigned wanted = std::min<unsigned>(h.channels, h.colorChannels + 1);
    std::map<int, std::vector<std::uint8_t>> planes;
    const std::size_t bytesPerSample = h.depth / 8;
    const std::size_t planeBytes = static_cast<std::size_t>(h.width) * h.height * bytesPerSample;

    if (compression == 0) {
        // Planes back to back; the whole stream must be in the file first.
        if (static_cast<std::uint64_t>(h.channels) * planeBytes > r.Left()) return nullptr;
        for (unsigned c = 0; c < h.channels; ++c) {
            if (c < wanted) {
                const int id = c < h.colorChannels ? static_cast<int>(c) : -1;
                if (!DecodePlane(r.p, r.p + planeBytes, 0, h.psb, h.width, h.height, h.depth,
                                 planes[id]))
                    return nullptr;
            }
            if (!r.Skip(planeBytes)) return nullptr;
        }
    } else if (compression == 1) {
        // One row-count table for every channel, then the rows channel by
        // channel (unlike layer channels, which carry their own table).
        const std::size_t rows = static_cast<std::size_t>(h.height) * h.channels;
        if (rows > r.Left() / (h.psb ? 4 : 2)) return nullptr;
        std::vector<std::uint64_t> rowCounts(rows);
        for (std::size_t i = 0; i < rows; ++i) {
            unsigned n = 0;
            if (!(h.psb ? r.U32(n) : r.U16(n))) return nullptr;
            rowCounts[i] = n;
        }
        std::uint64_t need = 0;
        for (std::uint64_t n : rowCounts) need += n;
        if (need > r.Left()) return nullptr;
        const std::size_t rowBytes = static_cast<std::size_t>(h.width) * bytesPerSample;
        for (unsigned c = 0; c < h.channels; ++c) {
            std::vector<std::uint8_t> raw;
            if (c < wanted) raw.resize(planeBytes);
            for (unsigned y = 0; y < h.height; ++y) {
                const std::uint64_t n = rowCounts[static_cast<std::size_t>(c) * h.height + y];
                if (c < wanted) {
                    const std::uint8_t* src = r.p;
                    if (!UnpackBits(src, r.p + static_cast<std::size_t>(n),
                                    raw.data() + static_cast<std::size_t>(y) * rowBytes, rowBytes))
                        return nullptr;
                }
                if (!r.Skip(n)) return nullptr;
            }
            if (c < wanted) {
                // Reuse the raw path for the 16-to-8-bit scaling.
                const int id = c < h.colorChannels ? static_cast<int>(c) : -1;
                if (!DecodePlane(raw.data(), raw.data() + raw.size(), 0, h.psb, h.width, h.height,
                                 h.depth, planes[id]))
                    return nullptr;
            }
        }
    } else {
        // ZIP: one zlib stream for all channels' planes back to back.
        const std::uint64_t total = static_cast<std::uint64_t>(h.channels) * planeBytes;
        if (total > 512ULL * 1024 * 1024) return nullptr;   // sanity cap on the inflate target
        std::vector<std::uint8_t> raw;
        if (r.Left() < 2 ||
            !InflateRawDeflate(r.p + 2, r.Left() - 2, static_cast<std::size_t>(total), raw))
            return nullptr;
        if (compression == 3) {
            const std::size_t rowBytes = static_cast<std::size_t>(h.width) * bytesPerSample;
            for (unsigned c = 0; c < h.channels; ++c) {
                std::uint8_t* plane = raw.data() + static_cast<std::size_t>(c) * planeBytes;
                for (unsigned y = 0; y < h.height; ++y)
                    UndoPrediction(plane + static_cast<std::size_t>(y) * rowBytes, h.width, h.depth);
            }
        }
        for (unsigned c = 0; c < wanted; ++c) {
            const int id = c < h.colorChannels ? static_cast<int>(c) : -1;
            const std::uint8_t* plane = raw.data() + static_cast<std::size_t>(c) * planeBytes;
            if (!DecodePlane(plane, plane + planeBytes, 0, h.psb, h.width, h.height, h.depth,
                             planes[id]))
                return nullptr;
        }
    }
    return PlanesToImage(h, h.width, h.height, planes);
}

// Photoshop blend key -> our LayerBlend value (see layer_doc.h). Keys with
// no counterpart (dissolve, hue, ...) come in Normal.
int BlendFromKey(const char key[5]) {
    struct Entry { const char* key; int blend; };
    static const Entry kEntries[] = {
        {"norm", 0}, {"mul ", 1}, {"scrn", 2}, {"over", 3}, {"dark", 4},
        {"lite", 5}, {"div ", 6}, {"idiv", 7}, {"hLit", 8}, {"sLit", 9},
        {"diff", 10}, {"smud", 11}, {"lddg", 12}, {"lbrn", 13}, {"fsub", 13},
    };
    for (const Entry& e : kEntries)
        if (std::memcmp(key, e.key, 4) == 0) return e.blend;
    return 0;
}

struct LayerRecord {
    int top = 0, left = 0, bottom = 0, right = 0;
    std::vector<std::pair<int, std::uint64_t>> channels;   // id, data length
    std::string name;
    int blend = 0;
    int opacity = 100;
    bool visible = true;
};

}  // namespace

bool LooksLikePsd(const std::vector<std::uint8_t>& bytes) {
    return bytes.size() >= 4 && std::memcmp(bytes.data(), "8BPS", 4) == 0;
}

std::unique_ptr<Image> DecodePsd(const std::vector<std::uint8_t>& bytes) {
    Header h;
    if (!ParseHeader(bytes, h)) return nullptr;
    return DecodeComposite(bytes, h);
}

std::unique_ptr<LayerStack> DecodePsdLayers(const std::vector<std::uint8_t>& bytes) {
    Header h;
    if (!ParseHeader(bytes, h)) return nullptr;
    if (h.layerSection == h.layerSectionEnd) return nullptr;   // no layer section

    Reader r{h.layerSection, h.layerSectionEnd};
    std::uint64_t layerInfoLength = 0;
    if (!r.Length(h.psb, layerInfoLength) || layerInfoLength == 0 || layerInfoLength > r.Left())
        return nullptr;
    Reader info{r.p, r.p + static_cast<std::size_t>(layerInfoLength)};
    int layerCount = 0;
    if (!info.I16(layerCount)) return nullptr;
    // A negative count means the first alpha channel holds transparency.
    const int count = layerCount < 0 ? -layerCount : layerCount;
    if (count == 0 || count > 1024) return nullptr;

    std::vector<LayerRecord> records;
    for (int i = 0; i < count; ++i) {
        LayerRecord rec;
        unsigned channelCount = 0;
        if (!info.I32(rec.top) || !info.I32(rec.left) || !info.I32(rec.bottom) ||
            !info.I32(rec.right) || !info.U16(channelCount))
            return nullptr;
        if (channelCount > 56) return nullptr;
        const long long lw = static_cast<long long>(rec.right) - rec.left;
        const long long lh = static_cast<long long>(rec.bottom) - rec.top;
        if (lw < 0 || lh < 0 || lw > 300000 || lh > 300000 || lw * lh > 120000000LL)
            return nullptr;
        for (unsigned c = 0; c < channelCount; ++c) {
            int id = 0;
            std::uint64_t length = 0;
            if (!info.I16(id) || !info.Length(h.psb, length)) return nullptr;
            rec.channels.push_back({id, length});
        }
        char signature[5] = {}, key[5] = {};
        unsigned opacity = 0, clipping = 0, flags = 0, filler = 0;
        if (!info.Tag(signature) || std::memcmp(signature, "8BIM", 4) != 0 || !info.Tag(key) ||
            !info.U8(opacity) || !info.U8(clipping) || !info.U8(flags) || !info.U8(filler))
            return nullptr;
        rec.blend = BlendFromKey(key);
        rec.opacity = static_cast<int>((opacity * 100 + 127) / 255);
        // Bit 1 is set when the layer is switched off (the spec's "visible"
        // label reads backwards; Photoshop and other readers agree).
        rec.visible = (flags & 0x02) == 0;
        unsigned extraLength = 0;
        if (!info.U32(extraLength) || extraLength > info.Left()) return nullptr;
        Reader extra{info.p, info.p + extraLength};
        // Layer mask data, then blending ranges: both length-prefixed.
        for (int part = 0; part < 2; ++part) {
            unsigned partLength = 0;
            if (!extra.U32(partLength) || !extra.Skip(partLength)) return nullptr;
        }
        // Pascal name, padded to a multiple of 4 bytes in total.
        unsigned nameLength = 0;
        if (!extra.U8(nameLength)) return nullptr;
        if (nameLength > extra.Left()) return nullptr;
        rec.name.assign(reinterpret_cast<const char*>(extra.p), nameLength);
        const std::size_t nameField = (static_cast<std::size_t>(nameLength) + 1 + 3) / 4 * 4;
        if (!extra.Skip(nameField - 1)) return nullptr;
        // Additional layer info blocks: a Unicode name ('luni') wins over the
        // Pascal one; everything else is skipped by length. Some keys widen
        // their length to 8 bytes in PSB.
        while (extra.Left() >= 12) {
            char blockSig[5] = {}, blockKey[5] = {};
            if (!extra.Tag(blockSig) || !extra.Tag(blockKey)) break;
            if (std::memcmp(blockSig, "8BIM", 4) != 0 && std::memcmp(blockSig, "8B64", 4) != 0)
                break;
            const bool wideLength = h.psb &&
                (std::memcmp(blockKey, "LMsk", 4) == 0 || std::memcmp(blockKey, "Lr16", 4) == 0 ||
                 std::memcmp(blockKey, "Lr32", 4) == 0 || std::memcmp(blockKey, "Layr", 4) == 0 ||
                 std::memcmp(blockKey, "Mt16", 4) == 0 || std::memcmp(blockKey, "Mt32", 4) == 0 ||
                 std::memcmp(blockKey, "Mtrn", 4) == 0 || std::memcmp(blockKey, "Alph", 4) == 0 ||
                 std::memcmp(blockKey, "FMsk", 4) == 0 || std::memcmp(blockKey, "lnk2", 4) == 0 ||
                 std::memcmp(blockKey, "FEid", 4) == 0 || std::memcmp(blockKey, "FXid", 4) == 0 ||
                 std::memcmp(blockKey, "PxSD", 4) == 0);
            std::uint64_t blockLength = 0;
            if (!extra.Length(wideLength, blockLength)) break;
            if (blockLength > extra.Left()) break;
            if (std::memcmp(blockKey, "luni", 4) == 0 && blockLength >= 4) {
                Reader name{extra.p, extra.p + static_cast<std::size_t>(blockLength)};
                unsigned chars = 0;
                if (name.U32(chars) && chars <= 1024 && chars * 2 <= name.Left()) {
                    std::string utf8;
                    for (unsigned c = 0; c < chars; ++c) {
                        unsigned unit = 0;
                        if (!name.U16(unit)) break;
                        if (unit == 0) continue;
                        if (unit < 0x80) {
                            utf8.push_back(static_cast<char>(unit));
                        } else if (unit < 0x800) {
                            utf8.push_back(static_cast<char>(0xC0 | (unit >> 6)));
                            utf8.push_back(static_cast<char>(0x80 | (unit & 0x3F)));
                        } else {
                            utf8.push_back(static_cast<char>(0xE0 | (unit >> 12)));
                            utf8.push_back(static_cast<char>(0x80 | ((unit >> 6) & 0x3F)));
                            utf8.push_back(static_cast<char>(0x80 | (unit & 0x3F)));
                        }
                    }
                    if (!utf8.empty()) rec.name = utf8;
                }
            }
            // Block data is padded to an even length.
            if (!extra.Skip(blockLength + (blockLength & 1))) break;
        }
        if (!info.Skip(extraLength)) return nullptr;
        records.push_back(std::move(rec));
    }

    // Channel image data follows the records, layer by layer. Each channel
    // span starts with its own compression code.
    auto stack = std::make_unique<LayerStack>(Size{static_cast<int>(h.width),
                                                    static_cast<int>(h.height)});
    stack->GetBackground().visible = false;
    for (const LayerRecord& rec : records) {
        const unsigned lw = static_cast<unsigned>(rec.right - rec.left);
        const unsigned lh = static_cast<unsigned>(rec.bottom - rec.top);
        std::map<int, std::vector<std::uint8_t>> planes;
        for (const auto& [id, length] : rec.channels) {
            if (length < 2 || length > info.Left()) return nullptr;
            const std::uint8_t* span = info.p;
            const unsigned compression = (span[0] << 8) | span[1];
            if (compression > 3) return nullptr;
            const bool wanted = (id >= 0 && id < static_cast<int>(h.colorChannels)) || id == -1;
            if (wanted && lw > 0 && lh > 0 &&
                !DecodePlane(span + 2, span + static_cast<std::size_t>(length), compression, h.psb,
                             lw, lh, h.depth, planes[id]))
                return nullptr;
            if (!info.Skip(length)) return nullptr;
        }
        std::unique_ptr<Image> placed;
        if (lw == 0 || lh == 0) {
            placed = Image::Create(stack->size(), Color{0});
        } else {
            auto layerImage = PlanesToImage(h, lw, lh, planes);
            if (!layerImage) return nullptr;
            if (lw == h.width && lh == h.height && rec.left == 0 && rec.top == 0) {
                placed = std::move(layerImage);
            } else {
                placed = Image::Create(stack->size(), Color{0});
                if (!placed) return nullptr;
                for (unsigned y = 0; y < lh; ++y) {
                    const int ty = rec.top + static_cast<int>(y);
                    if (ty < 0 || ty >= static_cast<int>(h.height)) continue;
                    for (unsigned x = 0; x < lw; ++x) {
                        const int tx = rec.left + static_cast<int>(x);
                        if (tx < 0 || tx >= static_cast<int>(h.width)) continue;
                        placed->SetPixel(Point{tx, ty},
                                         layerImage->GetPixel(Point{static_cast<int>(x),
                                                                    static_cast<int>(y)}));
                    }
                }
                placed->RefreshTransparency();
            }
        }
        if (!placed) return nullptr;
        stack->InsertLayer(std::move(placed),
                           rec.name.empty() ? "Layer " + std::to_string(stack->Layers().size() + 1)
                                            : rec.name);
        LayerMetadata& meta = stack->Layers().back().Metadata();
        meta.visible = rec.visible;
        meta.blend = rec.blend;
        meta.opacity = rec.opacity;
    }
    if (stack->Layers().empty()) return nullptr;
    return stack;
}

namespace {
std::vector<std::uint8_t> ReadFileBytes(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return {};
    return std::vector<std::uint8_t>((std::istreambuf_iterator<char>(file)),
                                     std::istreambuf_iterator<char>());
}
}  // namespace

std::unique_ptr<Image> LoadPsd(const std::wstring& path) {
    const std::vector<std::uint8_t> bytes = ReadFileBytes(std::filesystem::path(path));
    if (!LooksLikePsd(bytes)) return nullptr;
    return DecodePsd(bytes);
}

std::unique_ptr<LayerStack> LoadPsdLayers(const std::filesystem::path& path) {
    const std::vector<std::uint8_t> bytes = ReadFileBytes(path);
    if (!LooksLikePsd(bytes)) return nullptr;
    return DecodePsdLayers(bytes);
}

}  // namespace pr
