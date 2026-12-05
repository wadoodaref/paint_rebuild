#ifndef NOMINMAX
#define NOMINMAX
#endif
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
    L"Question mark", L"Warning", L"Music note", L"Leaf",
    L"Eye", L"Mouth", L"Planet", L"Rocket", L"Rainbow", L"Umbrella",
    L"Snowflake", L"Butterfly", L"Fish", L"Car", L"House", L"Tree",
    L"Crown", L"Diamond", L"Balloon", L"Camera"};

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
        case 16: {  // Eye
            gp::GraphicsPath e;
            e.AddBezier(gp::PointF(10 * u, 64 * u), gp::PointF(34 * u, 26 * u), gp::PointF(94 * u, 26 * u), gp::PointF(118 * u, 64 * u));
            e.AddBezier(gp::PointF(118 * u, 64 * u), gp::PointF(94 * u, 102 * u), gp::PointF(34 * u, 102 * u), gp::PointF(10 * u, 64 * u));
            e.CloseFigure();
            FillStroke(g, e, {Rgb(255, 255, 255), ink, lw});
            gp::GraphicsPath iris; iris.AddEllipse(44 * u, 44 * u, 40 * u, 40 * u);
            FillStroke(g, iris, {Rgb(70, 150, 220), Rgb(20, 70, 130), 3.5f * u});
            gp::SolidBrush pupil(Rgb(20, 20, 25));
            g.FillEllipse(&pupil, 55 * u, 55 * u, 18 * u, 18 * u);
            gp::SolidBrush hi(Rgb(255, 255, 255));
            g.FillEllipse(&hi, 50 * u, 50 * u, 8 * u, 8 * u);
            break;
        }
        case 17: {  // Mouth (lips)
            gp::GraphicsPath lips;
            lips.AddBezier(gp::PointF(10 * u, 64 * u), gp::PointF(36 * u, 36 * u), gp::PointF(54 * u, 40 * u), gp::PointF(64 * u, 52 * u));
            lips.AddBezier(gp::PointF(64 * u, 52 * u), gp::PointF(74 * u, 40 * u), gp::PointF(92 * u, 36 * u), gp::PointF(118 * u, 64 * u));
            lips.AddBezier(gp::PointF(118 * u, 64 * u), gp::PointF(92 * u, 96 * u), gp::PointF(36 * u, 96 * u), gp::PointF(10 * u, 64 * u));
            lips.CloseFigure();
            FillStroke(g, lips, {Rgb(235, 90, 100), Rgb(150, 30, 45), lw});
            gp::Pen m(Rgb(150, 30, 45), 4 * u); m.SetStartCap(gp::LineCapRound); m.SetEndCap(gp::LineCapRound);
            g.DrawBezier(&m, gp::PointF(14 * u, 64 * u), gp::PointF(40 * u, 66 * u), gp::PointF(88 * u, 66 * u), gp::PointF(114 * u, 64 * u));
            break;
        }
        case 18: {  // Planet (Saturn + ring)
            gp::Pen ringBack(Rgb(200, 170, 90), 7 * u);
            g.DrawArc(&ringBack, 2 * u, 44 * u, 124 * u, 40 * u, 180.0f, 180.0f);   // back half of the ring
            gp::GraphicsPath p; p.AddEllipse(28 * u, 20 * u, 72 * u, 72 * u);
            FillStroke(g, p, {Rgb(235, 190, 110), Rgb(170, 120, 50), lw});
            gp::Pen band(Rgb(200, 140, 70), 5 * u);
            g.DrawArc(&band, 28 * u, 20 * u, 72 * u, 72 * u, 10.0f, 60.0f);
            g.DrawArc(&band, 28 * u, 20 * u, 72 * u, 72 * u, 110.0f, 60.0f);
            gp::Pen ringFront(Rgb(220, 190, 110), 7 * u);
            g.DrawArc(&ringFront, 2 * u, 44 * u, 124 * u, 40 * u, 0.0f, 180.0f);    // front half of the ring
            break;
        }
        case 19: {  // Rocket
            gp::GraphicsPath flame;
            gp::PointF fl[] = {gp::PointF(64 * u, 118 * u), gp::PointF(48 * u, 92 * u), gp::PointF(80 * u, 92 * u)};
            flame.AddPolygon(fl, 3);
            FillStroke(g, flame, {Rgb(255, 150, 40), Rgb(200, 90, 0), 3.5f * u});
            gp::GraphicsPath finL, finR;
            gp::PointF l[] = {gp::PointF(38 * u, 62 * u), gp::PointF(24 * u, 96 * u), gp::PointF(46 * u, 88 * u)};
            gp::PointF rr[] = {gp::PointF(90 * u, 62 * u), gp::PointF(104 * u, 96 * u), gp::PointF(82 * u, 88 * u)};
            finL.AddPolygon(l, 3); finR.AddPolygon(rr, 3);
            FillStroke(g, finL, {Rgb(220, 60, 60), Rgb(140, 20, 20), 3.5f * u});
            FillStroke(g, finR, {Rgb(220, 60, 60), Rgb(140, 20, 20), 3.5f * u});
            gp::GraphicsPath body;
            body.AddBezier(gp::PointF(40 * u, 92 * u), gp::PointF(40 * u, 44 * u), gp::PointF(52 * u, 14 * u), gp::PointF(64 * u, 8 * u));
            body.AddBezier(gp::PointF(64 * u, 8 * u), gp::PointF(76 * u, 14 * u), gp::PointF(88 * u, 44 * u), gp::PointF(88 * u, 92 * u));
            body.CloseFigure();
            FillStroke(g, body, {Rgb(235, 240, 245), Rgb(90, 110, 130), lw});
            gp::GraphicsPath win; win.AddEllipse(52 * u, 40 * u, 24 * u, 24 * u);
            FillStroke(g, win, {Rgb(120, 200, 240), Rgb(30, 90, 140), 3.5f * u});
            break;
        }
        case 20: {  // Rainbow
            const gp::Color bands[5] = {Rgb(230, 50, 60), Rgb(255, 150, 30), Rgb(255, 215, 40), Rgb(70, 180, 90), Rgb(70, 130, 230)};
            for (int i = 0; i < 5; ++i) {
                gp::Pen p(bands[i], 10 * u);
                const float d = (116 - i * 10) * u;
                g.DrawArc(&p, 64 * u - d / 2, 108 * u - d / 2, d, d, 180.0f, 180.0f);
            }
            gp::GraphicsPath c1, c2;
            c1.AddEllipse(14 * u, 88 * u, 26 * u, 26 * u); c2.AddEllipse(88 * u, 88 * u, 26 * u, 26 * u);
            gp::SolidBrush cw(Rgb(255, 255, 255));
            g.FillPath(&cw, &c1); g.FillPath(&cw, &c2);
            gp::Pen cp(Rgb(110, 150, 200), 3.5f * u);
            g.DrawPath(&cp, &c1); g.DrawPath(&cp, &c2);
            break;
        }
        case 21: {  // Umbrella
            gp::GraphicsPath canopy;
            canopy.AddArc(14 * u, 14 * u, 100 * u, 100 * u, 180.0f, 180.0f);
            for (int i = 0; i < 4; ++i)   // scalloped lower edge
                canopy.AddArc((14 + i * 25) * u, 56 * u, 25 * u, 16 * u, 0.0f, 180.0f);
            canopy.CloseFigure();
            FillStroke(g, canopy, {Rgb(230, 60, 90), Rgb(150, 20, 45), lw});
            gp::Pen stick(Rgb(90, 70, 60), 6 * u); stick.SetStartCap(gp::LineCapRound); stick.SetEndCap(gp::LineCapRound);
            g.DrawLine(&stick, 64 * u, 62 * u, 64 * u, 112 * u);
            g.DrawArc(&stick, 52 * u, 100 * u, 24 * u, 24 * u, 0.0f, 180.0f);   // J handle
            gp::Pen rib(Rgb(150, 20, 45), 3 * u);
            g.DrawLine(&rib, 64 * u, 16 * u, 26 * u, 60 * u);
            g.DrawLine(&rib, 64 * u, 16 * u, 102 * u, 60 * u);
            break;
        }
        case 22: {  // Snowflake
            gp::Pen arm(Rgb(120, 180, 240), 6 * u);
            arm.SetStartCap(gp::LineCapRound); arm.SetEndCap(gp::LineCapRound);
            gp::Pen twig(Rgb(120, 180, 240), 4 * u);
            twig.SetStartCap(gp::LineCapRound); twig.SetEndCap(gp::LineCapRound);
            for (int i = 0; i < 6; ++i) {
                const float a = kPi * i / 3;
                const float dx = std::cos(a), dy = std::sin(a);
                g.DrawLine(&arm, 64 * u - 50 * u * dx, 64 * u - 50 * u * dy, 64 * u + 50 * u * dx, 64 * u + 50 * u * dy);
                for (int s = -1; s <= 1; s += 2) {
                    const float bx = 64 * u + s * 30 * u * dx, by = 64 * u + s * 30 * u * dy;
                    const float a1 = a + 0.6f, a2 = a - 0.6f;
                    g.DrawLine(&twig, bx, by, bx + 14 * u * std::cos(a1), by + 14 * u * std::sin(a1));
                    g.DrawLine(&twig, bx, by, bx + 14 * u * std::cos(a2), by + 14 * u * std::sin(a2));
                }
            }
            gp::SolidBrush c(Rgb(120, 180, 240));
            g.FillEllipse(&c, 56 * u, 56 * u, 16 * u, 16 * u);
            break;
        }
        case 23: {  // Butterfly
            gp::GraphicsPath w1, w2, w3, w4;
            w1.AddEllipse(14 * u, 12 * u, 46 * u, 52 * u);
            w2.AddEllipse(68 * u, 12 * u, 46 * u, 52 * u);
            w3.AddEllipse(22 * u, 66 * u, 38 * u, 40 * u);
            w4.AddEllipse(68 * u, 66 * u, 38 * u, 40 * u);
            FillStroke(g, w1, {Rgb(180, 120, 230), Rgb(110, 50, 170), 3.5f * u});
            FillStroke(g, w2, {Rgb(180, 120, 230), Rgb(110, 50, 170), 3.5f * u});
            FillStroke(g, w3, {Rgb(255, 140, 190), Rgb(190, 60, 120), 3.5f * u});
            FillStroke(g, w4, {Rgb(255, 140, 190), Rgb(190, 60, 120), 3.5f * u});
            gp::SolidBrush body(Rgb(60, 45, 70));
            g.FillEllipse(&body, 57 * u, 34 * u, 14 * u, 62 * u);
            gp::Pen ant(Rgb(60, 45, 70), 4 * u); ant.SetStartCap(gp::LineCapRound); ant.SetEndCap(gp::LineCapRound);
            g.DrawLine(&ant, 60 * u, 36 * u, 44 * u, 14 * u);
            g.DrawLine(&ant, 68 * u, 36 * u, 84 * u, 14 * u);
            gp::SolidBrush dot(Rgb(255, 215, 40));
            g.FillEllipse(&dot, 28 * u, 30 * u, 12 * u, 12 * u);
            g.FillEllipse(&dot, 88 * u, 30 * u, 12 * u, 12 * u);
            break;
        }
        case 24: {  // Fish
            gp::GraphicsPath tail;
            gp::PointF t[] = {gp::PointF(88 * u, 64 * u), gp::PointF(118 * u, 36 * u), gp::PointF(118 * u, 92 * u)};
            tail.AddPolygon(t, 3);
            FillStroke(g, tail, {Rgb(255, 150, 50), Rgb(190, 90, 0), lw});
            gp::GraphicsPath body;
            body.AddEllipse(10 * u, 34 * u, 86 * u, 60 * u);
            FillStroke(g, body, {Rgb(255, 170, 60), Rgb(190, 90, 0), lw});
            gp::GraphicsPath fin;
            gp::PointF f[] = {gp::PointF(52 * u, 40 * u), gp::PointF(66 * u, 20 * u), gp::PointF(74 * u, 42 * u)};
            fin.AddPolygon(f, 3);
            FillStroke(g, fin, {Rgb(255, 150, 50), Rgb(190, 90, 0), 3.5f * u});
            gp::SolidBrush eye(ink);
            g.FillEllipse(&eye, 28 * u, 54 * u, 10 * u, 10 * u);
            gp::Pen gill(Rgb(190, 90, 0), 3.5f * u);
            g.DrawArc(&gill, 40 * u, 44 * u, 22 * u, 40 * u, 270.0f, 180.0f);
            break;
        }
        case 25: {  // Car
            gp::GraphicsPath cabin;
            gp::PointF cb[] = {gp::PointF(38 * u, 62 * u), gp::PointF(46 * u, 34 * u), gp::PointF(82 * u, 34 * u), gp::PointF(92 * u, 62 * u)};
            cabin.AddPolygon(cb, 4);
            FillStroke(g, cabin, {Rgb(70, 160, 230), Rgb(20, 80, 150), lw});
            gp::GraphicsPath body;
            body.AddRectangle(gp::RectF(12 * u, 58 * u, 104 * u, 34 * u));
            FillStroke(g, body, {Rgb(230, 60, 60), Rgb(150, 20, 20), lw});
            gp::GraphicsPath w1, w2;
            w1.AddEllipse(28 * u, 84 * u, 24 * u, 24 * u);
            w2.AddEllipse(76 * u, 84 * u, 24 * u, 24 * u);
            FillStroke(g, w1, {Rgb(40, 40, 48), ink, 3.5f * u});
            FillStroke(g, w2, {Rgb(40, 40, 48), ink, 3.5f * u});
            gp::SolidBrush hub(Rgb(200, 200, 205));
            g.FillEllipse(&hub, 35 * u, 91 * u, 10 * u, 10 * u);
            g.FillEllipse(&hub, 83 * u, 91 * u, 10 * u, 10 * u);
            gp::SolidBrush light(Rgb(255, 240, 150));
            g.FillEllipse(&light, 106 * u, 66 * u, 10 * u, 10 * u);
            break;
        }
        case 26: {  // House
            gp::GraphicsPath roof;
            gp::PointF r[] = {gp::PointF(64 * u, 8 * u), gp::PointF(120 * u, 58 * u), gp::PointF(8 * u, 58 * u)};
            roof.AddPolygon(r, 3);
            FillStroke(g, roof, {Rgb(200, 70, 60), Rgb(130, 30, 25), lw});
            gp::GraphicsPath walls;
            walls.AddRectangle(gp::RectF(22 * u, 54 * u, 84 * u, 62 * u));
            FillStroke(g, walls, {Rgb(250, 225, 170), Rgb(180, 130, 60), lw});
            gp::GraphicsPath door;
            door.AddRectangle(gp::RectF(54 * u, 80 * u, 20 * u, 36 * u));
            FillStroke(g, door, {Rgb(140, 90, 50), Rgb(80, 45, 20), 3.5f * u});
            gp::GraphicsPath win;
            win.AddRectangle(gp::RectF(30 * u, 66 * u, 16 * u, 16 * u));
            FillStroke(g, win, {Rgb(150, 210, 240), Rgb(40, 110, 150), 3.5f * u});
            break;
        }
        case 27: {  // Tree
            gp::GraphicsPath trunk;
            trunk.AddRectangle(gp::RectF(56 * u, 88 * u, 16 * u, 28 * u));
            FillStroke(g, trunk, {Rgb(140, 95, 55), Rgb(85, 50, 20), 3.5f * u});
            gp::GraphicsPath c1, c2, c3;
            c1.AddEllipse(44 * u, 66 * u, 40 * u, 40 * u);
            c2.AddEllipse(34 * u, 42 * u, 60 * u, 44 * u);
            c3.AddEllipse(44 * u, 14 * u, 40 * u, 40 * u);
            FillStroke(g, c1, {Rgb(60, 170, 80), Rgb(25, 105, 40), 3.5f * u});
            FillStroke(g, c2, {Rgb(70, 185, 90), Rgb(25, 105, 40), 3.5f * u});
            FillStroke(g, c3, {Rgb(80, 200, 100), Rgb(25, 105, 40), 3.5f * u});
            break;
        }
        case 28: {  // Crown
            gp::GraphicsPath c;
            gp::PointF p[] = {gp::PointF(14 * u, 104 * u), gp::PointF(14 * u, 44 * u), gp::PointF(38 * u, 66 * u),
                              gp::PointF(64 * u, 18 * u), gp::PointF(90 * u, 66 * u), gp::PointF(114 * u, 44 * u),
                              gp::PointF(114 * u, 104 * u)};
            c.AddPolygon(p, 7);
            FillStroke(g, c, {Rgb(255, 205, 40), Rgb(190, 130, 0), lw});
            gp::SolidBrush j1(Rgb(230, 50, 70)), j2(Rgb(70, 130, 230)), j3(Rgb(90, 190, 90));
            g.FillEllipse(&j1, 58 * u, 52 * u, 12 * u, 12 * u);
            g.FillEllipse(&j2, 26 * u, 72 * u, 10 * u, 10 * u);
            g.FillEllipse(&j3, 92 * u, 72 * u, 10 * u, 10 * u);
            gp::Pen band(Rgb(190, 130, 0), 4 * u);
            g.DrawLine(&band, 14 * u, 92 * u, 114 * u, 92 * u);
            break;
        }
        case 29: {  // Diamond
            gp::GraphicsPath d;
            gp::PointF p[] = {gp::PointF(34 * u, 18 * u), gp::PointF(94 * u, 18 * u), gp::PointF(118 * u, 48 * u),
                              gp::PointF(64 * u, 116 * u), gp::PointF(10 * u, 48 * u)};
            d.AddPolygon(p, 5);
            FillStroke(g, d, {Rgb(150, 220, 245), Rgb(40, 120, 160), lw});
            gp::Pen facet(Rgb(40, 120, 160), 3.5f * u);
            g.DrawLine(&facet, 34 * u, 18 * u, 46 * u, 48 * u);
            g.DrawLine(&facet, 94 * u, 18 * u, 82 * u, 48 * u);
            g.DrawLine(&facet, 10 * u, 48 * u, 118 * u, 48 * u);
            g.DrawLine(&facet, 46 * u, 48 * u, 64 * u, 116 * u);
            g.DrawLine(&facet, 82 * u, 48 * u, 64 * u, 116 * u);
            gp::SolidBrush hi(Rgb(255, 255, 255));
            g.FillEllipse(&hi, 40 * u, 28 * u, 12 * u, 8 * u);
            break;
        }
        case 30: {  // Balloon
            gp::GraphicsPath b; b.AddEllipse(30 * u, 8 * u, 68 * u, 80 * u);
            FillStroke(g, b, {Rgb(235, 70, 120), Rgb(160, 25, 65), lw});
            gp::GraphicsPath knot;
            gp::PointF k[] = {gp::PointF(58 * u, 86 * u), gp::PointF(70 * u, 86 * u), gp::PointF(64 * u, 98 * u)};
            knot.AddPolygon(k, 3);
            FillStroke(g, knot, {Rgb(235, 70, 120), Rgb(160, 25, 65), 3.5f * u});
            gp::Pen s(Rgb(120, 120, 130), 4 * u); s.SetStartCap(gp::LineCapRound); s.SetEndCap(gp::LineCapRound);
            g.DrawBezier(&s, gp::PointF(64 * u, 98 * u), gp::PointF(52 * u, 108 * u), gp::PointF(76 * u, 114 * u), gp::PointF(64 * u, 124 * u));
            gp::SolidBrush hi(Rgb(255, 255, 255));
            g.FillEllipse(&hi, 42 * u, 22 * u, 12 * u, 18 * u);
            break;
        }
        case 31: {  // Camera
            gp::GraphicsPath body;
            body.AddRectangle(gp::RectF(10 * u, 38 * u, 108 * u, 70 * u));
            FillStroke(g, body, {Rgb(70, 75, 85), Rgb(25, 25, 30), lw});
            gp::GraphicsPath top;
            top.AddRectangle(gp::RectF(44 * u, 24 * u, 40 * u, 16 * u));
            FillStroke(g, top, {Rgb(70, 75, 85), Rgb(25, 25, 30), 3.5f * u});
            gp::SolidBrush btn(Rgb(220, 60, 60));
            g.FillEllipse(&btn, 92 * u, 26 * u, 12 * u, 12 * u);
            gp::GraphicsPath lens; lens.AddEllipse(44 * u, 52 * u, 40 * u, 40 * u);
            FillStroke(g, lens, {Rgb(40, 45, 55), Rgb(15, 15, 20), 3.5f * u});
            gp::GraphicsPath glass; glass.AddEllipse(54 * u, 62 * u, 20 * u, 20 * u);
            FillStroke(g, glass, {Rgb(90, 170, 230), Rgb(30, 90, 140), 3.5f * u});
            gp::SolidBrush hi(Rgb(255, 255, 255));
            g.FillEllipse(&hi, 58 * u, 66 * u, 6 * u, 6 * u);
            gp::SolidBrush flash(Rgb(255, 240, 150));
            g.FillEllipse(&flash, 20 * u, 50 * u, 12 * u, 12 * u);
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

std::unique_ptr<Image> RenderSticker(int index, int size, double opacity) {
    if (index < 0 || index >= kStickerCount || size < 8) return nullptr;
    opacity = std::max(0.0, std::min(1.0, opacity));   // clamp: outside [0, 1] behaves like the nearest end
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
    if (opacity < 1.0) {   // scale the alpha channel; RGB stays straight (unpremultiplied) alpha
        const std::size_t n = static_cast<std::size_t>(size) * size;
        std::uint32_t* px = img->Bitmap();
        for (std::size_t i = 0; i < n; ++i) {
            const std::uint32_t a = static_cast<std::uint32_t>((px[i] >> 24) * opacity + 0.5);
            px[i] = (px[i] & 0x00FFFFFFu) | (a << 24);
        }
    }
    return img;
}

}  // namespace pr
