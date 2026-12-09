#include "selection_mask.h"

#include <algorithm>

namespace pr {
namespace {

bool Valid(const Mask8& mask, int width, int height) {
    return width > 0 && height > 0 && mask.size() == static_cast<std::size_t>(width) * height;
}

// Runs `line` over every row, then every column.
template <class Fn>
Mask8 TwoPass(const Mask8& mask, int width, int height, Fn line) {
    Mask8 rows(mask.size()), out(mask.size());
    std::vector<std::uint8_t> in, res;
    in.resize(width);
    res.resize(width);
    for (int y = 0; y < height; ++y) {
        const std::size_t at = static_cast<std::size_t>(y) * width;
        std::copy(mask.begin() + at, mask.begin() + at + width, in.begin());
        line(in, res);
        std::copy(res.begin(), res.end(), rows.begin() + at);
    }
    // Columns are copied out several at a time: reading a large mask one column at a time
    // misses the cache on every pixel.
    constexpr int kBlock = 32;
    std::vector<std::vector<std::uint8_t>> cols(kBlock, std::vector<std::uint8_t>(height));
    res.resize(height);
    for (int x0 = 0; x0 < width; x0 += kBlock) {
        const int count = std::min(kBlock, width - x0);
        for (int y = 0; y < height; ++y)
            for (int c = 0; c < count; ++c) cols[c][y] = rows[static_cast<std::size_t>(y) * width + x0 + c];
        for (int c = 0; c < count; ++c) {
            line(cols[c], res);
            cols[c] = res;
        }
        for (int y = 0; y < height; ++y)
            for (int c = 0; c < count; ++c) out[static_cast<std::size_t>(y) * width + x0 + c] = cols[c][y];
    }
    return out;
}

// Sliding maximum / minimum in constant time per pixel (van Herk / Gil-Werman). The padding
// is the neutral value, so the window is simply cut off at the canvas edge.
Mask8 Extreme(const Mask8& mask, int width, int height, int radius, bool grow) {
    if (!Valid(mask, width, height) || radius <= 0) return mask;
    std::vector<std::uint8_t> pad, ahead, behind;
    return TwoPass(mask, width, height,
                   [&, radius, grow](const std::vector<std::uint8_t>& in, std::vector<std::uint8_t>& out) {
        const int n = static_cast<int>(in.size());
        const int r = std::min(radius, n);
        const int span = 2 * r + 1, total = n + 2 * r;
        pad.assign(static_cast<std::size_t>(total), grow ? 0 : 255);
        std::copy(in.begin(), in.end(), pad.begin() + r);
        ahead.resize(pad.size());
        behind.resize(pad.size());
        const auto pick = [grow](std::uint8_t a, std::uint8_t b) { return grow ? std::max(a, b) : std::min(a, b); };
        for (int i = 0; i < total; ++i) ahead[i] = i % span == 0 ? pad[i] : pick(ahead[i - 1], pad[i]);
        for (int i = total - 1; i >= 0; --i)
            behind[i] = (i == total - 1 || i % span == span - 1) ? pad[i] : pick(behind[i + 1], pad[i]);
        for (int i = 0; i < n; ++i) out[i] = pick(behind[i], ahead[i + 2 * r]);
    });
}

// Running-sum box blur; pixels past the ends repeat the end value.
Mask8 BoxBlurMask(const Mask8& mask, int width, int height, int radius) {
    return TwoPass(mask, width, height,
                   [radius](const std::vector<std::uint8_t>& in, std::vector<std::uint8_t>& out) {
        const int n = static_cast<int>(in.size());
        const int span = 2 * radius + 1;
        const auto at = [&](int i) { return static_cast<int>(in[std::max(0, std::min(n - 1, i))]); };
        int sum = 0;
        for (int i = -radius; i <= radius; ++i) sum += at(i);
        for (int i = 0; i < n; ++i) {
            out[i] = static_cast<std::uint8_t>((sum + span / 2) / span);
            sum += at(i + radius + 1) - at(i - radius);
        }
    });
}

}  // namespace

void CombineMask(Mask8& base, const Mask8& drawn, SelectOp op) {
    if (op == SelectOp::New || base.size() != drawn.size()) {
        base = drawn;
        return;
    }
    for (std::size_t i = 0; i < base.size(); ++i) {
        const std::uint8_t d = drawn[i];
        if (op == SelectOp::Add) base[i] = std::max(base[i], d);
        else if (op == SelectOp::Subtract) base[i] = std::min<std::uint8_t>(base[i], 255 - d);
        else base[i] = std::min(base[i], d);
    }
}

Mask8 GrowMask(const Mask8& mask, int width, int height, int radius) {
    return Extreme(mask, width, height, radius, true);
}

Mask8 ShrinkMask(const Mask8& mask, int width, int height, int radius) {
    return Extreme(mask, width, height, radius, false);
}

Mask8 FeatherMask(const Mask8& mask, int width, int height, int radius) {
    if (!Valid(mask, width, height) || radius <= 0) return mask;
    // Three box passes come close to a Gaussian; their radii add up to `radius`.
    Mask8 out = mask;
    for (int pass = 0; pass < 3; ++pass) {
        const int r = radius / 3 + (pass < radius % 3 ? 1 : 0);
        if (r > 0) out = BoxBlurMask(out, width, height, r);
    }
    return out;
}

Mask8 SmoothMask(const Mask8& mask, int width, int height, int radius) {
    if (!Valid(mask, width, height) || radius <= 0) return mask;
    Mask8 out = BoxBlurMask(mask, width, height, radius);
    for (auto& v : out) v = v >= 128 ? 255 : 0;
    return out;
}

Color MixByCoverage(Color from, Color to, int coverage) {
    const int c = std::max(0, std::min(255, coverage));
    if (c == 0) return from;
    if (c == 255) return to;
    const int wf = Alpha(from) * (255 - c), wt = Alpha(to) * c;
    const int total = wf + wt;
    if (total == 0) return MakeColor(0, 0, 0, 0);
    const auto mix = [&](int f, int t) {
        return static_cast<std::uint8_t>((f * wf + t * wt + total / 2) / total);
    };
    return MakeColor(mix(Red(from), Red(to)), mix(Green(from), Green(to)), mix(Blue(from), Blue(to)),
                     static_cast<std::uint8_t>((total + 127) / 255));
}

}  // namespace pr
