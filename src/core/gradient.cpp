#include "gradient.h"

#include <algorithm>
#include <cmath>

namespace pr {

double GradientPosition(GradientShape shape, const Point& from, const Point& to, int x, int y) {
    const double dx = to.x - from.x, dy = to.y - from.y;
    const double length2 = dx * dx + dy * dy;
    if (length2 <= 0.0) return 0.0;
    const double px = x - from.x, py = y - from.y;
    double t;
    if (shape == GradientShape::Radial) t = std::sqrt((px * px + py * py) / length2);
    else {
        t = (px * dx + py * dy) / length2;
        if (shape == GradientShape::Reflected) t = std::fabs(t);
    }
    return std::max(0.0, std::min(1.0, t));
}

void FillGradient(Image& image, const Point& from, const Point& to, Color start, Color end,
                  GradientShape shape, double opacity, const Mask8* limit) {
    if (from.x == to.x && from.y == to.y) return;
    const int w = image.width(), h = image.height();
    const bool limited = limit && limit->size() == static_cast<std::size_t>(w) * h;
    const double strength = std::max(0.0, std::min(1.0, opacity));
    static const int kBayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
    const double sc[4] = {static_cast<double>(Red(start)), static_cast<double>(Green(start)),
                          static_cast<double>(Blue(start)), static_cast<double>(Alpha(start))};
    const double ec[4] = {static_cast<double>(Red(end)), static_cast<double>(Green(end)),
                          static_cast<double>(Blue(end)), static_cast<double>(Alpha(end))};
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const std::size_t i = static_cast<std::size_t>(y) * w + x;
            const int inside = limited ? (*limit)[i] : 255;
            if (!inside) continue;
            const int coverage = static_cast<int>(std::lround(255.0 * strength * inside / 255.0));
            if (coverage <= 0) continue;
            const double t = GradientPosition(shape, from, to, x, y);
            const double noise = kBayer[y & 3][x & 3] / 16.0 - 0.47;
            int v[4];
            for (int k = 0; k < 4; ++k)
                v[k] = std::max(0, std::min(255, static_cast<int>(std::floor(sc[k] + (ec[k] - sc[k]) * t + 0.5 + noise))));
            const Color gradient = MakeColor(static_cast<std::uint8_t>(v[0]), static_cast<std::uint8_t>(v[1]),
                                             static_cast<std::uint8_t>(v[2]), static_cast<std::uint8_t>(v[3]));
            image.SetPixel(Point{x, y}, MixByCoverage(image.GetPixel(Point{x, y}), gradient, coverage));
        }
    }
}

}  // namespace pr
