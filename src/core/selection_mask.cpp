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
    in.resize(height);
    res.resize(height);
    for (int x = 0; x < width; ++x) {
        for (int y = 0; y < height; ++y) in[y] = rows[static_cast<std::size_t>(y) * width + x];
        line(in, res);
        for (int y = 0; y < height; ++y) out[static_cast<std::size_t>(y) * width + x] = res[y];
    }
    return out;
}

Mask8 Extreme(const Mask8& mask, int width, int height, int radius, bool grow) {
    if (!Valid(mask, width, height) || radius <= 0) return mask;
    return TwoPass(mask, width, height,
                   [radius, grow](const std::vector<std::uint8_t>& in, std::vector<std::uint8_t>& out) {
        const int n = static_cast<int>(in.size());
        for (int i = 0; i < n; ++i) {
            std::uint8_t v = in[i];
            const int to = std::min(n - 1, i + radius);
            for (int j = std::max(0, i - radius); j <= to; ++j)
                v = grow ? std::max(v, in[j]) : std::min(v, in[j]);
            out[i] = v;
        }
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
