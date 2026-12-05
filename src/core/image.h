// Image model. Mirrors BasePaint::Image (REA ev_4c7ccd8f9c9b806...):
// Create, Bitmap, Size, Clear, Crop, Resize(SIZE, ResizeMode, ResizeDirection),
// Rotate, HorizontalFlip, VerticalFlip, HorizontalSkew, VerticalSkew,
// InvertColors, HasTransparentPixels — plus the free geometry utilities
// NormalizeAngle, ToDegree, ToRadian, RotatePoint,
// ComputeRotatedDestinationSizeAndPoints, IsValidSkewValue.
#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

#include "color.h"
#include "geometry.h"

namespace pr {

enum class ResizeMode { Nearest, Bilinear };
enum class ResizeDirection { Both, HorizontalOnly, VerticalOnly };

// Paint 3D-style tone adjustments, each in [-100, 100] (vignette [0, 100]); 0 = unchanged.
struct ImageAdjust {
    int brightness = 0, contrast = 0, saturation = 0, temperature = 0, tint = 0, vignette = 0;
    int filter = 0;            // 0 = none, 1..kFilterCount = preset (see FilterName)
    int filterStrength = 100;  // [0, 100] blend between original and filtered
    bool IsIdentity() const {
        return !brightness && !contrast && !saturation && !temperature && !tint && !vignette &&
               (filter == 0 || filterStrength == 0);
    }
};
constexpr int kFilterCount = 12;
const wchar_t* FilterName(int filter);   // 0 -> "None"

class Image {
public:
    static std::unique_ptr<Image> Create(const Size& size);
    static std::unique_ptr<Image> Create(const Size& size, Color background);

    explicit Image(const Size& size);
    Image(const Size& size, Color background);
    Image(const Image&) = default;
    Image(Image&&) = default;
    // Assigning over an image must never repeat an older revision: the canvas cache is keyed on it.
    Image& operator=(const Image& other) { AssignPixels(other); return *this; }
    Image& operator=(Image&& other) noexcept {
        const std::uint64_t next = (revision_ > other.revision_ ? revision_ : other.revision_) + 1;
        size_ = other.size_;
        pixels_ = std::move(other.pixels_);
        hasAlpha_ = other.hasAlpha_;
        revision_ = next;
        return *this;
    }

    const Size& size() const { return size_; }
    int width() const { return size_.w; }
    int height() const { return size_.h; }
    std::uint32_t* Bitmap() { return pixels_.data(); }
    const std::uint32_t* Bitmap() const { return pixels_.data(); }

    Color GetPixel(const Point& p) const;
    std::uint64_t revision() const { return revision_; }
    void SetPixel(const Point& p, Color c);
    void Clear(Color background);
    void FillRect(const Rect& rect, Color c);
    void Blit(const Image& source, const Point& destination, bool transparent = false, Color key = Color{0});

    bool Crop(const Rect& rect);
    bool Resize(const Size& size, ResizeMode mode, ResizeDirection direction);
    bool ResizeCanvas(const Size& size, Color background);
    bool Rotate(double radians);
    bool RotateWithFill(double radians, Color fill);   // uncovered corners get `fill`
    void HorizontalFlip();
    void VerticalFlip();
    bool HorizontalSkew(int degrees);
    bool VerticalSkew(int degrees);
    void InvertColors();
    void ToGrayscale();
    void ToSepia();
    void AdjustBrightnessContrast(int brightness, int contrast);
    void Adjust(const ImageAdjust& a);           // brightness/contrast, saturation, temperature/tint, vignette
    void AssignPixels(const Image& other);       // copy pixels + size, revision keeps increasing
    void BoxBlur(int radius = 1);
    void Sharpen();
    void Pixelate(int blockSize = 8);
    void AutoContrast();
    void Posterize(int levels = 4);
    void EdgeDetect();
    void Emboss();
    void Sketch();                               // pencil-sketch look: dark edges on white paper
    void OilPaint(int radius = 3);               // painterly: most frequent intensity bucket in the neighbourhood
    // Makes the background transparent: flood from the border over pixels within `tolerance`
    // (sum of |dR|+|dG|+|dB|) of the key colour, then trims the cut to the colour midpoint
    // of soft edges (see RemoveBackground). The key is the most common border colour,
    // not just the top-left pixel, so a subject pixel touching one corner cannot hijack it.
    // Returns the number of pixels cleared. This is the best non-AI equivalent of Paint 11's
    // one-click AI removal: no cloud/AI is involved, so an enclosed same-colour hole and a
    // subject whose colours genuinely match the background are left alone by design.
    int RemoveBackground(int tolerance = 60);
    void Threshold(int level = 128);
    bool HasTransparentPixels() const;  // cached flag, no per-frame scan
    void RefreshTransparency() { RecomputeAlphaFlag(); }

private:
    Size size_;
    std::vector<std::uint32_t> pixels_;
    std::uint64_t revision_ = 0;
    bool hasAlpha_ = false;
    void touch() { ++revision_; }
    void RecomputeAlphaFlag();
};

// Free rotation of a floating object: bilinear (alpha-weighted), clockwise on screen, the box grows
// to hold the corners and everything outside the source is transparent. Right angles are exact.
Image RotatedSmooth(const Image& source, double radians);

// While alive, the areas that rotate / skew / canvas growth uncover get `fill` instead of their usual
// colour. Used for the upper layers of a layered image, which must stay see-through there.
class UncoveredFillScope {
public:
    explicit UncoveredFillScope(Color fill);
    ~UncoveredFillScope();
    UncoveredFillScope(const UncoveredFillScope&) = delete;
    UncoveredFillScope& operator=(const UncoveredFillScope&) = delete;
private:
    Color fill_;
    const Color* previous_;
};

inline double NormalizeAngle(double radians) {
    constexpr double twoPi = 6.28318530717958647692;
    double r = std::fmod(radians, twoPi);
    if (r < 0.0) r += twoPi;
    return r;
}
inline double ToDegree(double radians) { return radians * 180.0 / 3.14159265358979323846; }
inline double ToRadian(double degrees) { return degrees * 3.14159265358979323846 / 180.0; }

inline Point RotatePoint(const Point& p, const Point& center, double radians) {
    const double dx = static_cast<double>(p.x) - center.x;
    const double dy = static_cast<double>(p.y) - center.y;
    const double c = std::cos(radians);
    const double s = std::sin(radians);
    return Point{static_cast<int>(std::lround(center.x + dx * c - dy * s)),
                 static_cast<int>(std::lround(center.y + dx * s + dy * c))};
}

inline bool IsValidSkewValue(int degrees) { return degrees >= -89 && degrees <= 89; }

// Returns the destination size and the four rotated corners (in destination
// coordinates), matching the shape of the BasePaint export.
inline std::pair<Size, std::array<Point, 4>>
ComputeRotatedDestinationSizeAndPoints(const Size& size, double radians) {
    const Point center{size.w / 2, size.h / 2};
    const std::array<Point, 4> source = {
        Point{0, 0}, Point{size.w, 0}, Point{size.w, size.h}, Point{0, size.h}};
    std::array<Point, 4> rotated{};
    int minX = 0;
    int minY = 0;
    int maxX = 0;
    int maxY = 0;
    for (std::size_t i = 0; i < source.size(); ++i) {
        rotated[i] = RotatePoint(source[i], center, radians);
        minX = std::min(minX, rotated[i].x);
        minY = std::min(minY, rotated[i].y);
        maxX = std::max(maxX, rotated[i].x);
        maxY = std::max(maxY, rotated[i].y);
    }
    for (auto& p : rotated) {
        p.x -= minX;
        p.y -= minY;
    }
    return {Size{maxX - minX, maxY - minY}, rotated};
}

}  // namespace pr
