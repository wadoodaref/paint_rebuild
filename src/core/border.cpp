#include "border.h"

#include <algorithm>

namespace pr {

void AddBorder(Image& image, int width, Color color) {
    width = std::max(0, std::min(500, width));
    if (width == 0) return;
    const Image original(image);
    Image grown(Size{original.width() + 2 * width, original.height() + 2 * width}, color);
    const std::uint32_t* src = original.Bitmap();
    std::uint32_t* dst = grown.Bitmap();
    const int gw = grown.width();
    for (int y = 0; y < original.height(); ++y)
        std::copy(src + static_cast<size_t>(y) * original.width(), src + static_cast<size_t>(y + 1) * original.width(),
                  dst + static_cast<size_t>(y + width) * gw + width);
    grown.RefreshTransparency();
    image.AssignPixels(grown);
}

}  // namespace pr
