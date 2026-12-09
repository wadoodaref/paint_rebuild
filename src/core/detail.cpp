#include "detail.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <thread>
#include <vector>

namespace pr {
namespace {

using Plane = std::vector<std::uint8_t>;

// Moving average with edge pixels repeated; one pass along the rows.
void BoxPassRight(const Plane& in, Plane& out, int w, int h, int radius) {
    const int width = 2 * radius + 1;
    const auto run = [&](int begin, int end) {
        for (int y = begin; y < end; ++y) {
            const std::uint8_t* src = in.data() + static_cast<size_t>(y) * w;
            std::uint8_t* dst = out.data() + static_cast<size_t>(y) * w;
            long sum = 0;
            for (int k = -radius; k <= radius; ++k)
                sum += src[std::max(0, std::min(w - 1, k))];
            for (int i = 0; i < w; ++i) {
                dst[i] = static_cast<std::uint8_t>((sum + width / 2) / width);
                const int add = std::min(w - 1, i + radius + 1), drop = std::max(0, i - radius);
                sum += src[add] - src[drop];
            }
        }
    };
    // Rows are independent (they read `in`, write their own row of `out`), so split
    // them over the cores - same pattern as Image::OilPaint.
    const int workers = std::max(1, std::min(16, static_cast<int>(std::thread::hardware_concurrency())));
    if (workers == 1 || static_cast<long long>(w) * h < 200000) {
        run(0, h);
        return;
    }
    std::vector<std::thread> pool;
    for (int i = 0; i < workers; ++i)
        pool.emplace_back(run, h * i / workers, h * (i + 1) / workers);
    for (std::thread& t : pool) t.join();
}

// The same moving average down the columns, but walked in blocks of columns: one
// block is a cache line wide, so each row's bytes are fetched once and used by
// every row of the block, and each column keeps its running sum in L1. The plain
// column walk re-fetched every cache line once per column - that pass did not get
// faster with more cores because it was memory bound, not compute bound.
constexpr int kBlock = 64;   // columns per block: one 64-byte cache line
void BoxPassDown(const Plane& in, Plane& out, int w, int h, int radius) {
    const int width = 2 * radius + 1;
    const int blocks = (w + kBlock - 1) / kBlock;
    const auto run = [&](int b0, int b1) {
        long sums[kBlock];
        for (int b = b0; b < b1; ++b) {
            const int x0 = b * kBlock;
            const int count = std::min(kBlock, w - x0);
            for (int i = 0; i < count; ++i) {
                long s = 0;
                for (int k = -radius; k <= radius; ++k)
                    s += in[static_cast<size_t>(std::max(0, std::min(h - 1, k))) * w + x0 + i];
                sums[i] = s;
            }
            for (int y = 0; y < h; ++y) {
                const int add = std::min(h - 1, y + radius + 1), drop = std::max(0, y - radius);
                const std::uint8_t* addRow = in.data() + static_cast<size_t>(add) * w + x0;
                const std::uint8_t* dropRow = in.data() + static_cast<size_t>(drop) * w + x0;
                std::uint8_t* dst = out.data() + static_cast<size_t>(y) * w + x0;
                for (int i = 0; i < count; ++i) {
                    dst[i] = static_cast<std::uint8_t>((sums[i] + width / 2) / width);
                    sums[i] += addRow[i] - dropRow[i];
                }
            }
        }
    };
    const int workers = std::max(1, std::min(16, static_cast<int>(std::thread::hardware_concurrency())));
    if (workers == 1 || static_cast<long long>(w) * h < 200000) {
        run(0, blocks);
        return;
    }
    std::vector<std::thread> pool;
    for (int i = 0; i < workers; ++i)
        pool.emplace_back(run, blocks * i / workers, blocks * (i + 1) / workers);
    for (std::thread& t : pool) t.join();
}

// Three box passes in each direction come very close to a Gaussian blur of that sigma.
void BlurPlane(Plane& plane, int w, int h, double sigma) {
    const int radius = std::max(1, static_cast<int>(std::lround((std::sqrt(4 * sigma * sigma + 1) - 1) / 2)));
    Plane tmp(plane.size());
    for (int pass = 0; pass < 3; ++pass) {
        BoxPassRight(plane, tmp, w, h, radius);
        BoxPassDown(tmp, plane, w, h, radius);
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
