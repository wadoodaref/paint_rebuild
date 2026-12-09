// Batch convert / resize / watermark (Advanced mode, stage A6). Plain maths and
// naming rules, no Win32, so FastStone can use the same code.
#pragma once

#include <functional>
#include <memory>
#include <string>

#include "codec.h"
#include "export_options.h"
#include "image.h"

namespace pr {

enum class BatchResize { None, Percent, Fit };
enum class MarkPlace { BottomRight, BottomLeft, TopRight, TopLeft, Center };

struct BatchOptions {
    ImageFormat format = ImageFormat::Unknown;   // Unknown = keep each picture's own format
    int quality = 90;                            // JPEG only, 1..100
    BatchResize resize = BatchResize::None;
    int percent = 50;                            // Percent: 1..100
    int maxW = 1920, maxH = 1080;                // Fit: the picture ends up inside this box
    std::wstring suffix = L"_edit";              // added to each file name
    std::wstring watermark;                      // empty = none
    MarkPlace place = MarkPlace::BottomRight;
    int markSizePercent = 4;                     // text height as % of the picture's shorter side
    int markOpacity = 60;                        // 1..100
    bool applySteps = false;                     // the app runs the recorded steps on each picture first
};

// Size of the result. Never below 1 x 1 and never larger than the source.
Size BatchSize(const Size& source, const BatchOptions& options);

// Format written for a source file; a source of unknown type becomes PNG.
ImageFormat BatchOutputFormat(ImageFormat source, const BatchOptions& options);

// JPEG in, JPEG out, same size, no watermark: the file can be copied byte for byte,
// which loses nothing.
bool BatchIsCopyOnly(ImageFormat source, const Size& sourceSize, const BatchOptions& options);

// "<folder>\<name><suffix><ext>"; when that file exists, " (2)", " (3)" ... follow the name,
// so nothing is ever overwritten. `exists` tells whether a path is taken.
std::wstring BatchOutputPath(const std::wstring& folder, const std::wstring& sourcePath,
                             ImageFormat format, const BatchOptions& options,
                             const std::function<bool(const std::wstring&)>& exists);

// A copy at exactly `target` (never larger than the source in either direction).
std::unique_ptr<Image> ScaleToSize(const Image& source, const Size& target);

// Smallest rectangle holding every pixel that is not fully see-through; empty when there is none.
Rect OpaqueBounds(const Image& image);

// Top-left corner for a mark of `mark` size, `margin` pixels in from the chosen corner.
Point MarkPosition(const Size& picture, const Size& mark, MarkPlace place, int margin);

// Lays `mark` over `destination` at `at`, its own see-through areas and `opacityPercent` respected.
void StampMark(Image& destination, const Image& mark, const Point& at, int opacityPercent);

}  // namespace pr
