#include "layer_doc.h"

#include <algorithm>

namespace pr {
namespace {
inline std::uint32_t OverPixel(std::uint32_t dst, std::uint32_t src) {
    const std::uint32_t sa = src >> 24;
    if (sa == 255) return src;
    if (sa == 0) return dst;
    const std::uint32_t da = dst >> 24;
    if (da == 0) return src;
    const std::uint32_t outA = sa + (da * (255 - sa) + 127) / 255;
    auto ch = [&](int shift) -> std::uint32_t {
        const std::uint32_t s = (src >> shift) & 0xFF, d = (dst >> shift) & 0xFF;
        const std::uint32_t num = s * sa * 255 + d * da * (255 - sa);
        const std::uint32_t den = outA * 255;
        return den ? std::min<std::uint32_t>(255, (num + den / 2) / den) : 0;
    };
    return (outA << 24) | (ch(16) << 16) | (ch(8) << 8) | ch(0);
}

// Blended channel value (straight-alpha RGB, 0..255) for one channel.
inline std::uint32_t BlendChannel(std::uint32_t d, std::uint32_t s, LayerBlend blend) {
    switch (blend) {
        case LayerBlend::Multiply: return (d * s) / 255;
        case LayerBlend::Screen: return 255 - ((255 - d) * (255 - s)) / 255;
        case LayerBlend::Overlay:
            return d < 128 ? (2 * d * s) / 255 : 255 - (2 * (255 - d) * (255 - s)) / 255;
        case LayerBlend::Darken: return std::min(d, s);
        case LayerBlend::Lighten: return std::max(d, s);
        case LayerBlend::Normal:
        default: return s;
    }
}
}  // namespace

const char* LayerBlendName(LayerBlend blend) {
    switch (blend) {
        case LayerBlend::Multiply: return "Multiply";
        case LayerBlend::Screen: return "Screen";
        case LayerBlend::Overlay: return "Overlay";
        case LayerBlend::Darken: return "Darken";
        case LayerBlend::Lighten: return "Lighten";
        case LayerBlend::Normal:
        default: return "Normal";
    }
}

std::uint32_t BlendLayerPixel(std::uint32_t dst, std::uint32_t src, LayerBlend blend, int opacity) {
    const std::uint32_t sa = (src >> 24) * static_cast<std::uint32_t>(std::clamp(opacity, 0, 100)) / 100;
    if (sa == 0) return dst;
    const std::uint32_t eff = (src & 0x00FFFFFFu) | (sa << 24);
    if ((dst >> 24) == 0) return eff;  // blending against nothing is just the source
    if (blend == LayerBlend::Normal) {
        // Fast path identical to the old OverPixel for the default layer.
        return OverPixel(dst, eff);
    }
    const std::uint32_t blended =
        (sa << 24) |
        (BlendChannel((dst >> 16) & 0xFF, (src >> 16) & 0xFF, blend) << 16) |
        (BlendChannel((dst >> 8) & 0xFF, (src >> 8) & 0xFF, blend) << 8) |
        BlendChannel(dst & 0xFF, src & 0xFF, blend);
    return OverPixel(dst, blended);
}

void LayerDoc::SetOpacity(int i, int percent) {
    slots_[static_cast<size_t>(i)].opacity = std::clamp(percent, 0, 100);
    ++epoch_;
}

void LayerDoc::Reset() {
    slots_.clear();
    slots_.emplace_back();
    slots_[0].name = "Layer 1";
    active_ = 0;
    nextNumber_ = 2;
    ++epoch_;
}

void LayerDoc::SetAll(std::vector<std::unique_ptr<Image>> images, std::vector<std::string> names,
                      std::vector<bool> visible, int active, std::unique_ptr<Image>& live,
                      const std::vector<LayerBlend>& blends, const std::vector<int>& opacities) {
    slots_.clear();
    for (size_t i = 0; i < images.size(); ++i) {
        Slot s;
        s.img = std::move(images[i]);
        s.name = i < names.size() ? names[i] : "Layer " + std::to_string(i + 1);
        s.visible = i < visible.size() ? visible[i] : true;
        s.blend = i < blends.size() ? blends[i] : LayerBlend::Normal;
        s.opacity = i < opacities.size() ? std::clamp(opacities[i], 0, 100) : 100;
        slots_.push_back(std::move(s));
    }
    if (slots_.empty()) { Reset(); return; }
    active_ = std::clamp(active, 0, static_cast<int>(slots_.size()) - 1);
    live = std::move(slots_[static_cast<size_t>(active_)].img);
    nextNumber_ = static_cast<int>(slots_.size()) + 1;
    ++epoch_;
}

void LayerDoc::Add(std::unique_ptr<Image>& live) {
    const Size sz = live->size();
    slots_[static_cast<size_t>(active_)].img = std::move(live);
    Slot s;
    s.name = "Layer " + std::to_string(nextNumber_++);
    live = Image::Create(sz, MakeColor(0, 0, 0, 0));
    live->RefreshTransparency();
    slots_.insert(slots_.begin() + active_ + 1, std::move(s));
    ++active_;
    ++epoch_;
}

void LayerDoc::Select(int i, std::unique_ptr<Image>& live) {
    if (i < 0 || i >= Count() || i == active_) return;
    slots_[static_cast<size_t>(active_)].img = std::move(live);
    live = std::move(slots_[static_cast<size_t>(i)].img);
    active_ = i;
    ++epoch_;
}

bool LayerDoc::Delete(std::unique_ptr<Image>& live) {
    if (!Multi()) return false;
    slots_.erase(slots_.begin() + active_);
    if (active_ >= Count()) active_ = Count() - 1;
    live = std::move(slots_[static_cast<size_t>(active_)].img);
    ++epoch_;
    return true;
}

void LayerDoc::Duplicate(std::unique_ptr<Image>& live) {
    Slot s;
    s.name = slots_[static_cast<size_t>(active_)].name + " copy";
    s.visible = slots_[static_cast<size_t>(active_)].visible;
    s.blend = slots_[static_cast<size_t>(active_)].blend;
    s.opacity = slots_[static_cast<size_t>(active_)].opacity;
    std::unique_ptr<Image> copy = std::make_unique<Image>(*live);   // the copy becomes the active one
    slots_[static_cast<size_t>(active_)].img = std::move(live);
    live = std::move(copy);
    slots_.insert(slots_.begin() + active_ + 1, std::move(s));
    ++active_;
    ++epoch_;
}

bool LayerDoc::MoveActive(int direction) {
    const int to = active_ + (direction > 0 ? 1 : -1);
    if (to < 0 || to >= Count()) return false;
    std::swap(slots_[static_cast<size_t>(active_)], slots_[static_cast<size_t>(to)]);
    active_ = to;
    ++epoch_;
    return true;
}

bool LayerDoc::MergeDown(std::unique_ptr<Image>& live) {
    if (active_ <= 0) return false;
    Image& below = *slots_[static_cast<size_t>(active_ - 1)].img;
    if (slots_[static_cast<size_t>(active_)].visible) {
        std::uint32_t* d = below.Bitmap();
        const std::uint32_t* s = live->Bitmap();
        const size_t n = static_cast<size_t>(below.width()) * below.height();
        const LayerBlend blend = slots_[static_cast<size_t>(active_)].blend;
        const int opacity = slots_[static_cast<size_t>(active_)].opacity;
        for (size_t k = 0; k < n; ++k) d[k] = BlendLayerPixel(d[k], s[k], blend, opacity);
        below.RefreshTransparency();
    }
    slots_.erase(slots_.begin() + active_);
    --active_;
    live = std::move(slots_[static_cast<size_t>(active_)].img);
    ++epoch_;
    return true;
}

const Image& LayerDoc::LayerImage(int i, const Image& live) const {
    return i == active_ ? live : *slots_[static_cast<size_t>(i)].img;
}

std::unique_ptr<Image> LayerDoc::Composite(const Image& live) const {
    auto out = Image::Create(live.size(), MakeColor(0, 0, 0, 0));
    std::uint32_t* d = out->Bitmap();
    const size_t n = static_cast<size_t>(live.width()) * live.height();
    for (int i = 0; i < Count(); ++i) {
        if (!slots_[static_cast<size_t>(i)].visible) continue;
        const Image& src = LayerImage(i, live);
        if (src.width() != live.width() || src.height() != live.height()) continue;
        const std::uint32_t* s = src.Bitmap();
        const LayerBlend blend = slots_[static_cast<size_t>(i)].blend;
        const int opacity = slots_[static_cast<size_t>(i)].opacity;
        for (size_t k = 0; k < n; ++k) d[k] = BlendLayerPixel(d[k], s[k], blend, opacity);
    }
    out->RefreshTransparency();
    return out;
}

std::uint64_t LayerDoc::Signature(const Image& live) const {
    std::uint64_t h = 1469598103934665603ull;
    auto mix = [&](std::uint64_t v) { h ^= v + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2); };
    mix(epoch_);
    mix(static_cast<std::uint64_t>(active_));
    for (int i = 0; i < Count(); ++i) {
        const Image& im = LayerImage(i, live);
        mix(im.revision());
        mix(static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(&im)));
        mix(slots_[static_cast<size_t>(i)].visible ? 1 : 2);
        mix(static_cast<std::uint64_t>(slots_[static_cast<size_t>(i)].blend));
        mix(static_cast<std::uint64_t>(slots_[static_cast<size_t>(i)].opacity));
    }
    return h;
}

void LayerDoc::ForEachInactive(const std::function<void(Image&)>& fn) {
    for (int i = 0; i < Count(); ++i)
        if (i != active_ && slots_[static_cast<size_t>(i)].img) fn(*slots_[static_cast<size_t>(i)].img);
}

void LayerDoc::ForEachLayer(Image& live, const std::function<void(Image&, bool)>& fn) {
    for (int i = 0; i < Count(); ++i) {
        Image* image = i == active_ ? &live : slots_[static_cast<size_t>(i)].img.get();
        if (image) fn(*image, i == 0);
    }
}

}  // namespace pr
