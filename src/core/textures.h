// Procedural seamless texture tiles for the Texture brush (Paint 3D style textures).
#pragma once

#include <memory>

#include "image.h"

namespace pr {

constexpr int kTextureCount = 14;
const wchar_t* TextureName(int index);
// A 64x64 tile that repeats seamlessly; nullptr for an unknown index.
std::shared_ptr<Image> MakeTexture(int index);

}  // namespace pr
