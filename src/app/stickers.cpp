#define NOMINMAX
#include "stickers.h"

#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>
#include <objidl.h>
#include <gdiplus.h>

#include "aa_draw.h"

namespace pr {
namespace {
namespace gp = Gdiplus;

constexpr float kPi = 3.14159265358979f;

const wchar_t* const kNames[kStickerCount] = {
    L"Smiley", L"Heart", L"Star", L"Check mark", L"Cross", L"Sun",
    L"Moon", L"Cloud", L"Lightning", L"Arrow", L"Flower", L"Speech bubble",
    L"Question mark", L"Warning", L"Music note", L"Leaf"};

gp::Color Rgb(int r, int g, int b) {
    return gp::Color(255, static_cast<BYTE>(r), static_cast<BYTE>(g), static_cast<BYTE>(b));
}

struct Style { gp::Color fill; gp::Color line; float w; };

void FillStroke(gp::Graphics& g, gp::GraphicsPath& path, const Style& st) {
    gp::SolidBrush br(st.fill);
    g.FillPath(&br, &path);
    if (st.w > 0) {
        gp::Pen pen(st.line, st.w);
        pen.SetLineJoin(gp::LineJoinRound);
        g.DrawPath(&pen, &path);
    }
}

void StarPath(gp::GraphicsPath& p, float cx, float cy, float ro, float ri, int n, float rot) {
    std::vector<gp::PointF> pts;
    for (int i = 0; i < n * 2; ++i) {
        const float a = rot + kPi * i / n;
        const float r = (i % 2 == 0) ? ro : ri;
        pts.emplace_back(cx + r * std::cos(a), cy + r * std::sin(a));
    }
    p.AddPolygon(pts.data(), static_cast<INT>(pts.size()));
}

void Draw(gp::Graphics& g, int index, float S) {
    const float u = S / 128.0f;   // design grid is 128 x 128
    const float lw = 5.0f * u;
    const gp::Color ink = Rgb(40, 40, 48);
    switch (index) {
        case 0: {  // Smiley
            gp::GraphicsPath face; face.AddEllipse(8 * u, 8 * u, 112 * u, 112 * u);
            FillStroke(g, face, {Rgb(255, 205, 40), ink, lw});
            gp::SolidBrush eye(ink);
            g.FillEllipse(&eye, 38 * u, 38 * u, 14 * u, 22 * u);
            g.FillEllipse(&eye, 76 * u, 38 * u, 14 * u, 22 * u);
            gp::Pen m(ink, 6 * u); m.SetStartCap(gp::LineCapRound); m.SetEndCap(gp::LineCapRound);
            g.DrawArc(&m, 32 * u, 40 * u, 64 * u, 56 * u, 25.0f, 130.0f);
            break;
        }
        case 1: {  // Heart
            gp::GraphicsPath h;
            h.AddBezier(gp::PointF(64 * u, 116 * u), gp::PointF(8 * u, 78 * u), gp::PointF(8 * u, 22 * u), gp::PointF(40 * u, 22 * u));
            h.AddBezier(gp::PointF(40 * u, 22 * u), gp::PointF(54 * u, 22 * u), gp::PointF(62 * u, 32 * u), gp::PointF(64 * u, 42 * u));
            h.AddBezier(gp::PointF(64 * u, 42 * u), gp::PointF(66 * u, 32 * u), gp::PointF(74 * u, 22 * u), gp::PointF(88 * u, 22 * u));
            h.AddBezier(gp::PointF(88 * u, 22 * u), gp::PointF(120 * u, 22 * u), gp::PointF(120 * u, 78 * u), gp::PointF(64 * u, 116 * u));
            h.CloseFigure();
            FillStroke(g, h, {Rgb(230, 50, 70), Rgb(150, 20, 40), lw});
            break;
        }
        case 2: {  // Star
            gp::GraphicsPath s; StarPath(s, 64 * u, 68 * u, 58 * u, 24 * u, 5, -kPi / 2);
            FillStroke(g, s, {Rgb(255, 200, 30), Rgb(190, 130, 0), lw});
            break;
        }
        case 3: {  // Check mark
            gp::GraphicsPath c; c.AddEllipse(8 * u, 8 * u, 112 * u, 112 * u);
            FillStroke(g, c, {Rgb(46, 170, 90), Rgb(20, 110, 55), lw});
            gp::Pen p(Rgb(255, 255, 255), 13 * u);
            p.SetStartCap(gp::LineCapRound); p.SetEndCap(gp::LineCapRound); p.SetLineJoin(gp::LineJoinRound);
            gp::PointF pts[3] = {gp::PointF(34 * u, 66 * u), gp::PointF(56 * u, 88 * u), gp::PointF(94 * u, 42 * u)};
            g.DrawLines(&p, pts, 3);
            break;
        }
        case 4: {  // Cross
            gp::GraphicsPath c; c.AddEllipse(8 * u, 8 * u, 112 * u, 112 * u);
            FillStroke(g, c, {Rgb(220, 55, 55), Rgb(140, 20, 20), lw});
            gp::Pen p(Rgb(255, 255, 255), 13 * u);
            p.SetStartCap(gp::LineCapRound); p.SetEndCap(gp::LineCapRound);
            g.DrawLine(&p, 40 * u, 40 * u, 88 * u, 88 * u);
            g.DrawLine(&p, 88 * u, 40 * u, 40 * u, 88 * u);
            break;
        }
        case 5: {  // Sun
            gp::Pen ray(Rgb(255, 170, 20), 7 * u);
            ray.SetStartCap(gp::LineCapRound); ray.SetEndCap(gp::LineCapRound);
            for (int i = 0; i < 12; ++i) {
                const float a = kPi * 2 * i / 12;
                g.DrawLine(&ray, 64 * u + 42 * u * std::cos(a), 64 * u + 42 * u * std::sin(a),
                           64 * u + 58 * u * std::cos(a), 64 * u + 58 * u * std::sin(a));
            }
            gp::GraphicsPath d; d.AddEllipse(28 * u, 28 * u, 72 * u, 72 * u);
            FillStroke(g, d, {Rgb(255, 214, 50), Rgb(220, 140, 0), lw});
            break;
        }
        case 6: {  // Moon (crescent)
            gp::GraphicsPath m; m.AddEllipse(14 * u, 8 * u, 104 * u, 112 * u);
            gp::GraphicsPath cut; cut.AddEllipse(44 * u, 2 * u, 90 * u, 100 * u);
            gp::Region r(&m); gp::Region rc(&cut); r.Exclude(&rc);
            gp::SolidBrush br(Rgb(250, 220, 110)); g.FillRegion(&br, &r);
            gp::Pen pen(Rgb(200, 150, 30), lw);
            g.DrawArc(&pen, 14 * u, 8 * u, 104 * u, 112 * u, 108.0f, 144.0f);
            break;
        }
        case 7: {  // Cloud
            gp::GraphicsPath c;
            c.AddEllipse(10 * u, 56 * u, 46 * u, 46 * u);
            c.AddEllipse(34 * u, 30 * u, 60 * u, 60 * u);
            c.AddEllipse(72 * u, 50 * u, 46 * u, 46 * u);
            c.AddRectangle(gp::RectF(32 * u, 62 * u, 62 * u, 40 * u));
            gp::SolidBrush br(Rgb(235, 245, 255)); g.FillPath(&br, &c);
            gp::Pen pen(Rgb(110, 150, 200), lw); pen.SetLineJoin(gp::LineJoinRound);
            g.DrawPath(&pen, &c);
            g.FillRectangle(&br, 36 * u, 64 * u, 56 * u, 36 * u);   // hide inner seams
            break;
        }
        case 8: {  // Lightning
            gp::GraphicsPath b;
            gp::PointF p[] = {gp::PointF(76 * u, 6 * u), gp::PointF(24 * u, 72 * u), gp::PointF(58 * u, 72 * u),
                              gp::PointF(46 * u, 122 * u), gp::PointF(104 * u, 52 * u), gp::PointF(68 * u, 52 * u)};
            b.AddPolygon(p, 6);
            FillStroke(g, b, {Rgb(255, 214, 40), Rgb(200, 130, 0), lw});
            break;
        }
        case 9: {  // Arrow
            gp::GraphicsPath a;
            gp::PointF p[] = {gp::PointF(8 * u, 48 * u), gp::PointF(70 * u, 48 * u), gp::PointF(70 * u, 20 * u),
                              gp::PointF(120 * u, 64 * u), gp::PointF(70 * u, 108 * u), gp::PointF(70 * u, 80 * u),
                              gp::PointF(8 * u, 80 * u)};
            a.AddPolygon(p, 7);
            FillStroke(g, a, {Rgb(60, 130, 230), Rgb(25, 70, 150), lw});
            break;
        }
        case 10: {  // Flower
            for (int i = 0; i < 6; ++i) {
                const float a = kPi * 2 * i / 6;
                gp::GraphicsPath pt;
                pt.AddEllipse(64 * u + 28 * u * std::cos(a) - 20 * u, 64 * u + 28 * u * std::sin(a) - 20 * u,
                              40 * u, 40 * u);
                FillStroke(g, pt, {Rgb(255, 130, 180), Rgb(200, 70, 120), 3.5f * u});
            }
            gp::GraphicsPath c; c.AddEllipse(46 * u, 46 * u, 36 * u, 36 * u);
            FillStroke(g, c, {Rgb(255, 205, 40), Rgb(200, 140, 0), 3.5f * u});
            break;
        }
        case 12: {  // Question mark
            gp::GraphicsPath c; c.AddEllipse(8 * u, 8 * u, 112 * u, 112 * u);
            FillStroke(g, c, {Rgb(70, 130, 230), Rgb(30, 70, 150), lw});
            gp::Pen p(Rgb(255, 255, 255), 12 * u);
            p.SetStartCap(gp::LineCapRound); p.SetEndCap(gp::LineCapRound);
            g.DrawArc(&p, 40 * u, 28 * u, 48 * u, 44 * u, 180.0f, 230.0f);
            g.DrawLine(&p, 82 * u, 64 * u, 64 * u, 74 * u);
            g.DrawLine(&p, 64 * u, 74 * u, 64 * u, 80 * u);
            gp::SolidBrush w(Rgb(255, 255, 255));
            g.FillEllipse(&w, 56 * u, 92 * u, 16 * u, 16 * u);
            break;
        }
        case 13: {  // Warning
            gp::GraphicsPath t;
            gp::PointF p[] = {gp::PointF(64 * u, 10 * u), gp::PointF(122 * u, 112 * u), gp::PointF(6 * u, 112 * u)};
            t.AddPolygon(p, 3);
            FillStroke(g, t, {Rgb(255, 205, 40), ink, lw});
            gp::Pen d(ink, 12 * u); d.SetStartCap(gp::LineCapRound); d.SetEndCap(gp::LineCapRound);
            g.DrawLine(&d, 64 * u, 44 * u, 64 * u, 76 * u);
            gp::SolidBrush b(ink); g.FillEllipse(&b, 56 * u, 86 * u, 16 * u, 16 * u);
            break;
        }
        case 14: {  // Music note
            gp::SolidBrush br(ink);
            g.FillEllipse(&br, 22 * u, 84 * u, 38 * u, 30 * u);
            g.FillEllipse(&br, 72 * u, 72 * u, 38 * u, 30 * u);
            gp::Pen s(ink, 8 * u);
            g.DrawLine(&s, 56 * u, 98 * u, 56 * u, 24 * u);
            g.DrawLine(&s, 106 * u, 86 * u, 106 * u, 12 * u);
            gp::PointF beam[] = {gp::PointF(52 * u, 20 * u), gp::PointF(110 * u, 8 * u), gp::PointF(110 * u, 30 * u), gp::PointF(52 * u, 42 * u)};
            g.FillPolygon(&br, beam, 4);
            break;
        }
        case 15: {  // Leaf
            gp::GraphicsPath l;
            l.AddBezier(gp::PointF(16 * u, 112 * u), gp::PointF(10 * u, 40 * u), gp::PointF(60 * u, 8 * u), gp::PointF(118 * u, 10 * u));
            l.AddBezier(gp::PointF(118 * u, 10 * u), gp::PointF(122 * u, 70 * u), gp::PointF(86 * u, 118 * u), gp::PointF(16 * u, 112 * u));
            l.CloseFigure();
            FillStroke(g, l, {Rgb(90, 190, 80), Rgb(35, 110, 40), lw});
            gp::Pen v(Rgb(35, 110, 40), 4 * u); v.SetStartCap(gp::LineCapRound); v.SetEndCap(gp::LineCapRound);
            g.DrawLine(&v, 16 * u, 112 * u, 92 * u, 36 * u);
            break;
        }
        default: {  // Speech bubble
            gp::GraphicsPath b;
            b.AddArc(6 * u, 12 * u, 36 * u, 36 * u, 180.0f, 90.0f);
            b.AddArc(86 * u, 12 * u, 36 * u, 36 * u, 270.0f, 90.0f);
            b.AddArc(86 * u, 62 * u, 36 * u, 36 * u, 0.0f, 90.0f);
            b.AddLine(46 * u, 98 * u, 26 * u, 122 * u);
            b.AddLine(26 * u, 122 * u, 30 * u, 98 * u);
            b.AddArc(6 * u, 62 * u, 36 * u, 36 * u, 90.0f, 90.0f);
            b.CloseFigure();
            FillStroke(g, b, {Rgb(255, 255, 255), ink, lw});
            gp::Pen d(ink, 5 * u); d.SetStartCap(gp::LineCapRound); d.SetEndCap(gp::LineCapRound);
            g.DrawLine(&d, 30 * u, 42 * u, 98 * u, 42 * u);
            g.DrawLine(&d, 30 * u, 62 * u, 80 * u, 62 * u);
            break;
        }
    }
}

}  // namespace

const wchar_t* StickerName(int index) {
    return (index >= 0 && index < kStickerCount) ? kNames[index] : L"";
}

std::unique_ptr<Image> RenderSticker(int index, int size) {
    if (index < 0 || index >= kStickerCount || size < 8) return nullptr;
    AaStartup();
    gp::Bitmap bmp(size, size, PixelFormat32bppARGB);
    {
        gp::Graphics g(&bmp);
        g.SetSmoothingMode(gp::SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(gp::PixelOffsetModeHalf);
        g.Clear(gp::Color(0, 0, 0, 0));
        Draw(g, index, static_cast<float>(size));
    }
    auto img = Image::Create(Size{size, size}, MakeColor(0, 0, 0, 0));
    gp::BitmapData bd{};
    const gp::Rect rc(0, 0, size, size);
    if (bmp.LockBits(&rc, gp::ImageLockModeRead, PixelFormat32bppARGB, &bd) != gp::Ok) return nullptr;
    for (int y = 0; y < size; ++y)
        std::memcpy(img->Bitmap() + static_cast<std::size_t>(y) * size,
                    static_cast<const BYTE*>(bd.Scan0) + static_cast<std::ptrdiff_t>(y) * bd.Stride,
                    static_cast<std::size_t>(size) * 4);
    bmp.UnlockBits(&bd);
    return img;
}

}  // namespace pr
