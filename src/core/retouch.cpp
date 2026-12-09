#include "retouch.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace pr {
namespace {

int Clamp255(int v) { return std::max(0, std::min(255, v)); }

}  // namespace

Color BlurredPixel(const Image& source, const Point& at, int k) {
    long long r = 0, g = 0, b = 0, a = 0;
    int n = 0;
    for (int y = std::max(0, at.y - k); y <= std::min(source.height() - 1, at.y + k); ++y)
        for (int x = std::max(0, at.x - k); x <= std::min(source.width() - 1, at.x + k); ++x) {
            const Color c = source.GetPixel(Point{x, y});
            const int w = Alpha(c);
            r += Red(c) * w;
            g += Green(c) * w;
            b += Blue(c) * w;
            a += w;
            ++n;
        }
    if (n == 0 || a == 0) return MakeColor(0, 0, 0, 0);
    return MakeColor(static_cast<std::uint8_t>((r + a / 2) / a), static_cast<std::uint8_t>((g + a / 2) / a),
                     static_cast<std::uint8_t>((b + a / 2) / a), static_cast<std::uint8_t>((a + n / 2) / n));
}

Color SharpenedPixel(const Image& source, const Point& at) {
    const Color c = source.GetPixel(at);
    const Color soft = BlurredPixel(source, at, 1);
    const auto push = [](int v, int mean) { return static_cast<std::uint8_t>(Clamp255(v + (v - mean))); };
    return MakeColor(push(Red(c), Red(soft)), push(Green(c), Green(soft)), push(Blue(c), Blue(soft)), Alpha(c));
}

Color LightenPixel(Color c) {
    const auto up = [](int v) { return static_cast<std::uint8_t>(v + ((255 - v) * 35 + 50) / 100); };
    return MakeColor(up(Red(c)), up(Green(c)), up(Blue(c)), Alpha(c));
}

Color DarkenPixel(Color c) {
    const auto down = [](int v) { return static_cast<std::uint8_t>((v * 65 + 50) / 100); };
    return MakeColor(down(Red(c)), down(Green(c)), down(Blue(c)), Alpha(c));
}

Color FixRedEyePixel(Color c) {
    const int r = Red(c), g = Green(c), b = Blue(c);
    const int other = std::max(g, b);
    // Red must clearly dominate. Skin and lips stay below this ratio.
    if (r < 60 || r * 10 < other * 18) return c;
    const int mean = (g + b) / 2;
    return MakeColor(static_cast<std::uint8_t>(mean), static_cast<std::uint8_t>(g),
                     static_cast<std::uint8_t>(b), Alpha(c));
}

bool HealSpot(Image& image, const Mask8& spot) {
    const int w = image.width(), h = image.height();
    if (w <= 0 || h <= 0 || spot.size() != static_cast<std::size_t>(w) * h) return false;
    int minX = w, minY = h, maxX = -1, maxY = -1;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (spot[static_cast<std::size_t>(y) * w + x]) {
                minX = std::min(minX, x); maxX = std::max(maxX, x);
                minY = std::min(minY, y); maxY = std::max(maxY, y);
            }
    if (maxX < 0) return false;

    // Work in a box around the spot, 3 px wider on each side for the surrounding ring.
    constexpr int kRing = 3;
    const int bx = std::max(0, minX - kRing), by = std::max(0, minY - kRing);
    const int bw = std::min(w, maxX + kRing + 1) - bx, bh = std::min(h, maxY + kRing + 1) - by;
    const auto inSpot = [&](int x, int y) {
        return x >= 0 && y >= 0 && x < w && y < h && spot[static_cast<std::size_t>(y) * w + x] != 0;
    };
    std::vector<Point> hole, ring;
    for (int y = by; y < by + bh; ++y)
        for (int x = bx; x < bx + bw; ++x) {
            if (inSpot(x, y)) {
                hole.push_back(Point{x, y});
                continue;
            }
            bool near = false;
            for (int dy = -kRing; dy <= kRing && !near; ++dy)
                for (int dx = -kRing; dx <= kRing && !near; ++dx) near = inSpot(x + dx, y + dy);
            if (near) ring.push_back(Point{x, y});
        }
    if (ring.empty()) return false;   // the whole picture was painted over

    // Find the nearby area whose surroundings look most like the spot's. Brightness
    // differences are ignored here (variance of the difference): they are blended later.
    const int size = std::max(maxX - minX, maxY - minY) + 1;
    int bestX = 0, bestY = 0;
    double bestScore = -1.0;
    constexpr double kPi = 3.14159265358979323846;
    for (double reach : {1.2, 1.7, 2.4, 3.2}) {
        for (int step = 0; step < 24; ++step) {
            const double angle = step * kPi / 12.0;
            const int ox = static_cast<int>(std::lround(std::cos(angle) * (size * reach + kRing)));
            const int oy = static_cast<int>(std::lround(std::sin(angle) * (size * reach + kRing)));
            const auto usable = [&](const Point& p) {
                const int x = p.x + ox, y = p.y + oy;
                return x >= 0 && y >= 0 && x < w && y < h && !inSpot(x, y);
            };
            if (!std::all_of(hole.begin(), hole.end(), usable) || !std::all_of(ring.begin(), ring.end(), usable))
                continue;
            double sum[3] = {}, square = 0.0;
            for (const Point& p : ring) {
                const Color a = image.GetPixel(p), b = image.GetPixel(Point{p.x + ox, p.y + oy});
                const int d[3] = {Red(a) - Red(b), Green(a) - Green(b), Blue(a) - Blue(b)};
                for (int c = 0; c < 3; ++c) {
                    sum[c] += d[c];
                    square += static_cast<double>(d[c]) * d[c];
                }
            }
            const double n = static_cast<double>(ring.size());
            const double score = square / n - (sum[0] * sum[0] + sum[1] * sum[1] + sum[2] * sum[2]) / (n * n);
            if (bestScore < 0.0 || score < bestScore) {
                bestScore = score;
                bestX = ox;
                bestY = oy;
            }
        }
    }
    const bool patched = bestScore >= 0.0;

    // Smooth correction field: equals (surroundings - patch) on the ring and is
    // harmonic inside the spot. Without a patch it is simply the smooth fill itself.
    const std::size_t cells = static_cast<std::size_t>(bw) * bh;
    std::vector<float> field(cells * 3, 0.0f);
    const auto cell = [&](int x, int y) { return static_cast<std::size_t>(y - by) * bw + (x - bx); };
    const auto patchAt = [&](const Point& p) {
        return patched ? image.GetPixel(Point{p.x + bestX, p.y + bestY}) : MakeColor(0, 0, 0, 255);
    };
    float mean[3] = {};
    for (int y = by; y < by + bh; ++y)
        for (int x = bx; x < bx + bw; ++x) {
            if (inSpot(x, y)) continue;
            const Point p{x, y};
            // Box corners far from the spot may have no patch pixel; they never touch a hole cell.
            if (patched && (x + bestX < 0 || y + bestY < 0 || x + bestX >= w || y + bestY >= h)) continue;
            const Color a = image.GetPixel(p), b = patchAt(p);
            const std::size_t i = cell(x, y) * 3;
            field[i] = static_cast<float>(Red(a) - Red(b));
            field[i + 1] = static_cast<float>(Green(a) - Green(b));
            field[i + 2] = static_cast<float>(Blue(a) - Blue(b));
        }
    for (const Point& p : ring)
        for (int c = 0; c < 3; ++c) mean[c] += field[cell(p.x, p.y) * 3 + c] / static_cast<float>(ring.size());
    for (const Point& p : hole)
        for (int c = 0; c < 3; ++c) field[cell(p.x, p.y) * 3 + c] = mean[c];

    // Successive over-relaxation; enough sweeps for the box size.
    const int sweeps = std::min(600, 30 + 3 * std::max(bw, bh));
    for (int pass = 0; pass < sweeps; ++pass)
        for (const Point& p : hole) {
            const std::size_t i = cell(p.x, p.y) * 3;
            const Point around[4] = {{p.x - 1, p.y}, {p.x + 1, p.y}, {p.x, p.y - 1}, {p.x, p.y + 1}};
            for (int c = 0; c < 3; ++c) {
                float total = 0.0f;
                int n = 0;
                for (const Point& q : around) {
                    if (q.x < bx || q.y < by || q.x >= bx + bw || q.y >= by + bh) continue;
                    total += field[cell(q.x, q.y) * 3 + c];
                    ++n;
                }
                if (n) field[i + c] += 1.7f * (total / n - field[i + c]);
            }
        }

    // Patch pixels are never inside the spot, so writing in place is safe.
    for (const Point& p : hole) {
        const Color base = patchAt(p);
        const std::size_t i = cell(p.x, p.y) * 3;
        const auto out = [&](int v, int c) {
            return static_cast<std::uint8_t>(Clamp255(v + static_cast<int>(std::lround(field[i + c]))));
        };
        image.SetPixel(p, MakeColor(out(Red(base), 0), out(Green(base), 1), out(Blue(base), 2),
                                    Alpha(image.GetPixel(p))));
    }
    return true;
}

}  // namespace pr
