#include "layer_doc.h"

#include <algorithm>
#include <cstring>
#include <mutex>
#include <thread>

#include "photo.h"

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
        case LayerBlend::ColorDodge:
            return d == 0 ? 0 : s == 255 ? 255 : std::min<std::uint32_t>(255, d * 255 / (255 - s));
        case LayerBlend::ColorBurn:
            return d == 255 ? 255 : s == 0 ? 0 : 255 - std::min<std::uint32_t>(255, (255 - d) * 255 / s);
        case LayerBlend::HardLight:
            return s < 128 ? (2 * d * s) / 255 : 255 - (2 * (255 - d) * (255 - s)) / 255;
        case LayerBlend::SoftLight: {   // Pegtop: smooth, no jump at middle grey
            const std::uint32_t multiply = d * s / 255;
            const std::uint32_t screen = 255 - (255 - d) * (255 - s) / 255;
            return ((255 - d) * multiply + d * screen) / 255;
        }
        case LayerBlend::Difference: return d > s ? d - s : s - d;
        case LayerBlend::Exclusion: return d + s - 2 * d * s / 255;
        case LayerBlend::Add: return std::min<std::uint32_t>(255, d + s);
        case LayerBlend::Subtract: return d > s ? d - s : 0;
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
        case LayerBlend::ColorDodge: return "Color dodge";
        case LayerBlend::ColorBurn: return "Color burn";
        case LayerBlend::HardLight: return "Hard light";
        case LayerBlend::SoftLight: return "Soft light";
        case LayerBlend::Difference: return "Difference";
        case LayerBlend::Exclusion: return "Exclusion";
        case LayerBlend::Add: return "Add";
        case LayerBlend::Subtract: return "Subtract";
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

const char* LayerAdjustName(LayerAdjust adjust) {
    static const char* const kNames[kLayerAdjustCount] = {
        "None", "Brighter", "Darker", "More contrast", "Less contrast", "More colour",
        "Less colour", "Warmer", "Cooler", "Black and white", "Sepia", "Invert"};
    const int i = static_cast<int>(adjust);
    return i >= 0 && i < kLayerAdjustCount ? kNames[i] : kNames[0];
}

void ApplyLayerAdjust(Image& image, LayerAdjust adjust) {
    ImageAdjust a;
    switch (adjust) {
        case LayerAdjust::Brighter: a.brightness = 30; break;
        case LayerAdjust::Darker: a.brightness = -30; break;
        case LayerAdjust::MoreContrast: a.contrast = 30; break;
        case LayerAdjust::LessContrast: a.contrast = -30; break;
        case LayerAdjust::MoreColor: a.saturation = 40; break;
        case LayerAdjust::LessColor: a.saturation = -40; break;
        case LayerAdjust::Warmer: a.temperature = 30; break;
        case LayerAdjust::Cooler: a.temperature = -30; break;
        case LayerAdjust::BlackAndWhite: image.ToGrayscale(); return;
        case LayerAdjust::Sepia: image.ToSepia(); return;
        case LayerAdjust::Invert: image.InvertColors(); return;
        default: return;
    }
    image.Adjust(a);
}

int MaskCoverage(std::uint32_t p) {
    const int a = static_cast<int>(p >> 24);
    const int grey = static_cast<int>(
        (((p >> 16) & 0xFF) * 77 + ((p >> 8) & 0xFF) * 150 + (p & 0xFF) * 29) >> 8);
    return 255 - (a * (255 - grey) + 127) / 255;
}

namespace {
std::uint32_t ScaleAlpha(std::uint32_t pixel, int coverage) {
    const std::uint32_t a = ((pixel >> 24) * static_cast<std::uint32_t>(coverage) + 127) / 255;
    return (pixel & 0x00FFFFFFu) | (a << 24);
}

// Paints `color` over `tile` (whose corner is `at` in the picture) wherever `shape`, placed at
// (left, top) in the picture, is set.
void PaintShape(Image& tile, const Point& at, const Mask8& shape, int left, int top, int width,
                std::uint32_t color, int strength) {
    const int height = static_cast<int>(shape.size()) / width;
    const int x0 = std::max(left, at.x), x1 = std::min(left + width, at.x + tile.width());
    const int y0 = std::max(top, at.y), y1 = std::min(top + height, at.y + tile.height());
    std::uint32_t* d = tile.Bitmap();
    for (int y = y0; y < y1; ++y) {
        const std::uint8_t* row = shape.data() + static_cast<size_t>(y - top) * width;
        std::uint32_t* out = d + static_cast<size_t>(y - at.y) * tile.width();
        for (int x = x0; x < x1; ++x)
            if (row[x - left])
                out[x - at.x] = BlendLayerPixel(out[x - at.x], ScaleAlpha(color, row[x - left]),
                                                LayerBlend::Normal, strength);
    }
}

int StyleReach(const LayerStyle& style) { return style.Any() ? 2 * style.size + 2 : 0; }

}  // namespace

// The blurred / grown shapes of a styled layer. Building them is the slow part of drawing an
// effect, and it depends only on the layer's coverage, not on opacity or colours, so they are
// kept under a hash of that coverage. A large picture is drawn by several threads at once.
struct StyleMasks {
    Mask8 shadow, glow, outline;
    size_t Bytes() const { return shadow.size() + glow.size() + outline.size(); }
};
struct LayerStyleCache {
    std::mutex lock;
    std::vector<std::pair<std::uint64_t, std::shared_ptr<const StyleMasks>>> entries;
    size_t bytes = 0;

    std::shared_ptr<const StyleMasks> Find(std::uint64_t key) {
        std::lock_guard<std::mutex> hold(lock);
        for (const auto& e : entries)
            if (e.first == key) return e.second;
        return nullptr;
    }
    void Keep(std::uint64_t key, std::shared_ptr<const StyleMasks> masks) {
        std::lock_guard<std::mutex> hold(lock);
        bytes += masks->Bytes();
        entries.emplace_back(key, std::move(masks));
        while (entries.size() > 1 && (entries.size() > 32 || bytes > 64u * 1024 * 1024)) {
            bytes -= entries.front().second->Bytes();
            entries.erase(entries.begin());
        }
    }
};

namespace {

std::uint64_t HashBytes(const std::uint8_t* p, size_t n, std::uint64_t seed) {
    std::uint64_t h = seed ^ (n * 0x9E3779B97F4A7C15ull);
    size_t i = 0;
    for (; i + 8 <= n; i += 8) {
        std::uint64_t v;
        std::memcpy(&v, p + i, 8);
        h = (h ^ v) * 0x100000001B3ull;
        h ^= h >> 29;
    }
    for (; i < n; ++i) h = (h ^ p[i]) * 0x100000001B3ull;
    return h;
}

// Shadow, glow and outline of the pixels `s` (limited by mask `m`) of a `w` x `h` picture, as
// far as they fall on `tile`. Only the box the effects can reach is worked on.
void DrawStyle(Image& tile, const Point& at, const std::uint32_t* s, const std::uint32_t* m, int w,
               int h, const LayerStyle& style, int opacity, LayerStyleCache* cache) {
    const auto alphaAt = [&](int x, int y) {
        const size_t k = static_cast<size_t>(y) * w + x;
        return static_cast<std::uint8_t>(ScaleAlpha(s[k], m ? MaskCoverage(m[k]) : 255) >> 24);
    };
    const int margin = StyleReach(style);
    const int left = std::max(0, at.x - margin), right = std::min(w, at.x + tile.width() + margin);
    const int top = std::max(0, at.y - margin), bottom = std::min(h, at.y + tile.height() + margin);
    int x0 = w, y0 = h, x1 = -1, y1 = -1;
    for (int y = top; y < bottom; ++y)
        for (int x = left; x < right; ++x)
            if ((s[static_cast<size_t>(y) * w + x] >> 24) && alphaAt(x, y)) {
                x0 = std::min(x0, x);
                x1 = std::max(x1, x);
                y0 = std::min(y0, y);
                y1 = std::max(y1, y);
            }
    if (x1 < 0) return;
    x0 = std::max(left, x0 - margin);
    y0 = std::max(top, y0 - margin);
    x1 = std::min(right - 1, x1 + margin);
    y1 = std::min(bottom - 1, y1 + margin);
    const int bw = x1 - x0 + 1, bh = y1 - y0 + 1;
    Mask8 shape(static_cast<size_t>(bw) * bh);
    for (int y = 0; y < bh; ++y)
        for (int x = 0; x < bw; ++x) shape[static_cast<size_t>(y) * bw + x] = alphaAt(x0 + x, y0 + y);

    const std::uint64_t key = HashBytes(
        shape.data(), shape.size(),
        (static_cast<std::uint64_t>(bw) << 32) ^ (static_cast<std::uint64_t>(style.size) << 8) ^
            ((style.shadow ? 1u : 0u) | (style.outline ? 2u : 0u) | (style.glow ? 4u : 0u)));
    std::shared_ptr<const StyleMasks> masks = cache ? cache->Find(key) : nullptr;
    if (!masks) {
        auto built = std::make_shared<StyleMasks>();
        if (style.shadow) {   // moved down and right, then softened
            Mask8 moved(shape.size(), 0);
            const int off = style.size;
            for (int y = off; y < bh; ++y)
                for (int x = off; x < bw; ++x)
                    moved[static_cast<size_t>(y) * bw + x] = shape[static_cast<size_t>(y - off) * bw + x - off];
            built->shadow = FeatherMask(moved, bw, bh, std::max(1, style.size / 2));
        }
        if (style.glow) built->glow = FeatherMask(GrowMask(shape, bw, bh, style.size), bw, bh, style.size);
        if (style.outline) built->outline = GrowMask(shape, bw, bh, std::max(1, style.size / 2));
        masks = built;
        if (cache) cache->Keep(key, masks);
    }
    if (style.shadow) PaintShape(tile, at, masks->shadow, x0, y0, bw, 0xFF000000u, opacity * 55 / 100);
    if (style.glow) PaintShape(tile, at, masks->glow, x0, y0, bw, style.glowColor, opacity);
    if (style.outline) PaintShape(tile, at, masks->outline, x0, y0, bw, style.outlineColor, opacity);
}
}  // namespace

void LayerDoc::SetOpacity(int i, int percent) {
    slots_[static_cast<size_t>(i)].opacity = std::clamp(percent, 0, 100);
    ++epoch_;
}

void LayerDoc::Reset() {
    styleCache_ = std::make_shared<LayerStyleCache>();
    slots_.clear();
    slots_.emplace_back();
    slots_[0].name = "Layer 1";
    groups_.clear();
    editingMask_ = false;
    nextGroup_ = 1;
    active_ = 0;
    nextNumber_ = 2;
    ++epoch_;
}

void LayerDoc::Park(std::unique_ptr<Image>& live) {
    Slot& s = slots_[static_cast<size_t>(active_)];
    if (editingMask_) s.mask = std::move(live);   // the pixels are already in s.img
    else s.img = std::move(live);
    editingMask_ = false;
}

void LayerDoc::Take(std::unique_ptr<Image>& live) {
    Slot& s = slots_[static_cast<size_t>(active_)];
    editingMask_ = s.adjust != LayerAdjust::None && s.mask != nullptr;
    live = std::move(editingMask_ ? s.mask : s.img);
    ++epoch_;
}

void LayerDoc::SetAll(std::vector<std::unique_ptr<Image>> images, std::vector<std::string> names,
                      std::vector<bool> visible, int active, std::unique_ptr<Image>& live,
                      const std::vector<LayerBlend>& blends, const std::vector<int>& opacities,
                      std::vector<LayerExtras> extras, std::vector<LayerGroup> groups) {
    slots_.clear();
    editingMask_ = false;
    groups_ = std::move(groups);
    nextGroup_ = 1;
    for (const LayerGroup& g : groups_) nextGroup_ = std::max(nextGroup_, g.id + 1);
    for (size_t i = 0; i < images.size(); ++i) {
        Slot s;
        s.img = std::move(images[i]);
        s.name = i < names.size() ? names[i] : "Layer " + std::to_string(i + 1);
        s.visible = i < visible.size() ? visible[i] : true;
        s.blend = i < blends.size() ? blends[i] : LayerBlend::Normal;
        s.opacity = i < opacities.size() ? std::clamp(opacities[i], 0, 100) : 100;
        if (i < extras.size()) {
            LayerExtras& x = extras[i];
            s.mask = std::move(x.mask);
            s.style = x.style;
            s.adjust = x.adjust;
            s.group = FindGroup(x.group) ? x.group : 0;
            s.text = x.text;
            if (s.adjust != LayerAdjust::None && !s.mask)
                s.mask = Image::Create(s.img->size(), MakeColor(255, 255, 255, 255));
        }
        slots_.push_back(std::move(s));
    }
    if (slots_.empty()) { Reset(); return; }
    PruneGroups();
    active_ = std::clamp(active, 0, static_cast<int>(slots_.size()) - 1);
    nextNumber_ = static_cast<int>(slots_.size()) + 1;
    Take(live);
}

void LayerDoc::Add(std::unique_ptr<Image>& live) {
    const Size sz = live->size();
    Park(live);
    Slot s;
    s.name = "Layer " + std::to_string(nextNumber_++);
    s.group = slots_[static_cast<size_t>(active_)].group;
    live = Image::Create(sz, MakeColor(0, 0, 0, 0));
    live->RefreshTransparency();
    slots_.insert(slots_.begin() + active_ + 1, std::move(s));
    ++active_;
    ++epoch_;
}

void LayerDoc::AddAdjustment(LayerAdjust adjust, std::unique_ptr<Image>& live) {
    if (adjust == LayerAdjust::None) return;
    const Size sz = live->size();
    Park(live);
    Slot s;
    s.name = LayerAdjustName(adjust);
    s.adjust = adjust;
    s.group = slots_[static_cast<size_t>(active_)].group;
    s.img = Image::Create(sz, MakeColor(0, 0, 0, 0));
    s.img->RefreshTransparency();
    s.mask = Image::Create(sz, MakeColor(255, 255, 255, 255));
    slots_.insert(slots_.begin() + active_ + 1, std::move(s));
    ++active_;
    Take(live);
}

void LayerDoc::Select(int i, std::unique_ptr<Image>& live) {
    if (i < 0 || i >= Count() || i == active_) return;
    Park(live);
    active_ = i;
    Take(live);
}

bool LayerDoc::Delete(std::unique_ptr<Image>& live) {
    if (!Multi()) return false;
    editingMask_ = false;
    slots_.erase(slots_.begin() + active_);
    if (active_ >= Count()) active_ = Count() - 1;
    PruneGroups();
    Take(live);
    return true;
}

void LayerDoc::Duplicate(std::unique_ptr<Image>& live) {
    Park(live);
    const Slot& from = slots_[static_cast<size_t>(active_)];
    Slot s;
    s.name = from.name + " copy";
    s.visible = from.visible;
    s.blend = from.blend;
    s.opacity = from.opacity;
    s.style = from.style;
    s.adjust = from.adjust;
    s.group = from.group;
    s.text = from.text;
    s.img = std::make_unique<Image>(*from.img);
    if (from.mask) s.mask = std::make_unique<Image>(*from.mask);
    slots_.insert(slots_.begin() + active_ + 1, std::move(s));
    ++active_;
    Take(live);
}

bool LayerDoc::MoveActive(int direction) {
    const int to = active_ + (direction > 0 ? 1 : -1);
    if (to < 0 || to >= Count()) return false;
    Slot& a = slots_[static_cast<size_t>(active_)];
    const int other = slots_[static_cast<size_t>(to)].group;
    // Groups stay in one piece: the first step across a group edge only changes membership.
    if (a.group != other) {
        a.group = a.group != 0 ? 0 : other;
        PruneGroups();
        ++epoch_;
        return true;
    }
    std::swap(slots_[static_cast<size_t>(active_)], slots_[static_cast<size_t>(to)]);
    active_ = to;
    ++epoch_;
    return true;
}

bool LayerDoc::MergeDown(std::unique_ptr<Image>& live) {
    if (active_ <= 0) return false;
    Slot& under = slots_[static_cast<size_t>(active_ - 1)];
    if (under.adjust != LayerAdjust::None) return false;   // nothing to merge into
    Park(live);
    if (under.mask) {   // the mask belongs to the lower layer only, so bake it first
        std::uint32_t* d = under.img->Bitmap();
        const std::uint32_t* m = under.mask->Bitmap();
        const size_t n = static_cast<size_t>(under.img->width()) * under.img->height();
        for (size_t k = 0; k < n; ++k) d[k] = ScaleAlpha(d[k], MaskCoverage(m[k]));
        under.mask.reset();
    }
    if (slots_[static_cast<size_t>(active_)].visible) under.text.clear();   // its pixels are now mixed
    // `live` is parked, so every layer is stored and the live argument of Render is unused.
    if (slots_[static_cast<size_t>(active_)].visible) {
        const int top = active_;
        active_ = -1;
        Render(*under.img, Point{0, 0}, top, *under.img);
        active_ = top;
    }
    under.img->RefreshTransparency();
    slots_.erase(slots_.begin() + active_);
    --active_;
    PruneGroups();
    Take(live);
    return true;
}

bool LayerDoc::HasMask(int i) const {
    return (i == active_ && editingMask_) || slots_[static_cast<size_t>(i)].mask != nullptr;
}

const Image* LayerDoc::MaskImage(int i, const Image& live) const {
    if (i == active_ && editingMask_) return &live;
    return slots_[static_cast<size_t>(i)].mask.get();
}

void LayerDoc::AddMask(const Mask8* coverage, std::unique_ptr<Image>& live) {
    auto mask = Image::Create(live->size(), MakeColor(255, 255, 255, 255));
    const size_t n = static_cast<size_t>(live->width()) * live->height();
    if (coverage && coverage->size() == n) {
        std::uint32_t* d = mask->Bitmap();
        for (size_t k = 0; k < n; ++k) {
            const std::uint32_t v = (*coverage)[k];
            d[k] = 0xFF000000u | (v << 16) | (v << 8) | v;
        }
    }
    mask->RefreshTransparency();
    if (editingMask_) live = std::move(mask);
    else slots_[static_cast<size_t>(active_)].mask = std::move(mask);
    ++epoch_;
}

bool LayerDoc::BeginMaskEdit(std::unique_ptr<Image>& live) {
    Slot& s = slots_[static_cast<size_t>(active_)];
    if (editingMask_ || !s.mask) return false;
    s.img = std::move(live);
    live = std::move(s.mask);
    editingMask_ = true;
    ++epoch_;
    return true;
}

bool LayerDoc::EndMaskEdit(std::unique_ptr<Image>& live) {
    Slot& s = slots_[static_cast<size_t>(active_)];
    if (!editingMask_ || s.adjust != LayerAdjust::None) return false;
    s.mask = std::move(live);
    live = std::move(s.img);
    editingMask_ = false;
    ++epoch_;
    return true;
}

bool LayerDoc::InvertMask(std::unique_ptr<Image>& live) {
    Image* mask = editingMask_ ? live.get() : slots_[static_cast<size_t>(active_)].mask.get();
    if (!mask) return false;
    std::uint32_t* d = mask->Bitmap();
    const size_t n = static_cast<size_t>(mask->width()) * mask->height();
    for (size_t k = 0; k < n; ++k) {
        const std::uint32_t v = static_cast<std::uint32_t>(255 - MaskCoverage(d[k]));
        d[k] = 0xFF000000u | (v << 16) | (v << 8) | v;
    }
    mask->RefreshTransparency();
    ++epoch_;
    return true;
}

bool LayerDoc::DeleteMask(std::unique_ptr<Image>& live) {
    Slot& s = slots_[static_cast<size_t>(active_)];
    if (!HasMask(active_) || s.adjust != LayerAdjust::None) return false;
    EndMaskEdit(live);
    s.mask.reset();
    ++epoch_;
    return true;
}

bool LayerDoc::ApplyMask(std::unique_ptr<Image>& live) {
    Slot& s = slots_[static_cast<size_t>(active_)];
    if (!HasMask(active_) || s.adjust != LayerAdjust::None) return false;
    EndMaskEdit(live);
    std::uint32_t* d = live->Bitmap();
    const std::uint32_t* m = s.mask->Bitmap();
    const size_t n = static_cast<size_t>(live->width()) * live->height();
    for (size_t k = 0; k < n; ++k) d[k] = ScaleAlpha(d[k], MaskCoverage(m[k]));
    live->RefreshTransparency();
    s.mask.reset();
    ++epoch_;
    return true;
}

void LayerDoc::SetStyle(int i, const LayerStyle& style) {
    LayerStyle& s = slots_[static_cast<size_t>(i)].style;
    s = style;
    s.size = std::clamp(s.size, 1, 100);
    ++epoch_;
}

void LayerDoc::SetAdjust(int i, LayerAdjust adjust) {
    Slot& s = slots_[static_cast<size_t>(i)];
    if (s.adjust == LayerAdjust::None || adjust == LayerAdjust::None) return;
    if (s.name == LayerAdjustName(s.adjust)) s.name = LayerAdjustName(adjust);
    s.adjust = adjust;
    ++epoch_;
}

const LayerGroup* LayerDoc::FindGroup(int id) const {
    for (const LayerGroup& g : groups_)
        if (g.id == id) return &g;
    return nullptr;
}

bool LayerDoc::GroupWithBelow() {
    if (active_ <= 0) return false;
    Slot& a = slots_[static_cast<size_t>(active_)];
    Slot& b = slots_[static_cast<size_t>(active_ - 1)];
    if (a.group != 0 && b.group != 0) return false;   // already together, or two groups
    if (b.group != 0) a.group = b.group;
    else if (a.group != 0) b.group = a.group;
    else {
        LayerGroup g;
        g.id = nextGroup_++;
        g.name = "Group " + std::to_string(g.id);
        groups_.push_back(g);
        a.group = b.group = g.id;
    }
    ++epoch_;
    return true;
}

bool LayerDoc::Ungroup() {
    const int id = slots_[static_cast<size_t>(active_)].group;
    if (id == 0) return false;
    for (Slot& s : slots_)
        if (s.group == id) s.group = 0;
    PruneGroups();
    ++epoch_;
    return true;
}

void LayerDoc::PruneGroups() {
    groups_.erase(std::remove_if(groups_.begin(), groups_.end(), [&](const LayerGroup& g) {
        return std::none_of(slots_.begin(), slots_.end(), [&](const Slot& s) { return s.group == g.id; });
    }), groups_.end());
}

void LayerDoc::SetGroupVisible(int id, bool visible) {
    for (LayerGroup& g : groups_)
        if (g.id == id) g.visible = visible;
    ++epoch_;
}

void LayerDoc::SetGroupOpacity(int id, int percent) {
    for (LayerGroup& g : groups_)
        if (g.id == id) g.opacity = std::clamp(percent, 0, 100);
    ++epoch_;
}

bool LayerDoc::NeedsComposite() const {
    if (Multi() || editingMask_) return true;
    const Slot& s = slots_[0];
    return s.mask || s.style.Any() || s.adjust != LayerAdjust::None || s.group != 0 ||
           s.blend != LayerBlend::Normal || s.opacity != 100 || !s.visible;
}

const Image& LayerDoc::LayerImage(int i, const Image& live) const {
    return i == active_ && !editingMask_ ? live : *slots_[static_cast<size_t>(i)].img;
}

void LayerDoc::Render(Image& tile, const Point& at, int i, const Image& live) const {
    const Slot& slot = slots_[static_cast<size_t>(i)];
    const int w = live.width(), h = live.height();
    const Image* mask = MaskImage(i, live);
    if (mask && (mask->width() != w || mask->height() != h)) mask = nullptr;
    const std::uint32_t* m = mask ? mask->Bitmap() : nullptr;
    std::uint32_t* d = tile.Bitmap();
    const int tw = tile.width(), th = tile.height();

    if (slot.adjust != LayerAdjust::None) {
        Image changed(tile);
        ApplyLayerAdjust(changed, slot.adjust);
        const std::uint32_t* c = changed.Bitmap();
        for (int y = 0; y < th; ++y) {
            const size_t row = static_cast<size_t>(y) * tw;
            const size_t from = static_cast<size_t>(at.y + y) * w + at.x;
            for (int x = 0; x < tw; ++x) {
                const int coverage = (m ? MaskCoverage(m[from + x]) : 255) * slot.opacity / 100;
                if (coverage) d[row + x] = MixByCoverage(Color{d[row + x]}, Color{c[row + x]}, coverage).argb;
            }
        }
        return;
    }

    const Image& src = LayerImage(i, live);
    if (src.width() != w || src.height() != h) return;
    const std::uint32_t* s = src.Bitmap();
    if (slot.style.Any()) DrawStyle(tile, at, s, m, w, h, slot.style, slot.opacity, styleCache_.get());
    for (int y = 0; y < th; ++y) {
        const size_t row = static_cast<size_t>(y) * tw;
        const size_t from = static_cast<size_t>(at.y + y) * w + at.x;
        for (int x = 0; x < tw; ++x)
            d[row + x] = BlendLayerPixel(
                d[row + x], m ? ScaleAlpha(s[from + x], MaskCoverage(m[from + x])) : s[from + x],
                slot.blend, slot.opacity);
    }
}

void LayerDoc::CompositeInto(Image& tile, const Point& at, const Image& live, int from,
                             int upTo) const {
    const size_t n = static_cast<size_t>(tile.width()) * tile.height();
    const int stop = upTo < 0 ? Count() : std::min(upTo, Count());
    for (int i = from; i < stop;) {
        const int id = slots_[static_cast<size_t>(i)].group;
        int end = i + 1;
        while (id != 0 && end < stop && slots_[static_cast<size_t>(end)].group == id) ++end;
        const LayerGroup* group = id != 0 ? FindGroup(id) : nullptr;
        if (!group || (group->visible && group->opacity == 100)) {
            for (int k = i; k < end; ++k)
                if (slots_[static_cast<size_t>(k)].visible) Render(tile, at, k, live);
        } else if (group->visible && group->opacity > 0) {
            Image with(tile);
            for (int k = i; k < end; ++k)
                if (slots_[static_cast<size_t>(k)].visible) Render(with, at, k, live);
            std::uint32_t* d = tile.Bitmap();
            const std::uint32_t* s = with.Bitmap();
            const int coverage = group->opacity * 255 / 100;
            for (size_t k = 0; k < n; ++k) d[k] = MixByCoverage(Color{d[k]}, Color{s[k]}, coverage).argb;
        }
        i = end;
    }
}

bool LayerDoc::PrefixSplittable(int k) const {
    if (k <= 0 || k >= Count()) return false;
    const int g = slots_[static_cast<size_t>(k)].group;
    return g == 0 || slots_[static_cast<size_t>(k - 1)].group != g;
}

std::uint64_t LayerDoc::PrefixSignature(const Image& live, int k) const {
    std::uint64_t h = 1469598103934665603ull;
    auto mix = [&](std::uint64_t v) { h ^= v + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2); };
    mix(static_cast<std::uint64_t>(k));
    auto mixImage = [&](const Image& im) {
        mix(static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(&im)));
        mix(im.revision());
    };
    for (int i = 0; i < k && i < Count(); ++i) {
        const Slot& s = slots_[static_cast<size_t>(i)];
        mixImage(LayerImage(i, live));
        if (const Image* m = MaskImage(i, live)) mixImage(*m);
        mix(s.visible ? 1 : 2);
        mix(static_cast<std::uint64_t>(s.blend));
        mix(static_cast<std::uint64_t>(s.opacity));
        mix(static_cast<std::uint64_t>(s.adjust));
        mix(static_cast<std::uint64_t>(s.group));
        mix((s.style.shadow ? 1u : 0u) | (s.style.outline ? 2u : 0u) | (s.style.glow ? 4u : 0u));
        mix(static_cast<std::uint64_t>(s.style.size));
        mix(s.style.outlineColor);
        mix(s.style.glowColor);
        if (s.group != 0)
            if (const LayerGroup* g = FindGroup(s.group)) {
                mix(g->visible ? 1 : 2);
                mix(static_cast<std::uint64_t>(g->opacity));
            }
    }
    return h;
}

std::unique_ptr<Image> LayerDoc::Composite(const Image& live, const Image* base, int from,
                                           int upTo) const {
    if (base && (base->width() != live.width() || base->height() != live.height())) base = nullptr;
    if (!base) from = 0;
    auto out = Image::Create(live.size(), MakeColor(0, 0, 0, 0));
    const int w = live.width(), h = live.height();
    // A large picture is split into bands that are composited side by side.
    const int cores = static_cast<int>(std::thread::hardware_concurrency());
    const int bands = static_cast<long long>(w) * h < 1000000 ? 1 : std::max(1, std::min(8, cores));
    if (base)
        std::memcpy(out->Bitmap(), base->Bitmap(), static_cast<size_t>(w) * h * sizeof(std::uint32_t));
    if (bands == 1) {
        CompositeInto(*out, Point{0, 0}, live, from, upTo);
    } else {
        const auto band = [&](int i) {
            const int top = static_cast<int>(static_cast<long long>(h) * i / bands);
            const int bottom = static_cast<int>(static_cast<long long>(h) * (i + 1) / bands);
            auto tile = Image::Create(Size{w, bottom - top}, MakeColor(0, 0, 0, 0));
            if (base)
                std::memcpy(tile->Bitmap(), base->Bitmap() + static_cast<size_t>(top) * w,
                            static_cast<size_t>(w) * (bottom - top) * sizeof(std::uint32_t));
            CompositeInto(*tile, Point{0, top}, live, from, upTo);
            std::memcpy(out->Bitmap() + static_cast<size_t>(top) * w, tile->Bitmap(),
                        static_cast<size_t>(w) * (bottom - top) * sizeof(std::uint32_t));
        };
        std::vector<std::thread> workers;
        for (int i = 1; i < bands; ++i) workers.emplace_back(band, i);
        band(0);
        for (std::thread& t : workers) t.join();
    }
    out->RefreshTransparency();
    return out;
}

int LayerDoc::LiveReach() const { return StyleReach(slots_[static_cast<size_t>(active_)].style); }

std::uint64_t LayerDoc::SettingsSignature(const Image& live) const {
    std::uint64_t h = 1469598103934665603ull;
    auto mix = [&](std::uint64_t v) { h ^= v + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2); };
    mix(epoch_);
    mix(static_cast<std::uint64_t>(active_));
    auto mixImage = [&](const Image& im) {
        mix(static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(&im)));
        if (&im != &live) mix(im.revision());
    };
    for (int i = 0; i < Count(); ++i) {
        mixImage(LayerImage(i, live));
        if (const Image* m = MaskImage(i, live)) mixImage(*m);
    }
    return h;
}

void CompositeCache::Mark(const Rect& area) {
    if (changed_.w <= 0) {
        changed_ = area;
        return;
    }
    const int x0 = std::min(changed_.x, area.x), y0 = std::min(changed_.y, area.y);
    const int x1 = std::max(changed_.x + changed_.w, area.x + area.w);
    const int y1 = std::max(changed_.y + changed_.h, area.y + area.h);
    changed_ = Rect{x0, y0, x1 - x0, y1 - y0};
}

Rect CompositeCache::TakeChanged() {
    const Rect area = changed_;
    changed_ = Rect{0, 0, 0, 0};
    return area;
}

const Image& CompositeCache::Update(const LayerDoc& layers, const Image& live) {
    const int w = live.width(), h = live.height();
    const std::uint64_t settings = layers.SettingsSignature(live);
    const std::uint32_t* now = live.Bitmap();
    if (!out_ || settings != settings_ || out_->width() != w || out_->height() != h) {
        // Layers under the active one are reused when only the active layer's (or a higher
        // layer's) settings changed, e.g. dragging the opacity slider.
        const int k = layers.Active();
        std::uint64_t sig = 0;
        const bool split = layers.PrefixSplittable(k);
        if (split) sig = layers.PrefixSignature(live, k);
        if (split && below_ && belowK_ == k && belowSig_ == sig && below_->width() == w &&
            below_->height() == h) {
            out_ = layers.Composite(live, below_.get(), k);
        } else if (split) {
            below_ = layers.Composite(live, nullptr, 0, k);
            belowK_ = k;
            belowSig_ = sig;
            out_ = layers.Composite(live, below_.get(), k);
        } else {
            below_.reset();
            out_ = layers.Composite(live);
        }
        seen_.assign(now, now + static_cast<size_t>(w) * h);
        settings_ = settings;
        revision_ = live.revision();
        changed_ = Rect{0, 0, w, h};
        return *out_;
    }
    if (live.revision() == revision_) return *out_;
    revision_ = live.revision();

    // The box of pixels that differ from what was composited last time.
    const size_t bytes = static_cast<size_t>(w) * sizeof(std::uint32_t);
    int x0 = w, x1 = -1, y0 = -1, y1 = -1;
    for (int y = 0; y < h; ++y) {
        const std::uint32_t* a = now + static_cast<size_t>(y) * w;
        std::uint32_t* b = seen_.data() + static_cast<size_t>(y) * w;
        if (std::memcmp(a, b, bytes) == 0) continue;
        int first = 0, last = w - 1;
        while (a[first] == b[first]) ++first;
        while (a[last] == b[last]) --last;
        x0 = std::min(x0, first);
        x1 = std::max(x1, last);
        if (y0 < 0) y0 = y;
        y1 = y;
        std::memcpy(b, a, bytes);
    }
    if (y0 < 0) return *out_;
    const int reach = layers.LiveReach();
    x0 = std::max(0, x0 - reach);
    y0 = std::max(0, y0 - reach);
    x1 = std::min(w - 1, x1 + reach);
    y1 = std::min(h - 1, y1 + reach);
    const Rect area{x0, y0, x1 - x0 + 1, y1 - y0 + 1};
    auto tile = Image::Create(Size{area.w, area.h}, MakeColor(0, 0, 0, 0));
    layers.CompositeInto(*tile, Point{area.x, area.y}, live);
    for (int y = 0; y < area.h; ++y)
        std::memcpy(out_->Bitmap() + static_cast<size_t>(area.y + y) * w + area.x,
                    tile->Bitmap() + static_cast<size_t>(y) * area.w,
                    static_cast<size_t>(area.w) * sizeof(std::uint32_t));
    if (!out_->HasTransparentPixels()) {   // SetPixel records that the picture now has holes
        for (int k = 0; k < area.w * area.h; ++k)
            if ((tile->Bitmap()[k] >> 24) != 255) {
                out_->SetPixel(Point{area.x + k % area.w, area.y + k / area.w}, Color{tile->Bitmap()[k]});
                break;
            }
    }
    Mark(area);
    return *out_;
}

std::uint64_t LayerDoc::Signature(const Image& live) const {
    std::uint64_t h = 1469598103934665603ull;
    auto mix = [&](std::uint64_t v) { h ^= v + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2); };
    mix(epoch_);
    mix(static_cast<std::uint64_t>(active_));
    auto mixImage = [&](const Image& im) {
        mix(im.revision());
        mix(static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(&im)));
    };
    for (int i = 0; i < Count(); ++i) {
        mixImage(LayerImage(i, live));
        if (const Image* m = MaskImage(i, live)) mixImage(*m);
        mix(slots_[static_cast<size_t>(i)].visible ? 1 : 2);
        mix(static_cast<std::uint64_t>(slots_[static_cast<size_t>(i)].blend));
        mix(static_cast<std::uint64_t>(slots_[static_cast<size_t>(i)].opacity));
    }
    return h;
}

void LayerDoc::ForEachInactive(const std::function<void(Image&)>& fn) {
    for (Slot& s : slots_) {   // a null pointer is the live image
        if (s.img) fn(*s.img);
        if (s.mask) fn(*s.mask);
    }
}

void LayerDoc::ForEachLayer(Image& live, const std::function<void(Image&, bool)>& fn) {
    for (int i = 0; i < Count(); ++i) {
        Slot& s = slots_[static_cast<size_t>(i)];
        const bool maskIsLive = i == active_ && editingMask_;
        Image* image = i == active_ && !editingMask_ ? &live : s.img.get();
        if (image) fn(*image, i == 0);
        // New area in a mask is left see-through, which means "show the layer there".
        Image* mask = maskIsLive ? &live : s.mask.get();
        if (mask) fn(*mask, false);
    }
}

}  // namespace pr
