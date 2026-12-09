// Shrunk view of a large picture. Plain pixel maths, no Win32.
#pragma once

#include <cstdint>

#include "image.h"

namespace pr {

// The pixels of a `dw` x `dh` view that show any of `area` of an `sw` x `sh` picture.
Rect ViewAreaFor(const Rect& area, int sw, int sh, int dw, int dh);

// Fills `area` of the view, each pixel being the average of the source pixels it covers.
// Pixels are four bytes averaged one by one, so premultiplied colour stays correct.
void AverageDown(const std::uint32_t* src, int sw, int sh, std::uint32_t* dst, int dw, int dh,
                 const Rect& area);

}  // namespace pr
