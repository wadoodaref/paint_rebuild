#include "photo.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace pr {
namespace {

int Clamp8(double v) { return v <= 0.0 ? 0 : v >= 255.0 ? 255 : static_cast<int>(v + 0.5); }

int Luma(std::uint32_t p) {
    return static_cast<int>((((p >> 16) & 255) * 299 + ((p >> 8) & 255) * 587 + (p & 255) * 114) / 1000);
}

std::uint32_t Pack(std::uint32_t alphaSource, int r, int g, int b) {
    return (alphaSource & 0xFF000000u) | static_cast<std::uint32_t>(r) << 16 |
           static_cast<std::uint32_t>(g) << 8 | static_cast<std::uint32_t>(b);
}

// Writes `pixels` (size of `image`) back through the revision-bumping path.
void Commit(Image& image, const Image& result) { image.AssignPixels(result); }

// Bilinear sample at (x, y) in pixel-centre coordinates; edges are clamped.
std::uint32_t Sample(const Image& source, double x, double y) {
    const int w = source.width(), h = source.height();
    x = std::max(0.0, std::min(x, w - 1.0));
    y = std::max(0.0, std::min(y, h - 1.0));
    const int x0 = static_cast<int>(x), y0 = static_cast<int>(y);
    const int x1 = std::min(x0 + 1, w - 1), y1 = std::min(y0 + 1, h - 1);
    const double fx = x - x0, fy = y - y0;
    const std::uint32_t* p = source.Bitmap();
    const std::uint32_t c[4] = {p[y0 * w + x0], p[y0 * w + x1], p[y1 * w + x0], p[y1 * w + x1]};
    const double k[4] = {(1 - fx) * (1 - fy), fx * (1 - fy), (1 - fx) * fy, fx * fy};
    double a = 0, r = 0, g = 0, b = 0;
    for (int i = 0; i < 4; ++i) {
        const double alpha = k[i] * (c[i] >> 24);
        a += alpha;
        r += alpha * ((c[i] >> 16) & 255);
        g += alpha * ((c[i] >> 8) & 255);
        b += alpha * (c[i] & 255);
    }
    if (a <= 0.0) return 0;
    return static_cast<std::uint32_t>(Clamp8(a)) << 24 | static_cast<std::uint32_t>(Clamp8(r / a)) << 16 |
           static_cast<std::uint32_t>(Clamp8(g / a)) << 8 | static_cast<std::uint32_t>(Clamp8(b / a));
}

}  // namespace

std::array<int, 256> LumaHistogram(const Image& image) {
    std::array<int, 256> bins{};
    const std::uint32_t* p = image.Bitmap();
    const size_t n = static_cast<size_t>(image.width()) * image.height();
    for (size_t i = 0; i < n; ++i)
        if (p[i] >> 24) ++bins[Luma(p[i])];
    return bins;
}

void ApplyLevels(Image& image, int black, int gamma100, int white) {
    black = std::max(0, std::min(254, black));
    white = std::max(black + 1, std::min(255, white));
    gamma100 = std::max(10, std::min(999, gamma100));
    if (black == 0 && white == 255 && gamma100 == 100) return;
    int lut[256];
    for (int v = 0; v < 256; ++v) {
        const double t = std::max(0.0, std::min(1.0, (v - black) / static_cast<double>(white - black)));
        lut[v] = Clamp8(255.0 * std::pow(t, 100.0 / gamma100));
    }
    Image out(image);
    std::uint32_t* p = out.Bitmap();
    const size_t n = static_cast<size_t>(out.width()) * out.height();
    for (size_t i = 0; i < n; ++i)
        p[i] = Pack(p[i], lut[(p[i] >> 16) & 255], lut[(p[i] >> 8) & 255], lut[p[i] & 255]);
    Commit(image, out);
}

void AutoFix(Image& image) {
    const auto bins = LumaHistogram(image);
    long long total = 0;
    for (int v : bins) total += v;
    if (total == 0) return;
    const long long clip = total / 200;
    int low = 0, high = 255;
    for (long long seen = 0; low < 255 && (seen += bins[low]) <= clip; ++low) {}
    for (long long seen = 0; high > 0 && (seen += bins[high]) <= clip; --high) {}
    // A flat picture (one tone, or nearly) is left alone: stretching it only makes noise.
    if (high - low < 32) return;

    // Colour cast: compare channel means over the midtones, where paper white and
    // deep shadow cannot bias the answer. Only half the difference is removed.
    const std::uint32_t* src = image.Bitmap();
    const size_t n = static_cast<size_t>(image.width()) * image.height();
    double sum[3] = {0, 0, 0};
    long long counted = 0;
    for (size_t i = 0; i < n; ++i) {
        if (!(src[i] >> 24)) continue;
        const int y = Luma(src[i]);
        if (y < 32 || y > 224) continue;
        sum[0] += (src[i] >> 16) & 255;
        sum[1] += (src[i] >> 8) & 255;
        sum[2] += src[i] & 255;
        ++counted;
    }
    double gain[3] = {1, 1, 1};
    if (counted > 0) {
        const double mean = (sum[0] + sum[1] + sum[2]) / 3.0;
        for (int c = 0; c < 3; ++c)
            if (sum[c] > 0) gain[c] = std::max(0.85, std::min(1.15, 1.0 + (mean / sum[c] - 1.0) * 0.5));
    }

    const double stretch = 255.0 / (high - low);
    int lut[3][256];
    for (int c = 0; c < 3; ++c)
        for (int v = 0; v < 256; ++v) lut[c][v] = Clamp8((v - low) * stretch * gain[c]);
    Image out(image);
    std::uint32_t* p = out.Bitmap();
    for (size_t i = 0; i < n; ++i)
        p[i] = Pack(p[i], lut[0][(p[i] >> 16) & 255], lut[1][(p[i] >> 8) & 255], lut[2][p[i] & 255]);
    Commit(image, out);
}

void AdjustHueSaturation(Image& image, int hue, int saturation, int lightness) {
    if (!hue && !saturation && !lightness) return;
    const double shift = hue / 360.0;
    const double sat = 1.0 + std::max(-100, std::min(100, saturation)) / 100.0;
    const double light = std::max(-100, std::min(100, lightness)) / 100.0;
    Image out(image);
    std::uint32_t* p = out.Bitmap();
    const size_t n = static_cast<size_t>(out.width()) * out.height();
    for (size_t i = 0; i < n; ++i) {
        const double r = ((p[i] >> 16) & 255) / 255.0, g = ((p[i] >> 8) & 255) / 255.0, b = (p[i] & 255) / 255.0;
        const double hi = std::max(r, std::max(g, b)), lo = std::min(r, std::min(g, b)), d = hi - lo;
        double h = 0.0, l = (hi + lo) / 2.0, s = 0.0;
        if (d > 0.0) {
            s = d / (1.0 - std::fabs(2.0 * l - 1.0));
            if (hi == r) h = std::fmod((g - b) / d, 6.0);
            else if (hi == g) h = (b - r) / d + 2.0;
            else h = (r - g) / d + 4.0;
            h /= 6.0;
        }
        h += shift;
        h -= std::floor(h);
        s = std::max(0.0, std::min(1.0, s * sat));
        l = light >= 0 ? l + (1.0 - l) * light : l * (1.0 + light);
        const double c = (1.0 - std::fabs(2.0 * l - 1.0)) * s;
        const double hp = h * 6.0;
        const double x = c * (1.0 - std::fabs(std::fmod(hp, 2.0) - 1.0));
        const double m = l - c / 2.0;
        double rr = 0, gg = 0, bb = 0;
        switch (static_cast<int>(hp) % 6) {
            case 0: rr = c; gg = x; break;
            case 1: rr = x; gg = c; break;
            case 2: gg = c; bb = x; break;
            case 3: gg = x; bb = c; break;
            case 4: rr = x; bb = c; break;
            default: rr = c; bb = x; break;
        }
        p[i] = Pack(p[i], Clamp8((rr + m) * 255.0), Clamp8((gg + m) * 255.0), Clamp8((bb + m) * 255.0));
    }
    Commit(image, out);
}

bool Straighten(Image& image, double degrees) {
    const double a = ToRadian(degrees);
    if (std::fabs(degrees) < 0.05 || std::fabs(degrees) > 45.0) return false;
    const int w = image.width(), h = image.height();
    const double c = std::cos(a), s = std::sin(std::fabs(a));
    // Largest same-shape rectangle that fits inside the turned picture.
    const double scale = std::min(w / (w * c + h * s), h / (w * s + h * c));
    const Size size{std::max(1, static_cast<int>(w * scale)), std::max(1, static_cast<int>(h * scale))};
    Image out(size);
    std::uint32_t* p = out.Bitmap();
    const double sn = std::sin(a);
    for (int y = 0; y < size.h; ++y) {
        const double dy = y + 0.5 - size.h / 2.0;
        for (int x = 0; x < size.w; ++x) {
            const double dx = x + 0.5 - size.w / 2.0;
            // inverse of a clockwise (screen coordinates) turn
            p[y * size.w + x] = Sample(image, w / 2.0 + dx * c + dy * sn - 0.5, h / 2.0 - dx * sn + dy * c - 0.5);
        }
    }
    out.RefreshTransparency();
    image = std::move(out);
    return true;
}

bool QuadIsUsable(const Quad& q) {
    for (int i = 0; i < 4; ++i) {
        const int j = (i + 1) % 4, k = (i + 2) % 4;
        const double cross = (q.x[j] - q.x[i]) * (q.y[k] - q.y[j]) - (q.y[j] - q.y[i]) * (q.x[k] - q.x[j]);
        if (cross < 1.0) return false;   // clockwise on screen = positive at every corner
    }
    return true;
}

Size FlattenedSize(const Quad& q) {
    auto edge = [&](int i, int j) { return std::hypot(q.x[j] - q.x[i], q.y[j] - q.y[i]); };
    const double w = std::max(edge(0, 1), edge(3, 2));
    const double h = std::max(edge(0, 3), edge(1, 2));
    return Size{std::max(1, static_cast<int>(std::lround(w))), std::max(1, static_cast<int>(std::lround(h)))};
}

bool FlattenPage(Image& image, const Quad& q) {
    if (!QuadIsUsable(q)) return false;
    const Size size = FlattenedSize(q);
    if (static_cast<long long>(size.w) * size.h > 120000000LL) return false;
    // Projective map from the unit square to the quad (Heckbert's closed form).
    const double sx = q.x[0] - q.x[1] + q.x[2] - q.x[3], sy = q.y[0] - q.y[1] + q.y[2] - q.y[3];
    const double dx1 = q.x[1] - q.x[2], dx2 = q.x[3] - q.x[2], dy1 = q.y[1] - q.y[2], dy2 = q.y[3] - q.y[2];
    const double den = dx1 * dy2 - dx2 * dy1;
    if (std::fabs(den) < 1e-9) return false;
    const double g = (sx * dy2 - dx2 * sy) / den, h = (dx1 * sy - sx * dy1) / den;
    const double a = q.x[1] - q.x[0] + g * q.x[1], b = q.x[3] - q.x[0] + h * q.x[3];
    const double d = q.y[1] - q.y[0] + g * q.y[1], e = q.y[3] - q.y[0] + h * q.y[3];
    Image out(size);
    std::uint32_t* p = out.Bitmap();
    for (int y = 0; y < size.h; ++y) {
        const double v = (y + 0.5) / size.h;
        for (int x = 0; x < size.w; ++x) {
            const double u = (x + 0.5) / size.w;
            const double z = g * u + h * v + 1.0;
            p[y * size.w + x] = Sample(image, (a * u + b * v + q.x[0]) / z - 0.5, (d * u + e * v + q.y[0]) / z - 0.5);
        }
    }
    out.RefreshTransparency();
    image = std::move(out);
    return true;
}

bool UncurvePage(Image& image, int curvePercent, SpineSide side) {
    curvePercent = std::max(0, std::min(100, curvePercent));
    if (curvePercent == 0 || image.width() < 3 || image.height() < 3) return false;
    const int w = image.width(), h = image.height();
    // s'(t) = (1 - k) + 2 k t stays above 1 - k, so the map never folds.
    const double k = 0.009 * curvePercent;
    const bool horizontal = side == SpineSide::Left || side == SpineSide::Right;
    const bool lowSide = side == SpineSide::Left || side == SpineSide::Top;
    const int len = horizontal ? w : h;
    std::vector<double> map(static_cast<size_t>(len));
    for (int i = 0; i < len; ++i) {
        const double t = (i + 0.5) / len;
        // Photographed pages are squeezed near the spine: undo it by sampling
        // the source at a compressed position there and an expanded one at the
        // outer edge (the mirror for the opposite side).
        const double s = lowSide ? (1 - k) * t + k * t * t
                                 : 1.0 - ((1 - k) * (1 - t) + k * (1 - t) * (1 - t));
        map[static_cast<size_t>(i)] = std::max(0.0, std::min(len - 1.0, s * len - 0.5));
    }
    Image out(Size{w, h});
    std::uint32_t* p = out.Bitmap();
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            p[static_cast<size_t>(y) * w + x] =
                horizontal ? Sample(image, map[static_cast<size_t>(x)], y)
                           : Sample(image, x, map[static_cast<size_t>(y)]);
    out.RefreshTransparency();
    image = std::move(out);
    return true;
}

bool DetectPageCorners(const Image& image, Quad& quad) {
    const int w = image.width(), h = image.height();
    if (w < 16 || h < 16) return false;
    // Work on a small copy: faster, and text strokes inside the page blur away.
    const int step = std::max(1, std::max(w, h) / 400);
    const int sw = w / step, sh = h / step;
    std::vector<unsigned char> luma(static_cast<size_t>(sw) * sh);
    std::array<int, 256> bins{};
    const std::uint32_t* p = image.Bitmap();
    for (int y = 0; y < sh; ++y)
        for (int x = 0; x < sw; ++x) {
            int sum = 0;
            for (int j = 0; j < step; ++j)
                for (int i = 0; i < step; ++i) sum += Luma(p[(y * step + j) * w + x * step + i]);
            const int v = sum / (step * step);
            luma[static_cast<size_t>(y) * sw + x] = static_cast<unsigned char>(v);
            ++bins[v];
        }
    // Otsu: the threshold that best separates page from surface.
    const double total = static_cast<double>(sw) * sh;
    double all = 0;
    for (int v = 0; v < 256; ++v) all += static_cast<double>(v) * bins[v];
    double below = 0, belowSum = 0, best = 0, gap = 0;
    int threshold = 128;
    for (int v = 0; v < 255; ++v) {
        below += bins[v];
        belowSum += static_cast<double>(v) * bins[v];
        const double above = total - below;
        if (below == 0 || above == 0) continue;
        const double diff = (all - belowSum) / above - belowSum / below;
        const double score = below * above * diff * diff;
        if (score > best) { best = score; threshold = v; gap = diff; }
    }
    if (gap < 40) return false;

    // Largest light region.
    std::vector<char> seen(luma.size(), 0);
    std::vector<int> stack, region, largest;
    for (int start = 0; start < sw * sh; ++start) {
        if (seen[start] || luma[start] <= threshold) continue;
        region.clear();
        stack.assign(1, start);
        seen[start] = 1;
        while (!stack.empty()) {
            const int at = stack.back();
            stack.pop_back();
            region.push_back(at);
            const int x = at % sw, y = at / sw;
            const int next[4] = {x > 0 ? at - 1 : -1, x + 1 < sw ? at + 1 : -1,
                                 y > 0 ? at - sw : -1, y + 1 < sh ? at + sw : -1};
            for (int n : next)
                if (n >= 0 && !seen[n] && luma[n] > threshold) { seen[n] = 1; stack.push_back(n); }
        }
        if (region.size() > largest.size()) largest.swap(region);
    }
    if (largest.size() < total * 0.15 || largest.size() > total * 0.98) return false;

    // The four extreme points along the diagonals are the page corners.
    int tl = largest[0], tr = largest[0], br = largest[0], bl = largest[0];
    auto sum = [&](int at) { return at % sw + at / sw; };
    auto dif = [&](int at) { return at % sw - at / sw; };
    for (int at : largest) {
        if (sum(at) < sum(tl)) tl = at;
        if (sum(at) > sum(br)) br = at;
        if (dif(at) > dif(tr)) tr = at;
        if (dif(at) < dif(bl)) bl = at;
    }
    const int corner[4] = {tl, tr, br, bl};
    const int right[4] = {0, 1, 1, 0}, down[4] = {0, 0, 1, 1};   // take the outer pixel edge
    Quad found;
    for (int i = 0; i < 4; ++i) {
        found.x[i] = std::min<double>(w, (corner[i] % sw + right[i]) * step);
        found.y[i] = std::min<double>(h, (corner[i] / sw + down[i]) * step);
    }
    if (!QuadIsUsable(found)) return false;
    quad = found;
    return true;
}

}  // namespace pr
