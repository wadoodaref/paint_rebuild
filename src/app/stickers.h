// Vector stickers (Paint 3D "Stickers" 2D feature). Each sticker is drawn with
// anti-aliased GDI+ paths into a transparent ARGB image, then inserted through
// the normal floating-paste path so it can be moved / resized / committed.
#pragma once

#include <memory>

#include "../core/image.h"

namespace pr {

constexpr int kStickerCount = 32;
const wchar_t* StickerName(int index);
// Renders sticker `index` (0..kStickerCount-1) into a size x size transparent image.
// `opacity` in [0, 1] scales the alpha channel (1 = fully opaque, 0 = fully transparent).
std::unique_ptr<Image> RenderSticker(int index, int size, double opacity = 1.0);

}  // namespace pr
