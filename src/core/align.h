// Align a layer's drawn content to the picture's edges or centre. No Win32.
#pragma once

#include "image.h"

namespace pr {

enum class AlignMode { Left, CenterH, Right, Top, CenterV, Bottom };

// The smallest rectangle holding every pixel that is not fully transparent.
// Empty (w == 0) when the whole image is transparent.
Rect ContentBounds(const Image& image);

// Moves the content so its box touches the chosen edge or sits in the middle of the picture.
// The other direction stays as it is. Pixels are only moved, never changed. Returns false when
// there is no content or nothing needs to move.
bool AlignContent(Image& image, AlignMode mode);

}  // namespace pr
