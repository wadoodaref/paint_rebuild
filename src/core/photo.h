// Photo and scanned-page fixes (Advanced mode, stage A1). Pure pixel maths, no
// Win32, so FastStone can link the same code. All functions keep alpha.
#pragma once

#include <array>

#include "image.h"

namespace pr {

// 256-bin luminance histogram; fully transparent pixels are not counted.
std::array<int, 256> LumaHistogram(const Image& image);

// Input levels: `black` and below become 0, `white` and above become 255, and
// `gamma100` (10..999, 100 = straight) bends the midtones (higher = lighter).
void ApplyLevels(Image& image, int black, int gamma100, int white);

// One-click fix: stretches the tones (0.5% clipped at each end) and gently
// removes a colour cast. A picture that already looks fine barely changes.
void AutoFix(Image& image);

// hue in degrees [-180, 180]; saturation and lightness in [-100, 100].
void AdjustHueSaturation(Image& image, int hue, int saturation, int lightness);

// Levels a tilted picture (+ = clockwise) and trims the empty corners, keeping
// the original shape. Returns false (image untouched) when there is nothing to do.
bool Straighten(Image& image, double degrees);

// Corners in image pixels, in the order top-left, top-right, bottom-right, bottom-left.
struct Quad {
    std::array<double, 4> x{};
    std::array<double, 4> y{};
};

// True when the corners make a convex shape in the order above.
bool QuadIsUsable(const Quad& quad);

// Size of the flat page: the longer of each pair of opposite edges.
Size FlattenedSize(const Quad& quad);

// Removes perspective: the area inside `quad` becomes a flat rectangle.
bool FlattenPage(Image& image, const Quad& quad);

// Which page edge is nearest the book's spine (where the page bends).
enum class SpineSide { Left = 0, Right = 1, Top = 2, Bottom = 3 };

// Straightens the bend of a photographed book page; run Fix page first.
// `curvePercent` 0..100 is how strongly the page bends (0 changes nothing).
// Near the spine the pixels are stretched back to their flat spacing with a
// monotone quadratic map perpendicular to the spine; the other axis is untouched.
bool UncurvePage(Image& image, int curvePercent, SpineSide side);

// Looks for a light page on a darker surface. Returns false when none stands out.
bool DetectPageCorners(const Image& image, Quad& quad);

}  // namespace pr
