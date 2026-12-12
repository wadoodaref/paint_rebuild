// Recorded editing steps (Advanced mode, stage A6): whole-picture fixes that can be
// replayed on other pictures. Plain maths and text, no Win32.
#pragma once

#include <array>
#include <functional>
#include <string>
#include <vector>

#include "curves.h"
#include "border.h"
#include "detail.h"
#include "image.h"

namespace pr {

enum class StepKind { AutoFix, Levels, HueSat, Straighten, Adjust, Effect, Invert, FlipH, FlipV, Rotate, ResizePercent, ResizePixels, Crop, Curves, Sharpen, NoiseReduce, Border, FrameMask, Lens, BumpMap, Uncurve };

struct Step {
    StepKind kind = StepKind::AutoFix;
    // Levels: black, midtones(x100), white.  HueSat: hue, saturation, lightness.  Straighten: tenths of a degree.
    // Adjust: brightness, contrast, saturation, temperature, tint, vignette, filter, filter strength.
    // Border: width in pixels, red, green, blue.  FrameMask: shape, radius %, feather.
    // Lens: strength, radius %.  BumpMap: light angle, strength, depth.
    // Uncurve: curve %, spine side (0 left, 1 right, 2 top, 3 bottom).
    // Crop: left, top, width, height.  ResizePixels: width, height (nearest, like Properties).
    // Effect: command id of the effect.  Rotate: quarter turns clockwise (1..3).  ResizePercent: 1..1000.
    std::array<int, 52> p{};   // Curves: see CurveToInts
};

// Runs the effect with that command id on the picture; false when it does not exist.
using EffectRunner = std::function<bool(int id, Image&)>;

// False when the step is unknown, needs an effect that is not available, or has values it cannot use.
bool ApplyStep(Image& image, const Step& step, const EffectRunner& effect);

// Applies all steps in order; stops at the first one that fails and returns false.
bool ApplySteps(Image& image, const std::vector<Step>& steps, const EffectRunner& effect);

// One line per step ("levels 10 120 240"). Reading is strict: any bad line makes it return false.
std::string StepsToText(const std::vector<Step>& steps);
bool StepsFromText(const std::string& text, std::vector<Step>& steps);

// Short readable form, e.g. "Levels 10 / 1.20 / 240".
std::wstring DescribeStep(const Step& step);

}  // namespace pr
