#include "batch.h"

#include <algorithm>

#include "export_options.h"
#include "view_scale.h"

namespace pr {

Size BatchSize(const Size& source, const BatchOptions& o) {
    if (o.resize == BatchResize::Percent) return ExportSize(source, o.percent);
    if (o.resize == BatchResize::Fit) {
        const double sx = static_cast<double>(std::max(1, o.maxW)) / std::max(1, source.w);
        const double sy = static_cast<double>(std::max(1, o.maxH)) / std::max(1, source.h);
        const double s = std::min(1.0, std::min(sx, sy));
        if (s >= 1.0) return Size{std::max(1, source.w), std::max(1, source.h)};
        return Size{std::max(1, std::min(source.w, static_cast<int>(source.w * s + 0.5))),
                    std::max(1, std::min(source.h, static_cast<int>(source.h * s + 0.5)))};
    }
    return Size{std::max(1, source.w), std::max(1, source.h)};
}

ImageFormat BatchOutputFormat(ImageFormat source, const BatchOptions& o) {
    if (o.format != ImageFormat::Unknown) return o.format;
    // Formats we can read but not write as a flat picture convert to PNG.
    switch (source) {
        case ImageFormat::Bmp: case ImageFormat::Png: case ImageFormat::Jpeg:
        case ImageFormat::Gif: case ImageFormat::Tiff:
            return source;
        default:
            return ImageFormat::Png;
    }
}

bool BatchIsCopyOnly(ImageFormat source, const Size& sourceSize, const BatchOptions& o) {
    const Size target = BatchSize(sourceSize, o);
    return source == ImageFormat::Jpeg && BatchOutputFormat(source, o) == ImageFormat::Jpeg &&
           target.w == sourceSize.w && target.h == sourceSize.h && o.watermark.empty() && !o.applySteps;
}

std::wstring BatchOutputPath(const std::wstring& folder, const std::wstring& sourcePath, ImageFormat format,
                             const BatchOptions& o, const std::function<bool(const std::wstring&)>& exists) {
    std::wstring name = sourcePath.substr(sourcePath.find_last_of(L"\\/") + 1);
    if (const size_t dot = name.rfind(L'.'); dot != std::wstring::npos && dot > 0) name.resize(dot);
    std::wstring dir = folder;
    while (!dir.empty() && (dir.back() == L'\\' || dir.back() == L'/')) dir.pop_back();
    const std::wstring stem = dir + L"\\" + name + o.suffix;
    const std::wstring ext = ExportExtension(format);
    std::wstring path = stem + ext;
    for (int n = 2; exists(path) && n < 100000; ++n) path = stem + L" (" + std::to_wstring(n) + L")" + ext;
    return path;
}

std::unique_ptr<Image> ScaleToSize(const Image& source, const Size& target) {
    const Size t{std::max(1, std::min(target.w, source.width())), std::max(1, std::min(target.h, source.height()))};
    if (t.w == source.width() && t.h == source.height()) return std::make_unique<Image>(source);
    auto out = Image::Create(t);
    AverageDown(source.Bitmap(), source.width(), source.height(), out->Bitmap(), t.w, t.h, Rect{0, 0, t.w, t.h});
    out->RefreshTransparency();
    return out;
}

Rect OpaqueBounds(const Image& image) {
    int x0 = image.width(), y0 = image.height(), x1 = -1, y1 = -1;
    const std::uint32_t* p = image.Bitmap();
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x)
            if (p[static_cast<size_t>(y) * image.width() + x] >> 24) {
                x0 = std::min(x0, x); x1 = std::max(x1, x);
                y0 = std::min(y0, y); y1 = std::max(y1, y);
            }
    if (x1 < 0) return Rect{0, 0, 0, 0};
    return Rect{x0, y0, x1 - x0 + 1, y1 - y0 + 1};
}

Point MarkPosition(const Size& pic, const Size& mark, MarkPlace place, int margin) {
    const int left = margin, top = margin;
    const int right = pic.w - mark.w - margin, bottom = pic.h - mark.h - margin;
    switch (place) {
        case MarkPlace::TopLeft: return Point{std::max(0, left), std::max(0, top)};
        case MarkPlace::TopRight: return Point{std::max(0, right), std::max(0, top)};
        case MarkPlace::BottomLeft: return Point{std::max(0, left), std::max(0, bottom)};
        case MarkPlace::Center: return Point{std::max(0, (pic.w - mark.w) / 2), std::max(0, (pic.h - mark.h) / 2)};
        default: return Point{std::max(0, right), std::max(0, bottom)};
    }
}

void StampMark(Image& dst, const Image& mark, const Point& at, int opacityPercent) {
    const int op = std::max(0, std::min(100, opacityPercent));
    std::uint32_t* d = dst.Bitmap();
    const std::uint32_t* m = mark.Bitmap();
    for (int y = 0; y < mark.height(); ++y) {
        const int dy = at.y + y;
        if (dy < 0 || dy >= dst.height()) continue;
        for (int x = 0; x < mark.width(); ++x) {
            const int dx = at.x + x;
            if (dx < 0 || dx >= dst.width()) continue;
            const std::uint32_t s = m[static_cast<size_t>(y) * mark.width() + x];
            const unsigned sa = ((s >> 24) * static_cast<unsigned>(op) + 50) / 100;
            if (!sa) continue;
            std::uint32_t& t = d[static_cast<size_t>(dy) * dst.width() + dx];
            const unsigned ta = t >> 24;
            const unsigned oa = sa + ta * (255 - sa) / 255;   // result alpha
            if (!oa) continue;
            auto mix = [&](unsigned sc, unsigned tc) {
                return (sc * sa * 255 + tc * ta * (255 - sa) + oa * 127) / (oa * 255);
            };
            t = (oa << 24) | (std::min(255u, mix((s >> 16) & 255, (t >> 16) & 255)) << 16) |
                (std::min(255u, mix((s >> 8) & 255, (t >> 8) & 255)) << 8) | std::min(255u, mix(s & 255, t & 255));
        }
    }
    dst.RefreshTransparency();
}

}  // namespace pr
