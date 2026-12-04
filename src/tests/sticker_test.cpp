// Sticker test: renders every sticker through GDI+ and checks names, sizes and opacity.
// Runs under Wine (needs gdiplus). Kept separate from pr_selftest, which links
// src/core + src/tools only and has no GDI+ dependency.
// Build (MinGW): g++ -std=c++17 -O2 -Wall -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0602 -static
//   src/tests/sticker_test.cpp src/app/stickers.cpp src/app/aa_draw.cpp src/core/image.cpp
//   -o build/pr_sticker_test.exe -lgdiplus
// Run: wine build/pr_sticker_test.exe
#include <cstdio>
#include <cstdlib>
#include <cwchar>

#include "../app/stickers.h"
#include "../core/color.h"

using namespace pr;

static int g_checks = 0;
static int g_fails = 0;

#define CHECK(expr)                                                            \
    do {                                                                       \
        ++g_checks;                                                            \
        if (!(expr)) {                                                         \
            ++g_fails;                                                         \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);        \
        }                                                                      \
    } while (0)

static int MaxAlpha(const Image& img) {
    int m = 0;
    for (int y = 0; y < img.height(); ++y)
        for (int x = 0; x < img.width(); ++x) {
            const int a = Alpha(img.GetPixel(Point{x, y}));
            if (a > m) m = a;
        }
    return m;
}

static int OpaquePixels(const Image& img) {
    int n = 0;
    for (int y = 0; y < img.height(); ++y)
        for (int x = 0; x < img.width(); ++x)
            if (Alpha(img.GetPixel(Point{x, y})) > 0) ++n;
    return n;
}

int main() {
    CHECK(kStickerCount == 32);

    // Every index renders a non-null 64x64 image with real (non-empty) content.
    bool allOk = true, allNonEmpty = true;
    for (int i = 0; i < kStickerCount; ++i) {
        auto img = RenderSticker(i, 64);
        if (!img || img->width() != 64 || img->height() != 64) allOk = false;
        else if (OpaquePixels(*img) == 0) allNonEmpty = false;
    }
    CHECK(allOk);
    CHECK(allNonEmpty);

    // Names are non-empty and unique; out-of-range names are empty.
    bool namesOk = true, unique = true;
    for (int i = 0; i < kStickerCount; ++i) {
        const wchar_t* n = StickerName(i);
        if (!n || n[0] == L'\0') namesOk = false;
        for (int j = i + 1; j < kStickerCount; ++j)
            if (std::wcscmp(n, StickerName(j)) == 0) unique = false;
    }
    CHECK(namesOk);
    CHECK(unique);
    CHECK(StickerName(-1)[0] == L'\0' && StickerName(kStickerCount)[0] == L'\0');

    // The requested size is honoured.
    auto s32 = RenderSticker(0, 32);
    CHECK(s32 && s32->width() == 32 && s32->height() == 32);

    // Opacity: 0.5 halves the max alpha (+-2), 0 is fully transparent.
    auto full = RenderSticker(0, 64);
    auto half = RenderSticker(0, 64, 0.5);
    auto zero = RenderSticker(0, 64, 0.0);
    CHECK(full && half && zero);
    const int aFull = MaxAlpha(*full), aHalf = MaxAlpha(*half);
    CHECK(std::abs(2 * aHalf - aFull) <= 2);
    CHECK(MaxAlpha(*zero) == 0 && OpaquePixels(*zero) == 0);
    auto eFull = RenderSticker(16, 64);   // Eye: thin strokes, different sticker
    auto eHalf = RenderSticker(16, 64, 0.5);
    CHECK(eFull && eHalf && std::abs(2 * MaxAlpha(*eHalf) - MaxAlpha(*eFull)) <= 2);

    // Out-of-range index renders nothing.
    CHECK(RenderSticker(-1, 64) == nullptr && RenderSticker(kStickerCount, 64) == nullptr);

    // Default opacity is 1.0; out-of-range opacity clamps to the nearest end.
    auto one = RenderSticker(0, 64, 1.0);
    CHECK(one && MaxAlpha(*one) == aFull);
    auto over = RenderSticker(0, 64, 2.0);
    CHECK(over && MaxAlpha(*over) == aFull);
    auto under = RenderSticker(0, 64, -0.5);
    CHECK(under && MaxAlpha(*under) == 0);

    std::printf("pr_sticker_test: %d checks, %d FAIL\n", g_checks, g_fails);
    return g_fails == 0 ? 0 : 1;
}
