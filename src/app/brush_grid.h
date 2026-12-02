// Brushes dropdown laid out like the Paint 3D brush panel: the brushes as a grid of icons in
// rows (5 per line), then the texture / stamp entries as text rows below.
#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace pr {

constexpr int kBrushGridTextureBrush = 9990;   // returned for the "Texture brush >" row
constexpr int kBrushGridTextureFill = 9991;    // returned for the "Fill with texture >" row

// Shows the popup at `screenPt` (modal, closes on a click outside / Esc) and returns the chosen
// command id (701-710 brushes, 9610/9611 stamps, kBrushGridTexture*), or 0 when dismissed.
// `currentId` is the brush command to mark as selected; `rowAnchor` receives the screen point of
// the clicked text row so the caller can open a submenu beside it.
int ShowBrushGrid(HWND owner, POINT screenPt, int currentId, POINT* rowAnchor);

}  // namespace pr
