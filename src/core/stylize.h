// Extra creative effects (Advanced mode Effects dock): motion blur, zoom blur,
// add noise and lighting. Pure pixel maths, no Win32, so FastStone can link the
// same code. Alpha is kept from the original pixel, like the other effects.
#pragma once

#include <cstdint>

#include "image.h"

namespace pr {

// Averages the picture along a line of `length` pixels (1..64) at `angleDegrees`
// (0 = to the right, 90 = down). Edges repeat, so a border pixel does not darken.
void MotionBlur(Image& image, int angleDegrees, int length);

// Radial blur toward the picture centre: `strength` (0..100) is how far along the
// ray the samples reach. 0 leaves the picture alone.
void ZoomBlur(Image& image, int strength);

// Adds deterministic noise of +-`amount` (0..255) to every colour channel.
// The same `seed` gives the same noise, so a step replayed later matches.
void AddNoise(Image& image, int amount, std::uint32_t seed);

// A directional light: `strength` (0..100) brightens the side the light comes
// from and darkens the opposite side; `angleDegrees` is where the light is
// (135 = from the top left, 0 = from the left). 0 leaves the picture alone.
void ApplyLighting(Image& image, int angleDegrees, int strength);

}  // namespace pr
