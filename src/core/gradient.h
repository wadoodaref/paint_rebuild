// Gradient fills for Advanced mode. Plain pixel maths, no Win32.
#pragma once

#include "color.h"
#include "image.h"
#include "selection_mask.h"

namespace pr {

enum class GradientShape { Linear, Radial, Reflected };

// How far along the gradient (0 = start colour, 1 = end colour) pixel (x, y) is, for a gradient
// dragged from `from` to `to`. Linear runs across the drag, Radial grows around `from`,
// Reflected runs both ways from `from`.
double GradientPosition(GradientShape shape, const Point& from, const Point& to, int x, int y);

// Paints the gradient over `image`. `opacity` is 0..1. When `limit` has one value per pixel
// (0 = outside, 255 = fully inside) only that area is touched. A drag of length 0 does nothing.
// Rounding is dithered a little so wide gradients show no bands.
void FillGradient(Image& image, const Point& from, const Point& to, Color start, Color end,
                  GradientShape shape, double opacity, const Mask8* limit);

}  // namespace pr
