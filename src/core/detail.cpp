#include "detail.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace pr {
namespace {

using Plane = std::vector<std::uint8_t>;

// Moving average with edge pixels repeated; one pass along rows (or columns when `down`).
void BoxPass(const Plane& in, Plane& out, int w, int h, int radius, bool down) {
    const int lines = down ? w : h, len = down ? h : w;
    const int stride = down ? w : 1, step = down ? 1 : w;
    const int width = 2 * radius + 1;
    for (int line = 0; line < lines; ++line) {
        const std::uint8_t* src = in.data() + static_cast<size_t>(line) * step;
        std::uint8_t* dst = out.data() + static_cast<size_t>(line) * step;
        long sum = 0;
        for (int k = -radius; k <= radius; ++k)
            sum += src[static_cast<size_t>(std::max(0, std::min(len - 1, k))) * stride];
        for (int i = 0; i < len; ++i) {
            dst[static_cast<size_t>(i) * stride] = static_cast<std::uint8_t>((sum + width / 2) / width);
            const int add = std::min(len - 1, i + radius + 1), drop = std::max(0, i - radius);
            sum += src[static_cast<size_t>(add) * stride] - src[static_cast<size_t>(drop) * stride];
        }
    }
}

// Three box passes in each direction come very close to a Gaussian blur of that sigma.
void BlurPlane(Plane& plane, int w, int h, double sigma) {
    const int radius = std::max(1, static_cast<int>(std::lround((std::sqrt(4 * sigma * sigma + 1) - 1) / 2)));
    Plane tmp(plane.size());
    for (int pass = 0; pass < 3; ++pass) {
        BoxPass(plane, tmp, w, h, radius, false);
        BoxPass(tmp, plane, w, h, radius, true);
    }
}

void Split(const Image& image, Plane p[3]) {
    const std::uint32_t* px = image.Bitmap();
    const size_t n = static_cast<size_t>(image.width()) * image.height();
    for (int c = 0; c < 3; ++c) p[c].resize(n);
    for (size_t i = 0; i < n; ++i) {
        p[0][i] = static_cast<std::uint8_t>(px[i] >> 16);
        p[1][i] = static_cast<std::uint8_t>(px[i] >> 8);
        p[2][i] = static_cast<std::uint8_t>(px[i]);
    }
}

std::uint8_t Clamp8(int v) { return static_cast<std::uint8_t>(v < 0 ? 0 : v > 255 ? 255 : v); }

}  // namespace

void SharpenPhoto(Image& image, int amount, int radius10, int threshold) {
    amount = std::max(0, std::min(500, amount));
    radius10 = std::max(3, std::min(100, radius10));
    threshold = std::max(0, std::min(50, threshold));
    if (amount == 0 || image.width() < 2 || image.height() < 2) return;
    const int w = image.width(), h = image.height();
    Plane orig[3], blur[3];
    Split(image, orig);
    for (int c = 0; c < 3; ++c) {
        blur[c] = orig[c];
        BlurPlane(blur[c], w, h, radius10 / 10.0);
    }
    Image out(image);
    std::uint32_t* px = out.Bitmap();
    const size_t n = static_cast<size_t>(w) * h;
    for (size_t i = 0; i < n; ++i) {
        int v[3];
        for (int c = 0; c < 3; ++c) {
            const int d = orig[c][i] - blur[c][i];
            v[c] = std::abs(d) <= threshold ? orig[c][i] : orig[c][i] + (d * amount + (d >= 0 ? 50 : -50)) / 100;
        }
        px[i] = (px[i] & 0xFF000000u) | static_cast<std::uint32_t>(Clamp8(v[0])) << 16 |
                static_cast<std::uint32_t>(Clamp8(v[1])) << 8 | Clamp8(v[2]);
    }
    image.AssignPixels(out);
}

void ReduceNoise(Image& image, int strength, int keepDetail) {
    strength = std::max(0, std::min(100, strength));
    keepDetail = std::max(0, std::min(100, keepDetail));
    if (strength == 0 || image.width() < 2 || image.height() < 2) return;
    const int w = image.width(), h = image.height();
    Plane orig[3], blur[3];
    Split(image, orig);
    const double sigma = 0.8 + strength / 100.0 * 2.2;
    for (int c = 0; c < 3; ++c) {
        blur[c] = orig[c];
        BlurPlane(blur[c], w, h, sigma);
    }
    // A pixel that differs from its surroundings by less than `limit` is grain and is replaced
    // by the blur; a bigger difference is an edge or texture and stays.
    const double limit = (3.0 + strength * 0.4) * (1.25 - keepDetail / 100.0);
    std::vector<float> weight(256);
    for (int d = 0; d < 256; ++d) weight[d] = static_cast<float>(std::exp(-(d / limit) * (d / limit)));
    Image out(image);
    std::uint32_t* px = out.Bitmap();
    const size_t n = static_cast<size_t>(w) * h;
    for (size_t i = 0; i < n; ++i) {
        int biggest = 0;
        for (int c = 0; c < 3; ++c) biggest = std::max(biggest, std::abs(orig[c][i] - blur[c][i]));
        const float k = weight[biggest];
        int v[3];
        for (int c = 0; c < 3; ++c)
            v[c] = static_cast<int>(std::lround(orig[c][i] + (blur[c][i] - orig[c][i]) * k));
        px[i] = (px[i] & 0xFF000000u) | static_cast<std::uint32_t>(Clamp8(v[0])) << 16 |
                static_cast<std::uint32_t>(Clamp8(v[1])) << 8 | Clamp8(v[2]);
    }
    image.AssignPixels(out);
}

}  // namespace pr
