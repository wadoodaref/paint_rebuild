// Picture border (Advanced mode): a frame of one colour around the whole picture.
// Pure pixel maths, no Win32, so FastStone can link the same code.
#pragma once

#include "image.h"

namespace pr {

// Grows the picture by `width` pixels (0..500) on every side and fills the new edge with `color`.
// The original pixels stay exactly as they were.
void AddBorder(Image& image, int width, Color color);

}  // namespace pr
