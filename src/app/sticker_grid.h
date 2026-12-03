// Stickers dropdown laid out like the Paint 3D sticker panel: the built-in stickers as a grid of
// previews, then text rows for textures, my stickers, creating / adding stickers and the size.
#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace pr {

constexpr int kStickerGridTextures = 9992;   // "Textures >" row
constexpr int kStickerGridMine = 9993;       // "My stickers >" row (only shown when there are some)

// Modal popup at `screenPt`; closes on a click outside / Esc. Returns the chosen command id
// (9540+i built-in sticker, kStickerGrid* submenu rows, 9690 / 9691, 9520+size) or 0 when dismissed.
// `rowAnchor` receives the screen point beside the clicked row so a submenu can open there.
int ShowStickerGrid(HWND owner, POINT screenPt, int userStickerCount, int currentSize, POINT* rowAnchor);

}  // namespace pr
