#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cstring>
#include <memory>
#include <string>
#include <unordered_map>

#include "../core/codec.h"
#include "aa_draw.h"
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

void DrawIconAtSize(HDC hdc, const char* fileName, int x, int y, int size) {
    // Never enlarge a glyph beyond the native size of its source SVG; that is
    // what makes some icons look bigger than the original app's.
    Image* base = GetIcon(fileName);
    if (!base) return;
    const int target = std::min(size, base->width());
    Image* img = (target == size) ? base : GetIconAtSize(fileName, target);
    if (!img) img = base;
    const int ox = x + (size - target) / 2;
    const int oy = y + (size - target) / 2;
    DrawToolIcon(hdc, *img, ox, oy, target);
}

void DrawIconFilled(HDC hdc, const char* fileName, int x, int y, int size) {
    // Largest shipped variant (<=24px sources) gives GDI+ the most detail to scale from.
    Image* img = GetIconAtSize(fileName, 24);
    if (!img) img = GetIcon(fileName);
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
