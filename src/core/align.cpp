#include "align.h"

namespace pr {

Rect ContentBounds(const Image& image) {
    const int w = image.width(), h = image.height();
    int x0 = w, y0 = h, x1 = -1, y1 = -1;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (Alpha(image.GetPixel(Point{x, y})) != 0) {
                if (x < x0) x0 = x;
                if (x > x1) x1 = x;
                if (y < y0) y0 = y;
                if (y > y1) y1 = y;
            }
    if (x1 < 0) return Rect{};
    return Rect{x0, y0, x1 - x0 + 1, y1 - y0 + 1};
}

bool AlignContent(Image& image, AlignMode mode) {
    const Rect b = ContentBounds(image);
    if (b.w == 0) return false;
    const int w = image.width(), h = image.height();
    int dx = 0, dy = 0;
    switch (mode) {
        case AlignMode::Left: dx = -b.x; break;
        case AlignMode::CenterH: dx = (w - b.w) / 2 - b.x; break;
        case AlignMode::Right: dx = w - b.w - b.x; break;
        case AlignMode::Top: dy = -b.y; break;
        case AlignMode::CenterV: dy = (h - b.h) / 2 - b.y; break;
        case AlignMode::Bottom: dy = h - b.h - b.y; break;
    }
    if (dx == 0 && dy == 0) return false;
    Image source(image);
    const Color clear = MakeColor(0, 0, 0, 0);
    for (int y = b.y; y < b.y + b.h; ++y)
        for (int x = b.x; x < b.x + b.w; ++x) image.SetPixel(Point{x, y}, clear);
    for (int y = b.y; y < b.y + b.h; ++y)
        for (int x = b.x; x < b.x + b.w; ++x) image.SetPixel(Point{x + dx, y + dy}, source.GetPixel(Point{x, y}));
    return true;
}

}  // namespace pr
