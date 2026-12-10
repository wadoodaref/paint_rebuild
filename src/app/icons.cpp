#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <cstring>
#include <memory>
#include <string>
#include <unordered_map>

#include "../core/codec.h"
#include "aa_draw.h"
#include "color_icons.h"
#include "icons.h"

#ifdef _MSC_VER
#pragma comment(lib, "msimg32.lib")
#endif

namespace pr {
namespace {

std::wstring AssetDirectory() {
    wchar_t path[MAX_PATH] = {};
    const DWORD length = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (length == 0 || length >= MAX_PATH) return std::wstring();
    std::wstring exe(path);
    const std::size_t slash = exe.find_last_of(L"\\/");
    if (slash == std::wstring::npos) return std::wstring();
    const std::wstring exeDir = exe.substr(0, slash);
    const std::wstring local = exeDir + L"\\assets\\icons";
    if (GetFileAttributesW(local.c_str()) != INVALID_FILE_ATTRIBUTES) return local;
    // Running from build\ (the canonical run.ps1 path) keeps assets at the
    // repository root. Fall back one directory up so icons still load.
    const std::size_t parent = exeDir.find_last_of(L"\\/");
    if (parent != std::wstring::npos) {
        const std::wstring above = exeDir.substr(0, parent) + L"\\assets\\icons";
        if (GetFileAttributesW(above.c_str()) != INVALID_FILE_ATTRIBUTES) return above;
    }
    return local;
}

void PremultiplyAlpha(Image& img) {
    uint8_t* p = reinterpret_cast<uint8_t*>(img.Bitmap());
    const std::size_t n = static_cast<std::size_t>(img.width()) * img.height();
    for (std::size_t i = 0; i < n; ++i, p += 4) {
        const uint8_t a = p[3];
        if (a == 255) continue;
        if (a == 0) { p[0] = p[1] = p[2] = 0; continue; }
        p[0] = static_cast<uint8_t>((p[0] * a + 127) / 255);
        p[1] = static_cast<uint8_t>((p[1] * a + 127) / 255);
        p[2] = static_cast<uint8_t>((p[2] * a + 127) / 255);
    }
}

}  // namespace

Image* GetIcon(const char* fileName) {
    if (!fileName) return nullptr;
    static std::unordered_map<std::string, std::unique_ptr<Image>> cache;
    static std::wstring directory = AssetDirectory();
    auto it = cache.find(fileName);
    if (it != cache.end()) return it->second.get();
    if (directory.empty()) { cache[fileName] = nullptr; return nullptr; }
    std::wstring path = directory + L"\\";
    for (const char* c = fileName; *c; ++c) path.push_back(static_cast<wchar_t>(*c));
    std::unique_ptr<Image> img = LoadImageWic(path);
    if (img) PremultiplyAlpha(*img);
    Image* raw = img.get();
    cache[fileName] = std::move(img);
    return raw;
}

Image* GetIconAtSize(const char* fileName, int size) {
    if (!fileName) return nullptr;
    std::string name(fileName);
    const std::size_t dot = name.rfind('.');
    if (dot != std::string::npos) name = name.substr(0, dot);
    const std::string sized = name + "_" + std::to_string(size) + ".png";
    if (Image* img = GetIcon(sized.c_str())) return img;
    return GetIcon(fileName);
}

Image* GetToolIcon(int index) {
    if (index < 0 || index >= 18) return nullptr;
    return GetIcon(kToolIconFiles[index]);
}

void DrawToolIcon(HDC hdc, const Image& icon, int x, int y, int size) {
    if (icon.width() <= 0 || icon.height() <= 0) return;
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = icon.width();
    info.bmiHeader.biHeight = -icon.height();  // top-down
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    HDC mem = CreateCompatibleDC(hdc);
    void* bits = nullptr;
    HBITMAP dib = CreateDIBSection(mem, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!dib || !bits) { if (dib) DeleteObject(dib); DeleteDC(mem); return; }
    const std::size_t bytes = static_cast<std::size_t>(icon.width()) * icon.height() * 4;
    std::memcpy(bits, icon.Bitmap(), bytes);
    HGDIOBJ old = SelectObject(mem, dib);
    BLENDFUNCTION bf{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    AlphaBlend(hdc, x, y, size, size, mem, 0, 0, icon.width(), icon.height(), bf);
    SelectObject(mem, old);
    DeleteObject(dib);
    DeleteDC(mem);
}

namespace {

bool g_iconDisabled = false;

// Layers is a font glyph in Paint (Segoe Fluent Icons), not SVG art: draw the real glyph as text
// so it is vector-sharp at any size.
struct GlyphIcon { const char* file; wchar_t glyph; };
const GlyphIcon kGlyphIcons[] = {{"layers_glyph.png", 0xE81E}, {"history_glyph.png", 0xE81C},
                               {"hand_glyph.png", 0xE759},    // Windows' pan icon
                               {"autofix_glyph.png", 0xE706}, {"levels_glyph.png", 0xE9D9}, {"hue_glyph.png", 0xE790}, {"curves_glyph.png", 0xE9D2}, {"sharpen_glyph.png", 0xE890}, {"border_glyph.png", 0xE739}, {"denoise_glyph.png", 0xE9F9},
                               {"straighten_glyph.png", 0xE7AD}, {"page_glyph.png", 0xE7C3},
                               {"apply_glyph.png", 0xE73E}, {"cancel_glyph.png", 0xE711}};

const GlyphIcon* FindGlyph(const char* fileName) {
    for (const GlyphIcon& g : kGlyphIcons)
        if (std::strcmp(g.file, fileName) == 0) return &g;
    return nullptr;
}

HFONT GlyphFont(int px) {
    static std::unordered_map<int, HFONT> fonts;
    auto it = fonts.find(px);
    if (it != fonts.end()) return it->second;
    HFONT f = nullptr;
    for (const wchar_t* face : {L"Segoe Fluent Icons", L"Segoe MDL2 Assets"}) {
        f = CreateFontW(-px, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS,
                        CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_DONTCARE, face);
        if (!f) continue;
        HDC dc = GetDC(nullptr);
        HGDIOBJ old = SelectObject(dc, f);
        wchar_t got[64] = {};
        GetTextFaceW(dc, 64, got);
        SelectObject(dc, old);
        ReleaseDC(nullptr, dc);
        if (_wcsicmp(got, face) == 0) break;
        DeleteObject(f);
        f = nullptr;
    }
    fonts[px] = f;
    return f;
}

bool DrawGlyphIcon(HDC hdc, const GlyphIcon& gi, int x, int y, int size) {
    HFONT f = GlyphFont(size);
    if (!f) return false;
    HGDIOBJ old = SelectObject(hdc, f);
    SetBkMode(hdc, TRANSPARENT);
    // Paint 11's accent blue, like its other coloured icons.
    SetTextColor(hdc, g_iconDisabled ? RGB(150, 150, 150) : RGB(0, 95, 183));
    RECT r{x, y, x + size, y + size};
    wchar_t ch[2] = {gi.glyph, 0};
    DrawTextW(hdc, ch, 1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(hdc, old);
    return true;
}

// Smallest shipped render that is at least `px` wide (so we only ever scale DOWN, which
// keeps vector art crisp); the largest one when nothing is big enough.
Image* BestIcon(const char* fileName, int px) {
    std::string stem(fileName);
    const std::size_t dot = stem.rfind('.');
    if (dot != std::string::npos) stem = stem.substr(0, dot);
    static const int kSizes[] = {16, 18, 20, 24, 32, 40, 48, 64};
    Image* largest = nullptr;
    for (int sz : kSizes) {
        Image* img = GetIcon((stem + "_" + std::to_string(sz) + ".png").c_str());
        if (!img) continue;
        largest = img;
        if (sz >= px) return img;
    }
    Image* base = GetIcon(fileName);
    if (base && (!largest || base->width() >= largest->width())) return base;
    return largest ? largest : base;
}

// The shape gallery's outline icons are black line art; they are drawn in the accent blue.
bool IsGalleryShape(const char* file) {
    static const char* const kShapes[] = {
        "line.png", "curve.png", "oval.png", "rectangle.png", "rounded_rect.png", "polygon.png",
        "triangle.png", "right_triangle.png", "diamond.png", "pentagon.png", "hexagon.png",
        "right_arrow.png", "left_arrow.png", "up_arrow.png", "down_arrow.png", "four_point_star.png",
        "five_point_star.png", "six_point_star.png", "rounded_rect_callout.png", "oval_callout.png",
        "cloud_callout.png", "heart.png", "lightning.png"};
    for (const char* s : kShapes)
        if (std::strcmp(s, file) == 0) return true;
    return false;
}

// Premultiplied copy of `source` with every pixel repainted in RGB(0, 95, 183), made once.
const Image& Tinted(const Image& source) {
    static std::unordered_map<const Image*, std::unique_ptr<Image>> cache;
    std::unique_ptr<Image>& slot = cache[&source];
    if (!slot) {
        slot = std::make_unique<Image>(source);
        auto* px = reinterpret_cast<std::uint8_t*>(slot->Bitmap());
        const std::size_t n = static_cast<std::size_t>(slot->width()) * slot->height();
        for (std::size_t i = 0; i < n; ++i, px += 4) {
            const int a = std::min(255, px[3] * 3 / 2);   // thin strokes: a little more weight
            px[0] = static_cast<std::uint8_t>(183 * a / 255);
            px[1] = static_cast<std::uint8_t>(95 * a / 255);
            px[2] = 0;
            px[3] = static_cast<std::uint8_t>(a);
        }
    }
    return *slot;
}

}  // namespace

void SetIconDisabled(bool disabled) { g_iconDisabled = disabled; }

void DrawIconAtSize(HDC hdc, const char* fileName, int x, int y, int size) {
    if (!fileName || size <= 0) return;
    const bool greyed = g_iconDisabled || std::strstr(fileName, "_disabled") != nullptr;
    if (DrawColorIcon(hdc, fileName, x, y, size, greyed)) return;
    if (const GlyphIcon* gi = FindGlyph(fileName)) { if (DrawGlyphIcon(hdc, *gi, x, y, size)) return; }
    // Never draw a glyph larger than its source: the base PNG is the source's own
    // size (12-24 px for the Paint SVG set). Only the drawn size is capped (and
    // centred in the slot); the icon picture itself is unchanged.
    const Image* base = GetIcon(fileName);
    int target = size;
    if (base && base->width() > 0 && base->height() == base->width())
        target = std::min(size, base->width());
    const Image* img = BestIcon(fileName, target);
    if (!img) return;
    if (IsGalleryShape(fileName)) img = &Tinted(*img);
    const int ox = x + (size - target) / 2;
    const int oy = y + (size - target) / 2;
    AaDrawBitmap(hdc, img->Bitmap(), img->width(), img->height(), 0, 0, img->width(), img->height(),
                 ox, oy, target, target);
}

void DrawIconFilled(HDC hdc, const char* fileName, int x, int y, int size) {
    if (!fileName || size <= 0) return;
    const bool greyed = g_iconDisabled || std::strstr(fileName, "_disabled") != nullptr;
    if (DrawColorIcon(hdc, fileName, x, y, size, greyed)) return;
    if (const GlyphIcon* gi = FindGlyph(fileName)) { if (DrawGlyphIcon(hdc, *gi, x, y, size)) return; }
    Image* img = BestIcon(fileName, size);
    if (!img) return;
    const int w = img->width(), h = img->height();
    const std::uint32_t* px = img->Bitmap();
    int l = w, t = h, r = 0, b = 0;
    for (int yy = 0; yy < h; ++yy)
        for (int xx = 0; xx < w; ++xx)
            if ((px[static_cast<std::size_t>(yy) * w + xx] >> 24) > 8) {
                l = std::min(l, xx); r = std::max(r, xx + 1);
                t = std::min(t, yy); b = std::max(b, yy + 1);
            }
    if (r <= l || b <= t) { DrawIconAtSize(hdc, fileName, x, y, size); return; }
    const int cw = r - l, ch = b - t;
    const int side = std::max(cw, ch);
    const int dw = std::max(1, cw * size / side), dh = std::max(1, ch * size / side);
    AaDrawBitmap(hdc, px, w, h, l, t, r, b, x + (size - dw) / 2, y + (size - dh) / 2, dw, dh);
}

}  // namespace pr
