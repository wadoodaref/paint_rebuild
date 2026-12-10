// Layer model for the editor shell (source module: Paint's Layers panel).
//
// The active layer's pixels live in the application's `live` image (the surface every tool
// and operation already draws into). Every other layer is stored here. Selecting another
// layer swaps the stored image with `live`. Composite() returns what the canvas shows and
// what a flattened save writes. Pure data/logic: no Win32.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "image.h"
#include "selection_mask.h"

namespace pr {

// Per-layer blend mode (Advanced mode layers panel). Normal is the only mode
// the original composite used; the others are the standard Porter-Duff-style
// channel blends every layer editor offers, computed on straight-alpha RGB
// and then composited with the layer's effective alpha (opacity applied).
// No Paint.NET code, icons or assets are involved — just the arithmetic.
enum class LayerBlend : int {
    Normal = 0,
    Multiply = 1,
    Screen = 2,
    Overlay = 3,
    Darken = 4,
    Lighten = 5,
    ColorDodge = 6,
    ColorBurn = 7,
    HardLight = 8,
    SoftLight = 9,
    Difference = 10,
    Exclusion = 11,
    Add = 12,
    Subtract = 13,
};
constexpr int kLayerBlendCount = 14;
const char* LayerBlendName(LayerBlend blend);  // "Normal", "Multiply", ...
// Blends one source pixel over one destination pixel, applying `opacity`
// percent (0..100, clamped) to the source alpha first. Pure function, so the
// self-test can check it without a document.
std::uint32_t BlendLayerPixel(std::uint32_t dst, std::uint32_t src, LayerBlend blend, int opacity);

// An adjustment layer has no pixels of its own: it changes how everything below it looks.
// Its opacity is the strength and its mask limits where it acts.
enum class LayerAdjust : int {
    None = 0, Brighter, Darker, MoreContrast, LessContrast, MoreColor, LessColor,
    Warmer, Cooler, BlackAndWhite, Sepia, Invert,
};
constexpr int kLayerAdjustCount = 12;
const char* LayerAdjustName(LayerAdjust adjust);
void ApplyLayerAdjust(Image& image, LayerAdjust adjust);

// Effects drawn behind a layer from the shape of its pixels.
struct LayerStyle {
    bool shadow = false, outline = false, glow = false;
    int size = 8;                              // pixels, [1, 100]
    std::uint32_t outlineColor = 0xFF000000u;
    std::uint32_t glowColor = 0xFFFFD54Fu;
    bool Any() const { return shadow || outline || glow; }
};

struct LayerStyleCache;   // softened effect shapes kept between redraws (layer_doc.cpp)

// Neighbouring layers that are shown, hidden and faded together.
struct LayerGroup {
    int id = 0;
    std::string name;
    bool visible = true;
    int opacity = 100;
};

// What a layer carries besides name, visibility, blend and opacity.
struct LayerExtras {
    std::unique_ptr<Image> mask;
    LayerStyle style;
    LayerAdjust adjust = LayerAdjust::None;
    int group = 0;                             // 0 = not grouped
    std::string text;                          // editable-text record (see text_layer.h), empty = none
};

// How much of the layer a mask pixel lets through: white or see-through = all, black = none.
int MaskCoverage(std::uint32_t maskPixel);

class LayerDoc {
public:
    LayerDoc() { Reset(); }

    // Back to a single layer ("Layer 1") whose pixels are the app live image.
    void Reset();
    // Replace everything with `images` (bottom first); images[active] moves into `live`.
    // `blends` / `opacities` are per-layer, bottom first; a short or empty
    // list fills with Normal / 100 (old callers and old project files).
    void SetAll(std::vector<std::unique_ptr<Image>> images, std::vector<std::string> names,
                std::vector<bool> visible, int active, std::unique_ptr<Image>& live,
                const std::vector<LayerBlend>& blends = {},
                const std::vector<int>& opacities = {},
                std::vector<LayerExtras> extras = {}, std::vector<LayerGroup> groups = {});

    int Count() const { return static_cast<int>(slots_.size()); }
    int Active() const { return active_; }
    bool Multi() const { return slots_.size() > 1; }
    const std::string& Name(int i) const { return slots_[static_cast<size_t>(i)].name; }
    void SetName(int i, const std::string& n) { slots_[static_cast<size_t>(i)].name = n; }
    bool Visible(int i) const { return slots_[static_cast<size_t>(i)].visible; }
    void SetVisible(int i, bool v) { slots_[static_cast<size_t>(i)].visible = v; ++epoch_; }
    LayerBlend Blend(int i) const { return slots_[static_cast<size_t>(i)].blend; }
    void SetBlend(int i, LayerBlend b) { slots_[static_cast<size_t>(i)].blend = b; ++epoch_; }
    int Opacity(int i) const { return slots_[static_cast<size_t>(i)].opacity; }
    // Opacity is clamped to [0, 100]; out-of-range values never reach the composite.
    void SetOpacity(int i, int percent);

    // Structure changes. All keep `live` = active layer afterwards.
    void Add(std::unique_ptr<Image>& live);            // new transparent layer above the active one
    void Select(int i, std::unique_ptr<Image>& live);
    bool Delete(std::unique_ptr<Image>& live);         // refuses to delete the last layer
    void Duplicate(std::unique_ptr<Image>& live);
    bool MoveActive(int direction);                    // +1 toward the top, -1 toward the bottom
    bool MergeDown(std::unique_ptr<Image>& live);      // active merges into the layer below

    // Masks. While a mask is being painted the live image is the mask, so every drawing
    // tool works on it. An adjustment layer is always in that state when it is active.
    bool HasMask(int i) const;
    bool EditingMask() const { return editingMask_; }
    const Image* MaskImage(int i, const Image& live) const;             // null without a mask
    void AddMask(const Mask8* coverage, std::unique_ptr<Image>& live);  // null = show all
    bool BeginMaskEdit(std::unique_ptr<Image>& live);
    bool EndMaskEdit(std::unique_ptr<Image>& live);                     // not on adjustment layers
    bool InvertMask(std::unique_ptr<Image>& live);
    bool DeleteMask(std::unique_ptr<Image>& live);                      // not on adjustment layers
    bool ApplyMask(std::unique_ptr<Image>& live);                       // bakes it into the pixels

    const LayerStyle& Style(int i) const { return slots_[static_cast<size_t>(i)].style; }
    void SetStyle(int i, const LayerStyle& style);
    LayerAdjust Adjust(int i) const { return slots_[static_cast<size_t>(i)].adjust; }
    void AddAdjustment(LayerAdjust adjust, std::unique_ptr<Image>& live);
    void SetAdjust(int i, LayerAdjust adjust);                          // adjustment layers only

    const std::string& TextData(int i) const { return slots_[static_cast<size_t>(i)].text; }
    void SetTextData(int i, const std::string& encoded) { slots_[static_cast<size_t>(i)].text = encoded; }

    int Group(int i) const { return slots_[static_cast<size_t>(i)].group; }
    const LayerGroup* FindGroup(int id) const;
    const std::vector<LayerGroup>& Groups() const { return groups_; }
    bool GroupWithBelow();
    bool Ungroup();                                                     // the active layer's group
    void SetGroupVisible(int id, bool visible);
    void SetGroupOpacity(int id, int percent);

    // False only for one ordinary layer, whose composite is the live image itself.
    bool NeedsComposite() const;

    // Pixels of layer i (the live image for the active one, unless its mask is being painted).
    const Image& LayerImage(int i, const Image& live) const;
    // Visible layers, bottom to top. With `base` (the composite of layers below `from`, as
    // returned by an earlier Composite(live, nullptr, 0, from)-style call) only layers
    // `from` and up are drawn onto a copy of it. `upTo` stops before that layer (default all).
    std::unique_ptr<Image> Composite(const Image& live, const Image* base = nullptr, int from = 0,
                                     int upTo = -1) const;
    // True when layers [0, k) can be composited alone (no group runs across the boundary).
    bool PrefixSplittable(int k) const;
    // Changes whenever the composite of layers [0, k) would.
    std::uint64_t PrefixSignature(const Image& live, int k) const;
    // The part of the composite that `tile` covers when its top left corner is at `at`.
    // `tile` must start see-through.
    void CompositeInto(Image& tile, const Point& at, const Image& live, int from = 0,
                       int upTo = -1) const;
    // How far a change to the live image can show beyond the changed pixels (layer effects).
    int LiveReach() const;
    // Like Signature, but a change of pixels in the live image alone does not alter it.
    std::uint64_t SettingsSignature(const Image& live) const;
    std::uint64_t Signature(const Image& live) const;            // changes whenever Composite would
    // Runs `fn` on every inactive layer (geometry operations that must hit all layers).
    void ForEachInactive(const std::function<void(Image&)>& fn);
    // Every layer including the active one (`live`); `bottom` marks layer 0.
    void ForEachLayer(Image& live, const std::function<void(Image&, bool bottom)>& fn);

private:
    struct Slot {
        std::unique_ptr<Image> img;   // null for the active slot
        std::string name;
        bool visible = true;
        LayerBlend blend = LayerBlend::Normal;
        int opacity = 100;            // percent, [0, 100]
        std::unique_ptr<Image> mask;  // null while it is the live image
        LayerStyle style;
        LayerAdjust adjust = LayerAdjust::None;
        int group = 0;
        std::string text;             // editable-text record, empty = ordinary layer
    };
    void Park(std::unique_ptr<Image>& live);       // live goes back into the active slot
    void Take(std::unique_ptr<Image>& live);       // the active slot becomes live
    void Render(Image& tile, const Point& at, int i, const Image& live) const;
    void PruneGroups();
    std::vector<Slot> slots_;
    std::vector<LayerGroup> groups_;
    bool editingMask_ = false;
    int nextGroup_ = 1;
    int active_ = 0;
    std::uint64_t epoch_ = 0;         // bumped on visibility/structure changes
    int nextNumber_ = 2;
    std::shared_ptr<LayerStyleCache> styleCache_;   // made by Reset(); safe to use from the band threads
};

// Keeps the composite between redraws and recomputes only what was painted since the last
// call, so drawing on a large picture does not rebuild every pixel of every layer.
class CompositeCache {
public:
    const Image& Update(const LayerDoc& layers, const Image& live);
    // Area rewritten since the last TakeChanged (zero width: nothing).
    Rect TakeChanged();

private:
    void Mark(const Rect& area);
    std::unique_ptr<Image> out_;
    std::vector<std::uint32_t> seen_;   // live pixels as last composited
    std::unique_ptr<Image> below_;      // layers under the active one, kept for setting changes
    std::uint64_t belowSig_ = 0;
    int belowK_ = 0;
    std::uint64_t settings_ = 0;
    std::uint64_t revision_ = 0;
    Rect changed_{0, 0, 0, 0};
};

}  // namespace pr
