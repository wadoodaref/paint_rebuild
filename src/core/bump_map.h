// Bump map (Advanced mode): lights the picture's own brightness as if it were
// raised relief. Pure pixel maths, no Win32, so FastStone can link the same code.
#pragma once

#include "image.h"

namespace pr {

// `lightAngle` 0..359 degrees (0 = light from the right, counter-clockwise).
// `strength` 0..200 scales the lit result; `depth` 0..100 scales the relief.
// Alpha is kept.
void ApplyBumpMap(Image& image, int lightAngle, int strength, int depth);

}  // namespace pr
