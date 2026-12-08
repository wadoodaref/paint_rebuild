// 8-bit selection masks (0 = outside, 255 = fully selected) for Advanced mode.
// Plain pixel maths, no Win32, so other front ends can use it.
#pragma once

#include <cstdint>
#include <vector>

#include "color.h"

namespace pr {

using Mask8 = std::vector<std::uint8_t>;   // width * height values, row by row

enum class SelectOp { New, Add, Subtract, Intersect };

// Combines `drawn` into `base` (both the same size). New replaces `base`.
void CombineMask(Mask8& base, const Mask8& drawn, SelectOp op);

// Outward / inward by `radius` pixels. The canvas edge does not pull a selection in.
Mask8 GrowMask(const Mask8& mask, int width, int height, int radius);
Mask8 ShrinkMask(const Mask8& mask, int width, int height, int radius);

// Soft edge roughly `radius` pixels to each side of the old edge.
Mask8 FeatherMask(const Mask8& mask, int width, int height, int radius);

// Rounds off jagged corners and small notches; the result has a hard edge again.
Mask8 SmoothMask(const Mask8& mask, int width, int height, int radius);

// `from` moved towards `to` by coverage/255, weighted by alpha so that mixing with a
// see-through pixel does not darken the colour.
Color MixByCoverage(Color from, Color to, int coverage);

}  // namespace pr
