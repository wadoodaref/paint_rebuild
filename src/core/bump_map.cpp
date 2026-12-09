#include "bump_map.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace pr {
namespace {

int Clamp8(double v) { return static_cast<int>(std::lround(std::max(0.0, std::min(255.0, v)))); }

double Luma(const std::uint32_t* px, int w, int h, int x, int y) {
    x = std::max(0, std::min(w - 1, x));
    y = std::max(0, std::min(h - 1, y));
    const std::uint32_t p = px[static_cast<size_t>(y) * w + x];
    return 0.299 * ((p >> 16) & 0xFF) + 0.587 * ((p >> 8) & 0xFF) + 0.114 * (p & 0xFF);
}

}  // namespace

void ApplyBumpMap(Image& image, int lightAngle, int strength, int depth) {
    lightAngle = ((lightAngle % 360) + 360) % 360;
    strength = std::max(0, std::min(200, strength));
    depth = std::max(0, std::min(100, depth));
    const int w = image.width(), h = image.height();
    if (w < 3 || h < 3 || strength == 0 || depth == 0) return;
    const Image original(image);
    const std::uint32_t* src = original.Bitmap();
    std::uint32_t* dst = image.Bitmap();
    const double angle = lightAngle * 3.14159265358979323846 / 180.0;
    const double lx = std::cos(angle), ly = -std::sin(angle);
    const double scale = strength * depth / 100.0 / 255.0;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            // Sobel slope of the brightness treated as height.
            const double gx = (Luma(src, w, h, x + 1, y - 1) + 2 * Luma(src, w, h, x + 1, y) +
                               Luma(src, w, h, x + 1, y + 1)) -
                              (Luma(src, w, h, x - 1, y - 1) + 2 * Luma(src, w, h, x - 1, y) +
                               Luma(src, w, h, x - 1, y + 1));
            const double gy = (Luma(src, w, h, x - 1, y + 1) + 2 * Luma(src, w, h, x, y + 1) +
                               Luma(src, w, h, x + 1, y + 1)) -
                              (Luma(src, w, h, x - 1, y - 1) + 2 * Luma(src, w, h, x, y - 1) +
                               Luma(src, w, h, x + 1, y - 1));
            const double shade = (gx * lx + gy * ly) * scale;
            const std::uint32_t p = src[static_cast<size_t>(y) * w + x];
            const int r = Clamp8(((p >> 16) & 0xFF) + shade);
            const int g = Clamp8(((p >> 8) & 0xFF) + shade);
            const int b = Clamp8((p & 0xFF) + shade);
            dst[static_cast<size_t>(y) * w + x] =
                (p & 0xFF000000u) | (static_cast<std::uint32_t>(r) << 16) |
                (static_cast<std::uint32_t>(g) << 8) | static_cast<std::uint32_t>(b);
        }
    }
}

}  // namespace pr
