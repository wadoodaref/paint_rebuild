#include "curves.h"

#include <algorithm>
#include <cmath>

namespace pr {

bool CurveIsValid(const std::vector<CurvePoint>& p) {
    if (p.size() < 2 || p.size() > static_cast<size_t>(kCurveMaxInner) + 2) return false;
    if (p.front().x != 0 || p.back().x != 255) return false;
    for (size_t i = 0; i < p.size(); ++i) {
        if (p[i].y < 0 || p[i].y > 255) return false;
        if (i > 0 && p[i].x <= p[i - 1].x) return false;
    }
    return true;
}

void CurveSet::Reset() {
    for (auto& c : channel) c = {{0, 0}, {255, 255}};
}

bool CurveSet::IsIdentity() const {
    for (const auto& c : channel) {
        std::uint8_t lut[256];
        BuildCurveLut(c, lut);
        for (int v = 0; v < 256; ++v)
            if (lut[v] != v) return false;
    }
    return true;
}

void BuildCurveLut(const std::vector<CurvePoint>& points, std::uint8_t lut[256]) {
    if (!CurveIsValid(points)) {
        for (int v = 0; v < 256; ++v) lut[v] = static_cast<std::uint8_t>(v);
        return;
    }
    const int n = static_cast<int>(points.size());
    std::vector<double> d(n - 1), m(n);
    for (int i = 0; i + 1 < n; ++i)
        d[i] = static_cast<double>(points[i + 1].y - points[i].y) / (points[i + 1].x - points[i].x);
    m[0] = d[0];
    m[n - 1] = d[n - 2];
    for (int i = 1; i + 1 < n; ++i) m[i] = d[i - 1] * d[i] <= 0 ? 0.0 : (d[i - 1] + d[i]) / 2;
    // Fritsch-Carlson: keep each piece from overshooting its two end points.
    for (int i = 0; i + 1 < n; ++i) {
        if (d[i] == 0) { m[i] = m[i + 1] = 0; continue; }
        const double a = m[i] / d[i], b = m[i + 1] / d[i];
        const double s = a * a + b * b;
        if (s > 9) {
            const double t = 3 / std::sqrt(s);
            m[i] = t * a * d[i];
            m[i + 1] = t * b * d[i];
        }
    }
    int seg = 0;
    for (int v = 0; v < 256; ++v) {
        while (seg + 2 < n && v > points[seg + 1].x) ++seg;
        const double x0 = points[seg].x, x1 = points[seg + 1].x, h = x1 - x0;
        const double t = (v - x0) / h, t2 = t * t, t3 = t2 * t;
        const double y = (2 * t3 - 3 * t2 + 1) * points[seg].y + (t3 - 2 * t2 + t) * h * m[seg] +
                         (-2 * t3 + 3 * t2) * points[seg + 1].y + (t3 - t2) * h * m[seg + 1];
        lut[v] = static_cast<std::uint8_t>(std::max(0, std::min(255, static_cast<int>(std::lround(y)))));
    }
}

void ApplyCurves(Image& image, const CurveSet& curves) {
    if (curves.IsIdentity()) return;
    std::uint8_t master[256], own[3][256], lut[3][256];
    BuildCurveLut(curves.channel[0], master);
    for (int c = 0; c < 3; ++c) {
        BuildCurveLut(curves.channel[c + 1], own[c]);
        for (int v = 0; v < 256; ++v) lut[c][v] = master[own[c][v]];
    }
    Image out(image);
    std::uint32_t* p = out.Bitmap();
    const size_t n = static_cast<size_t>(out.width()) * out.height();
    for (size_t i = 0; i < n; ++i)
        p[i] = (p[i] & 0xFF000000u) | static_cast<std::uint32_t>(lut[0][(p[i] >> 16) & 255]) << 16 |
               static_cast<std::uint32_t>(lut[1][(p[i] >> 8) & 255]) << 8 | lut[2][p[i] & 255];
    image.AssignPixels(out);
}

const std::vector<CurvePreset>& CurvePresets() {
    static const std::vector<CurvePreset> presets = [] {
        std::vector<CurvePreset> list;
        auto add = [&](const char* name, std::vector<CurvePoint> master) {
            CurvePreset p{name, CurveSet()};
            p.curves.channel[0] = std::move(master);
            list.push_back(std::move(p));
        };
        add("No change", {{0, 0}, {255, 255}});
        add("Lighter", {{0, 0}, {128, 160}, {255, 255}});
        add("Darker", {{0, 0}, {128, 96}, {255, 255}});
        add("More contrast", {{0, 0}, {64, 46}, {192, 210}, {255, 255}});
        add("Less contrast", {{0, 20}, {64, 74}, {192, 184}, {255, 235}});
        add("Lighten shadows", {{0, 0}, {52, 92}, {255, 255}});
        add("Darken highlights", {{0, 0}, {200, 168}, {255, 255}});
        add("Faded look", {{0, 40}, {255, 225}});
        add("Invert", {{0, 255}, {255, 0}});
        return list;
    }();
    return presets;
}

std::array<int, kCurveInts> CurveToInts(const CurveSet& curves) {
    std::array<int, kCurveInts> out{};
    constexpr int per = 3 + 2 * kCurveMaxInner;
    for (int c = 0; c < kCurveChannels; ++c) {
        const auto& pts = curves.channel[c];
        const int inner = static_cast<int>(pts.size()) - 2;
        int* o = out.data() + c * per;
        // layout: [inner count, y at start, y at end, x1, y1, x2, y2, ...]
        o[0] = inner;
        o[1] = pts.front().y;
        o[2] = pts.back().y;
        for (int i = 0; i < inner; ++i) {
            o[3 + 2 * i] = pts[i + 1].x;
            o[4 + 2 * i] = pts[i + 1].y;
        }
    }
    return out;
}

bool CurveFromInts(const int* values, CurveSet& curves) {
    constexpr int per = 3 + 2 * kCurveMaxInner;
    CurveSet result;
    for (int c = 0; c < kCurveChannels; ++c) {
        const int* o = values + c * per;
        const int inner = o[0];
        if (inner < 0 || inner > kCurveMaxInner) return false;
        std::vector<CurvePoint> pts;
        pts.push_back({0, o[1]});
        for (int i = 0; i < inner; ++i) pts.push_back({o[3 + 2 * i], o[4 + 2 * i]});
        pts.push_back({255, o[2]});
        if (!CurveIsValid(pts)) return false;
        result.channel[c] = std::move(pts);
    }
    curves = std::move(result);
    return true;
}

}  // namespace pr
