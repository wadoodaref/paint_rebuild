#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

#include "text_render.h"

namespace pr {
namespace {

struct Dib {
    std::vector<std::uint8_t> bytes;
    BITMAPINFOHEADER header{};
};

Dib MakeDib(const Image& image) {
    Dib dib;
    const std::size_t pixelBytes = static_cast<std::size_t>(image.width()) * image.height() * 4u;
    dib.bytes.resize(sizeof(BITMAPINFOHEADER) + pixelBytes);
    dib.header.biSize = sizeof(BITMAPINFOHEADER);
    dib.header.biWidth = image.width();
    dib.header.biHeight = image.height();  // positive => bottom-up
    dib.header.biPlanes = 1;
    dib.header.biBitCount = 32;
    dib.header.biCompression = BI_RGB;
    std::memcpy(dib.bytes.data(), &dib.header, sizeof(dib.header));
    std::uint8_t* rows = dib.bytes.data() + sizeof(BITMAPINFOHEADER);
    const std::size_t stride = static_cast<std::size_t>(image.width()) * 4u;
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            const Color c = image.GetPixel(Point{x, y});
            std::uint8_t* p = rows + static_cast<std::size_t>(image.height() - 1 - y) * stride +
                              static_cast<std::size_t>(x) * 4;
            p[0] = Blue(c);
            p[1] = Green(c);
            p[2] = Red(c);
            p[3] = Alpha(c);
        }
    }
    return dib;
}

// Text with an effect: the glyph coverage is rendered once (white on black), the effect layer is
// derived from it (dilated outline / offset shadow / blurred glow) and both are alpha-composited.
bool RenderEffectText(Image& image, const Point& at, const std::wstring& text, Color color,
                      const TextFormat& format, int fontHeightPx) {
    const int W = image.width(), H = image.height();
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = W;
    bi.bmiHeader.biHeight = -H;   // top-down
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    HDC screen = GetDC(nullptr);
    HDC memory = CreateCompatibleDC(screen);
    void* bits = nullptr;
    HBITMAP section = CreateDIBSection(memory, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!memory || !section || !bits) {
        if (section) DeleteObject(section);
        if (memory) DeleteDC(memory);
        ReleaseDC(nullptr, screen);
        return false;
    }
    std::memset(bits, 0, static_cast<std::size_t>(W) * H * 4u);
    const HGDIOBJ oldBitmapFx = SelectObject(memory, section);   // GDI draws into the DIB only when selected
    HFONT font = CreateFontW(fontHeightPx, 0, 0, 0, format.bold ? FW_BOLD : FW_NORMAL,
                             format.italic ? TRUE : FALSE, format.underline ? TRUE : FALSE,
                             format.strikeOut ? TRUE : FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS,
                             CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, FF_DONTCARE,
                             format.fontFamily.empty() ? L"Segoe UI" : format.fontFamily.c_str());
    const HGDIOBJ oldFont = SelectObject(memory, font);
    SetTextColor(memory, RGB(255, 255, 255));
    SetBkMode(memory, TRANSPARENT);
    RECT rect{at.x, at.y, W, std::min(H, at.y + fontHeightPx * 8)};
    UINT alignFlags = DT_LEFT;
    if (format.align == TextAlign::Center) alignFlags = DT_CENTER;
    else if (format.align == TextAlign::Right) alignFlags = DT_RIGHT;
    RECT measured = rect;
    DrawTextW(memory, text.c_str(), static_cast<int>(text.size()), &measured,
              alignFlags | DT_TOP | DT_NOPREFIX | DT_CALCRECT);
    DrawTextW(memory, text.c_str(), static_cast<int>(text.size()), &rect, alignFlags | DT_TOP | DT_NOPREFIX);
    SelectObject(memory, oldFont);
    DeleteObject(font);
    GdiFlush();
    SelectObject(memory, oldBitmapFx);

    const int pad = std::max(3, fontHeightPx / 4);
    const int x0 = std::max(0, std::min<int>(at.x, measured.left) - pad);
    const int y0 = std::max(0, at.y - pad);
    const int x1 = std::min(W, std::max<int>(measured.right, at.x + 1) + pad);
    const int y1 = std::min(H, std::max<int>(measured.bottom, at.y + 1) + pad);
    const int bw = x1 - x0, bh = y1 - y0;
    if (bw <= 0 || bh <= 0) {
        DeleteObject(section); DeleteDC(memory); ReleaseDC(nullptr, screen);
        return false;
    }
    const std::uint8_t* src = static_cast<const std::uint8_t*>(bits);
    std::vector<float> cover(static_cast<std::size_t>(bw) * bh);
    for (int y = 0; y < bh; ++y)
        for (int x = 0; x < bw; ++x)
            cover[static_cast<std::size_t>(y) * bw + x] =
                src[(static_cast<std::size_t>(y0 + y) * W + (x0 + x)) * 4 + 2] / 255.0f;   // R channel

    const auto at2 = [&](const std::vector<float>& v, int x, int y) {
        return (x < 0 || y < 0 || x >= bw || y >= bh) ? 0.0f : v[static_cast<std::size_t>(y) * bw + x];
    };
    std::vector<float> effect(cover.size(), 0.0f);
    switch (format.effect) {
        case TextFormat::Effect::Outline: {
            const int r = std::max(1, fontHeightPx / 14);
            for (int y = 0; y < bh; ++y)
                for (int x = 0; x < bw; ++x) {
                    float m = 0.0f;
                    for (int dy = -r; dy <= r; ++dy)
                        for (int dx = -r; dx <= r; ++dx)
                            if (dx * dx + dy * dy <= r * r + r) m = std::max(m, at2(cover, x + dx, y + dy));
                    effect[static_cast<std::size_t>(y) * bw + x] = m;
                }
            break;
        }
        case TextFormat::Effect::Shadow: {
            const int d = std::max(2, fontHeightPx / 9);
            for (int y = 0; y < bh; ++y)
                for (int x = 0; x < bw; ++x) {
                    float sum = 0.0f;   // offset + 3x3 soften
                    for (int dy = -1; dy <= 1; ++dy)
                        for (int dx = -1; dx <= 1; ++dx) sum += at2(cover, x - d + dx, y - d + dy);
                    effect[static_cast<std::size_t>(y) * bw + x] = sum / 9.0f * 0.8f;
                }
            break;
        }
        case TextFormat::Effect::Glow: {
            const int r = std::max(2, fontHeightPx / 6);
            std::vector<float> a(cover), b(cover.size());
            for (int pass = 0; pass < 2; ++pass) {   // two separable box blurs ~ soft falloff
                for (int y = 0; y < bh; ++y)
                    for (int x = 0; x < bw; ++x) {
                        float sum = 0.0f;
                        for (int k = -r; k <= r; ++k) sum += at2(a, x + k, y);
                        b[static_cast<std::size_t>(y) * bw + x] = sum / (2 * r + 1);
                    }
                for (int y = 0; y < bh; ++y)
                    for (int x = 0; x < bw; ++x) {
                        float sum = 0.0f;
                        for (int k = -r; k <= r; ++k) sum += at2(b, x, y + k);
                        a[static_cast<std::size_t>(y) * bw + x] = sum / (2 * r + 1);
                    }
            }
            for (std::size_t i = 0; i < effect.size(); ++i) effect[i] = std::min(1.0f, a[i] * 2.4f);
            break;
        }
        default: break;
    }

    const auto over = [&](int x, int y, Color c, float a) {
        if (a <= 0.003f) return;
        a = std::min(1.0f, a);
        const Color dst = image.GetPixel(Point{x, y});
        const auto mix = [a](std::uint8_t s, std::uint8_t d) {
            return static_cast<std::uint8_t>(std::lround(s * a + d * (1.0f - a)));
        };
        const std::uint8_t outA = static_cast<std::uint8_t>(std::max<int>(Alpha(dst), std::lround(a * 255.0f)));
        image.SetPixel(Point{x, y}, MakeColor(mix(Red(c), Red(dst)), mix(Green(c), Green(dst)), mix(Blue(c), Blue(dst)), outA));
    };
    if (format.opaqueBackground) {
        for (int y = 0; y < bh; ++y)
            for (int x = 0; x < bw; ++x)
                if (x0 + x >= measured.left && x0 + x < measured.right && y0 + y >= measured.top && y0 + y < measured.bottom)
                    over(x0 + x, y0 + y, format.background, 1.0f);
    }
    for (int y = 0; y < bh; ++y)
        for (int x = 0; x < bw; ++x) {
            const std::size_t i = static_cast<std::size_t>(y) * bw + x;
            over(x0 + x, y0 + y, format.effectColor, effect[i]);
            over(x0 + x, y0 + y, color, cover[i]);
        }
    DeleteObject(section);
    DeleteDC(memory);
    ReleaseDC(nullptr, screen);
    return true;
}

}  // namespace

bool RenderTextIntoImage(Image& image, const Point& at, const std::wstring& text,
                         Color color, const TextFormat& format) {
    if (text.empty() || image.width() <= 0 || image.height() <= 0) return false;
    if (at.x < 0 || at.y < 0 || at.x >= image.width() || at.y >= image.height()) return false;
    const int fontHeightPx = std::max(6, format.heightPx);
    if (format.effect != TextFormat::Effect::None)
        return RenderEffectText(image, at, text, color, format, fontHeightPx);

    Dib dib = MakeDib(image);
    HDC screen = GetDC(nullptr);
    HDC memory = CreateCompatibleDC(screen);
    void* bits = nullptr;
    HBITMAP section = CreateDIBSection(memory, reinterpret_cast<BITMAPINFO*>(&dib.header),
                                       DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!memory || !section || !bits) {
        if (section) DeleteObject(section);
        if (memory) DeleteDC(memory);
        ReleaseDC(nullptr, screen);
        return false;
    }
    const std::size_t pixelBytes = static_cast<std::size_t>(image.width()) * image.height() * 4u;
    std::memcpy(bits, dib.bytes.data() + sizeof(BITMAPINFOHEADER), pixelBytes);
    const HGDIOBJ oldBitmap = SelectObject(memory, section);   // GDI draws into the DIB only when selected

    HFONT font = CreateFontW(fontHeightPx, 0, 0, 0,
                             format.bold ? FW_BOLD : FW_NORMAL,
                             format.italic ? TRUE : FALSE,
                             format.underline ? TRUE : FALSE,
                             format.strikeOut ? TRUE : FALSE,
                             DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
                             ANTIALIASED_QUALITY, FF_DONTCARE,
                             format.fontFamily.empty() ? L"Segoe UI" : format.fontFamily.c_str());
    const HGDIOBJ oldFont = SelectObject(memory, font);
    SetTextColor(memory, RGB(Red(color), Green(color), Blue(color)));
    if (format.opaqueBackground) {
        SetBkMode(memory, OPAQUE);
        SetBkColor(memory, RGB(Red(format.background), Green(format.background),
                               Blue(format.background)));
    } else {
        SetBkMode(memory, TRANSPARENT);
    }
    // Text flows to the right edge of the canvas, matching the in-place box.
    RECT rect{at.x, at.y, image.width(),
              std::min(image.height(), at.y + fontHeightPx * 8)};
    UINT alignFlags = DT_LEFT;
    if (format.align == TextAlign::Center) alignFlags = DT_CENTER;
    else if (format.align == TextAlign::Right) alignFlags = DT_RIGHT;
    DrawTextW(memory, text.c_str(), static_cast<int>(text.size()), &rect,
              alignFlags | DT_TOP | DT_NOPREFIX);
    SelectObject(memory, oldFont);
    DeleteObject(font);
    GdiFlush();
    SelectObject(memory, oldBitmap);

    std::memcpy(dib.bytes.data() + sizeof(BITMAPINFOHEADER), bits, pixelBytes);
    const std::uint8_t* rows = dib.bytes.data() + sizeof(BITMAPINFOHEADER);
    const std::size_t stride = static_cast<std::size_t>(image.width()) * 4u;
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            const std::uint8_t* p = rows + static_cast<std::size_t>(image.height() - 1 - y) * stride +
                                    static_cast<std::size_t>(x) * 4;
            image.SetPixel(Point{x, y}, MakeColor(p[2], p[1], p[0], p[3]));
        }
    }
    DeleteObject(section);
    DeleteDC(memory);
    ReleaseDC(nullptr, screen);
    return true;
}

}  // namespace pr
