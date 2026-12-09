#include "frame_mask.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace pr {
namespace {

// Signed distance (pixels, negative inside) to a rounded rectangle centred at 0,0.
double RoundedBoxDistance(double x, double y, double hx, double hy, double radius) {
    radius = std::max(0.0, std::min(radius, std::min(hx, hy)));
    const double qx = std::abs(x) - (hx - radius);
    const double qy = std::abs(y) - (hy - radius);
    const double ox = std::max(qx, 0.0), oy = std::max(qy, 0.0);
    return std::sqrt(ox * ox + oy * oy) + std::min(std::max(qx, qy), 0.0) - radius;
}

}  // namespace

void ApplyFrameMask(Image& image, int shape, int radiusPercent, int feather) {
    const int w = image.width(), h = image.height();
    if (w <= 0 || h <= 0) return;
    radiusPercent = std::max(0, std::min(100, radiusPercent));
    feather = std::max(0, std::min(100, feather));
    const double cx = (w - 1) / 2.0, cy = (h - 1) / 2.0;
    const double hx = w / 2.0, hy = h / 2.0;
    const double radius = radiusPercent / 100.0 * std::min(hx, hy);
    const double soft = feather;   // transition width in pixels
    const Image original(image);
    const std::uint32_t* src = original.Bitmap();
    std::uint32_t* dst = image.Bitmap();
    const size_t n = static_cast<size_t>(w) * h;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const double px = x - cx, py = y - cy;
            double d;
            if (shape == static_cast<int>(FrameShape::Oval)) {
                const double nx = px / std::max(1.0, hx), ny = py / std::max(1.0, hy);
                d = (std::sqrt(nx * nx + ny * ny) - 1.0) * std::min(hx, hy);
            } else {
                d = RoundedBoxDistance(px, py, hx, hy, radius);
            }
            // d <= 0 keeps the pixel; the soft edge spans [-soft/2, +soft/2].
            double keep = soft <= 0.0 ? (d <= 0.0 ? 1.0 : 0.0) : (0.5 - d / soft);
            keep = std::max(0.0, std::min(1.0, keep));
            const size_t i = static_cast<size_t>(y) * w + x;
            const unsigned a = (src[i] >> 24) & 0xFFu;
            const unsigned na = static_cast<unsigned>(std::lround(a * keep));
            dst[i] = (src[i] & 0x00FFFFFFu) | (na << 24);
        }
    }
    (void)n;
    image.RefreshTransparency();
}

}  // namespace pr
