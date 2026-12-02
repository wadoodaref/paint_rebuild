// GDI text rendering into the image model (TextTool commit).
#pragma once

#include <string>

#include "../core/image.h"

namespace pr {

// Faithful counterpart of the Paint 11 Text command bar controls: typeface,
// size, B/I/U/S styles, left/center/right alignment and the opaque/transparent
// background toggle.
enum class TextAlign { Left = 0, Center = 1, Right = 2 };

struct TextFormat {
    std::wstring fontFamily = L"Segoe UI";
    int heightPx = 16;
    TextAlign align = TextAlign::Left;
    bool bold = false;
    bool italic = false;
    bool underline = false;
    bool strikeOut = false;
    bool opaqueBackground = false;
    Color background = Color{};  // used only when opaqueBackground is true
    // Paint 3D style text effects, drawn in effectColor (the app passes Color 2).
    enum class Effect { None = 0, Outline = 1, Shadow = 2, Glow = 3 };
    Effect effect = Effect::None;
    Color effectColor = Color{};
};

bool RenderTextIntoImage(Image& image, const Point& at, const std::wstring& text,
                         Color color, const TextFormat& format);

}  // namespace pr
