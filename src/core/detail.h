// Photo detail (Advanced mode): Sharpen (unsharp mask) and Reduce noise. Pure pixel maths,
// no Win32, so FastStone can link the same code. Alpha is kept.
#pragma once

#include "image.h"

namespace pr {

// Unsharp mask: adds `amount` percent (0..500) of the difference between the picture and a
// blurred copy (`radius10` = blur radius in tenths of a pixel, 3..100). A tone that differs
// from its blur by `threshold` (0..50) or less is left alone, so smooth areas stay smooth.
void SharpenPhoto(Image& image, int amount, int radius10, int threshold);

// Smooths grain but keeps edges: `strength` 0..100 is how much grain is removed,
// `keepDetail` 0..100 is how firmly edges and fine texture are protected.
void ReduceNoise(Image& image, int strength, int keepDetail);

}  // namespace pr
