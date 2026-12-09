#include "text_layer.h"

#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <vector>

namespace pr {
namespace {

std::string Hex(const std::wstring& s) {
    std::string out;
    char buffer[8];
    for (wchar_t c : s) {
        std::snprintf(buffer, sizeof(buffer), "%04x", static_cast<unsigned>(c) & 0xFFFFu);
        out += buffer;
    }
    return out.empty() ? "-" : out;
}

bool Unhex(const std::string& s, std::wstring& out) {
    out.clear();
    if (s == "-") return true;
    if (s.size() % 4 != 0 || s.size() > 4 * 20000) return false;
    for (std::size_t i = 0; i < s.size(); i += 4) {
        unsigned v = 0;
        for (int k = 0; k < 4; ++k) {
            const char c = s[i + k];
            unsigned d;
            if (c >= '0' && c <= '9') d = static_cast<unsigned>(c - '0');
            else if (c >= 'a' && c <= 'f') d = static_cast<unsigned>(c - 'a' + 10);
            else return false;
            v = v * 16 + d;
        }
        out.push_back(static_cast<wchar_t>(v));
    }
    return true;
}

}  // namespace

std::string EncodeTextLayer(const TextLayerData& d) {
    const unsigned flags = (d.bold ? 1u : 0u) | (d.italic ? 2u : 0u) | (d.underline ? 4u : 0u) |
                           (d.strikeOut ? 8u : 0u) | (d.opaqueBackground ? 16u : 0u);
    std::ostringstream o;
    o << "T1 " << d.x << ' ' << d.y << ' ' << d.color << ' ' << d.heightPx << ' ' << d.align << ' ' << flags
      << ' ' << d.effect << ' ' << d.effectColor << ' ' << d.background << ' ' << Hex(d.font) << ' ' << Hex(d.text);
    return o.str();
}

bool DecodeTextLayer(const std::string& encoded, TextLayerData& out) {
    std::istringstream in(encoded);
    std::string tag, font, text;
    TextLayerData d;
    unsigned flags = 0;
    if (!(in >> tag) || tag != "T1") return false;
    if (!(in >> d.x >> d.y >> d.color >> d.heightPx >> d.align >> flags >> d.effect >> d.effectColor >> d.background >> font >> text))
        return false;
    if (d.heightPx < 1 || d.heightPx > 2000 || d.align < 0 || d.align > 2 || d.effect < 0 || d.effect > 3 || flags > 31)
        return false;
    if (!Unhex(font, d.font) || !Unhex(text, d.text) || d.font.empty()) return false;
    d.bold = flags & 1; d.italic = flags & 2; d.underline = flags & 4; d.strikeOut = flags & 8;
    d.opaqueBackground = (flags & 16) != 0;
    out = d;
    return true;
}

}  // namespace pr
