// Picture border (Advanced mode): a frame of one colour around the whole picture.
// Pure pixel maths, no Win32, so FastStone can link the same code.
#pragma once

#include "image.h"
#include "layer_doc.h"

namespace pr {

// Grows the picture by `width` pixels (0..500) on every side and fills the new edge with `color`.
// The original pixels stay exactly as they were.
void AddBorder(Image& image, int width, Color color);

// The same border on a layered picture: every layer (and mask) grows by `width` on
// each side and the original pixels move inwards by `width`. Only the bottom layer
// paints the ring in `color`; upper layers and masks stay see-through there, so the
// frame is one opaque ring, not one per layer. `live` is the active layer.
void AddBorderToLayers(LayerDoc& layers, Image& live, int width, Color color);

// Undo of a previewed AddBorderToLayers: crops every layer back to `inner`, the
// canvas size it had before the border. Exact, because the border only appended a ring.
void RemoveBorderFromLayers(LayerDoc& layers, Image& live, int width, Size inner);

}  // namespace pr
