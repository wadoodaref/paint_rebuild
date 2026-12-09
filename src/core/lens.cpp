#include "lens.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace pr {
namespace {

struct Rgba {
    double r, g, b, a;
};

// Bilinear sample with the edge pixel repeated.
Rgba Sample(const std::uint32_t* px, int w, int h, double x, double y) {
    x = std::max(0.0, std::min(w - 1.0, x));
    y = std::max(0.0, std::min(h - 1.0, y));
    const int x0 = static_cast<int>(std::floor(x)), y0 = static_cast<int>(std::floor(y));
    const int x1 = std::min(w - 1, x0 + 1), y1 = std::min(h - 1, y0 + 1);
    const double fx = x - x0, fy = y - y0;
    auto channel = [&](int shift) {
        const double c00 = (px[static_cast<size_t>(y0) * w + x0] >> shift) & 0xFF;
        const double c10 = (px[static_cast<size_t>(y0) * w + x1] >> shift) & 0xFF;
        const double c01 = (px[static_cast<size_t>(y1) * w + x0] >> shift) & 0xFF;
        const double c11 = (px[static_cast<size_t>(y1) * w + x1] >> shift) & 0xFF;
        return (c00 * (1 - fx) + c10 * fx) * (1 - fy) + (c01 * (1 - fx) + c11 * fx) * fy;
    };
    return {channel(16), channel(8), channel(0), channel(24)};
}

std::uint32_t Pack(const Rgba& c) {
    auto clamp8 = [](double v) { return static_cast<std::uint32_t>(std::lround(std::max(0.0, std::min(255.0, v)))); };
    return (clamp8(c.a) << 24) | (clamp8(c.r) << 16) | (clamp8(c.g) << 8) | clamp8(c.b);
}

}  // namespace

void ApplyLens(Image& image, int strength, int radiusPercent) {
    strength = std::max(-100, std::min(100, strength));
    radiusPercent = std::max(5, std::min(100, radiusPercent));
    const int w = image.width(), h = image.height();
    if (strength == 0 || w < 2 || h < 2) return;
    const double cx = (w - 1) / 2.0, cy = (h - 1) / 2.0;
    const double radius = radiusPercent / 100.0 * std::min(w, h) / 2.0;
    if (radius < 1.0) return;
    const double amount = strength / 100.0;
    const Image original(image);
    const std::uint32_t* src = original.Bitmap();
    std::uint32_t* dst = image.Bitmap();
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const double dx = x - cx, dy = y - cy;
            const double dist = std::sqrt(dx * dx + dy * dy);
            if (dist >= radius || dist < 1e-9) continue;
            const double d = dist / radius;
            // Magnification falls off smoothly to 1 at the rim; a negative
            // strength pulls pixels from further out (pinch).
            const double bend = (1.0 - d) * (1.0 - d);
            const double factor = std::max(0.2, 1.0 + amount * bend);
            const Rgba c = Sample(src, w, h, cx + dx / factor, cy + dy / factor);
            dst[static_cast<size_t>(y) * w + x] = Pack(c);
        }
    }
}

}  // namespace pr
