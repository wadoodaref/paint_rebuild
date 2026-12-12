#include "project.h"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <new>
#include <utility>

namespace pr {
namespace {
constexpr char kMagic[8] = {'P', 'R', 'P', 'R', 'O', 'J', '2', 0};
// v3 adds masks, layer effects, adjustment layers, groups and more blend modes. It is only
// written when a document uses one of them, so older builds can still open the rest.
constexpr char kMagicV3[8] = {'P', 'R', 'P', 'R', 'O', 'J', '3', 0};
// v4 adds, after each layer's v3 data, a length and the editable-text record (empty = none).
constexpr char kMagicV4[8] = {'P', 'R', 'P', 'R', 'O', 'J', '4', 0};
// v5 adds, after the groups, the guide lines: count then positions for each axis.
constexpr char kMagicV5[8] = {'P', 'R', 'P', 'R', 'O', 'J', '5', 0};
bool NeedsV5(const LayerStack& stack) { return !stack.GetGuides().Empty(); }
bool NeedsV4(const LayerStack& stack) {
    for (const auto& layer : stack.Layers())
        if (!layer.Metadata().text.empty()) return true;
    return false;
}
bool NeedsV3(const LayerStack& stack) {
    if (!stack.Groups().empty()) return true;
    for (const auto& layer : stack.Layers()) {
        const LayerMetadata& m = layer.Metadata();
        if (layer.mask || m.style.Any() || m.adjust != 0 || m.group != 0 || m.blend > 5) return true;
    }
    return false;
}
// v1 files ("PRPROJ1") have no per-layer blend/opacity and load as
// Normal / 100%; v2 ("PRPROJ2") writes, after each layer's visibility byte,
// one u32 blend (0..5) and one u32 opacity (0..100). The loader accepts
// both magics and rejects out-of-range blend/opacity like any other
// corrupt header field.
constexpr char kMagicV1[8] = {'P', 'R', 'P', 'R', 'O', 'J', '1', 0};
// A project file is untrusted input (it can arrive by email / download), so the loader
// validates everything before allocating: a 65536x65536 header used to pass the w/h
// checks and then attempt a 16 GB allocation (std::bad_alloc, uncaught), and the pixel
// loop counted in 32-bit, so w*h wrapped to 0 for exactly those dimensions.
constexpr std::uint64_t kMaxProjectPixels = 100000000;  // 100 Mpx = 400 MB of RGBA
constexpr std::uint32_t kMaxProjectLayers = 1024;

void WriteU32(std::ofstream& file, std::uint32_t value) {
    for (int i = 0; i < 4; ++i)
        file.put(static_cast<char>((value >> (8 * i)) & 0xFFu));
}
bool ReadU32(std::ifstream& file, std::uint32_t& value) {
    value = 0;
    for (int i = 0; i < 4; ++i) {
        const int byte = file.get();
        if (byte < 0) return false;
        value |= static_cast<std::uint32_t>(byte) << (8 * i);
    }
    return true;
}
// Whole pixel blocks at once: per-byte stream calls made a 4K layer take seconds.
// Pixels are stored little-endian, which is what the byte-wise writer produced.
void WritePixels(std::ofstream& file, const Image& image) {
    const std::size_t n = static_cast<std::size_t>(image.width()) * image.height();
    file.write(reinterpret_cast<const char*>(image.Bitmap()), static_cast<std::streamsize>(n * 4));
}
bool ReadPixels(std::ifstream& file, Image& image) {
    const std::size_t n = static_cast<std::size_t>(image.width()) * image.height();
    file.read(reinterpret_cast<char*>(image.Bitmap()), static_cast<std::streamsize>(n * 4));
    return static_cast<bool>(file);
}
}  // namespace

ImageLayer::ImageLayer(std::unique_ptr<Image> bitmap, LayerMetadata metadata)
    : bitmap_(std::move(bitmap)), metadata_(std::move(metadata)) {}

LayerStack::LayerStack(const Size& size) : size_(size) {}

void LayerStack::InsertLayer(std::unique_ptr<Image> bitmap, const std::string& name) {
    LayerMetadata metadata;
    metadata.name = name;
    layers_.emplace_back(std::move(bitmap), std::move(metadata));
}

void LayerStack::Preview(std::unique_ptr<Image> bitmap) { preview_ = std::move(bitmap); }

std::unique_ptr<Image> LayerStack::Flatten() const {
    const Color base = background_.visible ? background_.color : Color{0};
    auto result = Image::Create(size_, base);
    for (const auto& layer : layers_) {
        if (layer.Metadata().visible) result->Blit(layer.Bitmap(), Point{0, 0});
    }
    if (preview_) result->Blit(*preview_, Point{0, 0});
    return result;
}

bool SaveProject(const LayerStack& stack, const std::filesystem::path& path) {
    // Every layer must match the stack size: the format stores no per-layer dimensions,
    // so a mismatched layer would silently round-trip as transparent padding. Refuse
    // instead of writing a file that does not describe the document.
    for (const auto& layer : stack.Layers()) {
        if (layer.Bitmap().width() != stack.size().w || layer.Bitmap().height() != stack.size().h)
            return false;
        if (layer.mask && (layer.mask->width() != stack.size().w || layer.mask->height() != stack.size().h))
            return false;
    }
    const bool v5 = NeedsV5(stack);
    const bool v4 = v5 || NeedsV4(stack);
    const bool v3 = v4 || NeedsV3(stack);
    std::ofstream file(path, std::ios::binary);
    if (!file) return false;
    file.write(v5 ? kMagicV5 : v4 ? kMagicV4 : v3 ? kMagicV3 : kMagic, sizeof(kMagic));
    WriteU32(file, static_cast<std::uint32_t>(stack.size().w));
    WriteU32(file, static_cast<std::uint32_t>(stack.size().h));
    WriteU32(file, stack.GetBackground().color.argb);
    file.put(stack.GetBackground().visible ? 1 : 0);
    const auto dpiX = static_cast<std::uint32_t>(stack.DpiX() * 100.0);
    const auto dpiY = static_cast<std::uint32_t>(stack.DpiY() * 100.0);
    WriteU32(file, dpiX);
    WriteU32(file, dpiY);
    WriteU32(file, static_cast<std::uint32_t>(stack.Layers().size()));
    for (const auto& layer : stack.Layers()) {
        const std::string& name = layer.Metadata().name;
        WriteU32(file, static_cast<std::uint32_t>(name.size()));
        file.write(name.data(), static_cast<std::streamsize>(name.size()));
        file.put(layer.Metadata().visible ? 1 : 0);
        WriteU32(file, static_cast<std::uint32_t>(std::clamp(layer.Metadata().blend, 0, kLayerBlendCount - 1)));
        WriteU32(file, static_cast<std::uint32_t>(std::clamp(layer.Metadata().opacity, 0, 100)));
        WritePixels(file, layer.Bitmap());
        if (v3) {
            const LayerMetadata& m = layer.Metadata();
            WriteU32(file, (layer.mask ? 1u : 0u) | (m.style.shadow ? 2u : 0u) |
                               (m.style.outline ? 4u : 0u) | (m.style.glow ? 8u : 0u));
            WriteU32(file, static_cast<std::uint32_t>(std::clamp(m.style.size, 1, 100)));
            WriteU32(file, m.style.outlineColor);
            WriteU32(file, m.style.glowColor);
            WriteU32(file, static_cast<std::uint32_t>(std::clamp(m.adjust, 0, kLayerAdjustCount - 1)));
            WriteU32(file, static_cast<std::uint32_t>(std::max(0, m.group)));
            if (layer.mask) WritePixels(file, *layer.mask);
        }
        if (v4) {
            const std::string& t = layer.Metadata().text;
            WriteU32(file, static_cast<std::uint32_t>(t.size()));
            file.write(t.data(), static_cast<std::streamsize>(t.size()));
        }
    }
    if (v3) {
        WriteU32(file, static_cast<std::uint32_t>(stack.Groups().size()));
        for (const LayerGroup& g : stack.Groups()) {
            WriteU32(file, static_cast<std::uint32_t>(g.id));
            file.put(g.visible ? 1 : 0);
            WriteU32(file, static_cast<std::uint32_t>(std::clamp(g.opacity, 0, 100)));
            WriteU32(file, static_cast<std::uint32_t>(g.name.size()));
            file.write(g.name.data(), static_cast<std::streamsize>(g.name.size()));
        }
    }
    if (v5) {
        // Guides outside the picture are dropped (a crop can leave them behind): the loader
        // rejects them, and a document that saves must open again.
        const Guides& gd = stack.GetGuides();
        std::vector<int> vertical, horizontal;
        for (int x : gd.vertical) if (x >= 0 && x < stack.size().w) vertical.push_back(x);
        for (int y : gd.horizontal) if (y >= 0 && y < stack.size().h) horizontal.push_back(y);
        WriteU32(file, static_cast<std::uint32_t>(vertical.size()));
        for (int x : vertical) WriteU32(file, static_cast<std::uint32_t>(x));
        WriteU32(file, static_cast<std::uint32_t>(horizontal.size()));
        for (int y : horizontal) WriteU32(file, static_cast<std::uint32_t>(y));
    }
    return static_cast<bool>(file);
}

std::unique_ptr<LayerStack> LoadProject(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return nullptr;
    char magic[8];
    file.read(magic, sizeof(magic));
    const bool isV2 = std::memcmp(magic, kMagic, sizeof(kMagic)) == 0;
    const bool isV1 = std::memcmp(magic, kMagicV1, sizeof(kMagicV1)) == 0;
    const bool isV5 = std::memcmp(magic, kMagicV5, sizeof(kMagicV5)) == 0;
    const bool isV4 = isV5 || std::memcmp(magic, kMagicV4, sizeof(kMagicV4)) == 0;
    const bool isV3 = isV4 || std::memcmp(magic, kMagicV3, sizeof(kMagicV3)) == 0;
    if (!isV1 && !isV2 && !isV3) return nullptr;

    std::uint32_t w = 0;
    std::uint32_t h = 0;
    std::uint32_t color = 0;
    std::uint32_t dpiX = 9600;
    std::uint32_t dpiY = 9600;
    std::uint32_t layerCount = 0;
    if (!ReadU32(file, w) || !ReadU32(file, h) || w == 0 || h == 0 || w > 65536 || h > 65536)
        return nullptr;
    if (static_cast<std::uint64_t>(w) * h > kMaxProjectPixels) return nullptr;
    if (!ReadU32(file, color)) return nullptr;
    const int backgroundVisible = file.get();
    if (backgroundVisible < 0) return nullptr;  // EOF, not a visibility byte
    if (!ReadU32(file, dpiX) || !ReadU32(file, dpiY) || !ReadU32(file, layerCount)) return nullptr;
    if (layerCount > kMaxProjectLayers) return nullptr;

    auto stack = std::make_unique<LayerStack>(Size{static_cast<int>(w), static_cast<int>(h)});
    stack->GetBackground().color = Color{color};
    stack->GetBackground().visible = backgroundVisible != 0;
    // A stored DPI of 0 is invalid (nothing in the app divides by it today, but a 0 DPI
    // document must not be created by a load); fall back to 96 like a fresh document.
    stack->SetDpi(dpiX == 0 ? 96.0 : dpiX / 100.0, dpiY == 0 ? 96.0 : dpiY / 100.0);
    const std::uint64_t totalPixels = static_cast<std::uint64_t>(w) * h;
    try {
        for (std::uint32_t i = 0; i < layerCount; ++i) {
            std::uint32_t nameLength = 0;
            if (!ReadU32(file, nameLength) || nameLength > 4096) return nullptr;
            std::string name(nameLength, '\0');
            file.read(name.data(), static_cast<std::streamsize>(nameLength));
            if (!file) return nullptr;  // truncated name
            const int visible = file.get();
            if (visible < 0) return nullptr;
            std::uint32_t blend = 0, opacity = 100;  // v1 files: Normal, 100%
            if (isV2 || isV3) {
                if (!ReadU32(file, blend) || !ReadU32(file, opacity)) return nullptr;
                if (blend >= static_cast<std::uint32_t>(isV3 ? kLayerBlendCount : 6) || opacity > 100)
                    return nullptr;
            }
            auto bitmap = Image::Create(Size{static_cast<int>(w), static_cast<int>(h)});
            if (!ReadPixels(file, *bitmap)) return nullptr;
            LayerMetadata metadata;
            metadata.name = name;
            metadata.visible = visible != 0;
            metadata.blend = static_cast<int>(blend);
            metadata.opacity = static_cast<int>(opacity);
            std::unique_ptr<Image> mask;
            if (isV3) {
                std::uint32_t flags = 0, size = 0, adjust = 0, group = 0;
                if (!ReadU32(file, flags) || !ReadU32(file, size) ||
                    !ReadU32(file, metadata.style.outlineColor) || !ReadU32(file, metadata.style.glowColor) ||
                    !ReadU32(file, adjust) || !ReadU32(file, group))
                    return nullptr;
                if (flags > 15 || size < 1 || size > 100 || group > 1000000 ||
                    adjust >= static_cast<std::uint32_t>(kLayerAdjustCount))
                    return nullptr;
                metadata.style.shadow = (flags & 2) != 0;
                metadata.style.outline = (flags & 4) != 0;
                metadata.style.glow = (flags & 8) != 0;
                metadata.style.size = static_cast<int>(size);
                metadata.adjust = static_cast<int>(adjust);
                metadata.group = static_cast<int>(group);
                if (flags & 1) {
                    mask = Image::Create(Size{static_cast<int>(w), static_cast<int>(h)});
                    if (!ReadPixels(file, *mask)) return nullptr;
                }
            }
            if (isV4) {
                std::uint32_t length = 0;
                if (!ReadU32(file, length) || length > 200000) return nullptr;
                metadata.text.assign(length, '\0');
                file.read(metadata.text.data(), static_cast<std::streamsize>(length));
                if (!file) return nullptr;
            }
            stack->Layers().emplace_back(std::move(bitmap), std::move(metadata));
            stack->Layers().back().mask = std::move(mask);
        }
        if (isV3) {
            std::uint32_t groupCount = 0;
            if (!ReadU32(file, groupCount) || groupCount > kMaxProjectLayers) return nullptr;
            for (std::uint32_t i = 0; i < groupCount; ++i) {
                LayerGroup g;
                std::uint32_t id = 0, opacity = 0, length = 0;
                if (!ReadU32(file, id) || id == 0 || id > 1000000) return nullptr;
                const int shown = file.get();
                if (shown < 0 || !ReadU32(file, opacity) || opacity > 100 || !ReadU32(file, length) ||
                    length > 4096)
                    return nullptr;
                g.name.assign(length, '\0');
                file.read(g.name.data(), static_cast<std::streamsize>(length));
                if (!file) return nullptr;
                g.id = static_cast<int>(id);
                g.visible = shown != 0;
                g.opacity = static_cast<int>(opacity);
                stack->Groups().push_back(g);
            }
        }
        if (isV5) {
            Guides& gd = stack->GetGuides();
            for (int axis = 0; axis < 2; ++axis) {
                std::uint32_t count = 0;
                if (!ReadU32(file, count) || count > 100000) return nullptr;
                const std::uint32_t limit = axis == 0 ? w : h;
                for (std::uint32_t i = 0; i < count; ++i) {
                    std::uint32_t pos = 0;
                    if (!ReadU32(file, pos) || pos >= limit) return nullptr;
                    (axis == 0 ? gd.vertical : gd.horizontal).push_back(static_cast<int>(pos));
                }
            }
        }
    } catch (const std::bad_alloc&) {
        return nullptr;  // hostile dimensions that passed the caps on a small-memory machine
    }
    return stack;
}

}  // namespace pr
