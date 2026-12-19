// PSD/PSB import (Advanced/Simple): reads a Photoshop file's composite
// picture and, when present, its layers. Pure C++ (no Win32); the ZIP
// compression modes reuse the inflate in paint_import.cpp.
#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "image.h"
#include "project.h"

namespace pr {

// True when the bytes start with the Photoshop signature ("8BPS").
bool LooksLikePsd(const std::vector<std::uint8_t>& bytes);

// Decodes the composite (flattened) picture of a PSD (version 1) or PSB
// (version 2): 8- or 16-bit, grey / RGB / CMYK, raw, RLE, ZIP or
// ZIP-with-prediction compressed. 16-bit samples are scaled to 8-bit.
// Returns null when the file is unsupported (other depths/modes, damaged).
std::unique_ptr<Image> DecodePsd(const std::vector<std::uint8_t>& bytes);

// Decodes the layer stack (bottom layer first, full-canvas layers with the
// layer rectangle placed and clipped), carrying each layer's name, opacity,
// visibility and blend mode where it maps onto ours (unmapped blend keys
// come in Normal; linear dodge/burn map to Add/Subtract). Same depth, mode
// and compression support as DecodePsd. Returns null when the file has no
// usable layer section, so callers can fall back to the composite.
std::unique_ptr<LayerStack> DecodePsdLayers(const std::vector<std::uint8_t>& bytes);

// Reads the file and decodes it; null when it is not a PSD/PSB or cannot be read.
std::unique_ptr<Image> LoadPsd(const std::wstring& path);
std::unique_ptr<LayerStack> LoadPsdLayers(const std::filesystem::path& path);

}  // namespace pr
