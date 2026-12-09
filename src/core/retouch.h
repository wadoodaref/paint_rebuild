// Retouch maths for Advanced mode: classical, offline, no Win32.
#pragma once

#include "color.h"
#include "geometry.h"
#include "image.h"
#include "selection_mask.h"

namespace pr {

// The 3x3 .. (2k+1)x(2k+1) average around `at`, weighted by alpha so that
// see-through neighbours do not darken the result. Alpha is averaged too.
Color BlurredPixel(const Image& source, const Point& at, int k);
Color SharpenedPixel(const Image& source, const Point& at);
Color LightenPixel(Color c);   // "dodge"
Color DarkenPixel(Color c);    // "burn"

// Takes the red cast out of a flash-lit pupil; other colours come back unchanged.
Color FixRedEyePixel(Color c);

// Removes whatever lies under `spot` (canvas-sized, non-zero = remove): texture is
// copied from the best matching area nearby and its brightness is blended to meet
// the surroundings. With no usable area the hole is filled smoothly from its edge.
// Alpha is left as it was. Returns false when nothing could be done.
bool HealSpot(Image& image, const Mask8& spot);

}  // namespace pr
