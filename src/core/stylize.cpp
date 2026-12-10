#include "stylize.h"

#include <algorithm>
#include <cmath>
#include <thread>
#include <vector>

namespace pr {
namespace {

constexpr double kPi = 3.14159265358979323846;

// Splits rows over the cores, the same pattern as Image::OilPaint. Each call
// writes only its own rows of `image`, so the split needs no locking.
template <typename Fn>
void ForRows(int h, Fn rows) {
    const int workers = std::max(1, std::min(16, static_cast<int>(std::thread::hardware_concurrency())));
    if (workers == 1 || h < 64) {
        rows(0, h);
        return;
    }
    std::vector<std::thread> pool;
    for (int i = 0; i < workers; ++i)
        pool.emplace_back(rows, h * i / workers, h * (i + 1) / workers);
    for (std::thread& t : pool) t.join();
}

int Clamp255(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }

// Integer hash: the same (x, y, seed) always gives the same value, so noise is repeatable.
std::uint32_t NoiseHash(int x, int y, std::uint32_t seed) {
    std::uint32_t v = static_cast<std::uint32_t>(x) * 374761393u +
                      static_cast<std::uint32_t>(y) * 668265263u + seed * 2246822519u;
    v = (v ^ (v >> 13)) * 1274126177u;
    return v ^ (v >> 16);
}

}  // namespace

void MotionBlur(Image& image, int angleDegrees, int length) {
    if (image.width() < 1 || image.height() < 1) return;
    length = std::max(1, std::min(64, length));
    if (length == 1) return;
    const int w = image.width(), h = image.height();
    const Image src(image);
    const double a = angleDegrees * kPi / 180.0;
    const double dx = std::cos(a), dy = std::sin(a);
    const int half = length / 2;
    ForRows(h, [&](int y0, int y1) {
        for (int y = y0; y < y1; ++y)
            for (int x = 0; x < w; ++x) {
                int r = 0, g = 0, b = 0, n = 0;
                for (int t = -half; t <= half; ++t) {
                    const int sx = std::max(0, std::min(w - 1, x + static_cast<int>(std::lround(dx * t))));
                    const int sy = std::max(0, std::min(h - 1, y + static_cast<int>(std::lround(dy * t))));
                    const Color c = src.GetPixel(Point{sx, sy});
                    r += Red(c); g += Green(c); b += Blue(c); ++n;
                }
                const Color orig = src.GetPixel(Point{x, y});
                image.SetPixel(Point{x, y},
                               MakeColor(static_cast<std::uint8_t>(r / n), static_cast<std::uint8_t>(g / n),
                                         static_cast<std::uint8_t>(b / n), Alpha(orig)));
            }
    });
}

void ZoomBlur(Image& image, int strength) {
    strength = std::max(0, std::min(100, strength));
    if (strength == 0 || image.width() < 2 || image.height() < 2) return;
    const int w = image.width(), h = image.height();
    const Image src(image);
    constexpr int kSamples = 8;
    const double cx = w / 2.0, cy = h / 2.0;
    const double reach = strength / 100.0;   // fraction of the way to the centre at most
    ForRows(h, [&](int y0, int y1) {
        for (int y = y0; y < y1; ++y)
            for (int x = 0; x < w; ++x) {
                int r = 0, g = 0, b = 0;
                for (int k = 0; k < kSamples; ++k) {
                    const double t = 1.0 - reach * k / (kSamples - 1);
                    const int sx = std::max(0, std::min(w - 1, static_cast<int>(std::lround(cx + (x - cx) * t))));
                    const int sy = std::max(0, std::min(h - 1, static_cast<int>(std::lround(cy + (y - cy) * t))));
                    const Color c = src.GetPixel(Point{sx, sy});
                    r += Red(c); g += Green(c); b += Blue(c);
                }
                const Color orig = src.GetPixel(Point{x, y});
                image.SetPixel(Point{x, y},
                               MakeColor(static_cast<std::uint8_t>(r / kSamples), static_cast<std::uint8_t>(g / kSamples),
                                         static_cast<std::uint8_t>(b / kSamples), Alpha(orig)));
            }
    });
}

void AddNoise(Image& image, int amount, std::uint32_t seed) {
    amount = std::max(0, std::min(255, amount));
    if (amount == 0) return;
    const int w = image.width(), h = image.height();
    ForRows(h, [&](int y0, int y1) {
        for (int y = y0; y < y1; ++y)
            for (int x = 0; x < w; ++x) {
                const std::uint32_t v = NoiseHash(x, y, seed);
                const int n = static_cast<int>(v % static_cast<std::uint32_t>(2 * amount + 1)) - amount;
                const Color c = image.GetPixel(Point{x, y});
                image.SetPixel(Point{x, y},
                               MakeColor(static_cast<std::uint8_t>(Clamp255(Red(c) + n)),
                                         static_cast<std::uint8_t>(Clamp255(Green(c) + n)),
                                         static_cast<std::uint8_t>(Clamp255(Blue(c) + n)), Alpha(c)));
            }
    });
}

void ApplyLighting(Image& image, int angleDegrees, int strength) {
    strength = std::max(0, std::min(100, strength));
    if (strength == 0 || image.width() < 1 || image.height() < 1) return;
    const int w = image.width(), h = image.height();
    const double a = angleDegrees * kPi / 180.0;
    const double gx = std::cos(a), gy = std::sin(a);
    const double cx = w / 2.0, cy = h / 2.0;
    const double half = std::max(1.0, 0.5 * std::sqrt(static_cast<double>(w) * w + static_cast<double>(h) * h));
    const double k = strength / 100.0;
    ForRows(h, [&](int y0, int y1) {
        for (int y = y0; y < y1; ++y)
            for (int x = 0; x < w; ++x) {
                const double t = ((x - cx) * gx + (y - cy) * gy) / half;   // -1 .. 1 along the light
                const double factor = std::max(0.0, 1.0 - k * t);   // the side the light comes from is brighter
                const Color c = image.GetPixel(Point{x, y});
                image.SetPixel(Point{x, y},
                               MakeColor(static_cast<std::uint8_t>(Clamp255(static_cast<int>(std::lround(Red(c) * factor)))),
                                         static_cast<std::uint8_t>(Clamp255(static_cast<int>(std::lround(Green(c) * factor)))),
                                         static_cast<std::uint8_t>(Clamp255(static_cast<int>(std::lround(Blue(c) * factor)))),
                                         Alpha(c)));
            }
    });
}

}  // namespace pr
