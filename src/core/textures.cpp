#include "textures.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace pr {
namespace {

constexpr int kTile = 64;

std::uint32_t Hash(int x, int y, std::uint32_t seed) {
    x &= kTile - 1;
    y &= kTile - 1;   // wrap so the noise tiles
    std::uint32_t h = static_cast<std::uint32_t>(x) * 374761393u + static_cast<std::uint32_t>(y) * 668265263u +
                      seed * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

std::uint8_t Clamp8(double v) { return static_cast<std::uint8_t>(std::max(0.0, std::min(255.0, v))); }

}  // namespace

const wchar_t* TextureName(int i) {
    static const wchar_t* const names[kTextureCount] = {L"Bricks", L"Wood",   L"Paper",  L"Grass",
                                                        L"Stone",  L"Checker", L"Waves", L"Dots",
                                                        L"Marble", L"Concrete", L"Fur",  L"Sand",
                                                        L"Denim",  L"Leather"};
    return (i >= 0 && i < kTextureCount) ? names[i] : L"";
}

std::shared_ptr<Image> MakeTexture(int index) {
    if (index < 0 || index >= kTextureCount) return nullptr;
    auto img = std::make_shared<Image>(Size{kTile, kTile});
    const double twoPi = 6.28318530717958647692;
    for (int y = 0; y < kTile; ++y) {
        for (int x = 0; x < kTile; ++x) {
            const double noise = (Hash(x, y, static_cast<std::uint32_t>(index)) % 1000) / 1000.0;
            double r = 0, g = 0, b = 0;
            switch (index) {
                case 0: {   // bricks: 32x16 bricks, every other row offset by half a brick
                    const int row = y / 16;
                    const int bx = (x + (row % 2 ? 16 : 0)) % 32;
                    const bool mortar = (y % 16) < 2 || bx < 2;
                    if (mortar) { r = 200; g = 195; b = 185; }
                    else { r = 165 + noise * 30; g = 75 + noise * 20; b = 55 + noise * 15; }
                    break;
                }
                case 1: {   // wood: horizontal grain
                    const double grain = 0.5 + 0.5 * std::sin(twoPi * (y / 16.0 + 0.15 * std::sin(twoPi * x / kTile)));
                    r = 150 + grain * 55 + noise * 10; g = 100 + grain * 35 + noise * 8; b = 55 + grain * 20;
                    break;
                }
                case 2: r = 227 + noise * 15; g = 220 + noise * 15; b = 202 + noise * 15; break;   // paper
                case 3: {   // grass: vertical streaks
                    const double streak = (Hash(x, 0, 77) % 100) / 100.0;
                    r = 40 + streak * 40 + noise * 20; g = 120 + streak * 70 + noise * 25; b = 30 + streak * 25;
                    break;
                }
                case 4: { const double v = 120 + noise * 90; r = v; g = v; b = v + 6; break; }   // stone
                case 5: { const bool on = ((x / 8) + (y / 8)) % 2 == 0; r = g = b = on ? 30 : 235; break; }
                case 6: {   // waves
                    const double w = 0.5 + 0.5 * std::sin(twoPi * (y / 32.0 + 0.5 * std::sin(twoPi * x / kTile)));
                    r = 30 + w * 40; g = 110 + w * 80; b = 190 + w * 55;
                    break;
                }
                case 7: {   // dots
                    const double cx = (x % 16) - 7.5, cy = (y % 16) - 7.5;
                    if (cx * cx + cy * cy < 25) { r = 220; g = 50; b = 70; }
                    else { r = 250; g = 240; b = 225; }
                    break;
                }
                case 8: {   // marble: cool white/grey with dark sine veins (all integer
                            // frequencies, so the veins repeat seamlessly)
                    const double v = std::sin(twoPi * (3.0 * x / kTile + 0.35 * std::sin(twoPi * y / kTile)) +
                                              1.3 * std::sin(twoPi * (x / kTile + 2.0 * y / kTile)));
                    const double vein = std::pow(1.0 - std::fabs(v), 4.0);   // 1 on a vein
                    r = 232 - 140 * vein + noise * 8; g = 234 - 134 * vein + noise * 8;
                    b = 238 - 118 * vein + noise * 8;
                    break;
                }
                case 9: {   // concrete: warm mid-grey noise + speckles (Hash wraps, so speckles tile)
                    const double speck = (Hash(x, y, 991) % 97) / 97.0;
                    r = 148 + noise * 18; g = 138 + noise * 18; b = 124 + noise * 16;
                    if (speck < 0.05) { r -= 45; g -= 45; b -= 45; }
                    else if (speck > 0.96) { r += 40; g += 40; b += 40; }
                    break;
                }
                case 10: {   // fur: dense short vertical streaks, warm brown
                    const double streak = (Hash(x, y / 3, 331) % 100) / 100.0;
                    r = 110 + streak * 60 + noise * 12; g = 70 + streak * 40 + noise * 10;
                    b = 40 + streak * 25 + noise * 8;
                    break;
                }
                case 11: r = 205 + noise * 25; g = 180 + noise * 22; b = 135 + noise * 20; break;   // sand: fine warm grain
                case 12: {   // denim: blue twill diagonal; (x+y) % 8 shifts by one twill step
                            // across the seam, so the diagonal continues into the next tile
                    const int d = (x + y) % 8;
                    const double shade = (d < 4) ? 18 : -14;
                    r = 70 + shade + noise * 8; g = 105 + shade + noise * 8; b = 165 + shade + noise * 8;
                    break;
                }
                case 13: {   // leather: dark brown cellular blotches (integer frequencies tile)
                    const double cell = 0.5 + 0.5 * std::sin(twoPi * (3.0 * x / kTile + 2.0 * y / kTile) +
                                                            1.7 * std::sin(twoPi * (x / kTile - 3.0 * y / kTile)));
                    const double cell2 = 0.5 + 0.5 * std::sin(twoPi * (4.0 * x / kTile)) * std::sin(twoPi * (4.0 * y / kTile));
                    const double blotch = 0.6 * cell + 0.4 * cell2;
                    r = 95 + blotch * 45 + noise * 10; g = 60 + blotch * 30 + noise * 8;
                    b = 38 + blotch * 18 + noise * 6;
                    break;
                }
                default: break;   // unreachable: index is range-checked above
            }
            img->SetPixel(Point{x, y}, MakeColor(Clamp8(r), Clamp8(g), Clamp8(b), 255));
        }
    }
    return img;
}

}  // namespace pr
