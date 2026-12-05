#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "aa_draw.h"

#include <algorithm>
using std::min;
using std::max;
#include <objidl.h>
#include <gdiplus.h>

namespace pr {
namespace {
ULONG_PTR g_token = 0;
bool g_started = false;

Gdiplus::Color ToColor(COLORREF c) {
    return Gdiplus::Color(255, GetRValue(c), GetGValue(c), GetBValue(c));
}
}  // namespace

void AaStartup() {
    if (g_started) return;
    Gdiplus::GdiplusStartupInput in;
    g_started = Gdiplus::GdiplusStartup(&g_token, &in, nullptr) == Gdiplus::Ok;
}

void AaShutdown() {
    if (!g_started) return;
    Gdiplus::GdiplusShutdown(g_token);
    g_started = false;
}

void AaEllipse(HDC hdc, int l, int t, int r, int b, COLORREF fill, COLORREF pen, float penWidth) {
    AaStartup();
    if (!g_started) return;
    Gdiplus::Graphics g(hdc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
    const float inset = (pen != CLR_NONE) ? penWidth * 0.5f : 0.0f;
    const Gdiplus::RectF box(l + inset, t + inset, (r - l) - 2 * inset, (b - t) - 2 * inset);
    if (fill != CLR_NONE) {
        Gdiplus::SolidBrush brush(ToColor(fill));
        g.FillEllipse(&brush, box);
    }
    if (pen != CLR_NONE) {
        Gdiplus::Pen p(ToColor(pen), penWidth);
        g.DrawEllipse(&p, box);
    }
}

void AaRoundRect(HDC hdc, int l, int t, int r, int b, int radius, COLORREF fill, COLORREF pen,
                 float penWidth) {
    AaStartup();
    if (!g_started) return;
    Gdiplus::Graphics g(hdc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
    const float inset = (pen != CLR_NONE) ? penWidth * 0.5f : 0.0f;
    const float x = l + inset, y = t + inset;
    const float w = (r - l) - 2 * inset, h = (b - t) - 2 * inset;
    const float d = static_cast<float>(std::max(1, std::min(radius * 2, std::min(static_cast<int>(w), static_cast<int>(h)))));
    Gdiplus::GraphicsPath path;
    path.AddArc(x, y, d, d, 180, 90);
    path.AddArc(x + w - d, y, d, d, 270, 90);
    path.AddArc(x + w - d, y + h - d, d, d, 0, 90);
    path.AddArc(x, y + h - d, d, d, 90, 90);
    path.CloseFigure();
    if (fill != CLR_NONE) {
        Gdiplus::SolidBrush brush(ToColor(fill));
        g.FillPath(&brush, &path);
    }
    if (pen != CLR_NONE) {
        Gdiplus::Pen p(ToColor(pen), penWidth);
        g.DrawPath(&p, &path);
    }
}

void AaDrawBitmap(HDC hdc, const void* pixels, int w, int h, int sl, int st, int sr, int sb,
                  int dx, int dy, int dw, int dh) {
    AaStartup();
    if (!g_started || !pixels || w <= 0 || h <= 0 || dw <= 0 || dh <= 0) return;
    Gdiplus::Bitmap bmp(w, h, w * 4, PixelFormat32bppPARGB,
                        const_cast<BYTE*>(static_cast<const BYTE*>(pixels)));
    Gdiplus::Graphics g(hdc);
    g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
    g.SetCompositingQuality(Gdiplus::CompositingQualityHighQuality);
    Gdiplus::ImageAttributes ia;
    ia.SetWrapMode(Gdiplus::WrapModeTileFlipXY);   // no edge halo when scaling a sub-rect
    g.DrawImage(&bmp, Gdiplus::Rect(dx, dy, dw, dh), sl, st, sr - sl, sb - st,
                Gdiplus::UnitPixel, &ia);
}

}  // namespace pr
