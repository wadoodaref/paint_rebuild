// Source-derived tool-box icons (PNG rendered from the vendored SVG assets).
#pragma once

#include <windows.h>

#include "../core/image.h"

namespace pr {

constexpr const char* kToolIconFiles[18] = {
    "select.png", "freeform.png", "eraser.png", "fill.png", "picker.png", "zoom.png",
    "pencil.png", "brush.png", "airbrush.png", "calligraphy.png", "text.png", "line.png",
    "curve.png", "polygon.png", "rectangle.png", "oval.png", "rounded_rect.png", "tools.png"};

// Lazily loads and caches the icon; returns nullptr when the asset is absent.
Image* GetToolIcon(int index);          // by tool index (0-17)
Image* GetIcon(const char* fileName);  // by filename, e.g. "rotate.png"
// Prefer a source SVG rendered natively at the exact size the shell uses,
// avoiding AlphaBlend downscaling blur. Falls back to the base PNG.
Image* GetIconAtSize(const char* fileName, int size);
void DrawToolIcon(HDC hdc, const Image& icon, int x, int y, int size);
// Like DrawIconAtSize but trims the transparent padding of the glyph and scales
// it (bicubic) so the visible art fills `size` - used for the small icon-only
// quick-access / clipboard buttons whose artwork is padded inside its canvas.
void DrawIconFilled(HDC hdc, const char* fileName, int x, int y, int size);
// Greys the font-glyph icons (undo/redo/clipboard) while a disabled button is drawn.
void SetIconDisabled(bool disabled);
void DrawIconAtSize(HDC hdc, const char* fileName, int x, int y, int size);

}  // namespace pr
