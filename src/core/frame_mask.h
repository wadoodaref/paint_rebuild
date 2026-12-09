// Frame mask (Advanced mode): keeps a shaped window of the picture and makes the
// rest transparent. Pure pixel maths, no Win32, so FastStone can link the same code.
#pragma once

#include "image.h"

namespace pr {

enum class FrameShape { RoundedRect = 0, Oval = 1 };

// `radiusPercent` 0..100 is the corner rounding of the rounded rectangle as a
// percentage of half the shorter side (ignored for the oval).
// `feather` 0..100 softens the edge over that many pixels.
// Only alpha changes: pixels outside the window become transparent, colours stay.
void ApplyFrameMask(Image& image, int shape, int radiusPercent, int feather);

}  // namespace pr
