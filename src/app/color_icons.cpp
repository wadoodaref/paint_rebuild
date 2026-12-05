#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "color_icons.h"

#include <algorithm>
#include <cstring>
using std::min;
using std::max;
#include <objidl.h>
#include <gdiplus.h>

#include "aa_draw.h"

namespace pr {
namespace {

using Gdiplus::Graphics;
using Gdiplus::PointF;
using Gdiplus::RectF;

enum class Kind {
    None, Save, Undo, Redo, Cut, Copy, Paste,
    Crop, Rotate, Flip, Resize, Size, Palette, Invert, Zoom, Tolerance, Magic,
    Grid, Transparent, Ruler, Properties, Ribbon, StatusBar, FullScreen, Thumbnail, PrintPreview, FitWindow,
    Bold, Italic, Underline, Strike, FontColor, ShapeOutline, ShapeFill, ShapeNone,
    NewFile, OpenFile, FileLocation, NextFile, PrevFile, Wallpaper, PageSetup, RecentFile, ClearList, Exit, Aspect,
};

Kind KindOf(const char* file) {
    static const struct { const char* file; Kind kind; } kNames[] = {
        {"save.png", Kind::Save},
        {"ms_undo.png", Kind::Undo},          {"ms_undo_disabled.png", Kind::Undo},
        {"ms_redo.png", Kind::Redo},          {"ms_redo_disabled.png", Kind::Redo},
        {"office_cut.png", Kind::Cut},        {"office_copy.png", Kind::Copy},
        {"office_paste.png", Kind::Paste},
        {"crop.png", Kind::Crop},             {"ms_rotate.png", Kind::Rotate},
        {"ms_flip_h.png", Kind::Flip},        {"resize.png", Kind::Resize},
        {"ms_size.png", Kind::Size},          {"ms_palette.png", Kind::Palette},
        {"invert.png", Kind::Invert},         {"ms_zoom.png", Kind::Zoom},
        {"ppt_zoom.png", Kind::Zoom},         {"ms_tolerance.png", Kind::Tolerance},
        {"magic.png", Kind::Magic},           {"grid.png", Kind::Grid},
        {"transparent.png", Kind::Transparent}, {"ruler.png", Kind::Ruler},
        {"properties.png", Kind::Properties}, {"ribbon.png", Kind::Ribbon},
        {"statusbar.png", Kind::StatusBar},   {"fullscreen.png", Kind::FullScreen},
        {"thumbnail.png", Kind::Thumbnail},   {"printpreview.png", Kind::PrintPreview},
        {"fit_window.png", Kind::FitWindow},  {"office_bold.png", Kind::Bold},
        {"office_italic.png", Kind::Italic},  {"office_underline.png", Kind::Underline},
        {"office_strikethrough.png", Kind::Strike}, {"office_font_color.png", Kind::FontColor},
        {"shape_outline.png", Kind::ShapeOutline}, {"shape_fill.png", Kind::ShapeFill},
        {"shape_nofill.png", Kind::ShapeNone},
        // Drawn only (no bitmap): the entries of the File and Select panels.
        {"file_new.png", Kind::NewFile},      {"file_open.png", Kind::OpenFile},
        {"file_location.png", Kind::FileLocation}, {"file_next.png", Kind::NextFile},
        {"file_prev.png", Kind::PrevFile},    {"wallpaper.png", Kind::Wallpaper},
        {"page_setup.png", Kind::PageSetup},  {"recent_file.png", Kind::RecentFile},
        {"clear_list.png", Kind::ClearList},  {"exit.png", Kind::Exit},
        {"aspect.png", Kind::Aspect},
    };
    for (const auto& n : kNames)
        if (std::strcmp(n.file, file) == 0) return n.kind;
    return Kind::None;
}

// Draws on a 16 x 16 design grid; a disabled icon keeps its shape in pale grey.
struct Painter {
    Graphics& g;
    bool disabled;

    Gdiplus::Color Tone(COLORREF c) const {
        if (!disabled) return Gdiplus::Color(255, GetRValue(c), GetGValue(c), GetBValue(c));
        const int grey = (GetRValue(c) * 30 + GetGValue(c) * 59 + GetBValue(c) * 11) / 100;
        const BYTE v = static_cast<BYTE>(150 + grey * 90 / 255);
        return Gdiplus::Color(255, v, v, v);
    }
    void Box(float x, float y, float w, float h, COLORREF fill, COLORREF edge) const {
        Gdiplus::SolidBrush b(Tone(fill));
        Gdiplus::Pen p(Tone(edge), 1.0f);
        g.FillRectangle(&b, RectF(x, y, w, h));
        g.DrawRectangle(&p, RectF(x, y, w, h));
    }
    void Fill(const PointF* pts, int n, COLORREF fill, COLORREF edge) const {
        Gdiplus::SolidBrush b(Tone(fill));
        Gdiplus::Pen p(Tone(edge), 1.0f);
        p.SetLineJoin(Gdiplus::LineJoinRound);
        g.FillPolygon(&b, pts, n);
        g.DrawPolygon(&p, pts, n);
    }
    void Line(float x0, float y0, float x1, float y1, COLORREF c, float width) const {
        Gdiplus::Pen p(Tone(c), width);
        p.SetStartCap(Gdiplus::LineCapRound);
        p.SetEndCap(Gdiplus::LineCapRound);
        g.DrawLine(&p, x0, y0, x1, y1);
    }
    void Dot(float cx, float cy, float r, COLORREF c) const {
        Gdiplus::SolidBrush b(Tone(c));
        g.FillEllipse(&b, cx - r, cy - r, 2 * r, 2 * r);
    }
    void Solid(float x, float y, float w, float h, COLORREF c) const {
        Gdiplus::SolidBrush b(Tone(c));
        g.FillRectangle(&b, RectF(x, y, w, h));
    }
    // A letter centred in the grid, for the text-format buttons.
    void Letter(const wchar_t* text, int style, COLORREF c, float height, float cy) const {
        Gdiplus::FontFamily family(L"Segoe UI");
        Gdiplus::Font font(&family, height, style, Gdiplus::UnitPixel);
        Gdiplus::StringFormat format;
        format.SetAlignment(Gdiplus::StringAlignmentCenter);
        format.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        format.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap | Gdiplus::StringFormatFlagsNoClip);
        Gdiplus::SolidBrush b(Tone(c));
        g.DrawString(text, -1, &font, PointF(8.0f, cy), &format, &b);
    }
    void Ring(float cx, float cy, float r, COLORREF c, float width) const {
        Gdiplus::Pen p(Tone(c), width);
        g.DrawEllipse(&p, cx - r, cy - r, 2 * r, 2 * r);
    }
};

constexpr COLORREF kBlue = RGB(15, 108, 189), kDarkBlue = RGB(11, 75, 135), kPaleBlue = RGB(205, 228, 250);
constexpr COLORREF kWhite = RGB(255, 255, 255), kSteel = RGB(96, 94, 92), kRed = RGB(209, 52, 56);
constexpr COLORREF kBoard = RGB(232, 163, 61), kBoardEdge = RGB(161, 101, 20);
constexpr COLORREF kPurple = RGB(116, 77, 169), kGreen = RGB(16, 137, 62), kOrange = RGB(247, 99, 12);
constexpr COLORREF kYellow = RGB(255, 200, 40), kTeal = RGB(3, 131, 135), kPaleTeal = RGB(190, 235, 232);

void DrawSave(const Painter& p) {
    const PointF body[] = {{1.5f, 1.5f}, {12.0f, 1.5f}, {14.5f, 4.0f}, {14.5f, 14.5f}, {1.5f, 14.5f}};
    p.Fill(body, 5, kPurple, RGB(80, 50, 125));
    p.Box(4.5f, 1.8f, 6.5f, 4.0f, RGB(225, 215, 242), RGB(80, 50, 125));
    p.Box(8.5f, 2.6f, 1.2f, 2.4f, kPurple, kPurple);
    p.Box(3.8f, 8.5f, 8.4f, 6.0f, kWhite, RGB(80, 50, 125));
    p.Line(5.5f, 10.5f, 10.5f, 10.5f, kBlue, 1.0f);
    p.Line(5.5f, 12.5f, 10.5f, 12.5f, kBlue, 1.0f);
}

// A U-turn arrow pointing left; redo is the same drawing mirrored.
void DrawUndo(const Painter& p) {
    Gdiplus::Pen pen(p.Tone(kBlue), 2.2f);
    pen.SetEndCap(Gdiplus::LineCapRound);
    Gdiplus::GraphicsPath path;
    path.AddLine(4.0f, 6.0f, 9.5f, 6.0f);
    path.AddArc(5.5f, 6.0f, 8.0f, 7.5f, 270.0f, 180.0f);
    path.AddLine(9.5f, 13.5f, 6.0f, 13.5f);
    p.g.DrawPath(&pen, &path);
    const PointF head[] = {{1.2f, 6.0f}, {6.4f, 1.6f}, {6.4f, 10.4f}};
    p.Fill(head, 3, kBlue, kBlue);
}

void DrawCut(const Painter& p) {
    p.Line(4.2f, 1.5f, 10.6f, 10.6f, kSteel, 1.7f);
    p.Line(11.8f, 1.5f, 5.4f, 10.6f, kSteel, 1.7f);
    p.Ring(4.1f, 12.3f, 2.2f, kRed, 1.7f);
    p.Ring(11.9f, 12.3f, 2.2f, kRed, 1.7f);
}

void DrawCopy(const Painter& p) {
    p.Box(1.5f, 1.5f, 8.5f, 10.5f, kPaleBlue, kDarkBlue);
    p.Box(5.5f, 4.5f, 9.0f, 10.0f, kWhite, kDarkBlue);
    for (float y = 7.5f; y <= 11.5f; y += 2.0f) p.Line(7.8f, y, 12.2f, y, kBlue, 1.0f);
}

void DrawPaste(const Painter& p) {
    p.Box(1.5f, 2.5f, 10.5f, 12.0f, kBoard, kBoardEdge);
    p.Box(4.5f, 1.0f, 4.5f, 3.0f, RGB(210, 208, 206), kSteel);
    p.Box(6.5f, 6.5f, 8.0f, 8.5f, kWhite, kDarkBlue);
    for (float y = 9.0f; y <= 13.0f; y += 2.0f) p.Line(8.5f, y, 12.5f, y, kBlue, 1.0f);
}

void DrawCrop(const Painter& p) {
    p.Solid(5.0f, 5.0f, 6.0f, 6.0f, kPaleBlue);
    p.Line(4.2f, 1.2f, 4.2f, 11.8f, kOrange, 1.8f);
    p.Line(4.2f, 11.8f, 14.8f, 11.8f, kOrange, 1.8f);
    p.Line(1.2f, 4.2f, 11.8f, 4.2f, kBlue, 1.8f);
    p.Line(11.8f, 4.2f, 11.8f, 14.8f, kBlue, 1.8f);
}

void DrawRotate(const Painter& p) {
    Gdiplus::Pen pen(p.Tone(kGreen), 2.2f);
    pen.SetStartCap(Gdiplus::LineCapRound);
    p.g.DrawArc(&pen, 2.5f, 2.5f, 11.0f, 11.0f, 20.0f, 285.0f);
    const PointF head[] = {{14.9f, 7.4f}, {9.3f, 6.2f}, {13.6f, 1.8f}};
    p.Fill(head, 3, kGreen, kGreen);
}

void DrawFlip(const Painter& p) {
    const PointF left[] = {{1.2f, 13.5f}, {6.2f, 13.5f}, {6.2f, 3.0f}};
    const PointF right[] = {{14.8f, 13.5f}, {9.8f, 13.5f}, {9.8f, 3.0f}};
    p.Fill(left, 3, kTeal, kTeal);
    p.Fill(right, 3, kPaleTeal, kTeal);
    for (float y = 1.5f; y < 15.0f; y += 3.4f) p.Line(8.0f, y, 8.0f, y + 1.4f, kSteel, 1.0f);
}

void DrawResize(const Painter& p) {
    p.Box(1.5f, 1.5f, 13.0f, 13.0f, kPaleBlue, kBlue);
    p.Box(1.5f, 8.5f, 6.0f, 6.0f, kBlue, kDarkBlue);
    p.Line(8.0f, 8.0f, 11.8f, 4.2f, kOrange, 1.6f);
    p.Line(8.8f, 4.0f, 12.0f, 4.0f, kOrange, 1.6f);
    p.Line(12.0f, 4.0f, 12.0f, 7.2f, kOrange, 1.6f);
}

void DrawSize(const Painter& p) {
    p.Line(2.0f, 3.0f, 14.0f, 3.0f, kGreen, 1.2f);
    p.Line(2.2f, 7.4f, 13.8f, 7.4f, kBlue, 2.4f);
    p.Line(2.8f, 12.6f, 13.2f, 12.6f, kPurple, 4.0f);
}

void DrawPalette(const Painter& p) {
    Gdiplus::SolidBrush wood(p.Tone(RGB(240, 200, 140)));
    Gdiplus::Pen edge(p.Tone(kBoardEdge), 1.0f);
    p.g.FillEllipse(&wood, 1.0f, 1.5f, 14.0f, 13.0f);
    p.g.DrawEllipse(&edge, 1.0f, 1.5f, 14.0f, 13.0f);
    p.Dot(10.8f, 11.0f, 1.7f, kWhite);
    p.Dot(5.0f, 5.0f, 1.7f, kRed);
    p.Dot(9.8f, 4.6f, 1.7f, kYellow);
    p.Dot(12.2f, 7.8f, 1.5f, kGreen);
    p.Dot(4.2f, 9.4f, 1.7f, kBlue);
    p.Dot(6.8f, 12.0f, 1.4f, kPurple);
}

void DrawInvert(const Painter& p) {
    Gdiplus::SolidBrush a(p.Tone(kBlue)), b(p.Tone(kYellow));
    p.g.FillPie(&a, 1.5f, 1.5f, 13.0f, 13.0f, 135.0f, 180.0f);
    p.g.FillPie(&b, 1.5f, 1.5f, 13.0f, 13.0f, 315.0f, 180.0f);
    p.Ring(8.0f, 8.0f, 6.5f, kDarkBlue, 1.0f);
}

void DrawZoom(const Painter& p) {
    p.Line(9.8f, 9.8f, 14.0f, 14.0f, kBoardEdge, 2.6f);
    p.Dot(6.5f, 6.5f, 4.8f, kPaleBlue);
    p.Ring(6.5f, 6.5f, 4.8f, kBlue, 1.7f);
}

void DrawTolerance(const Painter& p) {
    p.Line(2.0f, 4.5f, 14.0f, 4.5f, kSteel, 1.2f);
    p.Line(2.0f, 11.5f, 14.0f, 11.5f, kSteel, 1.2f);
    p.Dot(10.0f, 4.5f, 2.6f, kBlue);
    p.Dot(5.5f, 11.5f, 2.6f, kOrange);
}

void DrawMagic(const Painter& p) {
    p.Line(2.2f, 13.8f, 9.0f, 7.0f, kPurple, 2.4f);
    const PointF star[] = {{11.2f, 1.0f}, {12.4f, 3.8f}, {15.2f, 5.0f}, {12.4f, 6.2f},
                           {11.2f, 9.0f}, {10.0f, 6.2f}, {7.2f, 5.0f}, {10.0f, 3.8f}};
    p.Fill(star, 8, kYellow, kBoardEdge);
    p.Dot(4.0f, 4.0f, 1.0f, kOrange);
    p.Dot(13.5f, 11.8f, 1.0f, kOrange);
}

void DrawGrid(const Painter& p) {
    p.Box(1.5f, 1.5f, 13.0f, 13.0f, kPaleBlue, kBlue);
    for (float v = 5.8f; v < 14.0f; v += 4.4f) {
        p.Line(v, 1.5f, v, 14.5f, kBlue, 1.0f);
        p.Line(1.5f, v, 14.5f, v, kBlue, 1.0f);
    }
}

void DrawTransparent(const Painter& p) {
    p.Box(1.5f, 1.5f, 13.0f, 13.0f, kWhite, kPurple);
    for (int y = 0; y < 4; ++y)
        for (int x = 0; x < 4; ++x)
            if ((x + y) % 2 == 0) p.Solid(2.0f + x * 3.0f, 2.0f + y * 3.0f, 3.0f, 3.0f, RGB(180, 160, 215));
}

void DrawRuler(const Painter& p) {
    p.Box(1.0f, 4.5f, 14.0f, 7.0f, kYellow, kBoardEdge);
    for (int i = 0; i < 6; ++i)
        p.Line(3.0f + i * 2.1f, 5.0f, 3.0f + i * 2.1f, (i % 2) ? 7.0f : 8.5f, kBoardEdge, 0.9f);
}

void DrawProperties(const Painter& p) {
    p.Box(2.5f, 1.5f, 11.0f, 13.0f, kWhite, kDarkBlue);
    p.Dot(8.0f, 8.0f, 4.2f, kBlue);
    p.Dot(8.0f, 5.8f, 0.9f, kWhite);
    p.Line(8.0f, 7.8f, 8.0f, 10.4f, kWhite, 1.4f);
}

void DrawWindow(const Painter& p) {
    p.Box(1.5f, 2.5f, 13.0f, 11.0f, kWhite, kDarkBlue);
}

void DrawRibbon(const Painter& p) {
    DrawWindow(p);
    p.Solid(2.0f, 3.0f, 12.0f, 3.5f, kBlue);
}

void DrawStatusBar(const Painter& p) {
    DrawWindow(p);
    p.Solid(2.0f, 10.0f, 12.0f, 3.0f, kGreen);
}

void DrawFullScreen(const Painter& p) {
    static const float corner[4][4] = {{2, 2, 1, 1}, {14, 2, -1, 1}, {2, 14, 1, -1}, {14, 14, -1, -1}};
    for (const auto& k : corner) {
        p.Line(k[0], k[1], k[0] + 4.0f * k[2], k[1], kBlue, 1.8f);
        p.Line(k[0], k[1], k[0], k[1] + 4.0f * k[3], kBlue, 1.8f);
    }
    p.Solid(5.5f, 5.5f, 5.0f, 5.0f, kOrange);
}

void DrawThumbnail(const Painter& p) {
    DrawWindow(p);
    p.Box(7.0f, 7.0f, 7.5f, 6.5f, kPaleBlue, kBlue);
    const PointF hill[] = {{7.8f, 13.0f}, {10.2f, 9.6f}, {13.8f, 13.0f}};
    p.Fill(hill, 3, kGreen, kGreen);
}

void DrawPrintPreview(const Painter& p) {
    p.Box(4.0f, 1.5f, 8.0f, 5.0f, kWhite, kDarkBlue);
    p.Box(1.5f, 5.5f, 13.0f, 6.0f, kBlue, kDarkBlue);
    p.Box(4.0f, 9.0f, 8.0f, 5.5f, kWhite, kDarkBlue);
    p.Line(5.8f, 11.0f, 10.2f, 11.0f, kSteel, 1.0f);
    p.Dot(12.4f, 7.4f, 0.9f, kYellow);
}

void DrawFitWindow(const Painter& p) {
    DrawWindow(p);
    p.Box(5.0f, 5.5f, 6.0f, 5.0f, RGB(190, 235, 200), kGreen);
    p.Line(2.8f, 3.8f, 4.4f, 5.0f, kGreen, 1.2f);
    p.Line(13.2f, 3.8f, 11.6f, 5.0f, kGreen, 1.2f);
    p.Line(2.8f, 12.2f, 4.4f, 11.0f, kGreen, 1.2f);
    p.Line(13.2f, 12.2f, 11.6f, 11.0f, kGreen, 1.2f);
}

void DrawShapeStyle(const Painter& p, Kind kind) {
    if (kind == Kind::ShapeFill) {
        p.Box(2.5f, 2.5f, 11.0f, 11.0f, kOrange, RGB(160, 60, 5));
    } else if (kind == Kind::ShapeOutline) {
        Gdiplus::Pen pen(p.Tone(kBlue), 2.4f);
        p.g.DrawRectangle(&pen, RectF(2.8f, 2.8f, 10.4f, 10.4f));
    } else {
        p.Box(2.5f, 2.5f, 11.0f, 11.0f, kWhite, kSteel);
        p.Line(3.2f, 12.8f, 12.8f, 3.2f, kRed, 1.6f);
    }
}

void DrawTextFormat(const Painter& p, Kind kind) {
    switch (kind) {
        case Kind::Bold: p.Letter(L"B", Gdiplus::FontStyleBold, kDarkBlue, 15.0f, 8.0f); break;
        case Kind::Italic: p.Letter(L"I", Gdiplus::FontStyleItalic | Gdiplus::FontStyleBold, kDarkBlue, 15.0f, 8.0f); break;
        case Kind::Underline:
            p.Letter(L"U", Gdiplus::FontStyleRegular, kDarkBlue, 14.0f, 6.8f);
            p.Line(3.5f, 14.5f, 12.5f, 14.5f, kBlue, 1.5f);
            break;
        case Kind::Strike:
            p.Letter(L"ab", Gdiplus::FontStyleRegular, kDarkBlue, 13.0f, 8.0f);
            p.Line(1.0f, 9.0f, 15.0f, 9.0f, kRed, 1.3f);
            break;
        default:
            p.Letter(L"A", Gdiplus::FontStyleBold, kDarkBlue, 13.0f, 6.0f);
            p.Solid(2.5f, 12.5f, 11.0f, 3.0f, kRed);
            break;
    }
}

void DrawPage(const Painter& p) {
    const PointF sheet[] = {{3.0f, 1.2f}, {9.8f, 1.2f}, {13.0f, 4.4f}, {13.0f, 14.8f}, {3.0f, 14.8f}};
    p.Fill(sheet, 5, kWhite, kDarkBlue);
    p.Line(9.8f, 1.6f, 9.8f, 4.4f, kDarkBlue, 1.0f);
    p.Line(9.8f, 4.4f, 12.6f, 4.4f, kDarkBlue, 1.0f);
}

void DrawFolder(const Painter& p) {
    const PointF back[] = {{1.2f, 2.8f}, {6.0f, 2.8f}, {7.6f, 4.6f}, {13.4f, 4.6f}, {13.4f, 13.8f}, {1.2f, 13.8f}};
    p.Fill(back, 6, kBoard, kBoardEdge);
    const PointF front[] = {{3.4f, 7.2f}, {15.2f, 7.2f}, {13.4f, 13.8f}, {1.2f, 13.8f}};
    p.Fill(front, 4, kYellow, kBoardEdge);
}

void DrawArrow(const Painter& p, float from, float to, float y, COLORREF c) {
    const float back = to > from ? -3.2f : 3.2f;
    p.Line(from, y, to, y, c, 1.8f);
    p.Line(to, y, to + back, y - 3.2f, c, 1.8f);
    p.Line(to, y, to + back, y + 3.2f, c, 1.8f);
}

void DrawPicture(const Painter& p, float x, float y, float w, float h) {
    p.Box(x, y, w, h, kPaleBlue, kDarkBlue);
    p.Dot(x + w * 0.72f, y + h * 0.30f, w * 0.11f, kYellow);
    const PointF hill[] = {{x + 0.6f, y + h - 0.6f}, {x + w * 0.40f, y + h * 0.42f}, {x + w * 0.80f, y + h - 0.6f}};
    p.Fill(hill, 3, kGreen, kGreen);
}

void DrawFileEntry(const Painter& p, Kind kind) {
    switch (kind) {
        case Kind::NewFile:
            DrawPage(p);
            p.Dot(11.4f, 11.6f, 3.8f, kGreen);
            p.Line(9.4f, 11.6f, 13.4f, 11.6f, kWhite, 1.4f);
            p.Line(11.4f, 9.6f, 11.4f, 13.6f, kWhite, 1.4f);
            break;
        case Kind::OpenFile: DrawFolder(p); break;
        case Kind::FileLocation:
            DrawFolder(p);
            p.Dot(10.6f, 10.2f, 2.8f, kPaleBlue);
            p.Ring(10.6f, 10.2f, 2.8f, kBlue, 1.3f);
            p.Line(12.6f, 12.2f, 14.8f, 14.6f, kDarkBlue, 1.8f);
            break;
        case Kind::NextFile:
        case Kind::PrevFile:
            DrawPage(p);
            if (kind == Kind::NextFile) DrawArrow(p, 4.6f, 11.4f, 10.0f, kBlue);
            else DrawArrow(p, 11.4f, 4.6f, 10.0f, kBlue);
            break;
        case Kind::Wallpaper:
            DrawPicture(p, 1.2f, 2.0f, 13.6f, 9.4f);
            p.Line(8.0f, 11.8f, 8.0f, 14.0f, kSteel, 1.8f);
            p.Line(5.0f, 14.4f, 11.0f, 14.4f, kSteel, 1.4f);
            break;
        case Kind::PageSetup:
            DrawPage(p);
            p.Line(5.0f, 6.6f, 11.0f, 6.6f, kOrange, 0.9f);
            p.Line(5.0f, 12.6f, 11.0f, 12.6f, kOrange, 0.9f);
            p.Line(5.0f, 6.6f, 5.0f, 12.6f, kOrange, 0.9f);
            p.Line(11.0f, 6.6f, 11.0f, 12.6f, kOrange, 0.9f);
            break;
        case Kind::RecentFile: DrawPicture(p, 2.0f, 3.0f, 12.0f, 10.0f); break;
        case Kind::ClearList:
            p.Line(1.6f, 3.4f, 9.0f, 3.4f, kSteel, 1.4f);
            p.Line(1.6f, 7.4f, 7.4f, 7.4f, kSteel, 1.4f);
            p.Line(1.6f, 11.4f, 6.4f, 11.4f, kSteel, 1.4f);
            p.Line(9.0f, 8.6f, 14.4f, 14.0f, kRed, 1.9f);
            p.Line(14.4f, 8.6f, 9.0f, 14.0f, kRed, 1.9f);
            break;
        case Kind::Exit:
            p.Box(2.0f, 1.5f, 7.6f, 13.0f, kPaleBlue, kDarkBlue);
            DrawArrow(p, 6.4f, 14.6f, 8.0f, kRed);
            break;
        default:   // Aspect: a frame with its width and height marked
            p.Box(1.5f, 3.5f, 13.0f, 9.0f, kWhite, kBlue);
            p.Line(4.0f, 10.2f, 4.0f, 6.0f, kOrange, 1.4f);
            p.Line(4.0f, 6.0f, 8.2f, 6.0f, kOrange, 1.4f);
            p.Line(12.0f, 6.0f, 12.0f, 10.2f, kGreen, 1.4f);
            p.Line(7.8f, 10.2f, 12.0f, 10.2f, kGreen, 1.4f);
            break;
    }
}

}  // namespace

bool DrawColorIcon(HDC hdc, const char* fileName, int x, int y, int size, bool disabled) {
    const Kind kind = fileName ? KindOf(fileName) : Kind::None;
    if (kind == Kind::None || size <= 0) return false;
    AaStartup();
    Graphics g(hdc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
    g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAlias);
    // Same visual size as the neighbouring trimmed bitmap icons: a small inset in the box.
    // The text-format buttons are low, so their letters get a larger inset.
    const bool textFormat = kind >= Kind::Bold && kind <= Kind::FontColor;
    const float fill = textFormat ? 0.66f : 0.86f;
    const float scale = size * fill / 16.0f;
    g.TranslateTransform(x + size * (1.0f - fill) / 2, y + size * (1.0f - fill) / 2);
    g.ScaleTransform(scale, scale);
    if (kind == Kind::Redo) {
        g.TranslateTransform(16.0f, 0.0f);
        g.ScaleTransform(-1.0f, 1.0f);
    }
    const Painter p{g, disabled};
    switch (kind) {
        case Kind::Save: DrawSave(p); break;
        case Kind::Undo:
        case Kind::Redo: DrawUndo(p); break;
        case Kind::Cut: DrawCut(p); break;
        case Kind::Copy: DrawCopy(p); break;
        case Kind::Paste: DrawPaste(p); break;
        case Kind::Crop: DrawCrop(p); break;
        case Kind::Rotate: DrawRotate(p); break;
        case Kind::Flip: DrawFlip(p); break;
        case Kind::Resize: DrawResize(p); break;
        case Kind::Size: DrawSize(p); break;
        case Kind::Palette: DrawPalette(p); break;
        case Kind::Invert: DrawInvert(p); break;
        case Kind::Zoom: DrawZoom(p); break;
        case Kind::Tolerance: DrawTolerance(p); break;
        case Kind::Magic: DrawMagic(p); break;
        case Kind::Grid: DrawGrid(p); break;
        case Kind::Transparent: DrawTransparent(p); break;
        case Kind::Ruler: DrawRuler(p); break;
        case Kind::Properties: DrawProperties(p); break;
        case Kind::Ribbon: DrawRibbon(p); break;
        case Kind::StatusBar: DrawStatusBar(p); break;
        case Kind::FullScreen: DrawFullScreen(p); break;
        case Kind::Thumbnail: DrawThumbnail(p); break;
        case Kind::PrintPreview: DrawPrintPreview(p); break;
        case Kind::FitWindow: DrawFitWindow(p); break;
        case Kind::Bold:
        case Kind::Italic:
        case Kind::Underline:
        case Kind::Strike:
        case Kind::FontColor: DrawTextFormat(p, kind); break;
        case Kind::ShapeOutline:
        case Kind::ShapeFill:
        case Kind::ShapeNone: DrawShapeStyle(p, kind); break;
        case Kind::NewFile: case Kind::OpenFile: case Kind::FileLocation: case Kind::NextFile:
        case Kind::PrevFile: case Kind::Wallpaper: case Kind::PageSetup: case Kind::RecentFile:
        case Kind::ClearList: case Kind::Exit: case Kind::Aspect: DrawFileEntry(p, kind); break;
        default: break;
    }
    return true;
}

}  // namespace pr
