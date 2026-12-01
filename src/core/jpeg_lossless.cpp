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
            info.arithmetic = false;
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
    if (info.sofMarker != 0xC0 && info.sofMarker != 0xC2) return false;
    if (info.arithmetic) return false;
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

// ---- Progressive JPEG (SOF2) coefficient decoder ------------------------------
// Accumulates every scan (DC/AC first + refinement passes) into the same McuGrid the
// baseline path uses; the file is then written back as a baseline JPEG with the
// standard Huffman tables. The DCT coefficients are never touched, so this is lossless.

// Bit reader that never fails at a marker: it feeds zero bits instead (like libjpeg),
// so restart / end-of-scan boundaries are handled by the caller.
struct PBits {
    const std::uint8_t* d = nullptr;
    size_t n = 0, pos = 0;
    std::uint32_t buf = 0;
    int bits = 0;
    bool marker = false;
    void fill() {
        while (bits <= 24) {
            std::uint8_t b = 0;
            if (!marker && pos < n) {
                b = d[pos++];
                if (b == 0xFF) {
                    if (pos < n && d[pos] == 0x00) ++pos;
                    else { --pos; marker = true; b = 0; }
                }
            } else {
                marker = true;
            }
            buf = (buf << 8) | b;
            bits += 8;
        }
    }
    unsigned get(int k) {
        if (k == 0) return 0;
        if (bits < k) fill();
        bits -= k;
        return (buf >> bits) & ((1u << k) - 1u);
    }
    int bit() { return static_cast<int>(get(1)); }
    // Align to the next restart marker and reset the reader.
    bool restart() {
        bits = 0; buf = 0;
        marker = false;
        while (pos + 1 < n && !(d[pos] == 0xFF && d[pos + 1] >= 0xD0 && d[pos + 1] <= 0xD7)) {
            if (d[pos] == 0xFF && d[pos + 1] != 0x00 && d[pos + 1] != 0xFF) return false;  // other marker
            ++pos;
        }
        if (pos + 1 >= n) return false;
        pos += 2;
        return true;
    }
};

static int PDecodeHuff(PBits& br, const HuffTable& t, bool& err) {
    if (!t.present) { err = true; return 0; }
    int code = 0;
    for (int i = 0; i < 16; ++i) {
        code = (code << 1) | br.bit();
        if (t.maxcode[i] >= 0 && code <= t.maxcode[i]) {
            const int idx = t.valptr[i] + code - t.mincode[i];
            if (idx < 0 || idx >= static_cast<int>(t.huffval.size())) { err = true; return 0; }
            return t.huffval[static_cast<size_t>(idx)];
        }
    }
    err = true;
    return 0;
}

static int PReceiveExtend(PBits& br, int s) {
    if (s == 0) return 0;
    const int v = static_cast<int>(br.get(s));
    return v < (1 << (s - 1)) ? v - ((1 << s) - 1) : v;
}

static bool DecodeProgressiveMCUs(const std::vector<std::uint8_t>& b, const JpegInfo& info, McuGrid& grid) {
    grid.mcuW = (info.width + info.maxHSamp * 8 - 1) / (info.maxHSamp * 8);
    grid.mcuH = (info.height + info.maxVSamp * 8 - 1) / (info.maxVSamp * 8);
    grid.comps = static_cast<int>(info.comps.size());
    grid.compH.resize(grid.comps); grid.compV.resize(grid.comps);
    grid.blocks.assign(grid.comps, {});
    for (int c = 0; c < grid.comps; ++c) {
        grid.compH[c] = info.comps[c].hSamp;
        grid.compV[c] = info.comps[c].vSamp;
        Block zero; zero.fill(0);
        grid.blocks[c].assign(static_cast<size_t>(grid.mcuW) * grid.mcuH * grid.compH[c] * grid.compV[c], zero);
    }
    HuffTables tables;
    int restartInterval = 0;
    bool sawScan = false;
    size_t i = 2;
    while (i + 3 < b.size()) {
        if (b[i] != 0xFF) { ++i; continue; }
        while (i < b.size() && b[i] == 0xFF) ++i;
        if (i >= b.size()) break;
        const std::uint8_t m = b[i++];
        if (m == 0xD8 || m == 0x01 || (m >= 0xD0 && m <= 0xD7) || m == 0x00) continue;
        if (m == 0xD9) break;
        if (i + 1 >= b.size()) return false;
        const size_t len = BE16(&b[i]);
        if (len < 2 || i + len > b.size()) return false;
        const std::uint8_t* p = &b[i + 2];
        const size_t plen = len - 2;
        if (m == 0xC4) {
            if (!ParseDHT(p, plen, tables)) return false;
            i += len;
        } else if (m == 0xDD) {
            if (plen >= 2) restartInterval = BE16(p);
            i += len;
        } else if (m == 0xDA) {
            if (plen < 1) return false;
            const int ns = p[0];
            if (ns < 1 || ns > 4 || plen < static_cast<size_t>(1 + ns * 2 + 3)) return false;
            int sc[4], sdc[4], sac[4];
            for (int s = 0; s < ns; ++s) {
                const int id = p[1 + s * 2];
                const int td = p[2 + s * 2];
                sc[s] = -1;
                for (int c = 0; c < grid.comps; ++c) if (info.comps[static_cast<size_t>(c)].id == id) sc[s] = c;
                if (sc[s] < 0) return false;
                sdc[s] = (td >> 4) & 0xF; sac[s] = td & 0xF;
                if (sdc[s] > 3 || sac[s] > 3) return false;
            }
            const int Ss = p[1 + ns * 2], Se = p[2 + ns * 2];
            const int Ah = (p[3 + ns * 2] >> 4) & 0xF, Al = p[3 + ns * 2] & 0xF;
            if (Ss > Se || Se > 63 || (Ss == 0 && Se != 0 && false)) return false;
            if (Ss > 0 && ns != 1) return false;       // AC scans are single-component
            size_t dataStart = i + len;
            size_t dataEnd = dataStart;
            while (dataEnd + 1 < b.size()) {            // find the next real marker
                if (b[dataEnd] == 0xFF && b[dataEnd + 1] != 0x00 && !(b[dataEnd + 1] >= 0xD0 && b[dataEnd + 1] <= 0xD7) &&
                    b[dataEnd + 1] != 0xFF)
                    break;
                ++dataEnd;
            }
            if (dataEnd + 1 >= b.size()) dataEnd = b.size();

            PBits br; br.d = b.data() + dataStart; br.n = dataEnd - dataStart;
            bool err = false;
            int pred[4] = {0, 0, 0, 0};
            int eobrun = 0;
            int mcuCount = 0;

            auto handleRestart = [&]() -> bool {
                if (restartInterval > 0 && mcuCount > 0 && (mcuCount % restartInterval) == 0) {
                    if (!br.restart()) return false;
                    pred[0] = pred[1] = pred[2] = pred[3] = 0;
                    eobrun = 0;
                }
                return true;
            };

            auto decodeBlock = [&](Block& blk, int s) {
                int16_t* co = blk.data();
                if (Ss == 0) {
                    if (Ah == 0) {
                        const int t = PDecodeHuff(br, tables.dc[sdc[s]], err);
                        const int diff = PReceiveExtend(br, t);
                        pred[s] += diff;
                        co[0] = static_cast<int16_t>(pred[s] * (1 << Al));
                    } else if (br.bit()) {
                        co[0] = static_cast<int16_t>(co[0] | (1 << Al));
                    }
                } else if (Ah == 0) {                                   // AC first
                    if (eobrun > 0) { --eobrun; return; }
                    for (int k = Ss; k <= Se && !err; ++k) {
                        const int rs = PDecodeHuff(br, tables.ac[sac[s]], err);
                        const int r = rs >> 4, sz = rs & 15;
                        if (sz) {
                            k += r;
                            if (k > 63) { err = true; return; }
                            co[kZigZag[k]] = static_cast<int16_t>(PReceiveExtend(br, sz) * (1 << Al));
                        } else if (r == 15) {
                            k += 15;
                        } else {
                            eobrun = 1 << r;
                            if (r) eobrun += static_cast<int>(br.get(r));
                            --eobrun;
                            break;
                        }
                    }
                } else {                                                // AC refine
                    const int p1 = 1 << Al, m1 = -(1 << Al);
                    int k = Ss;
                    if (eobrun == 0) {
                        for (; k <= Se && !err; ++k) {
                            const int rs = PDecodeHuff(br, tables.ac[sac[s]], err);
                            int r = rs >> 4, sz = rs & 15, val = 0;
                            if (sz) {
                                val = br.bit() ? p1 : m1;
                            } else if (r != 15) {
                                eobrun = 1 << r;
                                if (r) eobrun += static_cast<int>(br.get(r));
                                break;
                            }
                            do {
                                int16_t& c = co[kZigZag[k]];
                                if (c != 0) {
                                    if (br.bit() && (c & p1) == 0) c = static_cast<int16_t>(c + (c >= 0 ? p1 : m1));
                                } else if (--r < 0) {
                                    break;
                                }
                                ++k;
                            } while (k <= Se);
                            if (val && k <= 63) co[kZigZag[k]] = static_cast<int16_t>(val);
                        }
                    }
                    if (eobrun > 0) {
                        for (; k <= Se; ++k) {
                            int16_t& c = co[kZigZag[k]];
                            if (c != 0 && br.bit() && (c & p1) == 0) c = static_cast<int16_t>(c + (c >= 0 ? p1 : m1));
                        }
                        --eobrun;
                    }
                }
            };

            if (ns == 1) {                                  // non-interleaved: the component's own block grid
                const int c = sc[0];
                const Component& comp = info.comps[static_cast<size_t>(c)];
                const int cw = (info.width * comp.hSamp + info.maxHSamp - 1) / info.maxHSamp;
                const int ch = (info.height * comp.vSamp + info.maxVSamp - 1) / info.maxVSamp;
                const int bw = (cw + 7) / 8, bh = (ch + 7) / 8;
                for (int by = 0; by < bh && !err; ++by) {
                    for (int bx = 0; bx < bw && !err; ++bx) {
                        if (!handleRestart()) return false;
                        const size_t mcuIndex = static_cast<size_t>(by / comp.vSamp) * grid.mcuW + (bx / comp.hSamp);
                        const size_t local = static_cast<size_t>(by % comp.vSamp) * comp.hSamp + (bx % comp.hSamp);
                        decodeBlock(grid.blocks[static_cast<size_t>(c)][mcuIndex * (comp.hSamp * comp.vSamp) + local], 0);
                        ++mcuCount;
                    }
                }
            } else {                                        // interleaved (DC only)
                for (int my = 0; my < grid.mcuH && !err; ++my) {
                    for (int mx = 0; mx < grid.mcuW && !err; ++mx) {
                        if (!handleRestart()) return false;
                        for (int s = 0; s < ns; ++s) {
                            const int c = sc[s];
                            const Component& comp = info.comps[static_cast<size_t>(c)];
                            for (int vy = 0; vy < comp.vSamp; ++vy)
                                for (int vx = 0; vx < comp.hSamp; ++vx) {
                                    const size_t mcuIndex = static_cast<size_t>(my) * grid.mcuW + mx;
                                    const size_t local = static_cast<size_t>(vy) * comp.hSamp + vx;
                                    decodeBlock(grid.blocks[static_cast<size_t>(c)][mcuIndex * (comp.hSamp * comp.vSamp) + local], s);
                                }
                        }
                        ++mcuCount;
                    }
                }
            }
            if (err) return false;
            sawScan = true;
            i = dataEnd;
        } else {
            i += len;
        }
    }
    return sawScan;
}

// Baseline scan with restart markers (DRI): the plain reader cannot resynchronise, this one can.
static bool DecodeBaselineRestartMCUs(const std::vector<std::uint8_t>& b, const JpegInfo& info,
                                      const HuffTables& tables, McuGrid& grid) {
    grid.mcuW = (info.width + info.maxHSamp * 8 - 1) / (info.maxHSamp * 8);
    grid.mcuH = (info.height + info.maxVSamp * 8 - 1) / (info.maxVSamp * 8);
    grid.comps = static_cast<int>(info.comps.size());
    grid.compH.resize(grid.comps); grid.compV.resize(grid.comps);
    grid.blocks.assign(grid.comps, {});
    for (int c = 0; c < grid.comps; ++c) {
        grid.compH[c] = info.comps[c].hSamp;
        grid.compV[c] = info.comps[c].vSamp;
        Block zero; zero.fill(0);
        grid.blocks[c].assign(static_cast<size_t>(grid.mcuW) * grid.mcuH * grid.compH[c] * grid.compV[c], zero);
    }
    PBits br; br.d = b.data() + info.scanDataStart; br.n = info.scanDataEnd - info.scanDataStart;
    std::vector<int> pred(static_cast<size_t>(grid.comps), 0);
    bool err = false;
    int count = 0;
    for (int my = 0; my < grid.mcuH && !err; ++my)
        for (int mx = 0; mx < grid.mcuW && !err; ++mx) {
            if (info.restartInterval > 0 && count > 0 && (count % info.restartInterval) == 0) {
                if (!br.restart()) return false;
                std::fill(pred.begin(), pred.end(), 0);
            }
            ++count;
            for (int c = 0; c < grid.comps; ++c) {
                const Component& comp = info.comps[static_cast<size_t>(c)];
                for (int vy = 0; vy < comp.vSamp; ++vy)
                    for (int vx = 0; vx < comp.hSamp; ++vx) {
                        const size_t mcuIndex = static_cast<size_t>(my) * grid.mcuW + mx;
                        const size_t local = static_cast<size_t>(vy) * comp.hSamp + vx;
                        Block& blk = grid.blocks[static_cast<size_t>(c)][mcuIndex * (comp.hSamp * comp.vSamp) + local];
                        const int t = PDecodeHuff(br, tables.dc[comp.dcTable], err);
                        pred[static_cast<size_t>(c)] += PReceiveExtend(br, t);
                        blk[0] = static_cast<int16_t>(pred[static_cast<size_t>(c)]);
                        for (int k = 1; k < 64 && !err;) {
                            const int rs = PDecodeHuff(br, tables.ac[comp.acTable], err);
                            const int r = rs >> 4, sz = rs & 15;
                            if (sz == 0) { if (r == 15) { k += 16; continue; } break; }
                            k += r;
                            if (k > 63) { err = true; break; }
                            blk[kZigZag[k]] = static_cast<int16_t>(PReceiveExtend(br, sz));
                            ++k;
                        }
                    }
            }
        }
    return !err;
}

static bool DecodeCoefficients(const std::vector<std::uint8_t>& b, const JpegInfo& info,
                               const HuffTables& tables, McuGrid& grid) {
    if (info.progressive) return DecodeProgressiveMCUs(b, info, grid);
    if (info.restartInterval > 0) return DecodeBaselineRestartMCUs(b, info, tables, grid);
    return DecodeMCUs(b, info, tables, grid);
}

// ---- Standard (Annex K) Huffman tables for writing baseline output -------------
static const std::uint8_t kStdDcLumBits[16] = {0, 1, 5, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0};
static const std::uint8_t kStdDcChrBits[16] = {0, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0};
static const std::uint8_t kStdDcVals[12] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
static const std::uint8_t kStdAcLumBits[16] = {0, 2, 1, 3, 3, 2, 4, 3, 5, 5, 4, 4, 0, 0, 1, 0x7d};
static const std::uint8_t kStdAcLumVals[162] = {
    0x01, 0x02, 0x03, 0x00, 0x04, 0x11, 0x05, 0x12, 0x21, 0x31, 0x41, 0x06, 0x13, 0x51, 0x61, 0x07,
    0x22, 0x71, 0x14, 0x32, 0x81, 0x91, 0xa1, 0x08, 0x23, 0x42, 0xb1, 0xc1, 0x15, 0x52, 0xd1, 0xf0,
    0x24, 0x33, 0x62, 0x72, 0x82, 0x09, 0x0a, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x25, 0x26, 0x27, 0x28,
    0x29, 0x2a, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49,
    0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69,
    0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89,
    0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7,
    0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xc2, 0xc3, 0xc4, 0xc5,
    0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xe1, 0xe2,
    0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8,
    0xf9, 0xfa};
static const std::uint8_t kStdAcChrBits[16] = {0, 2, 1, 2, 4, 4, 3, 4, 7, 5, 4, 4, 0, 1, 2, 0x77};
static const std::uint8_t kStdAcChrVals[162] = {
    0x00, 0x01, 0x02, 0x03, 0x11, 0x04, 0x05, 0x21, 0x31, 0x06, 0x12, 0x41, 0x51, 0x07, 0x61, 0x71,
    0x13, 0x22, 0x32, 0x81, 0x08, 0x14, 0x42, 0x91, 0xa1, 0xb1, 0xc1, 0x09, 0x23, 0x33, 0x52, 0xf0,
    0x15, 0x62, 0x72, 0xd1, 0x0a, 0x16, 0x24, 0x34, 0xe1, 0x25, 0xf1, 0x17, 0x18, 0x19, 0x1a, 0x26,
    0x27, 0x28, 0x29, 0x2a, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48,
    0x49, 0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68,
    0x69, 0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87,
    0x88, 0x89, 0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a, 0xa2, 0xa3, 0xa4, 0xa5,
    0xa6, 0xa7, 0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xc2, 0xc3,
    0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda,
    0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8,
    0xf9, 0xfa};

// A table is usable only if every symbol the encoder can emit has a code.
static bool TableComplete(const HuffEnc& e, bool dc) {
    if (!e.present) return false;
    if (dc) { for (int s = 0; s <= 11; ++s) if (e.size[static_cast<size_t>(s)] == 0) return false; return true; }
    if (e.size[0x00] == 0 || e.size[0xF0] == 0) return false;
    for (int r = 0; r < 16; ++r)
        for (int s = 1; s <= 10; ++s)
            if (e.size[static_cast<size_t>((r << 4) | s)] == 0) return false;
    return true;
}

struct StdTableSet {
    std::vector<std::uint8_t> dht;   // DHT segments (marker + length + payload) ready to write
    bool ok = false;
};

// Fills `enc` slots 0 (luma) and 1 (chroma) and returns the DHT bytes describing them.
static StdTableSet MakeStandardTables(HuffEncTables& enc) {
    StdTableSet out;
    const std::uint8_t* bitsets[4] = {kStdDcLumBits, kStdAcLumBits, kStdDcChrBits, kStdAcChrBits};
    const std::uint8_t* valsets[4] = {kStdDcVals, kStdAcLumVals, kStdDcVals, kStdAcChrVals};
    const int counts[4] = {12, 162, 12, 162};
    for (int t = 0; t < 4; ++t) {
        const bool dc = (t % 2 == 0);
        const int id = t / 2;
        HuffEnc& e = dc ? enc.dc[static_cast<size_t>(id)] : enc.ac[static_cast<size_t>(id)];
        if (!BuildEncTable(bitsets[t], valsets[t], counts[t], e) || !TableComplete(e, dc)) return out;
        out.dht.push_back(0xFF); out.dht.push_back(0xC4);
        PutBE16(out.dht, static_cast<std::uint16_t>(2 + 1 + 16 + counts[t]));
        out.dht.push_back(static_cast<std::uint8_t>((dc ? 0 : 0x10) | id));
        out.dht.insert(out.dht.end(), bitsets[t], bitsets[t] + 16);
        out.dht.insert(out.dht.end(), valsets[t], valsets[t] + counts[t]);
    }
    out.ok = true;
    return out;
}

// Baseline scan header for components 0..n-1 using table 0 (first comp) / 1 (others).
static std::vector<std::uint8_t> MakeBaselineSos(const JpegInfo& info) {
    std::vector<std::uint8_t> s;
    s.push_back(0xFF); s.push_back(0xDA);
    PutBE16(s, static_cast<std::uint16_t>(6 + 2 * info.comps.size()));
    s.push_back(static_cast<std::uint8_t>(info.comps.size()));
    for (size_t c = 0; c < info.comps.size(); ++c) {
        s.push_back(static_cast<std::uint8_t>(info.comps[c].id));
        const int t = c == 0 ? 0 : 1;
        s.push_back(static_cast<std::uint8_t>((t << 4) | t));
    }
    s.push_back(0); s.push_back(63); s.push_back(0);
    return s;
}

// Turns the info of a progressive source into the info of the baseline file we write.
static void MakeBaselineInfo(JpegInfo& info) {
    info.sofMarker = 0xC0;
    info.progressive = false;
    for (size_t c = 0; c < info.comps.size(); ++c) {
        info.comps[c].dcTable = c == 0 ? 0 : 1;
        info.comps[c].acTable = c == 0 ? 0 : 1;
    }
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

// A 90/270 degree rotation transposes every DCT block, so the quantisation tables must be
// transposed with it (jpegtran does the same); symmetric tables are unchanged by this.
static void TransposeDqtSegment(std::uint8_t* p, size_t plen) {
    size_t q = 0;
    while (q < plen) {
        const int prec = (p[q] >> 4) & 0xF;
        const size_t bytes = prec ? 2 : 1;
        if (q + 1 + 64 * bytes > plen) return;
        std::uint8_t* t = p + q + 1;
        int posOf[64];
        for (int k = 0; k < 64; ++k) posOf[kZigZag[k]] = k;
        std::uint8_t tmp[128];
        for (int k = 0; k < 64; ++k) {
            const int n = kZigZag[k];
            const int nt = (n % 8) * 8 + (n / 8);
            const int from = posOf[nt];
            for (size_t b = 0; b < bytes; ++b) tmp[k * bytes + b] = t[from * bytes + b];
        }
        std::memcpy(t, tmp, 64 * bytes);
        q += 1 + 64 * bytes;
    }
}

static std::vector<std::uint8_t> BuildJpeg(const std::vector<std::uint8_t>& src, const JpegInfo& srcInfo,
                                            const JpegInfo& newInfo, const std::vector<std::uint8_t>& scanData,
                                            bool transposeQuant = false) {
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
        } else if (m == 0xC4 && srcInfo.progressive) {
            // progressive DHTs describe the original scans; baseline output gets the standard tables
        } else {
            const size_t segStart = out.size();
            out.insert(out.end(), src.begin() + mpos, src.begin() + i + len);
            if (m == 0xDB && transposeQuant) {
                // marker bytes (mpos..i) precede the 2-byte length; payload starts after them
                TransposeDqtSegment(out.data() + segStart + (i - mpos) + 2, len - 2);
            }
            // The pixels are written in display orientation by the caller's recipe;
            // keep the file consistent for every other viewer.
            if (m == 0xE1) ResetExifOrientationInBuffer(out);
        }
        i += len;
    }
    if (!wroteSOF) return {};

    if (srcInfo.progressive) {
        HuffEncTables unused;
        const StdTableSet std_tables = MakeStandardTables(unused);
        if (!std_tables.ok) return {};
        out.insert(out.end(), std_tables.dht.begin(), std_tables.dht.end());
        const auto sos = MakeBaselineSos(newInfo);
        out.insert(out.end(), sos.begin(), sos.end());
    } else {
    // write SOS header (reuse original SOS, but ensure no restart interval in scan)
    out.insert(out.end(), src.begin() + srcInfo.sosPos, src.begin() + srcInfo.sosPos + srcInfo.sosLen);
    }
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
    if (info.progressive) { if (!MakeStandardTables(enc).ok) return false; }
    else if (!BuildAllEncTables(b, enc)) return false;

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
    if (!DecodeCoefficients(b, info, tables, grid)) return false;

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
    if (info.progressive) MakeBaselineInfo(newInfo);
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
    if (info.progressive) { if (!MakeStandardTables(enc).ok) return false; }
    else if (!BuildAllEncTables(b, enc)) return false;
    McuGrid grid;
    if (!DecodeCoefficients(b, info, tables, grid)) return false;

    // For simplicity and correctness, we only support transforms that keep MCU
    // grid aligned. 90/270 require mcuWpx==mcuHpx in block terms per component;
    // we handle the common 8x8 block case generally by transforming block arrays.
    // Implement rotate 180 and flips fully; 90/270 for square MCU grids.
    const bool rotate90 = (angleDeg == 90 || angleDeg == 270);
    const bool rotate180 = (angleDeg == 180);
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
    if (rotate90) {
        out.mcuW = grid.mcuH; out.mcuH = grid.mcuW;
        for (int c = 0; c < out.comps; ++c) std::swap(out.compH[c], out.compV[c]);   // e.g. 4:2:2 -> 4:4:0
    }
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

    // Blocks are placed by component-level block coordinates, which handles every
    // sampling layout (4:4:4, 4:2:0, 4:2:2, 4:4:0 ...) the same way.
    for (int c = 0; c < grid.comps; ++c) {
        const int sH = grid.compH[c], sV = grid.compV[c];            // source blocks per MCU
        const int dH = out.compH[c], dV = out.compV[c];              // destination blocks per MCU
        const int BW = grid.mcuW * sH, BH = grid.mcuH * sV;          // source blocks across / down
        const int OW = out.mcuW * dH, OH = out.mcuH * dV;            // destination blocks across / down
        for (int my = 0; my < grid.mcuH; ++my) {
            for (int mx = 0; mx < grid.mcuW; ++mx) {
                for (int vy = 0; vy < sV; ++vy) {
                    for (int vx = 0; vx < sH; ++vx) {
                        const int bx = mx * sH + vx, by = my * sV + vy;
                        int nx = bx, ny = by;
                        if (angleDeg == 90)  { nx = BH - 1 - by; ny = bx; }
                        else if (angleDeg == 180) { nx = BW - 1 - bx; ny = BH - 1 - by; }
                        else if (angleDeg == 270) { nx = by; ny = BW - 1 - bx; }
                        if (flipH) nx = OW - 1 - nx;
                        if (flipV) ny = OH - 1 - ny;
                        const size_t srcIdx = (static_cast<size_t>(my) * grid.mcuW + mx) * (sH * sV) + static_cast<size_t>(vy) * sH + vx;
                        const size_t dstIdx = (static_cast<size_t>(ny / dV) * out.mcuW + (nx / dH)) * (dH * dV) +
                                              static_cast<size_t>(ny % dV) * dH + (nx % dH);
                        transformBlock(grid.blocks[c][srcIdx], out.blocks[c][dstIdx], angleDeg==90, angleDeg==180, angleDeg==270, flipH, flipV);
                    }
                }
            }
        }
    }

    JpegInfo newInfo = info;
    if (info.progressive) MakeBaselineInfo(newInfo);
    if (rotate90) {
        newInfo.width = info.height;
        newInfo.height = info.width;
        for (auto& comp : newInfo.comps) std::swap(comp.hSamp, comp.vSamp);
        std::swap(newInfo.maxHSamp, newInfo.maxVSamp);
    }
    newInfo.restartInterval = 0;
    std::vector<std::uint8_t> scanData;
    if (!EncodeMCUs(out, newInfo, enc, scanData)) return false;
    auto outBytes = BuildJpeg(b, info, newInfo, scanData, rotate90);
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

std::vector<std::uint8_t> ReadJpegMetadata(const std::wstring& path) {
    std::vector<std::uint8_t> b;
    if (!ReadFile(path, b) || b.size() < 4 || b[0] != 0xFF || b[1] != 0xD8) return {};
    std::vector<std::uint8_t> segs = {0xFF, 0xD8};      // keeps FindExifOrientationOffset happy
    size_t i = 2;
    while (i + 4 <= b.size() && b[i] == 0xFF) {
        const std::uint8_t m = b[i + 1];
        if (m == 0xDA || m == 0xD9) break;
        const size_t len = (static_cast<size_t>(b[i + 2]) << 8) | b[i + 3];
        if (len < 2 || i + 2 + len > b.size()) break;
        const std::uint8_t* pl = &b[i + 4];
        const size_t pn = len - 2;
        const bool exif = m == 0xE1 && pn >= 6 && std::memcmp(pl, "Exif  ", 6) == 0;
        const bool xmp = m == 0xE1 && pn >= 29 && std::memcmp(pl, "http://ns.adobe.com/xap/1.0/", 28) == 0;
        const bool icc = m == 0xE2 && pn >= 12 && std::memcmp(pl, "ICC_PROFILE ", 12) == 0;
        if (exif || xmp || icc) segs.insert(segs.end(), b.begin() + i, b.begin() + i + 2 + len);
        i += 2 + len;
    }
    ResetExifOrientationInBuffer(segs);
    segs.erase(segs.begin(), segs.begin() + 2);
    return segs;
}

bool InjectJpegMetadata(const std::wstring& path, const std::vector<std::uint8_t>& segments) {
    if (segments.empty()) return true;
    std::vector<std::uint8_t> b;
    if (!ReadFile(path, b) || b.size() < 4 || b[0] != 0xFF || b[1] != 0xD8) return false;
    if (JpegExifOrientation(path) != 1 || FindExifOrientationOffset(b, nullptr) != 0) return true;  // already has EXIF
    size_t at = 2;
    if (b[2] == 0xFF && b[3] == 0xE0) at = 2 + 2 + ((static_cast<size_t>(b[4]) << 8) | b[5]);      // after JFIF
    if (at > b.size()) return false;
    b.insert(b.begin() + at, segments.begin(), segments.end());
    return WriteFile(path, b);
}

}  // namespace pr

