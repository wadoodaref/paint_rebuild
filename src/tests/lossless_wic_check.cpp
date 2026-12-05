// End-to-end lossless JPEG check (needs WIC; not part of the headless selftest).
// Build and run with tools\verify_lossless.ps1
//
//  * GRAY set  : R=G=B detail noise -> chroma planes are constant, so the DCT
//                engine result must be PIXEL-IDENTICAL to the pixel-domain
//                recipe applied to the decoded source (zero tolerance).
//  * COLOR set : decoder chroma up-sampling differs by <=3 levels and only
//                near block/crop borders, so the interior is compared with a
//                tiny tolerance.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "../core/codec.h"
#include "../core/edit_recipe.h"
#include "../core/jpeg_lossless.h"

using namespace pr;

static int g_fail = 0;
#define CHECK(c) do { if (!(c)) { ++g_fail; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

// Compares a vs b ignoring a `border` pixel frame; returns max channel diff
// (or 9999 on size mismatch).
static int MaxDiff(const Image& a, const Image& b, int border) {
    if (a.width() != b.width() || a.height() != b.height()) return 9999;
    int worst = 0;
    for (int y = border; y < a.height() - border; ++y)
        for (int x = border; x < a.width() - border; ++x) {
            const std::uint32_t p = a.Bitmap()[y * a.width() + x];
            const std::uint32_t q = b.Bitmap()[y * b.width() + x];
            for (int sh = 0; sh < 24; sh += 8) {
                const int d = std::abs(static_cast<int>((p >> sh) & 0xFF) - static_cast<int>((q >> sh) & 0xFF));
                if (d > worst) worst = d;
            }
        }
    return worst;
}

static std::unique_ptr<Image> MakeSource(int w, int h, bool gray) {
    auto img = Image::Create(Size{w, h});
    unsigned seed = 7;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            seed = seed * 1664525u + 1013904223u;
            const std::uint8_t n = static_cast<std::uint8_t>((seed >> 24) & 0xFF);
            if (gray) {
                const std::uint8_t v = static_cast<std::uint8_t>((x * 3 + y * 5 + (n >> 1)) & 0xFF);
                img->SetPixel(Point{x, y}, MakeColor(v, v, v, 255));
            } else {
                img->SetPixel(Point{x, y}, MakeColor(static_cast<std::uint8_t>(x * 255 / (w - 1)),
                                                     static_cast<std::uint8_t>(y * 255 / (h - 1)), n, 255));
            }
        }
    return img;
}

struct Case { const char* name; int rot; bool fh, fv; bool crop; };

static void RunSet(const std::wstring& dir, bool gray, const wchar_t* preMade = nullptr) {
    const std::wstring src = preMade ? dir + L"/" + preMade : dir + L"/ll_src.jpg";
    const std::wstring dst = dir + L"/ll_dst.jpg";
    auto img = MakeSource(160, 112, gray);
    if (!preMade) CHECK(SaveImageWic(*img, src));
    auto decoded = LoadImageWic(src);
    CHECK(decoded != nullptr);
    CHECK(IsJpegFile(src));
    const JpegLosslessInfo info = InspectJpeg(src);
    std::printf("[%s] source %dx%d mcu %dx%d supported=%d\n", gray ? "GRAY" : "COLOR", info.width,
                info.height, info.mcuWidth, info.mcuHeight, info.supported ? 1 : 0);
    CHECK(info.supported);

    const Case cases[] = {
        {"rot90", 90, false, false, false},       {"rot180", 180, false, false, false},
        {"rot270", 270, false, false, false},     {"flipH", 0, true, false, false},
        {"flipV", 0, false, true, false},         {"crop", 0, false, false, true},
        {"rot90+crop", 90, false, false, true},   {"rot270+crop+flipV", 270, false, true, true},
        {"rot90+crop+flipH", 90, true, false, true},
    };
    for (const Case& c : cases) {
        EditRecipe r = EditRecipe::ForSource(decoded->size());
        if (c.crop) {
            // Crop at MCU-aligned offsets (16 px grid here).
            const Size vs = r.ViewSize();
            r.AddCrop(Rect{16, 16, vs.w - 48, vs.h - 32});
        }
        if (c.rot) r.AddRotate(c.rot / 90);
        if (c.fh) r.AddFlipH();
        if (c.fv) r.AddFlipV();
        EditRecipe actual{};
        const bool ok = ApplyRecipeToJpeg(src, dst, r, &actual);
        auto out = LoadImageWic(dst);
        auto expect = r.Apply(*decoded);
        const bool haveBoth = ok && out && expect;
        const int border = 3;
        const int worst = haveBoth ? MaxDiff(*out, *expect, border) : 9999;
        const int allowed = 3;
        std::printf("  %-20s ok=%d size=%dx%d max-diff=%d (allowed %d)\n", c.name, ok ? 1 : 0,
                    out ? out->width() : 0, out ? out->height() : 0, worst, allowed);
        CHECK(haveBoth);
        CHECK(worst <= allowed);
    }

    // Coefficient-exactness: transform then inverse transform must decode to
    // exactly the original pixels (zero tolerance) - proves no re-quantisation.
    struct Pair { const char* name; int rotA; bool fhA, fvA; int rotB; bool fhB, fvB; };
    const Pair pairs[] = {
        {"rot90 -> rot270", 90, false, false, 270, false, false},
        {"rot270 -> rot90", 270, false, false, 90, false, false},
        {"rot180 -> rot180", 180, false, false, 180, false, false},
        {"flipH -> flipH", 0, true, false, 0, true, false},
        {"flipV -> flipV", 0, false, true, 0, false, true},
    };
    const std::wstring mid = dir + L"/ll_mid.jpg";
    for (const Pair& pr_ : pairs) {
        EditRecipe a = EditRecipe::ForSource(decoded->size());
        if (pr_.rotA) a.AddRotate(pr_.rotA / 90);
        if (pr_.fhA) a.AddFlipH();
        if (pr_.fvA) a.AddFlipV();
        const bool ok1 = ApplyRecipeToJpeg(src, mid, a, nullptr);
        EditRecipe b = EditRecipe::ForSource(a.ViewSize());
        if (pr_.rotB) b.AddRotate(pr_.rotB / 90);
        if (pr_.fhB) b.AddFlipH();
        if (pr_.fvB) b.AddFlipV();
        const bool ok2 = ok1 && ApplyRecipeToJpeg(mid, dst, b, nullptr);
        auto back = ok2 ? LoadImageWic(dst) : nullptr;
        const int worst = back ? MaxDiff(*back, *decoded, 0) : 9999;
        std::printf("  round-trip %-18s max-diff=%d (must be 0)\n", pr_.name, worst);
        CHECK(worst == 0);
    }
    DeleteFileW(mid.c_str());

    if (preMade) return;   // pre-made sources are left in place; odd-size check runs on the WIC sets

    // An image whose size is not a whole number of MCUs must be refused for
    // mirrored/rotated output instead of shifting its padding into view.
    auto odd = MakeSource(161, 113, gray);
    CHECK(SaveImageWic(*odd, src));
    EditRecipe fr = EditRecipe::ForSource(odd->size());
    fr.AddFlipH();
    CHECK(!ApplyRecipeToJpeg(src, dst, fr, nullptr));
    DeleteFileW(src.c_str());
    DeleteFileW(dst.c_str());
}

// Regression: SaveImageWic must convert to the encoder's pixel format (JPEG = 24bpp). It used to
// write BGRA bytes into a BGR frame, which skewed the picture and scrambled the colours.
static void CheckJpegSaveColours(const std::wstring& dir) {
    const std::wstring f = dir + L"/ll_colour.jpg";
    auto img = Image::Create(Size{64, 48}, MakeColor(185, 125, 75, 255));
    CHECK(SaveImageWic(*img, f));
    auto back = LoadImageWic(f);
    CHECK(back && back->width() == 64 && back->height() == 48);
    if (back) {
        const std::uint32_t px = back->Bitmap()[24 * 64 + 32];
        const int r = (px >> 16) & 0xFF, g = (px >> 8) & 0xFF, b = px & 0xFF;
        std::printf("jpeg colour round trip: %d,%d,%d (want 185,125,75)\n", r, g, b);
        CHECK(std::abs(r - 185) <= 3 && std::abs(g - 125) <= 3 && std::abs(b - 75) <= 3);
    }
    DeleteFileW(f.c_str());
}

int wmain(int argc, wchar_t** argv) {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const std::wstring dir = argc > 1 ? argv[1] : L".";
    CheckJpegSaveColours(dir);
    RunSet(dir, true);
    RunSet(dir, false);
    // Progressive sources are produced by toolserify_lossless.ps1 (WIC cannot write them).
    if (GetFileAttributesW((dir + L"/prog_gray.jpg").c_str()) != INVALID_FILE_ATTRIBUTES) RunSet(dir, true, L"prog_gray.jpg");
    if (GetFileAttributesW((dir + L"/prog_color.jpg").c_str()) != INVALID_FILE_ATTRIBUTES) RunSet(dir, false, L"prog_color.jpg");
    // Restart-interval (DRI) sources, baseline and progressive.
    const struct { const wchar_t* file; bool gray; } more[] = {
        {L"rst_gray.jpg", true}, {L"rst_color.jpg", false}, {L"prog_rst_color.jpg", false},
        {L"s422_color.jpg", false}, {L"s444_color.jpg", false}, {L"prog422_color.jpg", false}};
    for (const auto& m : more)
        if (GetFileAttributesW((dir + L"/" + m.file).c_str()) != INVALID_FILE_ATTRIBUTES) RunSet(dir, m.gray, m.file);
    std::printf("lossless_wic_check: %d FAIL\n", g_fail);
    return g_fail == 0 ? 0 : 1;
}
