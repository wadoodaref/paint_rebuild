// Choices of the Export dialog (Advanced mode). Plain pixel maths, no Win32.
#pragma once

#include <memory>
#include <string>

#include "codec.h"
#include "image.h"

namespace pr {

struct ExportOptions {
    ImageFormat format = ImageFormat::Png;
    int quality = 90;          // JPEG only, 1..100
    int scalePercent = 100;    // 1..100 of the picture's size
};

// Size after scaling, never below 1 x 1; percent is clamped to 1..100.
Size ExportSize(const Size& source, int scalePercent);

// A copy at the export size (averaged down, so shrinking stays smooth).
std::unique_ptr<Image> ScaleForExport(const Image& source, int scalePercent);

// Formats without see-through pixels (JPEG, BMP) get the picture laid over white.
bool ExportNeedsOpaque(ImageFormat format);
void FlattenOnWhite(Image& image);

// ".png", ".jpg", ".bmp", ".gif", ".tif"
const wchar_t* ExportExtension(ImageFormat format);

}  // namespace pr
