// What an editable text layer remembers, so its text can be changed later. The layer's pixels are
// always the rendered result; this record is kept next to them as a short text string (so layers,
// projects and copies carry it without knowing its content). No Win32.
#pragma once

#include <string>

namespace pr {

struct TextLayerData {
    std::wstring text;
    int x = 0, y = 0;                    // where the text starts, in picture pixels
    unsigned color = 0xFF000000u;        // text colour (ARGB)
    std::wstring font = L"Segoe UI";
    int heightPx = 16;
    int align = 0;                       // 0 left, 1 centre, 2 right
    bool bold = false, italic = false, underline = false, strikeOut = false;
    int effect = 0;                      // 0 none, 1 outline, 2 shadow, 3 glow
    unsigned effectColor = 0xFFFFFFFFu;
    bool opaqueBackground = false;
    unsigned background = 0xFFFFFFFFu;
};

// Plain ASCII, so it can be stored anywhere. Empty string = not a text layer.
std::string EncodeTextLayer(const TextLayerData& data);
// False (and `out` untouched) when the string is empty or not a valid record.
bool DecodeTextLayer(const std::string& encoded, TextLayerData& out);

}  // namespace pr
