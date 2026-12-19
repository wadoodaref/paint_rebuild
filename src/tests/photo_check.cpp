// Real-photo check of the Advanced photo tools (needs WIC; not part of the headless selftest).
// Build and run with tools\verify_photo.ps1 <photo.jpg> <outdir>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>

#include <chrono>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>

#include "../core/border.h"
#include "../core/bump_map.h"
#include "../core/codec.h"
#include "../core/curves.h"
#include "../core/detail.h"
#include "../core/frame_mask.h"
#include "../core/lens.h"
#include "../core/photo.h"
#include "../core/retouch.h"

using namespace pr;

static double MeanLuma(const Image& im) {
    double sum = 0;
    const std::size_t n = static_cast<std::size_t>(im.width()) * im.height();
    const std::uint32_t* p = im.Bitmap();
    for (std::size_t i = 0; i < n; i += 7) {
        const std::uint32_t c = p[i];
        sum += 0.299 * ((c >> 16) & 255) + 0.587 * ((c >> 8) & 255) + 0.114 * (c & 255);
    }
    return sum / ((n + 6) / 7);
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 3) { std::printf("usage: photo_check <photo> <outdir>\n"); return 2; }
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const std::wstring outDir = argv[2];
    CreateDirectoryW(outDir.c_str(), nullptr);
    auto src = LoadImageWic(argv[1]);
    if (!src) { std::printf("FAIL cannot open the photo\n"); return 1; }
    std::printf("photo %dx%d (%.1f MP) meanLuma=%.1f\n", src->width(), src->height(),
                src->width() * double(src->height()) / 1e6, MeanLuma(*src));
    int bad = 0;
    auto run = [&](const char* name, auto&& fn) {
        auto img = Image::Create(Size{src->width(), src->height()});
        if (img) std::memcpy(img->Bitmap(), src->Bitmap(), sizeof(std::uint32_t) * static_cast<std::size_t>(src->width()) * src->height());
        if (!img) { std::printf("FAIL %s: no clone\n", name); ++bad; return; }
        const auto t0 = std::chrono::steady_clock::now();
        const bool ok = fn(*img);
        const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        const bool sizeOk = img->width() >= src->width() && img->height() >= src->height();
        std::printf("%s %-14s %6.2fs  meanLuma %.1f -> %.1f\n", (ok && sizeOk) ? "OK  " : "FAIL", name, sec,
                    MeanLuma(*src), MeanLuma(*img));
        if (!(ok && sizeOk)) ++bad;
        const std::wstring path = outDir + L"\\" + std::wstring(name, name + std::strlen(name)) + L".jpg";
        SaveImageWicQuality(*img, path, 80);
    };
    run("autofix", [](Image& im) { AutoFix(im); return true; });
    run("levels", [](Image& im) { ApplyLevels(im, 20, 120, 235); return true; });
    run("huesat", [](Image& im) { AdjustHueSaturation(im, 15, 30, 0); return true; });
    run("curves_contrast", [](Image& im) {
        for (const auto& p : CurvePresets()) if (std::string(p.name).find("contrast") != std::string::npos) { ApplyCurves(im, p.curves); return true; }
        return false; });
    run("sharpen", [](Image& im) { SharpenPhoto(im, 150, 10, 0); return true; });
    run("denoise", [](Image& im) { ReduceNoise(im, 60, 50); return true; });
    run("lens", [](Image& im) { ApplyLens(im, 40, 60); return true; });
    run("framemask", [](Image& im) { ApplyFrameMask(im, 0, 80, 20); return true; });
    run("bump", [](Image& im) { ApplyBumpMap(im, 135, 50, 3); return true; });
    run("border", [](Image& im) { AddBorder(im, 40, MakeColor(255, 255, 255)); return true; });
    run("heal", [](Image& im) {
        Mask8 spot(static_cast<std::size_t>(im.width()) * im.height(), 0);
        const int cx = im.width() / 2, cy = im.height() / 2, r = std::max(8, im.height() / 40);
        for (int y = cy - r; y <= cy + r; ++y) for (int x = cx - r; x <= cx + r; ++x)
            if ((x - cx) * (x - cx) + (y - cy) * (y - cy) <= r * r) spot[static_cast<std::size_t>(y) * im.width() + x] = 255;
        return HealSpot(im, spot); });
    std::printf("photo_check: %d problem(s)\n", bad);
    return bad == 0 ? 0 : 1;
}
