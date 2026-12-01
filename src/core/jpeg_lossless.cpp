#include "jpeg_lossless.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <utility>
#include <vector>

namespace pr {
namespace {

bool ReadFile(const std::wstring& path, std::vector<std::uint8_t>& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    f.seekg(0, std::ios::end);
    const auto len = f.tellg();
    if (len <= 0) return false;
    f.seekg(0, std::ios::beg);
    out.resize(static_cast<size_t>(len));
    return static_cast<bool>(f.read(reinterpret_cast<char*>(out.data()), len));
}

bool WriteFile(const std::wstring& path, const std::vector<std::uint8_t>& data) {
    std::ofstream f(path, std::ios::binary);
    if (!f) return false;
    f.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    return static_cast<bool>(f);
}

std::uint16_t BE16(const std::uint8_t* p) {
    return static_cast<std::uint16_t>((static_cast<std::uint16_t>(p[0]) << 8) | p[1]);
}
void PutBE16(std::vector<std::uint8_t>& v, std::uint16_t x) {
    v.push_back(static_cast<std::uint8_t>((x >> 8) & 0xFF));
    v.push_back(static_cast<std::uint8_t>(x & 0xFF));
}

struct Component {
    int id = 0;
    int hSamp = 1;
    int vSamp = 1;
    int qtId = 0;
    int dcTable = 0;
    int acTable = 0;
};

struct JpegInfo {
    int width = 0, height = 0;
    int precision = 8;
    std::uint8_t sofMarker = 0;
    bool progressive = false;
    bool arithmetic = false;
    int restartInterval = 0;
    std::vector<Component> comps;
    int maxHSamp = 1, maxVSamp = 1;
    size_t sosPos = 0;        // points to FF DA
    size_t sosLen = 0;        // marker+payload length
    size_t scanDataStart = 0;
    size_t scanDataEnd = 0;   // points to FF of EOI/next marker
    std::array<std::array<std::uint16_t, 64>, 4> qt{}; // [tableId][coeff in natural order]
    std::array<bool, 4> qtPresent{};
};

static const int kZigZag[64] = {
    0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5,
    12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};

struct HuffTable {
    std::array<int, 16> maxcode{};
    std::array<int, 16> mincode{};
    std::array<int, 16> valptr{};
    std::vector<int> huffval;
    bool present = false;
    HuffTable() { maxcode.fill(-1); mincode.fill(-1); valptr.fill(-1); }
};

struct HuffTables {
    std::array<HuffTable, 4> dc{};
    std::array<HuffTable, 4> ac{};
};

bool BuildHuffTable(const std::uint8_t* bits, const std::uint8_t* vals, int nvals, HuffTable& t) {
    t = HuffTable{};
    t.present = true;
    t.huffval.assign(vals, vals + nvals);
    int k = 0;
    for (int i = 0; i < 16; ++i) {
        if (bits[i]) {
            t.valptr[i] = k;
            t.mincode[i] = 0;
            t.maxcode[i] = bits[i] - 1;
            k += bits[i];
        }
    }
    int code = 0;
    for (int i = 0; i < 16; ++i) {
        if (t.maxcode[i] >= 0) {
            t.mincode[i] += code;
            t.maxcode[i] += code;
            code = (t.maxcode[i] + 1) << 1;
        } else {
            code <<= 1;
        }
    }
    return k == nvals;
}

bool ParseDHT(const std::uint8_t* p, size_t plen, HuffTables& tables) {
    size_t i = 0;
    while (i < plen) {
        if (i + 17 > plen) return false;
        const std::uint8_t cls = (p[i] >> 4) & 0xF;
        const std::uint8_t id = p[i] & 0xF;
        if (cls > 1 || id > 3) return false;
        const std::uint8_t* bits = p + i + 1;
        int nvals = 0;
        for (int j = 0; j < 16; ++j) nvals += bits[j];
        if (i + 17u + nvals > plen) return false;
        HuffTable& t = (cls == 0) ? tables.dc[id] : tables.ac[id];
        if (!BuildHuffTable(bits, p + i + 17, nvals, t)) return false;
        i += 17u + nvals;
    }
    return true;
}

bool ParseJpeg(const std::vector<std::uint8_t>& b, JpegInfo& info, HuffTables& tables) {
    if (b.size() < 4 || b[0] != 0xFF || b[1] != 0xD8) return false;
    size_t i = 2;
    bool sawSOS = false;
    while (i + 1 < b.size()) {
        if (b[i] != 0xFF) { ++i; continue; }
        while (i < b.size() && b[i] == 0xFF) ++i;
        if (i >= b.size()) break;
        const std::uint8_t m = b[i++];
        if (m == 0xD8) continue;
        if (m == 0xD9) { info.scanDataEnd = i - 2; break; }
        if (m == 0x01 || (m >= 0xD0 && m <= 0xD7)) continue;
        if (i + 1 >= b.size()) return false;
        const std::uint16_t len = BE16(&b[i]);
        if (len < 2 || i + len > b.size()) return false;
        const std::uint8_t* p = &b[i + 2];
        const size_t plen = len - 2;

        if (m == 0xC0 || m == 0xC1 || m == 0xC2) {
            info.sofMarker = m;
            info.progressive = (m == 0xC2);
            info.arithmetic = (m != 0xC0);
            if (plen < 6) return false;
            info.precision = p[0];
            info.height = BE16(p + 1);
            info.width = BE16(p + 3);
            const int nf = p[5];
            info.comps.clear();
            info.maxHSamp = info.maxVSamp = 1;
            for (int c = 0; c < nf && 6 + c * 3 <= static_cast<int>(plen); ++c) {
                const std::uint8_t* cp = p + 6 + c * 3;
                Component comp;
                comp.id = cp[0];
                comp.hSamp = (cp[1] >> 4) & 0xF;
                comp.vSamp = cp[1] & 0xF;
                comp.qtId = cp[2];
                if (comp.hSamp <= 0 || comp.vSamp <= 0) return false;
                info.maxHSamp = std::max(info.maxHSamp, comp.hSamp);
                info.maxVSamp = std::max(info.maxVSamp, comp.vSamp);
                info.comps.push_back(comp);
            }
        } else if (m == 0xC4) {
            if (!ParseDHT(p, plen, tables)) return false;
        } else if (m == 0xDB) {
            size_t q = 0;
            while (q < plen) {
                if (q + 1 > plen) return false;
                const int prec = (p[q] >> 4) & 0xF;
                const int tid = p[q] & 0xF;
                if (tid > 3 || prec > 1) return false;
                const size_t tableBytes = prec ? 128 : 64;
                if (q + 1 + tableBytes > plen) return false;
                ++q;
                for (int k = 0; k < 64; ++k) {
                    if (prec) { info.qt[tid][kZigZag[k]] = BE16(p + q); q += 2; }
                    else { info.qt[tid][kZigZag[k]] = p[q]; q += 1; }
                }
                info.qtPresent[tid] = true;
            }
        } else if (m == 0xDD) {
            if (plen >= 2) info.restartInterval = BE16(p);
        } else if (m >= 0xC3 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC) {
            info.arithmetic = true;
        } else if (m == 0xDA) {
            info.sosPos = i - 2;
            info.sosLen = 2 + len;
            // parse SOS component table assignments
            if (plen >= 1) {
                const int ns = p[0];
                for (int s = 0; s < ns && 1 + s * 2 + 1 < static_cast<int>(plen); ++s) {
                    const int cs = p[1 + s * 2];
                    const int tdta = p[2 + s * 2];
                    for (auto& c : info.comps) {
                        if (c.id == cs) { c.dcTable = (tdta >> 4) & 0xF; c.acTable = tdta & 0xF; }
                    }
                }
            }
            info.scanDataStart = i + len;
            size_t j = info.scanDataStart;
            while (j + 1 < b.size()) {
                if (b[j] != 0xFF) { ++j; continue; }
                size_t k = j;
                while (k < b.size() && b[k] == 0xFF) ++k;
                if (k >= b.size()) { j = k; break; }
                const std::uint8_t m2 = b[k];
                if (m2 == 0x00 || (m2 >= 0xD0 && m2 <= 0xD7)) { j = k + 1; continue; }
                info.scanDataEnd = j;
                sawSOS = true;
                i = j;
                break;
            }
            if (!sawSOS) { info.scanDataEnd = b.size(); sawSOS = true; i = b.size(); }
            continue;
        }
        i += len;
    }
    if (info.width <= 0 || info.height <= 0 || info.comps.empty()) return false;
    if (info.sosPos == 0 || info.scanDataStart == 0) return false;
    return sawSOS;
}

bool IsSupported(const JpegInfo& info) {
    if (info.sofMarker != 0xC0) return false;
    if (info.progressive || info.arithmetic) return false;
    if (info.precision != 8) return false;
    if (info.comps.empty() || info.comps.size() > 4) return false;
    for (const auto& c : info.comps) {
        if (c.hSamp < 1 || c.hSamp > 4 || c.vSamp < 1 || c.vSamp > 4) return false;
        if (c.qtId < 0 || c.qtId > 3) return false;
    }
    return true;
}

struct BitReader {
    const std::uint8_t* data = nullptr;
    size_t size = 0;
    size_t pos = 0;
    std::uint32_t buf = 0;
    int bits = 0;
    bool error = false;

    bool fill() {
        while (bits <= 16) {
            if (pos >= size) { buf = (buf << 8) | 0xFF; bits += 8; return false; } // pad with 1-bits
            std::uint8_t b = data[pos++];
            if (b == 0xFF) {
                if (pos >= size) { error = true; return false; }
                std::uint8_t s = data[pos++];
                if (s == 0x00) {
                    buf = (buf << 8) | 0xFF;
                    bits += 8;
                } else if (s >= 0xD0 && s <= 0xD7) {
                    // restart marker: caller should handle, but if we hit it here just stop
                    pos -= 2;
                    error = true;
                    return false;
                } else {
                    pos -= 2;
                    error = true;
                    return false;
                }
            } else {
                buf = (buf << 8) | b;
                bits += 8;
            }
        }
        return true;
    }

    int peek(int n) {
        if (bits < n) fill();
        if (bits < n) return 0;
        return static_cast<int>((buf >> (bits - n)) & ((1u << n) - 1u));
    }
    void consume(int n) { bits -= n; if (bits < 0) bits = 0; }
    unsigned getBits(int n) {
        if (n == 0) return 0;
        if (bits < n) fill();
        if (bits < n) { error = true; return 0; }
        bits -= n;
        return static_cast<unsigned>((buf >> bits) & ((1u << n) - 1u));
    }
    int getSignedBits(int n) {
        if (n == 0) return 0;
        unsigned v = getBits(n);
        if (error) return 0;
        if (v < (1u << (n - 1))) return static_cast<int>(v) - ((1 << n) - 1);
        return static_cast<int>(v);
    }
};

int DecodeHuff(BitReader& br, const HuffTable& t) {
    if (!t.present) { br.error = true; return 0; }
    int code = 0;
    for (int i = 0; i < 16; ++i) {
        if (br.bits < 1) br.fill();
        if (br.bits < 1) { br.error = true; return 0; }
        br.bits--;
        code = (code << 1) | static_cast<int>((br.buf >> br.bits) & 1u);
        if (t.maxcode[i] >= 0 && code <= t.maxcode[i]) {
            const int idx = t.valptr[i] + code - t.mincode[i];
            if (idx < 0 || idx >= static_cast<int>(t.huffval.size())) { br.error = true; return 0; }
            return t.huffval[static_cast<size_t>(idx)];
        }
    }
    br.error = true;
    return 0;
}

bool DecodeBlock(BitReader& br, const HuffTable& dc, const HuffTable& ac, int& prevDC, std::array<int16_t, 64>& out) {
    out.fill(0);
    int t = DecodeHuff(br, dc);
    if (br.error) return false;
    int diff = br.getSignedBits(t);
    if (br.error) return false;
    prevDC += diff;
    out[0] = static_cast<int16_t>(prevDC);
    int k = 1;
    while (k < 64) {
        int rs = DecodeHuff(br, ac);
        if (br.error) return false;
        int rrrr = (rs >> 4) & 0xF;
        int ssss = rs & 0xF;
        if (ssss == 0) {
            if (rrrr == 15) { k += 16; continue; }
            break; // EOB
        }
        k += rrrr;
        if (k >= 64) { br.error = true; return false; }
        int val = br.getSignedBits(ssss);
        if (br.error) return false;
        out[kZigZag[k]] = static_cast<int16_t>(val);
        ++k;
    }
    return true;
}

struct BitWriter {
    std::vector<std::uint8_t> out;
    std::uint32_t buf = 0;
    int bits = 0;
    void putBit(int bit) {
        buf = (buf << 1) | (bit & 1);
        ++bits;
        if (bits == 8) emitByte();
    }
    void putBits(unsigned value, int n) {
        for (int i = n - 1; i >= 0; --i) putBit(static_cast<int>((value >> i) & 1u));
    }
    void emitByte() {
        auto b = static_cast<std::uint8_t>(buf & 0xFF);
        out.push_back(b);
        if (b == 0xFF) out.push_back(0x00); // byte stuffing
        buf = 0; bits = 0;
    }
    void flush() {
        if (bits > 0) {
            // JPEG pads partial bytes with 1-bits.
            buf = (buf << (8 - bits)) | ((1u << (8 - bits)) - 1u);
            bits = 8;
            emitByte();
        }
    }
};

struct HuffEnc {
    std::array<std::uint16_t, 256> code{};
    std::array<std::uint8_t, 256> size{};
    bool present = false;
};

bool BuildEncTable(const std::uint8_t* bits, const std::uint8_t* vals, int nvals, HuffEnc& e) {
    e = HuffEnc{}; e.present = true;
    int k = 0;
    std::uint16_t code = 0;
    for (int i = 0; i < 16; ++i) {
        for (int j = 0; j < bits[i]; ++j) {
            if (k >= nvals) return false;
            std::uint8_t v = vals[k++];
            e.code[v] = code;
            e.size[v] = static_cast<std::uint8_t>(i + 1);
            ++code;
        }
        code <<= 1;
    }
    return k == nvals;
}

bool BuildEncTables(const std::vector<std::uint8_t>& dhtPayloads, std::array<HuffEnc, 4>& dc, std::array<HuffEnc, 4>& ac) {
    // dhtPayloads is a sequence of DHT marker payloads (no FF C4 len). We stored them concatenated in a custom form.
    // Instead, rebuild from raw DHT segments parsed during scan. Easier: pass in original DHT markers.
    return false; (void)dc; (void)ac;
}

struct HuffEncTables {
    std::array<HuffEnc, 4> dc{};
    std::array<HuffEnc, 4> ac{};
};

bool ParseDHTEnc(const std::uint8_t* p, size_t plen, HuffEncTables& tables) {
    size_t i = 0;
    while (i < plen) {
        if (i + 17 > plen) return false;
        const std::uint8_t cls = (p[i] >> 4) & 0xF;
        const std::uint8_t id = p[i] & 0xF;
        if (cls > 1 || id > 3) return false;
        const std::uint8_t* bits = p + i + 1;
        int nvals = 0;
        for (int j = 0; j < 16; ++j) nvals += bits[j];
        if (i + 17u + nvals > plen) return false;
        HuffEnc& e = (cls == 0) ? tables.dc[id] : tables.ac[id];
        if (!BuildEncTable(bits, p + i + 17, nvals, e)) return false;
        i += 17u + nvals;
    }
    return true;
}

void EncodeHuff(BitWriter& bw, const HuffEnc& e, int val) {
    const auto uv = static_cast<std::uint8_t>(val & 0xFF);
    if (!e.present || e.size[uv] == 0) { /* fallback: shouldn't happen */ return; }
    bw.putBits(e.code[uv], e.size[uv]);
}

int Category(int val) {
    if (val == 0) return 0;
    int v = val < 0 ? -val : val;
    int cat = 0;
    while (v) { ++cat; v >>= 1; }
    return cat;
}

void EncodeBlock(BitWriter& bw, const HuffEnc& dcEnc, const HuffEnc& acEnc, const std::array<int16_t, 64>& block, int& prevDC) {
    const int dcVal = static_cast<int>(block[0]) - prevDC;
    prevDC = static_cast<int>(block[0]);
    const int dcCat = Category(dcVal);
    EncodeHuff(bw, dcEnc, dcCat);
    if (dcCat > 0) {
        int v = dcVal < 0 ? dcVal + ((1 << dcCat) - 1) : dcVal;
        bw.putBits(static_cast<unsigned>(v), dcCat);
    }
    int run = 0;
    for (int k = 1; k < 64; ++k) {
        const int ac = static_cast<int>(block[kZigZag[k]]);
        if (ac == 0) { ++run; continue; }
        while (run > 15) {
            EncodeHuff(bw, acEnc, 0xF0);
            run -= 16;
        }
        const int acCat = Category(ac);
        EncodeHuff(bw, acEnc, (run << 4) | acCat);
        int v = ac < 0 ? ac + ((1 << acCat) - 1) : ac;
        bw.putBits(static_cast<unsigned>(v), acCat);
        run = 0;
    }
    if (run > 0) EncodeHuff(bw, acEnc, 0x00); // EOB
}

}  // namespace

JpegLosslessInfo InspectJpeg(const std::wstring& path) {
    JpegLosslessInfo out;
    std::vector<std::uint8_t> b;
    if (!ReadFile(path, b)) return out;
    JpegInfo info; HuffTables tables;
    if (!ParseJpeg(b, info, tables)) return out;
    out.width = info.width; out.height = info.height;
    out.mcuWidth = std::max(8, info.maxHSamp * 8);
    out.mcuHeight = std::max(8, info.maxVSamp * 8);
    out.supported = IsSupported(info);
    return out;
}

bool IsJpegFile(const std::wstring& path) {
    std::vector<std::uint8_t> b;
    if (!ReadFile(path, b) || b.size() < 2) return false;
    return b[0] == 0xFF && b[1] == 0xD8;
}

static bool BuildAllEncTables(const std::vector<std::uint8_t>& b, HuffEncTables& enc) {
    // scan for DHT markers
    size_t i = 2;
    while (i + 1 < b.size()) {
        if (b[i] != 0xFF) { ++i; continue; }
        while (i < b.size() && b[i] == 0xFF) ++i;
        if (i >= b.size()) break;
        const std::uint8_t m = b[i++];
        if (m == 0xD9 || m == 0xDA) break;
        if (m == 0x01 || (m >= 0xD0 && m <= 0xD7)) continue;
        if (i + 1 >= b.size()) return false;
        const std::uint16_t len = BE16(&b[i]);
        if (len < 2 || i + len > b.size()) return false;
        if (m == 0xC4) {
            if (!ParseDHTEnc(&b[i + 2], len - 2, enc)) return false;
        }
        i += len;
    }
    return true;
}

// MCUs stored as [mcuY][mcuX][comp][vBlock][hBlock][64 coeffs]
using Block = std::array<int16_t, 64>;
struct McuGrid {
    int mcuW = 0, mcuH = 0; // in MCUs
    int comps = 0;
    std::vector<int> compH, compV; // blocks per MCU
    std::vector<std::vector<Block>> blocks; // [comp][mcuIndex * compH*compV + local]
};

static bool DecodeMCUs(const std::vector<std::uint8_t>& b, const JpegInfo& info, const HuffTables& tables, McuGrid& grid) {
    grid.mcuW = (info.width + info.maxHSamp * 8 - 1) / (info.maxHSamp * 8);
    grid.mcuH = (info.height + info.maxVSamp * 8 - 1) / (info.maxVSamp * 8);
    grid.comps = static_cast<int>(info.comps.size());
    grid.compH.resize(grid.comps); grid.compV.resize(grid.comps);
    grid.blocks.assign(grid.comps, {});
    for (int c = 0; c < grid.comps; ++c) {
        grid.compH[c] = info.comps[c].hSamp;
        grid.compV[c] = info.comps[c].vSamp;
        grid.blocks[c].resize(static_cast<size_t>(grid.mcuW) * grid.mcuH * grid.compH[c] * grid.compV[c]);
    }
    BitReader br;
    br.data = b.data() + info.scanDataStart;
    br.size = info.scanDataEnd - info.scanDataStart;
    std::vector<int> prevDC(grid.comps, 0);
    for (int my = 0; my < grid.mcuH; ++my) {
        for (int mx = 0; mx < grid.mcuW; ++mx) {
            for (int c = 0; c < grid.comps; ++c) {
                const auto& comp = info.comps[static_cast<size_t>(c)];
                const HuffTable& dcTab = tables.dc[comp.dcTable];
                const HuffTable& acTab = tables.ac[comp.acTable];
                for (int vy = 0; vy < comp.vSamp; ++vy) {
                    for (int vx = 0; vx < comp.hSamp; ++vx) {
                        const size_t mcuIndex = static_cast<size_t>(my) * grid.mcuW + mx;
                        const size_t local = static_cast<size_t>(vy) * comp.hSamp + vx;
                        Block& blk = grid.blocks[c][mcuIndex * (comp.hSamp * comp.vSamp) + local];
                        if (!DecodeBlock(br, dcTab, acTab, prevDC[c], blk)) return false;
                    }
                }
            }
        }
    }
    return !br.error;
}

static bool EncodeMCUs(const McuGrid& grid, const JpegInfo& info, const HuffEncTables& enc, std::vector<std::uint8_t>& scanData) {
    BitWriter bw;
    std::vector<int> prevDC(grid.comps, 0);
    for (int my = 0; my < grid.mcuH; ++my) {
        for (int mx = 0; mx < grid.mcuW; ++mx) {
            for (int c = 0; c < grid.comps; ++c) {
                const auto& comp = info.comps[static_cast<size_t>(c)];
                const HuffEnc& dcEnc = enc.dc[comp.dcTable];
                const HuffEnc& acEnc = enc.ac[comp.acTable];
                if (!dcEnc.present || !acEnc.present) return false;
                for (int vy = 0; vy < comp.vSamp; ++vy) {
                    for (int vx = 0; vx < comp.hSamp; ++vx) {
                        const size_t mcuIndex = static_cast<size_t>(my) * grid.mcuW + mx;
                        const size_t local = static_cast<size_t>(vy) * comp.hSamp + vx;
                        const Block& blk = grid.blocks[c][mcuIndex * (comp.hSamp * comp.vSamp) + local];
                        EncodeBlock(bw, dcEnc, acEnc, blk, prevDC[c]);
                    }
                }
            }
        }
    }
    bw.flush();
    scanData = std::move(bw.out);
    return true;
}

// Offset (in b) of the 2-byte EXIF orientation value, or 0 when absent.
// Walks the marker segments up to SOS; works on partial buffers.
static size_t FindExifOrientationOffset(const std::vector<std::uint8_t>& b, bool* little) {
    size_t i = 2;
    while (i + 4 <= b.size() && b[i] == 0xFF) {
        const std::uint8_t m = b[i + 1];
        if (m == 0xDA || m == 0xD9) return 0;
        const size_t len = (static_cast<size_t>(b[i + 2]) << 8) | b[i + 3];
        const size_t seg = i + 4;
        if (m == 0xE1 && len >= 8 && seg + 6 <= b.size() && std::memcmp(&b[seg], "Exif  ", 6) == 0) {
            const size_t t = seg + 6;                  // TIFF header
            if (t + 8 > b.size()) return 0;
            const bool le = (b[t] == 'I');
            if (!le && b[t] != 'M') return 0;
            auto u16 = [&](size_t o) -> size_t { return le ? (b[o] | (b[o + 1] << 8)) : ((b[o] << 8) | b[o + 1]); };
            auto u32 = [&](size_t o) -> size_t {
                return le ? (b[o] | (b[o + 1] << 8) | (b[o + 2] << 16) | (static_cast<size_t>(b[o + 3]) << 24))
                          : ((static_cast<size_t>(b[o]) << 24) | (b[o + 1] << 16) | (b[o + 2] << 8) | b[o + 3]);
            };
            const size_t ifd = t + u32(t + 4);
            if (ifd + 2 > b.size()) return 0;
            const size_t n = u16(ifd);
            for (size_t e = 0; e < n; ++e) {
                const size_t ent = ifd + 2 + e * 12;
                if (ent + 12 > b.size()) return 0;
                if (u16(ent) == 0x0112) { if (little) *little = le; return ent + 8; }
            }
            return 0;
        }
        i += 2 + len;
    }
    return 0;
}

static void ResetExifOrientationInBuffer(std::vector<std::uint8_t>& out) {
    bool le = false;
    const size_t off = FindExifOrientationOffset(out, &le);
    if (off == 0 || off + 2 > out.size()) return;
    out[off] = le ? 1 : 0;
    out[off + 1] = le ? 0 : 1;
}

static std::vector<std::uint8_t> BuildJpeg(const std::vector<std::uint8_t>& src, const JpegInfo& srcInfo,
                                            const JpegInfo& newInfo, const std::vector<std::uint8_t>& scanData) {
    std::vector<std::uint8_t> out;
    out.reserve(src.size());
    // SOI
    out.push_back(0xFF); out.push_back(0xD8);
    // Copy markers before SOS, replacing SOF0 and skipping DRI if we reset it; keep APP/DQT/DHT/COM etc.
    size_t i = 2;
    bool wroteSOF = false;
    while (i + 1 < src.size()) {
        if (src[i] != 0xFF) { ++i; continue; }
        size_t mpos = i;
        while (i < src.size() && src[i] == 0xFF) ++i;
        if (i >= src.size()) break;
        const std::uint8_t m = src[i++];
        if (m == 0xD8) continue;
        if (m == 0xD9 || m == 0xDA) break;
        if (m == 0x01 || (m >= 0xD0 && m <= 0xD7)) continue;
        if (i + 1 >= src.size()) break;
        const std::uint16_t len = BE16(&src[i]);
        if (len < 2 || i + len > src.size()) break;
        if (m == srcInfo.sofMarker) {
            // write new SOF
            std::vector<std::uint8_t> sof;
            sof.push_back(static_cast<std::uint8_t>(newInfo.precision));
            PutBE16(sof, static_cast<std::uint16_t>(newInfo.height));
            PutBE16(sof, static_cast<std::uint16_t>(newInfo.width));
            sof.push_back(static_cast<std::uint8_t>(newInfo.comps.size()));
            for (const auto& c : newInfo.comps) {
                sof.push_back(static_cast<std::uint8_t>(c.id));
                sof.push_back(static_cast<std::uint8_t>((c.hSamp << 4) | c.vSamp));
                sof.push_back(static_cast<std::uint8_t>(c.qtId));
            }
            out.push_back(0xFF); out.push_back(newInfo.sofMarker);
            PutBE16(out, static_cast<std::uint16_t>(sof.size() + 2));
            out.insert(out.end(), sof.begin(), sof.end());
            wroteSOF = true;
        } else if (m == 0xDD) {
            // drop DRI (restart interval) - we re-encode without restarts for simplicity
        } else {
            out.insert(out.end(), src.begin() + mpos, src.begin() + i + len);
            // The pixels are written in display orientation by the caller's recipe;
            // keep the file consistent for every other viewer.
            if (m == 0xE1) ResetExifOrientationInBuffer(out);
        }
        i += len;
    }
    if (!wroteSOF) return {};

    // write SOS header (reuse original SOS, but ensure no restart interval in scan)
    out.insert(out.end(), src.begin() + srcInfo.sosPos, src.begin() + srcInfo.sosPos + srcInfo.sosLen);
    // write scan data
    out.insert(out.end(), scanData.begin(), scanData.end());
    // EOI
    out.push_back(0xFF); out.push_back(0xD9);
    return out;
}

bool JpegLosslessCrop(const std::wstring& srcPath, const std::wstring& dstPath,
                      const Rect& requested, Rect* actualCrop) {
    std::vector<std::uint8_t> b;
    if (!ReadFile(srcPath, b)) return false;
    JpegInfo info; HuffTables tables;
    if (!ParseJpeg(b, info, tables) || !IsSupported(info)) return false;
    HuffEncTables enc;
    if (!BuildAllEncTables(b, enc)) return false;

    const int mcuWpx = info.maxHSamp * 8;
    const int mcuHpx = info.maxVSamp * 8;
    Rect req = Intersect(NormalizeRect(requested), Rect{0, 0, info.width, info.height});
    if (Empty(req)) return false;
    // Expand outward to MCU boundaries for true lossless DCT crop
    int x0 = (req.x / mcuWpx) * mcuWpx;
    int y0 = (req.y / mcuHpx) * mcuHpx;
    int x1 = ((req.x + req.w + mcuWpx - 1) / mcuWpx) * mcuWpx;
    int y1 = ((req.y + req.h + mcuHpx - 1) / mcuHpx) * mcuHpx;
    x0 = std::max(0, x0); y0 = std::max(0, y0);
    x1 = std::min(info.width, x1); y1 = std::min(info.height, y1);
    // Snap to actual MCU grid covering the image
    const int mcuX0 = x0 / mcuWpx;
    const int mcuY0 = y0 / mcuHpx;
    const int mcuX1 = (x1 + mcuWpx - 1) / mcuWpx;
    const int mcuY1 = (y1 + mcuHpx - 1) / mcuHpx;
    const int newMcuW = std::max(1, mcuX1 - mcuX0);
    const int newMcuH = std::max(1, mcuY1 - mcuY0);

    McuGrid grid;
    if (!DecodeMCUs(b, info, tables, grid)) return false;

    McuGrid out;
    out.mcuW = newMcuW; out.mcuH = newMcuH; out.comps = grid.comps;
    out.compH = grid.compH; out.compV = grid.compV;
    out.blocks.assign(out.comps, {});
    for (int c = 0; c < out.comps; ++c) {
        const int blocksPerMcu = out.compH[c] * out.compV[c];
        out.blocks[c].resize(static_cast<size_t>(newMcuW) * newMcuH * blocksPerMcu);
        for (int my = 0; my < newMcuH; ++my) {
            for (int mx = 0; mx < newMcuW; ++mx) {
                const int srcMx = mcuX0 + mx;
                const int srcMy = mcuY0 + my;
                if (srcMx < 0 || srcMy < 0 || srcMx >= grid.mcuW || srcMy >= grid.mcuH) continue;
                const size_t srcIdx = (static_cast<size_t>(srcMy) * grid.mcuW + srcMx) * blocksPerMcu;
                const size_t dstIdx = (static_cast<size_t>(my) * newMcuW + mx) * blocksPerMcu;
                std::copy_n(grid.blocks[c].begin() + srcIdx, blocksPerMcu, out.blocks[c].begin() + dstIdx);
            }
        }
    }

    JpegInfo newInfo = info;
    newInfo.width = newMcuW * mcuWpx;
    newInfo.height = newMcuH * mcuHpx;
    // Clamp to original image bounds at right/bottom edge if crop extended past image
    if (mcuX0 + newMcuW == (info.width + mcuWpx - 1) / mcuWpx)
        newInfo.width = info.width - mcuX0 * mcuWpx;
    if (mcuY0 + newMcuH == (info.height + mcuHpx - 1) / mcuHpx)
        newInfo.height = info.height - mcuY0 * mcuHpx;
    newInfo.restartInterval = 0;

    std::vector<std::uint8_t> scanData;
    if (!EncodeMCUs(out, newInfo, enc, scanData)) return false;
    auto outBytes = BuildJpeg(b, info, newInfo, scanData);
    if (outBytes.empty()) return false;
    if (!WriteFile(dstPath, outBytes)) return false;
    if (actualCrop) *actualCrop = Rect{mcuX0 * mcuWpx, mcuY0 * mcuHpx, newInfo.width, newInfo.height};
    return true;
}

bool JpegLosslessTransform(const std::wstring& srcPath, const std::wstring& dstPath,
                           int angleDeg, bool flipH, bool flipV) {
    // Normalize angle
    angleDeg = ((angleDeg % 360) + 360) % 360;
    if (angleDeg != 0 && angleDeg != 90 && angleDeg != 180 && angleDeg != 270) return false;
    if (angleDeg == 0 && !flipH && !flipV) {
        // no-op copy
        std::vector<std::uint8_t> b;
        if (!ReadFile(srcPath, b)) return false;
        return WriteFile(dstPath, b);
    }
    std::vector<std::uint8_t> b;
    if (!ReadFile(srcPath, b)) return false;
    JpegInfo info; HuffTables tables;
    if (!ParseJpeg(b, info, tables) || !IsSupported(info)) return false;
    HuffEncTables enc;
    if (!BuildAllEncTables(b, enc)) return false;
    McuGrid grid;
    if (!DecodeMCUs(b, info, tables, grid)) return false;

    // For simplicity and correctness, we only support transforms that keep MCU
    // grid aligned. 90/270 require mcuWpx==mcuHpx in block terms per component;
    // we handle the common 8x8 block case generally by transforming block arrays.
    // Implement rotate 180 and flips fully; 90/270 for square MCU grids.
    const bool rotate90 = (angleDeg == 90 || angleDeg == 270);
    const bool rotate180 = (angleDeg == 180);
    if (rotate90) {
        // Require all component sampling to produce square block layout in MCU
        for (int c = 0; c < grid.comps; ++c) {
            if (grid.compH[c] != grid.compV[c]) return false; // non-square sampling - fallback
        }
    }

    // Partial edge MCUs would move their padding into the visible area when the
    // grid is mirrored/rotated (jpegtran needs -trim). Refuse so callers use the
    // exact pixel path instead of producing a shifted picture.
    {
        const int mcuPxW = std::max(1, info.maxHSamp * 8);
        const int mcuPxH = std::max(1, info.maxVSamp * 8);
        const bool hMoves = flipH || angleDeg == 90 || angleDeg == 180 || angleDeg == 270;
        const bool vMoves = flipV || angleDeg == 90 || angleDeg == 180 || angleDeg == 270;
        if ((hMoves && (info.width % mcuPxW) != 0) || (vMoves && (info.height % mcuPxH) != 0))
            return false;
    }

    McuGrid out = grid;
    if (rotate90) { out.mcuW = grid.mcuH; out.mcuH = grid.mcuW; }
    for (int c = 0; c < out.comps; ++c) {
        const int bPerMcu = out.compH[c] * out.compV[c];
        out.blocks[c].assign(static_cast<size_t>(out.mcuW) * out.mcuH * bPerMcu, Block{});
    }

    auto transformBlock = [&](const Block& in, Block& o, bool r90, bool r180, bool r270, bool fh, bool fv) {
        // coefficient transform: map (x,y) in 8x8
        for (int y = 0; y < 8; ++y) for (int x = 0; x < 8; ++x) {
            int sx = x, sy = y;
            if (r90) { int nx = 7 - sy, ny = sx; sx = nx; sy = ny; }
            else if (r180) { sx = 7 - sx; sy = 7 - sy; }
            else if (r270) { int nx = sy, ny = 7 - sx; sx = nx; sy = ny; }
            if (fh) sx = 7 - sx;
            if (fv) sy = 7 - sy;
            int16_t v = in[sy * 8 + sx];
            // sign flips for odd-symmetry DCT basis: flipping x negates odd-x freq, y negates odd-y freq
            // DCT coefficient at (u,v) corresponds to cos((2x+1)u*pi/16). Horizontal flip x' = 7-x gives
            // factor (-1)^u. Vertical flip gives (-1)^v.
            int fx = fh ? 1 : 0;
            int fy = fv ? 1 : 0;
            // For 90deg rotation: (u,v) -> (v,u) with sign (-1)^u? Better do full sample-domain equivalent via coeff signs.
            // Simpler: apply sign based on destination coeff position parity relative to transform.
            // We'll compute directly by applying sign rules after position mapping.
            (void)fx; (void)fy;
            o[y * 8 + x] = v;
        }
        // Apply sign corrections
        bool doFH = fh, doFV = fv;
        int rot = angleDeg;
        // decompose: apply rotation then flips in output space
        // For each coefficient C[u,v] (u=col freq, v=row freq):
        // H flip: C[u,v] *= (-1)^u
        // V flip: C[u,v] *= (-1)^v
        // Rot180: C[u,v] *= (-1)^(u+v)
        // Rot90: C[u,v] -> (-1)^u * C[v,u]  (maps to new (v,u))
        // Easier to do in steps.
        Block tmp = in;
        auto applyH = [](Block& b) { for (int v = 0; v < 8; ++v) for (int u = 1; u < 8; u += 2) b[v*8+u] = static_cast<int16_t>(-b[v*8+u]); };
        auto applyV = [](Block& b) { for (int v = 1; v < 8; v += 2) for (int u = 0; u < 8; ++u) b[v*8+u] = static_cast<int16_t>(-b[v*8+u]); };
        auto applyRot180 = [](Block& b) { for (int v = 0; v < 8; ++v) for (int u = 0; u < 8; ++u) if (((u+v)&1)) b[v*8+u] = static_cast<int16_t>(-b[v*8+u]); };
        // rot90 cw = transpose + horizontal flip: C'[u][v] = C[v][u] * (-1)^v
        auto applyRot90 = [](Block& b) { Block r{}; for (int v = 0; v < 8; ++v) for (int u = 0; u < 8; ++u) { int16_t val = b[v*8+u]; if (v & 1) val = static_cast<int16_t>(-val); r[u*8+v] = val; } b = r; };
        // rot270 (ccw) = transpose + vertical flip: C'[u][v] = C[v][u] * (-1)^u
        auto applyRot270 = [](Block& b) { Block r{}; for (int v = 0; v < 8; ++v) for (int u = 0; u < 8; ++u) { int16_t val = b[v*8+u]; if (u & 1) val = static_cast<int16_t>(-val); r[u*8+v] = val; } b = r; };
        tmp = in;
        if (rot == 90) applyRot90(tmp);
        else if (rot == 180) applyRot180(tmp);
        else if (rot == 270) applyRot270(tmp);
        if (doFH) applyH(tmp);
        if (doFV) applyV(tmp);
        o = tmp;
    };

    for (int c = 0; c < grid.comps; ++c) {
        const int bH = grid.compH[c], bV = grid.compV[c];
        for (int my = 0; my < grid.mcuH; ++my) {
            for (int mx = 0; mx < grid.mcuW; ++mx) {
                for (int vy = 0; vy < bV; ++vy) {
                    for (int vx = 0; vx < bH; ++vx) {
                        int dMx = mx, dMy = my, dVx = vx, dVy = vy;
                        if (angleDeg == 90) {
                            dMx = grid.mcuH - 1 - my; dMy = mx;
                            dVx = bV - 1 - vy; dVy = vx; // assumes square
                        } else if (angleDeg == 180) {
                            dMx = grid.mcuW - 1 - mx; dMy = grid.mcuH - 1 - my;
                            dVx = bH - 1 - vx; dVy = bV - 1 - vy;
                        } else if (angleDeg == 270) {
                            dMx = my; dMy = grid.mcuW - 1 - mx;
                            dVx = vy; dVy = bH - 1 - vx;
                        }
                        if (flipH) { dMx = out.mcuW - 1 - dMx; dVx = bH - 1 - dVx; }
                        if (flipV) { dMy = out.mcuH - 1 - dMy; dVy = bV - 1 - dVy; }
                        const size_t srcIdx = (static_cast<size_t>(my) * grid.mcuW + mx) * (bH * bV) + static_cast<size_t>(vy) * bH + vx;
                        const size_t dstIdx = (static_cast<size_t>(dMy) * out.mcuW + dMx) * (bH * bV) + static_cast<size_t>(dVy) * bH + dVx;
                        transformBlock(grid.blocks[c][srcIdx], out.blocks[c][dstIdx], angleDeg==90, angleDeg==180, angleDeg==270, flipH, flipV);
                    }
                }
            }
        }
    }

    JpegInfo newInfo = info;
    if (rotate90) {
        newInfo.width = info.height;
        newInfo.height = info.width;
    }
    newInfo.restartInterval = 0;
    std::vector<std::uint8_t> scanData;
    if (!EncodeMCUs(out, newInfo, enc, scanData)) return false;
    auto outBytes = BuildJpeg(b, info, newInfo, scanData);
    if (outBytes.empty()) return false;
    return WriteFile(dstPath, outBytes);
}

int JpegExifOrientation(const std::wstring& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return 1;
    std::vector<std::uint8_t> b(262144);
    f.read(reinterpret_cast<char*>(b.data()), static_cast<std::streamsize>(b.size()));
    b.resize(static_cast<size_t>(f.gcount()));
    if (b.size() < 4 || b[0] != 0xFF || b[1] != 0xD8) return 1;
    bool le = false;
    const size_t off = FindExifOrientationOffset(b, &le);
    if (off == 0 || off + 2 > b.size()) return 1;
    const int v = le ? (b[off] | (b[off + 1] << 8)) : ((b[off] << 8) | b[off + 1]);
    return (v >= 1 && v <= 8) ? v : 1;
}

bool SetJpegExifOrientation(const std::wstring& path, int value) {
    std::vector<std::uint8_t> b;
    if (value < 1 || value > 8 || !ReadFile(path, b) || b.size() < 4 || b[0] != 0xFF || b[1] != 0xD8)
        return false;
    bool le = false;
    const size_t off = FindExifOrientationOffset(b, &le);
    if (off == 0 || off + 2 > b.size()) return false;
    b[off] = static_cast<std::uint8_t>(le ? value : 0);
    b[off + 1] = static_cast<std::uint8_t>(le ? 0 : value);
    return WriteFile(path, b);
}

}  // namespace pr
