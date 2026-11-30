#include "jpeg_lossless.h"

#include <algorithm>
#include <cstdint>
#include <fstream>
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

std::uint16_t BE16(const std::uint8_t* p) {
    return static_cast<std::uint16_t>((static_cast<std::uint16_t>(p[0]) << 8) | p[1]);
}

struct JpegInfo {
    int width = 0;
    int height = 0;
    int maxHSamp = 1;
    int maxVSamp = 1;
    std::uint8_t sofMarker = 0;
    bool progressive = false;
    bool arithmetic = false;
    int components = 0;
};

bool ParseBasic(const std::vector<std::uint8_t>& b, JpegInfo& info) {
    if (b.size() < 4 || b[0] != 0xFF || b[1] != 0xD8) return false;
    size_t i = 2;
    while (i + 1 < b.size()) {
        if (b[i] != 0xFF) { ++i; continue; }
        while (i < b.size() && b[i] == 0xFF) ++i;
        if (i >= b.size()) break;
        const std::uint8_t m = b[i++];
        if (m == 0xD9) break;
        if (m == 0x01 || (m >= 0xD0 && m <= 0xD7)) continue;
        if (i + 1 >= b.size()) return false;
        const std::uint16_t len = BE16(&b[i]);
        if (len < 2 || i + len > b.size()) return false;
        const std::uint8_t* p = &b[i + 2];
        const size_t plen = len - 2;
        if ((m == 0xC0 || m == 0xC1 || m == 0xC2) && plen >= 6) {
            info.sofMarker = m;
            info.progressive = (m == 0xC2);
            info.arithmetic = (m == 0xC1 || m == 0xC2);
            info.height = BE16(p + 1);
            info.width = BE16(p + 3);
            info.components = p[5];
            info.maxHSamp = info.maxVSamp = 1;
            for (int c = 0; c < info.components && 6 + c * 3 + 2 < static_cast<int>(plen); ++c) {
                const std::uint8_t* cp = p + 6 + c * 3;
                const int hs = (cp[1] >> 4) & 0xF;
                const int vs = cp[1] & 0xF;
                if (hs > 0) info.maxHSamp = std::max(info.maxHSamp, hs);
                if (vs > 0) info.maxVSamp = std::max(info.maxVSamp, vs);
            }
        } else if (m >= 0xC3 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC) {
            info.arithmetic = true;
        }
        if (m == 0xDA) break; // scan data follows; basic info is enough
        i += len;
    }
    return info.width > 0 && info.height > 0;
}

}  // namespace

JpegLosslessInfo InspectJpeg(const std::wstring& path) {
    JpegLosslessInfo out;
    std::vector<std::uint8_t> b;
    if (!ReadFile(path, b)) return out;
    JpegInfo info;
    if (!ParseBasic(b, info)) return out;
    out.width = info.width;
    out.height = info.height;
    out.mcuWidth = std::max(8, info.maxHSamp * 8);
    out.mcuHeight = std::max(8, info.maxVSamp * 8);
    out.supported = (info.sofMarker == 0xC0 && !info.progressive && !info.arithmetic &&
                     (info.components == 1 || info.components == 3));
    return out;
}

bool IsJpegFile(const std::wstring& path) {
    std::vector<std::uint8_t> b;
    if (!ReadFile(path, b) || b.size() < 2) return false;
    return b[0] == 0xFF && b[1] == 0xD8;
}

bool JpegLosslessCrop(const std::wstring&, const std::wstring&, const Rect&, Rect*) {
    // DCT-domain lossless crop requires a full Huffman coefficient transcoder.
    // This safe stub returns false so callers fall back to decode/crop/re-encode
    // at maximum quality (pixel-lossless crop, near-exact JPEG re-encode).
    return false;
}

bool JpegLosslessTransform(const std::wstring&, const std::wstring&, int, bool, bool) {
    // DCT-domain lossless transform not yet implemented; caller falls back to
    // decode/transform/re-encode at maximum quality.
    return false;
}

}  // namespace pr
