// View zoom: screen pixels per image pixel, from far zoomed out (below 1) to 16.
// `image * zoom` gives screen pixels and `screen / zoom` gives image pixels.
#pragma once

#include <cmath>

namespace pr {

struct Zoom {
    double factor = 1.0;
    Zoom() = default;
    Zoom(int f) : factor(f) {}
    Zoom(double f) : factor(f) {}
};

inline int operator*(int v, Zoom z) { return static_cast<int>(std::lround(v * z.factor)); }
inline int operator*(long v, Zoom z) { return static_cast<int>(std::lround(v * z.factor)); }
inline int operator*(Zoom z, int v) { return v * z; }
inline double operator*(double v, Zoom z) { return v * z.factor; }
// Truncates toward zero, like the integer division it replaces. The tiny term keeps
// an exact multiple from landing one pixel short through rounding error.
inline int operator/(int v, Zoom z) { return static_cast<int>(v / z.factor + (v < 0 ? -1e-9 : 1e-9)); }
inline int operator/(long v, Zoom z) { return static_cast<int>(v / z.factor + (v < 0 ? -1e-9 : 1e-9)); }

inline bool operator==(Zoom a, Zoom b) { return a.factor == b.factor; }
inline bool operator!=(Zoom a, Zoom b) { return a.factor != b.factor; }
inline bool operator<(Zoom a, Zoom b) { return a.factor < b.factor; }
inline bool operator>=(Zoom a, Zoom b) { return a.factor >= b.factor; }

// Slider stops: 12.5%, 25%, 50%, then every whole step from 100% to 1600%.
constexpr int kZoomStopCount = 19;
inline Zoom ZoomStop(int index) {
    if (index < 0) index = 0;
    if (index >= kZoomStopCount) index = kZoomStopCount - 1;
    return index < 3 ? Zoom(0.125 * (1 << index)) : Zoom(index - 2);
}
inline int ZoomStopIndex(Zoom z) {
    int best = 0;
    for (int i = 1; i < kZoomStopCount; ++i)
        if (std::fabs(ZoomStop(i).factor - z.factor) < std::fabs(ZoomStop(best).factor - z.factor)) best = i;
    return best;
}

// The +/- buttons and Ctrl+wheel: doubling steps from 12.5% to 1600%.
inline Zoom ZoomedIn(Zoom z) {
    for (double s = 0.125; s <= 16.0; s *= 2)
        if (s > z.factor + 1e-9) return Zoom(s);
    return Zoom(16);
}
inline Zoom ZoomedOut(Zoom z) {
    for (double s = 16.0; s >= 0.125; s /= 2)
        if (s < z.factor - 1e-9) return Zoom(s);
    return z.factor < 0.125 ? z : Zoom(0.125);   // a very large picture fitted below 12.5% stays put
}

// Whole picture inside the view. Enlarging stays at whole steps so pixels remain square.
inline Zoom ZoomToFit(int imageW, int imageH, int viewW, int viewH) {
    if (imageW <= 0 || imageH <= 0 || viewW <= 0 || viewH <= 0) return Zoom(1);
    const double sx = static_cast<double>(viewW) / imageW, sy = static_cast<double>(viewH) / imageH;
    const double s = sx < sy ? sx : sy;
    if (s >= 1.0) return Zoom(s >= 16.0 ? 16 : static_cast<int>(s));
    return Zoom(s < 0.01 ? 0.01 : s);
}

}  // namespace pr
