#include "export_options.h"

#include <algorithm>

#include "view_scale.h"

namespace pr {

Size ExportSize(const Size& source, int scalePercent) {
    const int p = std::max(1, std::min(100, scalePercent));
    return Size{std::max(1, static_cast<int>((static_cast<long long>(source.w) * p + 50) / 100)),
                std::max(1, static_cast<int>((static_cast<long long>(source.h) * p + 50) / 100))};
}

std::unique_ptr<Image> ScaleForExport(const Image& source, int scalePercent) {
    const Size target = ExportSize(source.size(), scalePercent);
    if (target.w == source.width() && target.h == source.height()) return std::make_unique<Image>(source);
    auto out = Image::Create(target);
    AverageDown(source.Bitmap(), source.width(), source.height(), out->Bitmap(), target.w, target.h,
                Rect{0, 0, target.w, target.h});
    out->RefreshTransparency();
    return out;
}

bool ExportNeedsOpaque(ImageFormat format) { return format == ImageFormat::Jpeg || format == ImageFormat::Bmp; }

void FlattenOnWhite(Image& image) {
    std::uint32_t* p = image.Bitmap();
    const std::size_t n = static_cast<std::size_t>(image.width()) * image.height();
    for (std::size_t i = 0; i < n; ++i) {
        const std::uint32_t v = p[i];
        const unsigned a = v >> 24;
        if (a == 255) continue;
        auto mix = [&](unsigned c) { return (c * a + 255u * (255u - a) + 127u) / 255u; };
        p[i] = 0xFF000000u | (mix((v >> 16) & 255u) << 16) | (mix((v >> 8) & 255u) << 8) | mix(v & 255u);
    }
    image.RefreshTransparency();
}

const wchar_t* ExportExtension(ImageFormat format) {
    switch (format) {
        case ImageFormat::Jpeg: return L".jpg";
        case ImageFormat::Bmp: return L".bmp";
        case ImageFormat::Gif: return L".gif";
        case ImageFormat::Tiff: return L".tif";
        default: return L".png";
    }
}

}  // namespace pr
