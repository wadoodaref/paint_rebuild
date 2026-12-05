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
};
constexpr int kLayerBlendCount = 6;
const char* LayerBlendName(LayerBlend blend);  // "Normal", "Multiply", ...
// Blends one source pixel over one destination pixel, applying `opacity`
// percent (0..100, clamped) to the source alpha first. Pure function, so the
// self-test can check it without a document.
std::uint32_t BlendLayerPixel(std::uint32_t dst, std::uint32_t src, LayerBlend blend, int opacity);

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
                const std::vector<int>& opacities = {});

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

    // Pixels of layer i (the live image for the active one).
    const Image& LayerImage(int i, const Image& live) const;
    std::unique_ptr<Image> Composite(const Image& live) const;   // visible layers, bottom to top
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
    };
    std::vector<Slot> slots_;
    int active_ = 0;
    std::uint64_t epoch_ = 0;         // bumped on visibility/structure changes
    int nextNumber_ = 2;
};

}  // namespace pr
