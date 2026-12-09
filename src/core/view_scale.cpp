#include "view_scale.h"

#include <algorithm>
#include <vector>

namespace pr {

Rect ViewAreaFor(const Rect& area, int sw, int sh, int dw, int dh) {
    if (area.w <= 0 || area.h <= 0 || sw <= 0 || sh <= 0) return Rect{0, 0, 0, 0};
    const auto down = [](long long v, int to, int from) { return static_cast<int>(v * to / from); };
    const auto up = [](long long v, int to, int from) { return static_cast<int>((v * to + from - 1) / from); };
    const int x0 = std::max(0, down(area.x, dw, sw)), y0 = std::max(0, down(area.y, dh, sh));
    const int x1 = std::min(dw, up(area.x + area.w, dw, sw)), y1 = std::min(dh, up(area.y + area.h, dh, sh));
    return Rect{x0, y0, std::max(0, x1 - x0), std::max(0, y1 - y0)};
}

void AverageDown(const std::uint32_t* src, int sw, int sh, std::uint32_t* dst, int dw, int dh,
                 const Rect& area) {
    if (area.w <= 0 || area.h <= 0) return;
    std::vector<int> from(static_cast<std::size_t>(area.w) + 1);
    for (int i = 0; i <= area.w; ++i) from[i] = static_cast<int>(static_cast<long long>(area.x + i) * sw / dw);
    std::vector<std::uint32_t> sum(static_cast<std::size_t>(area.w) * 4);
    for (int y = area.y; y < area.y + area.h; ++y) {
        const int top = static_cast<int>(static_cast<long long>(y) * sh / dh);
        const int bottom = std::max(top + 1, static_cast<int>(static_cast<long long>(y + 1) * sh / dh));
        std::fill(sum.begin(), sum.end(), 0u);
        for (int sy = top; sy < bottom && sy < sh; ++sy) {
            const std::uint32_t* row = src + static_cast<std::size_t>(sy) * sw;
            for (int i = 0; i < area.w; ++i) {
                const int end = std::max(from[i] + 1, from[i + 1]);
                std::uint32_t a = 0, r = 0, g = 0, b = 0;
                for (int sx = from[i]; sx < end && sx < sw; ++sx) {
                    const std::uint32_t p = row[sx];
                    a += p >> 24;
                    r += (p >> 16) & 0xFF;
                    g += (p >> 8) & 0xFF;
                    b += p & 0xFF;
                }
                sum[i * 4] += a;
                sum[i * 4 + 1] += r;
                sum[i * 4 + 2] += g;
                sum[i * 4 + 3] += b;
            }
        }
        std::uint32_t* out = dst + static_cast<std::size_t>(y) * dw + area.x;
        const int rows = std::min(bottom, sh) - top;
        for (int i = 0; i < area.w; ++i) {
            const int count = std::max(1, (std::min(std::max(from[i] + 1, from[i + 1]), sw) - from[i]) * rows);
            const auto mean = [&](int k) { return (sum[i * 4 + k] + count / 2) / count; };
            out[i] = (mean(0) << 24) | (mean(1) << 16) | (mean(2) << 8) | mean(3);
        }
    }
}

}  // namespace pr
