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

void AddBorderToLayers(LayerDoc& layers, Image& live, int width, Color color) {
    width = std::max(0, std::min(500, width));
    if (width == 0) return;
    layers.ForEachLayer(live, [&](Image& image, bool bottom) {
        const int w = image.width(), h = image.height();
        // Only the bottom layer shows the frame; everything above it (and every mask)
        // gets a see-through ring, which a mask reads as "show the layer there".
        Image grown(Size{w + 2 * width, h + 2 * width}, bottom ? color : MakeColor(0, 0, 0, 0));
        // Raw row copy, not Blit: a blend would tint semi-transparent content with the ring colour.
        const std::uint32_t* src = image.Bitmap();
        std::uint32_t* dst = grown.Bitmap();
        const int gw = grown.width();
        for (int y = 0; y < h; ++y)
            std::copy(src + static_cast<size_t>(y) * w, src + static_cast<size_t>(y + 1) * w,
                      dst + static_cast<size_t>(y + width) * gw + width);
        grown.RefreshTransparency();
        image.AssignPixels(grown);
    });
}

void RemoveBorderFromLayers(LayerDoc& layers, Image& live, int width, Size inner) {
    if (width <= 0) return;
    const Rect rect{width, width, inner.w, inner.h};
    layers.ForEachLayer(live, [&](Image& image, bool) { image.Crop(rect); });
}

}  // namespace pr
