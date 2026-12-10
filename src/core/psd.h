// PSD import (Advanced/Simple): reads the flattened picture of a Photoshop file.
// Pure C++ (no Win32), so FastStone can link the same code.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "image.h"

namespace pr {

// True when the bytes start with the Photoshop signature ("8BPS").
bool LooksLikePsd(const std::vector<std::uint8_t>& bytes);

// Decodes the composite (flattened) picture of a PSD: 8-bit, RGB / grey / CMYK,
// raw or RLE compressed. Layers are not read (the saved preview is what you see).
// Returns null when the file is unsupported (16-bit, PSB, damaged, ...).
std::unique_ptr<Image> DecodePsd(const std::vector<std::uint8_t>& bytes);

// Reads the file and decodes it; null when it is not a PSD or cannot be read.
std::unique_ptr<Image> LoadPsd(const std::wstring& path);

}  // namespace pr
