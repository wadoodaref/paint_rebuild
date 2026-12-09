// Curves (Advanced mode): bend the tones with a smooth line, for all colours at once or per
// colour. Pure pixel maths, no Win32, so FastStone can link the same code.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "image.h"

namespace pr {

struct CurvePoint {
    int x = 0, y = 0;   // input and output tone, 0..255
};

constexpr int kCurveChannels = 4;     // 0 = all colours, 1 = red, 2 = green, 3 = blue
constexpr int kCurveMaxInner = 5;     // bend points between the two ends
constexpr int kCurveInts = kCurveChannels * (3 + 2 * kCurveMaxInner);

// A usable curve starts at x = 0, ends at x = 255, has up to kCurveMaxInner points between
// them with rising x, and every y in 0..255. The two ends may move up and down.
bool CurveIsValid(const std::vector<CurvePoint>& points);

struct CurveSet {
    std::array<std::vector<CurvePoint>, kCurveChannels> channel;
    CurveSet() { Reset(); }
    void Reset();
    bool IsIdentity() const;
};

// Smooth, never overshooting line through the points (monotone cubic): output tone per input tone.
void BuildCurveLut(const std::vector<CurvePoint>& points, std::uint8_t lut[256]);

// The "all colours" curve is applied after the colour's own curve. Alpha is kept.
void ApplyCurves(Image& image, const CurveSet& curves);

// Ready-made curves with plain names (shown in the dialog's quick-fix list).
struct CurvePreset {
    const char* name;
    CurveSet curves;
};
const std::vector<CurvePreset>& CurvePresets();

// Fixed-size integer form (used by recorded steps); FromInts returns false for unusable data.
std::array<int, kCurveInts> CurveToInts(const CurveSet& curves);
bool CurveFromInts(const int* values, CurveSet& curves);

}  // namespace pr
