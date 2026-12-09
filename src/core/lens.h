// Lens (Advanced mode): a circular bulge or pinch in the middle of the picture.
// Pure pixel maths, no Win32, so FastStone can link the same code.
#pragma once

#include "image.h"

namespace pr {

// `strength` -100..100: positive bulges (magnifies the middle), negative pinches.
// `radiusPercent` 5..100 is the lens radius as a percentage of half the shorter side.
// Pixels outside the lens and the alpha channel are left alone.
void ApplyLens(Image& image, int strength, int radiusPercent);

}  // namespace pr
