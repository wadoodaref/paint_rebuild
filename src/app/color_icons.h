// Coloured Save / Undo / Redo / Cut / Copy / Paste icons. Paint draws these as one-colour font
// glyphs and its asset set has no coloured art for them, so they are our own vector drawings.
#pragma once

#include <windows.h>

namespace pr {

// Draws the icon known by `fileName` into the size x size box at (x, y); false if there is none.
bool DrawColorIcon(HDC hdc, const char* fileName, int x, int y, int size, bool disabled);

}  // namespace pr
