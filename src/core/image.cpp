#include "image.h"

#include <algorithm>
#include <cstddef>
#include <map>
#include <thread>
#include <vector>

namespace pr {

namespace {
constexpr Color kCanvasBackground = MakeColor(255, 255, 255);

Color BlendOver(Color destination, Color source) {
    const int sa = Alpha(source);
    if (sa >= 255) return source;
    if (sa <= 0) return destination;
    const int da = Alpha(destination);
    const int outA = sa + (da * (255 - sa)) / 255;
    if (outA == 0) return Color{0};
    const auto mix = [sa, da, outA](int s, int d) {
        return static_cast<std::uint8_t>((s * sa + d * da * (255 - sa) / 255) / outA);
    };
    return MakeColor(mix(Red(source), Red(destination)),
                     mix(Green(source), Green(destination)),
                     mix(Blue(source), Blue(destination)),
                     static_cast<std::uint8_t>(outA));
}
const Color* g_uncoveredFill = nullptr;
Color Uncovered(Color usual) { return g_uncoveredFill ? *g_uncoveredFill : usual; }
}  // namespace

UncoveredFillScope::UncoveredFillScope(Color fill) : fill_(fill), previous_(g_uncoveredFill) {
    g_uncoveredFill = &fill_;
}
UncoveredFillScope::~UncoveredFillScope() { g_uncoveredFill = previous_; }

std::unique_ptr<Image> Image::Create(const Size& size) {
    return std::make_unique<Image>(size);
}

std::unique_ptr<Image> Image::Create(const Size& size, Color background) {
    return std::make_unique<Image>(size, background);
}

Image::Image(const Size& size) : Image(size, kCanvasBackground) {}

Image::Image(const Size& size, Color background)
    : size_{std::max(0, size.w), std::max(0, size.h)},
      pixels_(static_cast<std::size_t>(size_.w) * static_cast<std::size_t>(size_.h),
              background.argb),
      hasAlpha_(Alpha(background) < 255) {}

Color Image::GetPixel(const Point& p) const {
    if (p.x < 0 || p.y < 0 || p.x >= size_.w || p.y >= size_.h) return Color{0};
    return Color{pixels_[static_cast<std::size_t>(p.y) * size_.w + p.x]};
}

void Image::SetPixel(const Point& p, Color c) {
    if (p.x < 0 || p.y < 0 || p.x >= size_.w || p.y >= size_.h) return;
    pixels_[static_cast<std::size_t>(p.y) * size_.w + p.x] = c.argb;
    if (Alpha(c) < 255) hasAlpha_ = true;  // conservative: once true stays true
    touch();
}

void Image::Clear(Color background) {
    std::fill(pixels_.begin(), pixels_.end(), background.argb);
    hasAlpha_ = Alpha(background) < 255;
    touch();
}

void Image::FillRect(const Rect& rect, Color c) {
    const Rect r = Intersect(NormalizeRect(rect), Rect{0, 0, size_.w, size_.h});
    for (int y = r.y; y < r.y + r.h; ++y) {
        for (int x = r.x; x < r.x + r.w; ++x) SetPixel(Point{x, y}, c);
    }
}

void Image::Blit(const Image& source, const Point& destination, bool transparent, Color key) {
    touch();
    const Rect clip{0, 0, size_.w, size_.h};
    const std::uint32_t keyRgb = key.argb & 0x00FFFFFFu;
    for (int y = 0; y < source.height(); ++y) {
        for (int x = 0; x < source.width(); ++x) {
            const Point to{destination.x + x, destination.y + y};
            if (!Contains(clip, to)) continue;
            const Color src = source.GetPixel(Point{x, y});
            if (transparent && (src.argb & 0x00FFFFFFu) == keyRgb) continue;
            SetPixel(to, BlendOver(GetPixel(to), src));
        }
    }
    if (source.HasTransparentPixels()) hasAlpha_ = true;
}

bool Image::Crop(const Rect& rect) {
    Rect r = Intersect(NormalizeRect(rect), Rect{0, 0, size_.w, size_.h});
    if (Empty(r)) return false;
    touch();
    std::vector<std::uint32_t> cropped(static_cast<std::size_t>(r.w) * r.h);
    for (int y = 0; y < r.h; ++y) {
        for (int x = 0; x < r.w; ++x) {
            cropped[static_cast<std::size_t>(y) * r.w + x] =
                pixels_[static_cast<std::size_t>(r.y + y) * size_.w + (r.x + x)];
        }
    }
    size_ = Size{r.w, r.h};
    pixels_ = std::move(cropped);
    RecomputeAlphaFlag();
    return true;
}

bool Image::Resize(const Size& newSize, ResizeMode mode, ResizeDirection direction) {
    Size target = newSize;
    if (direction == ResizeDirection::HorizontalOnly) target.h = size_.h;
    if (direction == ResizeDirection::VerticalOnly) target.w = size_.w;
    if (target.w <= 0 || target.h <= 0 || size_.w <= 0 || size_.h <= 0) return false;
    touch();

    Image result(target, kCanvasBackground);
    for (int y = 0; y < target.h; ++y) {
        for (int x = 0; x < target.w; ++x) {
            const double sx = (static_cast<double>(x) + 0.5) * size_.w / target.w - 0.5;
            const double sy = (static_cast<double>(y) + 0.5) * size_.h / target.h - 0.5;
            Color c = kCanvasBackground;
            if (mode == ResizeMode::Nearest) {
                const int ix = Clamp(static_cast<int>(std::lround(sx)), 0, size_.w - 1);
                const int iy = Clamp(static_cast<int>(std::lround(sy)), 0, size_.h - 1);
                c = GetPixel(Point{ix, iy});
            } else {
                const int x0 = Clamp(static_cast<int>(std::floor(sx)), 0, size_.w - 1);
                const int y0 = Clamp(static_cast<int>(std::floor(sy)), 0, size_.h - 1);
                const int x1 = Clamp(x0 + 1, 0, size_.w - 1);
                const int y1 = Clamp(y0 + 1, 0, size_.h - 1);
                const double fx = std::max(0.0, std::min(1.0, sx - x0));
                const double fy = std::max(0.0, std::min(1.0, sy - y0));
                const Color c00 = GetPixel(Point{x0, y0});
                const Color c10 = GetPixel(Point{x1, y0});
                const Color c01 = GetPixel(Point{x0, y1});
                const Color c11 = GetPixel(Point{x1, y1});
                const auto lerp4 = [&](int a, int b, int cc, int d) {
                    const double top = a * (1.0 - fx) + b * fx;
                    const double bottom = cc * (1.0 - fx) + d * fx;
                    return static_cast<std::uint8_t>(
                        std::lround(top * (1.0 - fy) + bottom * fy));
                };
                // Proper 4-tap bilinear: the previous version mixed the green
                // channel vertically with the wrong x column and kept alpha flat.
                if ((Alpha(c00) & Alpha(c10) & Alpha(c01) & Alpha(c11)) != 255) {
                    // Weight colour by alpha, otherwise see-through neighbours darken the edges.
                    const Color taps[4] = {c00, c10, c01, c11};
                    const double weights[4] = {(1 - fx) * (1 - fy), fx * (1 - fy), (1 - fx) * fy, fx * fy};
                    double a = 0, r = 0, gr = 0, b = 0;
                    for (int k = 0; k < 4; ++k) {
                        const double wa = weights[k] * Alpha(taps[k]);
                        a += wa;
                        r += wa * Red(taps[k]);
                        gr += wa * Green(taps[k]);
                        b += wa * Blue(taps[k]);
                    }
                    const auto q = [](double v) { return static_cast<std::uint8_t>(std::min(255.0, v + 0.5)); };
                    c = a < 0.5 ? Color{0} : MakeColor(q(r / a), q(gr / a), q(b / a), q(a));
                } else c = MakeColor(lerp4(Red(c00), Red(c10), Red(c01), Red(c11)),
                              lerp4(Green(c00), Green(c10), Green(c01), Green(c11)),
                              lerp4(Blue(c00), Blue(c10), Blue(c01), Blue(c11)),
                              lerp4(Alpha(c00), Alpha(c10), Alpha(c01), Alpha(c11)));
            }
            result.SetPixel(Point{x, y}, c);
        }
    }
    *this = std::move(result);
    return true;
}

bool Image::ResizeCanvas(const Size& newSize, Color background) {
    if (newSize.w <= 0 || newSize.h <= 0) return false;
    if (newSize.w == size_.w && newSize.h == size_.h) return true;
    touch();
    Image result(newSize, Uncovered(background));
    const int cw = std::min(size_.w, newSize.w);
    const int ch = std::min(size_.h, newSize.h);
    for (int y = 0; y < ch; ++y)
        for (int x = 0; x < cw; ++x)
            result.SetPixel(Point{x, y}, GetPixel(Point{x, y}));
    *this = std::move(result);
    return true;
}

bool Image::Rotate(double radians) { return RotateWithFill(radians, kCanvasBackground); }

bool Image::RotateWithFill(double radians, Color fill) {
    if (size_.w <= 0 || size_.h <= 0) return false;
    touch();
    // Exact pixel transposition for right angles (the generic path below can be 1-2 px short).
    {
        const double quarter = NormalizeAngle(radians) / 1.57079632679489661923;
        const double nearest = std::round(quarter);
        if (std::abs(quarter - nearest) < 1e-6) {
            const int k = static_cast<int>(nearest) % 4;
            if (k == 0) return true;
            const int w = size_.w, h = size_.h;
            const Size target = (k == 2) ? Size{w, h} : Size{h, w};
            std::vector<std::uint32_t> out(static_cast<size_t>(target.w) * target.h);
            for (int y = 0; y < h; ++y) {
                for (int x = 0; x < w; ++x) {
                    int dx, dy;
                    if (k == 1) { dx = h - 1 - y; dy = x; }
                    else if (k == 2) { dx = w - 1 - x; dy = h - 1 - y; }
                    else { dx = y; dy = w - 1 - x; }
                    out[static_cast<size_t>(dy) * target.w + dx] = pixels_[static_cast<size_t>(y) * w + x];
                }
            }
            size_ = target;
            pixels_ = std::move(out);
            return true;
        }
    }
    const auto geometry = ComputeRotatedDestinationSizeAndPoints(size_, radians);
    const Size target = geometry.first;
    if (target.w <= 0 || target.h <= 0) return false;

    // Recover the offset that the helper applied to its corners.
    const Point center{size_.w / 2, size_.h / 2};
    double minX = 0.0;
    double minY = 0.0;
    const std::array<Point, 4> corners = {
        Point{0, 0}, Point{size_.w, 0}, Point{size_.w, size_.h}, Point{0, size_.h}};
    for (const auto& p : corners) {
        const Point r = RotatePoint(p, center, radians);
        minX = std::min<double>(minX, r.x);
        minY = std::min<double>(minY, r.y);
    }

    Image result(target, Uncovered(fill));
    const double c = std::cos(-radians);
    const double s = std::sin(-radians);
    for (int y = 0; y < target.h; ++y) {
        for (int x = 0; x < target.w; ++x) {
            const double rx = static_cast<double>(x) + minX - center.x;
            const double ry = static_cast<double>(y) + minY - center.y;
            const int sx = static_cast<int>(std::lround(center.x + rx * c - ry * s));
            const int sy = static_cast<int>(std::lround(center.y + rx * s + ry * c));
            if (sx >= 0 && sy >= 0 && sx < size_.w && sy < size_.h)
                result.SetPixel(Point{x, y}, GetPixel(Point{sx, sy}));
        }
    }
    *this = std::move(result);
    return true;
}

Image RotatedSmooth(const Image& source, double radians) {
    const double quarter = radians / 1.57079632679489661923;
    if (std::abs(quarter - std::round(quarter)) < 1e-6) {
        Image exact(source);
        exact.RotateWithFill(radians, Color{0});
        return exact;
    }
    const int w = source.width(), h = source.height();
    const double c = std::cos(radians), s = std::sin(radians);
    const Size target{static_cast<int>(std::ceil(std::abs(w * c) + std::abs(h * s) - 1e-6)),
                      static_cast<int>(std::ceil(std::abs(w * s) + std::abs(h * c) - 1e-6))};
    Image result(target, Color{0});
    const std::uint32_t* in = source.Bitmap();
    std::uint32_t* out = result.Bitmap();
    for (int y = 0; y < target.h; ++y) {
        for (int x = 0; x < target.w; ++x) {
            const double rx = x + 0.5 - target.w / 2.0, ry = y + 0.5 - target.h / 2.0;
            const double sx = rx * c + ry * s + w / 2.0 - 0.5, sy = -rx * s + ry * c + h / 2.0 - 0.5;
            const int x0 = static_cast<int>(std::floor(sx)), y0 = static_cast<int>(std::floor(sy));
            const double fx = sx - x0, fy = sy - y0;
            double a = 0, r = 0, g = 0, b = 0;
            for (int k = 0; k < 4; ++k) {
                const int ix = x0 + (k & 1), iy = y0 + (k >> 1);
                if (ix < 0 || iy < 0 || ix >= w || iy >= h) continue;
                const std::uint32_t p = in[static_cast<size_t>(iy) * w + ix];
                const double wa = ((k & 1) ? fx : 1 - fx) * ((k >> 1) ? fy : 1 - fy) * (p >> 24);
                a += wa;
                r += wa * ((p >> 16) & 0xFF);
                g += wa * ((p >> 8) & 0xFF);
                b += wa * (p & 0xFF);
            }
            if (a < 0.5) continue;
            auto q = [](double v) { return static_cast<std::uint32_t>(std::min(255.0, v + 0.5)); };
            out[static_cast<size_t>(y) * target.w + x] = (q(a) << 24) | (q(r / a) << 16) | (q(g / a) << 8) | q(b / a);
        }
    }
    result.RefreshTransparency();
    return result;
}

void Image::HorizontalFlip() {
    touch();
    for (int y = 0; y < size_.h; ++y) {
        for (int x = 0; x < size_.w / 2; ++x) {
            const Color a = GetPixel(Point{x, y});
            SetPixel(Point{x, y}, GetPixel(Point{size_.w - 1 - x, y}));
            SetPixel(Point{size_.w - 1 - x, y}, a);
        }
    }
}

void Image::VerticalFlip() {
    touch();
    for (int y = 0; y < size_.h / 2; ++y) {
        for (int x = 0; x < size_.w; ++x) {
            const Color a = GetPixel(Point{x, y});
            SetPixel(Point{x, y}, GetPixel(Point{x, size_.h - 1 - y}));
            SetPixel(Point{x, size_.h - 1 - y}, a);
        }
    }
}

bool Image::HorizontalSkew(int degrees) {
    if (!IsValidSkewValue(degrees)) return false;
    touch();
    Image result(size_, Uncovered(kCanvasBackground));
    const double t = std::tan(ToRadian(static_cast<double>(degrees)));
    const double cy = static_cast<double>(size_.h) / 2.0;
    for (int y = 0; y < size_.h; ++y) {
        const int shift = static_cast<int>(std::lround((y - cy) * t));
        for (int x = 0; x < size_.w; ++x) {
            const int sx = x - shift;
            if (sx >= 0 && sx < size_.w) result.SetPixel(Point{x, y}, GetPixel(Point{sx, y}));
        }
    }
    *this = std::move(result);
    return true;
}

bool Image::VerticalSkew(int degrees) {
    if (!IsValidSkewValue(degrees)) return false;
    touch();
    Image result(size_, Uncovered(kCanvasBackground));
    const double t = std::tan(ToRadian(static_cast<double>(degrees)));
    const double cx = static_cast<double>(size_.w) / 2.0;
    for (int x = 0; x < size_.w; ++x) {
        const int shift = static_cast<int>(std::lround((x - cx) * t));
        for (int y = 0; y < size_.h; ++y) {
            const int sy = y - shift;
            if (sy >= 0 && sy < size_.h) result.SetPixel(Point{x, y}, GetPixel(Point{x, sy}));
        }
    }
    *this = std::move(result);
    return true;
}

void Image::InvertColors() {
    touch();
    for (auto& pixel : pixels_) pixel = Invert(Color{pixel}).argb;
}

void Image::ToGrayscale() {
    touch();
    for (auto& pixel : pixels_) {
        const Color c{pixel};
        const std::uint8_t y = static_cast<std::uint8_t>(
            (77 * Red(c) + 150 * Green(c) + 29 * Blue(c)) >> 8);
        pixel = MakeColor(y, y, y, Alpha(c)).argb;
    }
}

void Image::ToSepia() {
    touch();
    auto clamp8 = [](int v) -> std::uint8_t {
        return static_cast<std::uint8_t>(std::max(0, std::min(255, v)));
    };
    for (auto& pixel : pixels_) {
        const Color c{pixel};
        const int r = Red(c), g = Green(c), b = Blue(c);
        const int nr = (393 * r + 769 * g + 189 * b) / 1000;
        const int ng = (349 * r + 686 * g + 168 * b) / 1000;
        const int nb = (272 * r + 534 * g + 131 * b) / 1000;
        pixel = MakeColor(clamp8(nr), clamp8(ng), clamp8(nb), Alpha(c)).argb;
    }
}

void Image::AdjustBrightnessContrast(int brightness, int contrast) {
    touch();
    const int b = std::max(-100, std::min(100, brightness));
    const int c = std::max(-100, std::min(100, contrast));
    const double factor = (259.0 * (c + 255.0)) / (255.0 * (259.0 - c));
    const double offset = b * 2.55;
    auto adj = [&](std::uint8_t ch) -> std::uint8_t {
        const double v = factor * (ch - 128.0) + 128.0 + offset;
        return static_cast<std::uint8_t>(std::max<long>(0, std::min<long>(255, std::lround(v))));
    };
    for (auto& pixel : pixels_) {
        const Color px{pixel};
        pixel = MakeColor(adj(Red(px)), adj(Green(px)), adj(Blue(px)), Alpha(px)).argb;
    }
}

void Image::AssignPixels(const Image& other) {
    size_ = other.size_;
    pixels_ = other.pixels_;
    hasAlpha_ = other.hasAlpha_;
    touch();   // never reuse an older revision: the canvas cache is keyed on it
}

const wchar_t* FilterName(int f) {
    static const wchar_t* const names[kFilterCount + 1] = {
        L"None", L"Mono", L"Noir", L"Sepia", L"Vivid", L"Warm", L"Cool", L"Fade",
        L"Vintage", L"Dramatic", L"Cyanotype", L"Rose", L"Invert"};
    return (f >= 0 && f <= kFilterCount) ? names[f] : names[0];
}

namespace {
void FilterPixel(int f, double& r, double& g, double& b) {
    const auto gray = [&] { return 0.299 * r + 0.587 * g + 0.114 * b; };
    const auto contrast = [&](double k) { r = (r - 128.0) * k + 128.0; g = (g - 128.0) * k + 128.0; b = (b - 128.0) * k + 128.0; };
    const auto saturate = [&](double k) { const double y = gray(); r = y + (r - y) * k; g = y + (g - y) * k; b = y + (b - y) * k; };
    const auto sepia = [&] {
        const double nr = 0.393 * r + 0.769 * g + 0.189 * b;
        const double ng = 0.349 * r + 0.686 * g + 0.168 * b;
        const double nb = 0.272 * r + 0.534 * g + 0.131 * b;
        r = nr; g = ng; b = nb;
    };
    switch (f) {
        case 1: { const double y = gray(); r = g = b = y; break; }                         // Mono
        case 2: { const double y = gray(); r = g = b = y; contrast(1.4); r -= 12; g -= 12; b -= 12; break; }  // Noir
        case 3: sepia(); break;                                                              // Sepia
        case 4: saturate(1.5); contrast(1.15); break;                                        // Vivid
        case 5: r = r * 1.08 + 10; b = b * 0.9; break;                                       // Warm
        case 6: r = r * 0.9; b = b * 1.1 + 10; break;                                        // Cool
        case 7: r = r * 0.8 + 40; g = g * 0.8 + 40; b = b * 0.8 + 40; saturate(0.8); break;  // Fade
        case 8: { const double r0 = r, g0 = g, b0 = b; sepia();
                  r = (r + r0) * 0.5 * 0.85 + 30; g = (g + g0) * 0.5 * 0.85 + 30; b = (b + b0) * 0.5 * 0.85 + 30; break; }  // Vintage
        case 9: contrast(1.35); saturate(0.7); break;                                        // Dramatic
        case 10: { const double y = gray(); r = y * 0.55; g = y * 0.8 + 20; b = y + 30; break; }  // Cyanotype
        case 11: r += 15; g -= 5; b += 10; saturate(1.1); break;                             // Rose
        case 12: r = 255 - r; g = 255 - g; b = 255 - b; break;                               // Invert
        default: break;
    }
}
}  // namespace

void Image::Adjust(const ImageAdjust& a) {
    if (a.IsIdentity() || size_.w <= 0 || size_.h <= 0) return;
    touch();
    const auto clampi = [](int v, int lo, int hi) { return std::max(lo, std::min(hi, v)); };
    const int c = clampi(a.contrast, -100, 100);
    const double factor = (259.0 * (c + 255.0)) / (255.0 * (259.0 - c));
    const double offset = clampi(a.brightness, -100, 100) * 2.55;
    const double sat = 1.0 + clampi(a.saturation, -100, 100) / 100.0;
    const double warm = clampi(a.temperature, -100, 100) * 0.4;   // + = warmer (red up, blue down)
    const double tintG = clampi(a.tint, -100, 100) * 0.4;         // + = magenta (green down)
    const double vig = clampi(a.vignette, 0, 100) / 100.0;
    const double cx = (size_.w - 1) / 2.0, cy = (size_.h - 1) / 2.0;
    const double maxD = std::sqrt(cx * cx + cy * cy);
    const bool tone = a.brightness || a.contrast;
    for (int y = 0; y < size_.h; ++y) {
        for (int x = 0; x < size_.w; ++x) {
            std::uint32_t& pixel = pixels_[static_cast<size_t>(y) * size_.w + x];
            const Color px{pixel};
            double r = Red(px), g = Green(px), b = Blue(px);
            if (a.filter > 0 && a.filterStrength > 0) {
                const double r0 = r, g0 = g, b0 = b;
                FilterPixel(a.filter, r, g, b);
                r = std::max(0.0, std::min(255.0, r)); g = std::max(0.0, std::min(255.0, g)); b = std::max(0.0, std::min(255.0, b));
                const double k = std::max(0, std::min(100, a.filterStrength)) / 100.0;
                r = r0 + (r - r0) * k; g = g0 + (g - g0) * k; b = b0 + (b - b0) * k;
            }
            if (tone) {
                r = factor * (r - 128.0) + 128.0 + offset;
                g = factor * (g - 128.0) + 128.0 + offset;
                b = factor * (b - 128.0) + 128.0 + offset;
            }
            if (a.saturation) {
                const double gray = 0.299 * r + 0.587 * g + 0.114 * b;
                r = gray + (r - gray) * sat;
                g = gray + (g - gray) * sat;
                b = gray + (b - gray) * sat;
            }
            r += warm; b -= warm;
            g -= tintG;
            if (vig > 0.0) {
                const double d = maxD > 0.0 ? std::sqrt((x - cx) * (x - cx) + (y - cy) * (y - cy)) / maxD : 0.0;
                double t = (d - 0.35) / 0.65;
                t = std::max(0.0, std::min(1.0, t));
                const double k = 1.0 - vig * t * t * (3.0 - 2.0 * t);
                r *= k; g *= k; b *= k;
            }
            const auto q = [](double v) {
                return static_cast<std::uint8_t>(std::max<long>(0, std::min<long>(255, std::lround(v))));
            };
            pixel = MakeColor(q(r), q(g), q(b), Alpha(px)).argb;
        }
    }
}

void Image::BoxBlur(int radius) {
    if (radius <= 0 || size_.w <= 0 || size_.h <= 0) return;
    touch();
    const std::vector<std::uint32_t> src = pixels_;
    for (int y = 0; y < size_.h; ++y) {
        for (int x = 0; x < size_.w; ++x) {
            int sr = 0, sg = 0, sb = 0, sa = 0, cnt = 0;
            for (int dy = -radius; dy <= radius; ++dy) {
                const int ny = std::max(0, std::min(size_.h - 1, y + dy));
                for (int dx = -radius; dx <= radius; ++dx) {
                    const int nx = std::max(0, std::min(size_.w - 1, x + dx));
                    const Color c{src[static_cast<std::size_t>(ny) * size_.w + nx]};
                    sr += Red(c); sg += Green(c); sb += Blue(c); sa += Alpha(c);
                    ++cnt;
                }
            }
            pixels_[static_cast<std::size_t>(y) * size_.w + x] =
                MakeColor(static_cast<std::uint8_t>(sr / cnt),
                          static_cast<std::uint8_t>(sg / cnt),
                          static_cast<std::uint8_t>(sb / cnt),
                          static_cast<std::uint8_t>(sa / cnt)).argb;
        }
    }
}

void Image::Sharpen() {
    if (size_.w <= 0 || size_.h <= 0) return;
    touch();
    const std::vector<std::uint32_t> src = pixels_;
    auto at = [&](int x, int y) {
        x = std::max(0, std::min(size_.w - 1, x));
        y = std::max(0, std::min(size_.h - 1, y));
        return Color{src[static_cast<std::size_t>(y) * size_.w + x]};
    };
    auto clamp8 = [](int v) -> std::uint8_t {
        return static_cast<std::uint8_t>(std::max(0, std::min(255, v)));
    };
    for (int y = 0; y < size_.h; ++y) {
        for (int x = 0; x < size_.w; ++x) {
            const Color c = at(x, y);
            const Color u = at(x, y - 1), d = at(x, y + 1);
            const Color l = at(x - 1, y), r = at(x + 1, y);
            const int nr = 5 * Red(c) - Red(u) - Red(d) - Red(l) - Red(r);
            const int ng = 5 * Green(c) - Green(u) - Green(d) - Green(l) - Green(r);
            const int nb = 5 * Blue(c) - Blue(u) - Blue(d) - Blue(l) - Blue(r);
            pixels_[static_cast<std::size_t>(y) * size_.w + x] =
                MakeColor(clamp8(nr), clamp8(ng), clamp8(nb), Alpha(c)).argb;
        }
    }
}

void Image::Pixelate(int blockSize) {
    if (blockSize <= 1 || size_.w <= 0 || size_.h <= 0) return;
    touch();
    for (int by = 0; by < size_.h; by += blockSize) {
        const int yEnd = std::min(size_.h, by + blockSize);
        for (int bx = 0; bx < size_.w; bx += blockSize) {
            const int xEnd = std::min(size_.w, bx + blockSize);
            int sr = 0, sg = 0, sb = 0, sa = 0, cnt = 0;
            for (int y = by; y < yEnd; ++y) {
                for (int x = bx; x < xEnd; ++x) {
                    const Color c{pixels_[static_cast<std::size_t>(y) * size_.w + x]};
                    sr += Red(c); sg += Green(c); sb += Blue(c); sa += Alpha(c);
                    ++cnt;
                }
            }
            const std::uint32_t avg = MakeColor(
                static_cast<std::uint8_t>(sr / cnt), static_cast<std::uint8_t>(sg / cnt),
                static_cast<std::uint8_t>(sb / cnt), static_cast<std::uint8_t>(sa / cnt)).argb;
            for (int y = by; y < yEnd; ++y)
                for (int x = bx; x < xEnd; ++x)
                    pixels_[static_cast<std::size_t>(y) * size_.w + x] = avg;
        }
    }
}

void Image::AutoContrast() {
    if (pixels_.empty()) return;
    std::uint8_t minR = 255, maxR = 0, minG = 255, maxG = 0, minB = 255, maxB = 0;
    bool any = false;
    for (const auto pixel : pixels_) {
        const Color c{pixel};
        if (Alpha(c) == 0) continue;
        any = true;
        minR = std::min(minR, Red(c)); maxR = std::max(maxR, Red(c));
        minG = std::min(minG, Green(c)); maxG = std::max(maxG, Green(c));
        minB = std::min(minB, Blue(c)); maxB = std::max(maxB, Blue(c));
    }
    if (!any) return;
    touch();
    auto stretch = [](std::uint8_t v, std::uint8_t lo, std::uint8_t hi) -> std::uint8_t {
        if (hi <= lo) return v;
        return static_cast<std::uint8_t>((static_cast<int>(v - lo) * 255) / (hi - lo));
    };
    for (auto& pixel : pixels_) {
        const Color c{pixel};
        if (Alpha(c) == 0) continue;
        pixel = MakeColor(stretch(Red(c), minR, maxR), stretch(Green(c), minG, maxG),
                          stretch(Blue(c), minB, maxB), Alpha(c)).argb;
    }
}

void Image::Posterize(int levels) {
    if (levels < 2) levels = 2;
    if (levels > 16) levels = 16;
    touch();
    const int step = 255 / (levels - 1);
    auto quant = [levels, step](std::uint8_t v) -> std::uint8_t {
        const int idx = (static_cast<int>(v) * (levels - 1) + 127) / 255;
        return static_cast<std::uint8_t>(std::min(255, idx * step));
    };
    for (auto& pixel : pixels_) {
        const Color c{pixel};
        pixel = MakeColor(quant(Red(c)), quant(Green(c)), quant(Blue(c)), Alpha(c)).argb;
    }
}

void Image::EdgeDetect() {
    if (size_.w <= 0 || size_.h <= 0) return;
    touch();
    const std::vector<std::uint32_t> src = pixels_;
    auto at = [&](int x, int y) {
        x = std::max(0, std::min(size_.w - 1, x));
        y = std::max(0, std::min(size_.h - 1, y));
        return Color{src[static_cast<std::size_t>(y) * size_.w + x]};
    };
    auto clamp8 = [](int v) -> std::uint8_t {
        return static_cast<std::uint8_t>(std::max(0, std::min(255, v)));
    };
    for (int y = 0; y < size_.h; ++y) {
        for (int x = 0; x < size_.w; ++x) {
            const Color c = at(x, y);
            int sr = 8 * Red(c), sg = 8 * Green(c), sb = 8 * Blue(c);
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    if (dx == 0 && dy == 0) continue;
                    const Color n = at(x + dx, y + dy);
                    sr -= Red(n); sg -= Green(n); sb -= Blue(n);
                }
            }
            pixels_[static_cast<std::size_t>(y) * size_.w + x] =
                MakeColor(clamp8(sr), clamp8(sg), clamp8(sb), Alpha(c)).argb;
        }
    }
}

void Image::Emboss() {
    if (size_.w <= 0 || size_.h <= 0) return;
    touch();
    const std::vector<std::uint32_t> src = pixels_;
    auto lum = [&](int x, int y) {
        x = std::max(0, std::min(size_.w - 1, x));
        y = std::max(0, std::min(size_.h - 1, y));
        const Color c{src[static_cast<std::size_t>(y) * size_.w + x]};
        return (299 * Red(c) + 587 * Green(c) + 114 * Blue(c)) / 1000;
    };
    for (int y = 0; y < size_.h; ++y) {
        for (int x = 0; x < size_.w; ++x) {
            // Diagonal difference (top-left minus bottom-right) lifted to mid grey.
            const int v = std::max(0, std::min(255, 128 + lum(x - 1, y - 1) - lum(x + 1, y + 1)));
            const std::uint8_t g = static_cast<std::uint8_t>(v);
            const Color c{src[static_cast<std::size_t>(y) * size_.w + x]};
            pixels_[static_cast<std::size_t>(y) * size_.w + x] = MakeColor(g, g, g, Alpha(c)).argb;
        }
    }
}

void Image::Sketch() {
    if (size_.w <= 0 || size_.h <= 0) return;
    touch();
    const std::vector<std::uint32_t> src = pixels_;
    auto lum = [&](int x, int y) {
        x = std::max(0, std::min(size_.w - 1, x));
        y = std::max(0, std::min(size_.h - 1, y));
        const Color c{src[static_cast<std::size_t>(y) * size_.w + x]};
        return (299 * Red(c) + 587 * Green(c) + 114 * Blue(c)) / 1000;
    };
    for (int y = 0; y < size_.h; ++y) {
        for (int x = 0; x < size_.w; ++x) {
            const int gx = lum(x + 1, y - 1) + 2 * lum(x + 1, y) + lum(x + 1, y + 1) -
                           lum(x - 1, y - 1) - 2 * lum(x - 1, y) - lum(x - 1, y + 1);
            const int gy = lum(x - 1, y + 1) + 2 * lum(x, y + 1) + lum(x + 1, y + 1) -
                           lum(x - 1, y - 1) - 2 * lum(x, y - 1) - lum(x + 1, y - 1);
            const int edge = std::min(255, (std::abs(gx) + std::abs(gy)) / 2);
            const std::uint8_t v = static_cast<std::uint8_t>(255 - edge);
            const Color c{src[static_cast<std::size_t>(y) * size_.w + x]};
            pixels_[static_cast<std::size_t>(y) * size_.w + x] = MakeColor(v, v, v, Alpha(c)).argb;
        }
    }
}

void Image::OilPaint(int radius) {
    if (size_.w <= 0 || size_.h <= 0) return;
    radius = std::max(1, std::min(8, radius));
    touch();
    const std::vector<std::uint32_t> src = pixels_;
    static constexpr int kLevels = 20;
    const auto rows = [&](int yBegin, int yEnd) {
    for (int y = yBegin; y < yEnd; ++y) {
        for (int x = 0; x < size_.w; ++x) {
            int count[kLevels] = {};
            int sr[kLevels] = {}, sg[kLevels] = {}, sb[kLevels] = {};
            for (int dy = -radius; dy <= radius; ++dy) {
                const int yy = std::max(0, std::min(size_.h - 1, y + dy));
                for (int dx = -radius; dx <= radius; ++dx) {
                    const int xx = std::max(0, std::min(size_.w - 1, x + dx));
                    const Color c{src[static_cast<std::size_t>(yy) * size_.w + xx]};
                    const int level = ((299 * Red(c) + 587 * Green(c) + 114 * Blue(c)) / 1000) * (kLevels - 1) / 255;
                    ++count[level]; sr[level] += Red(c); sg[level] += Green(c); sb[level] += Blue(c);
                }
            }
            int best = 0;
            for (int i = 1; i < kLevels; ++i) if (count[i] > count[best]) best = i;
            const Color orig{src[static_cast<std::size_t>(y) * size_.w + x]};
            pixels_[static_cast<std::size_t>(y) * size_.w + x] =
                MakeColor(static_cast<std::uint8_t>(sr[best] / count[best]), static_cast<std::uint8_t>(sg[best] / count[best]),
                          static_cast<std::uint8_t>(sb[best] / count[best]), Alpha(orig)).argb;
        }
    }
    };
    // Rows are independent (they read `src`, write their own pixels), so split them over the cores.
    const int workers = std::max(1, std::min(16, static_cast<int>(std::thread::hardware_concurrency())));
    if (workers == 1 || static_cast<long long>(size_.w) * size_.h < 200000) { rows(0, size_.h); return; }
    std::vector<std::thread> pool;
    for (int i = 0; i < workers; ++i)
        pool.emplace_back(rows, size_.h * i / workers, size_.h * (i + 1) / workers);
    for (auto& t : pool) t.join();
}

int Image::RemoveBackground(int tolerance) {
    if (size_.w <= 0 || size_.h <= 0) return 0;
    // Key = the most common border colour. The old code keyed on the top-left pixel alone,
    // so a subject that touches one corner (or a stray speck there) hijacked the whole
    // removal. Ties resolve to the first colour seen scanning from the top-left, so a
    // uniform border still keys exactly as before.
    std::map<std::uint32_t, int> borderCount;
    auto countBorder = [&](int x, int y) {
        ++borderCount[pixels_[static_cast<std::size_t>(y) * size_.w + x]];
    };
    for (int x = 0; x < size_.w; ++x) { countBorder(x, 0); countBorder(x, size_.h - 1); }
    for (int y = 1; y < size_.h - 1; ++y) { countBorder(0, y); countBorder(size_.w - 1, y); }
    std::uint32_t keyArgb = pixels_[0];
    int keyVotes = -1;
    auto voteBorder = [&](int x, int y) {
        const std::uint32_t argb = pixels_[static_cast<std::size_t>(y) * size_.w + x];
        const int votes = borderCount[argb];
        if (votes > keyVotes) { keyVotes = votes; keyArgb = argb; }
    };
    for (int x = 0; x < size_.w; ++x) { voteBorder(x, 0); voteBorder(x, size_.h - 1); }
    for (int y = 1; y < size_.h - 1; ++y) { voteBorder(0, y); voteBorder(size_.w - 1, y); }
    const Color key{keyArgb};
    auto dist = [&](Color a) {
        return std::abs(static_cast<int>(Red(a)) - Red(key)) + std::abs(static_cast<int>(Green(a)) - Green(key)) +
               std::abs(static_cast<int>(Blue(a)) - Blue(key));
    };
    std::vector<std::uint8_t> kept(static_cast<std::size_t>(size_.w) * size_.h, 1);
    std::vector<Point> stack;
    auto push = [&](int x, int y) {
        if (x < 0 || y < 0 || x >= size_.w || y >= size_.h) return;
        const std::size_t i = static_cast<std::size_t>(y) * size_.w + x;
        if (!kept[i]) return;
        if (dist(Color{pixels_[i]}) > tolerance) return;
        kept[i] = 0;
        stack.push_back(Point{x, y});
    };
    for (int x = 0; x < size_.w; ++x) { push(x, 0); push(x, size_.h - 1); }
    for (int y = 0; y < size_.h; ++y) { push(0, y); push(size_.w - 1, y); }
    while (!stack.empty()) {
        const Point p = stack.back();
        stack.pop_back();
        push(p.x + 1, p.y); push(p.x - 1, p.y); push(p.x, p.y + 1); push(p.x, p.y - 1);
    }
    // Edge-aware trim: a flood stops where the colour distance first exceeds the tolerance,
    // which on a soft (anti-aliased or shadowed) edge lands part-way up the ramp and leaves a
    // light fringe clinging to the subject. For each kept pixel on the cut boundary, compare
    // its distance to the key against its distance to the subject colour sampled 2 px inward
    // along the boundary normal: if it looks more like background than subject, clear it.
    // The cut therefore settles at the colour midpoint of the ramp instead of at the
    // tolerance crossing. Bounded to a few passes so a long shallow gradient cannot march
    // the cut across the whole image (at most kTrimPasses px past the flood boundary).
    // Note: Magic Select's RefineMaskEdges (shrink-only Sobel snap) is deliberately NOT used
    // here: a flood boundary always straddles the colour transition, so its pixels already
    // carry a strong gradient and the weak-gradient precondition of that snap never fires.
    constexpr int kTrimPasses = 4;
    const Point dirs[4] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    for (int pass = 0; pass < kTrimPasses; ++pass) {
        std::vector<std::uint8_t> next = kept;
        bool trimmed = false;
        for (int y = 0; y < size_.h; ++y) {
            for (int x = 0; x < size_.w; ++x) {
                const std::size_t i = static_cast<std::size_t>(y) * size_.w + x;
                if (!kept[i]) continue;
                for (const Point& d : dirs) {
                    const int ox = x + d.x, oy = y + d.y;
                    if (ox < 0 || oy < 0 || ox >= size_.w || oy >= size_.h) continue;
                    if (kept[static_cast<std::size_t>(oy) * size_.w + ox]) continue;
                    // Outside direction is d; sample the subject 2 px inward.
                    const int ix = x - d.x * 2, iy = y - d.y * 2;
                    Color inward{0};
                    bool haveInward = false;
                    if (ix >= 0 && iy >= 0 && ix < size_.w && iy < size_.h &&
                        kept[static_cast<std::size_t>(iy) * size_.w + ix]) {
                        inward = Color{pixels_[static_cast<std::size_t>(iy) * size_.w + ix]};
                        haveInward = true;
                    } else {
                        // No kept pixel 2 px in (thin feature): fall back to the mean of
                        // the kept 4-neighbours; if there is none, leave the pixel alone.
                        int n = 0, sr = 0, sg = 0, sb = 0;
                        for (const Point& ndir : dirs) {
                            const int nx = x + ndir.x, ny = y + ndir.y;
                            if (nx < 0 || ny < 0 || nx >= size_.w || ny >= size_.h) continue;
                            if (!kept[static_cast<std::size_t>(ny) * size_.w + nx]) continue;
                            const Color c{pixels_[static_cast<std::size_t>(ny) * size_.w + nx]};
                            sr += Red(c); sg += Green(c); sb += Blue(c); ++n;
                        }
                        if (n > 0) {
                            inward = MakeColor(static_cast<std::uint8_t>(sr / n), static_cast<std::uint8_t>(sg / n),
                                             static_cast<std::uint8_t>(sb / n), 255);
                            haveInward = true;
                        }
                    }
                    if (!haveInward) continue;
                    const Color here{pixels_[i]};
                    const int toKey = dist(here);
                    const int toSubject = std::abs(static_cast<int>(Red(here)) - Red(inward)) +
                                          std::abs(static_cast<int>(Green(here)) - Green(inward)) +
                                          std::abs(static_cast<int>(Blue(here)) - Blue(inward));
                    if (toKey < toSubject) {
                        next[i] = 0;
                        trimmed = true;
                    }
                    break;  // one outside direction decides the pixel
                }
            }
        }
        kept = std::move(next);
        if (!trimmed) break;
    }
    int cleared = 0;
    for (std::size_t i = 0; i < pixels_.size(); ++i) {
        if (kept[i]) continue;
        if (Alpha(Color{pixels_[i]}) != 0) ++cleared;
        pixels_[i] = MakeColor(0, 0, 0, 0).argb;
    }
    if (cleared > 0) { touch(); RecomputeAlphaFlag(); }
    return cleared;
}

void Image::Threshold(int level) {
    level = std::max(0, std::min(255, level));
    touch();
    for (auto& pixel : pixels_) {
        const Color c{pixel};
        const int l = (299 * Red(c) + 587 * Green(c) + 114 * Blue(c)) / 1000;
        const std::uint8_t v = l >= level ? 255 : 0;
        pixel = MakeColor(v, v, v, Alpha(c)).argb;
    }
}

void Image::RecomputeAlphaFlag() {
    hasAlpha_ = false;
    for (const auto pixel : pixels_) {
        if (Alpha(Color{pixel}) < 255) {
            hasAlpha_ = true;
            return;
        }
    }
}

bool Image::HasTransparentPixels() const {
    return hasAlpha_;  // maintained eagerly; no per-frame full-image scan
}

}  // namespace pr
