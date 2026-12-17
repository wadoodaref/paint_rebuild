#include "steps.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sstream>

#include "bump_map.h"
#include "frame_mask.h"
#include "lens.h"
#include "photo.h"

namespace pr {
namespace {

struct Name { StepKind kind; const char* text; int count; };
constexpr Name kNames[] = {
    {StepKind::AutoFix, "autofix", 0}, {StepKind::Levels, "levels", 3}, {StepKind::HueSat, "hue", 3},
    {StepKind::Straighten, "straighten", 1}, {StepKind::Adjust, "adjust", 8}, {StepKind::Effect, "effect", 1},
    {StepKind::Invert, "invert", 0}, {StepKind::FlipH, "fliph", 0}, {StepKind::FlipV, "flipv", 0},
    {StepKind::Rotate, "rotate", 1}, {StepKind::ResizePercent, "resize", 1},
    {StepKind::ResizePixels, "resizepx", 2}, {StepKind::Crop, "crop", 4},
    {StepKind::Curves, "curves", kCurveInts},
    {StepKind::Sharpen, "sharpen", 3}, {StepKind::NoiseReduce, "denoise", 2}, {StepKind::Border, "border", 4},
    {StepKind::FrameMask, "framemask", 3}, {StepKind::Lens, "lens", 2}, {StepKind::BumpMap, "bumpmap", 3},
    {StepKind::Uncurve, "uncurve", 2},
};

const Name* Find(StepKind k) {
    for (const Name& n : kNames) if (n.kind == k) return &n;
    return nullptr;
}

}  // namespace

bool ApplyStep(Image& image, const Step& s, const EffectRunner& effect) {
    switch (s.kind) {
        case StepKind::AutoFix: AutoFix(image); return true;
        case StepKind::Levels: ApplyLevels(image, s.p[0], s.p[1], s.p[2]); return true;
        case StepKind::HueSat: AdjustHueSaturation(image, s.p[0], s.p[1], s.p[2]); return true;
        case StepKind::Straighten: Straighten(image, s.p[0] / 10.0); return true;
        case StepKind::Adjust: {
            ImageAdjust a;
            a.brightness = s.p[0]; a.contrast = s.p[1]; a.saturation = s.p[2]; a.temperature = s.p[3];
            a.tint = s.p[4]; a.vignette = s.p[5]; a.filter = s.p[6]; a.filterStrength = s.p[7];
            image.Adjust(a);
            return true;
        }
        case StepKind::Curves: {
            CurveSet curves;
            if (!CurveFromInts(s.p.data(), curves)) return false;
            ApplyCurves(image, curves);
            return true;
        }
        case StepKind::Sharpen: SharpenPhoto(image, s.p[0], s.p[1], s.p[2]); return true;
        case StepKind::NoiseReduce: ReduceNoise(image, s.p[0], s.p[1]); return true;
        case StepKind::Border:
            if (s.p[0] < 0 || s.p[0] > 500) return false;
            for (int k = 1; k <= 3; ++k)
                if (s.p[k] < 0 || s.p[k] > 255) return false;
            AddBorder(image, s.p[0], MakeColor(s.p[1], s.p[2], s.p[3], 255));
            return true;
        case StepKind::FrameMask:
            if (s.p[0] < 0 || s.p[0] > 1 || s.p[1] < 0 || s.p[1] > 100 ||
                s.p[2] < 0 || s.p[2] > 100) return false;
            ApplyFrameMask(image, s.p[0], s.p[1], s.p[2]);
            return true;
        case StepKind::Lens:
            if (s.p[0] < -100 || s.p[0] > 100 || s.p[1] < 5 || s.p[1] > 100) return false;
            ApplyLens(image, s.p[0], s.p[1]);
            return true;
        case StepKind::BumpMap:
            if (s.p[0] < 0 || s.p[0] > 359 || s.p[1] < 0 || s.p[1] > 200 ||
                s.p[2] < 0 || s.p[2] > 100) return false;
            ApplyBumpMap(image, s.p[0], s.p[1], s.p[2]);
            return true;
        case StepKind::Uncurve:
            if (s.p[0] < 0 || s.p[0] > 100 || s.p[1] < 0 || s.p[1] > 3) return false;
            UncurvePage(image, s.p[0], static_cast<SpineSide>(s.p[1]));
            return true;
        case StepKind::Effect: return effect && effect(s.p[0], image);
        case StepKind::Invert: image.InvertColors(); return true;
        case StepKind::FlipH: image.HorizontalFlip(); return true;
        case StepKind::FlipV: image.VerticalFlip(); return true;
        case StepKind::Rotate:
            if (s.p[0] < 1 || s.p[0] > 3) return false;
            for (int i = 0; i < s.p[0]; ++i) image.Rotate(1.5707963267948966);
            return true;
        case StepKind::ResizePercent: {
            if (s.p[0] < 1 || s.p[0] > 1000) return false;
            const long long w = std::max(1LL, (static_cast<long long>(image.width()) * s.p[0] + 50) / 100);
            const long long h = std::max(1LL, (static_cast<long long>(image.height()) * s.p[0] + 50) / 100);
            if (w * h > 200000000LL) return false;
            image.Resize(Size{static_cast<int>(w), static_cast<int>(h)}, ResizeMode::Bilinear, ResizeDirection::Both);
            return true;
        }
        case StepKind::ResizePixels: {
            const int w = s.p[0], h = s.p[1];
            if (w < 1 || h < 1 || w > 65536 || h > 65536) return false;
            if (static_cast<long long>(w) * h > 200000000LL) return false;
            image.Resize(Size{w, h}, ResizeMode::Nearest, ResizeDirection::Both);
            return true;
        }
        case StepKind::Crop: {
            const int x = s.p[0], y = s.p[1], w = s.p[2], h = s.p[3];
            // Checked against the picture before Image::Crop, which clamps: a replayed crop
            // that does not fit must fail, not silently cut a different region.
            if (x < 0 || y < 0 || w < 1 || h < 1 ||
                static_cast<long long>(x) + w > image.width() ||
                static_cast<long long>(y) + h > image.height())
                return false;
            return image.Crop(Rect{x, y, w, h});
        }
    }
    return false;
}

bool ApplySteps(Image& image, const std::vector<Step>& steps, const EffectRunner& effect) {
    for (const Step& s : steps)
        if (!ApplyStep(image, s, effect)) return false;
    return true;
}

std::string StepsToText(const std::vector<Step>& steps) {
    std::string out;
    for (const Step& s : steps) {
        const Name* n = Find(s.kind);
        if (!n) continue;
        out += n->text;
        for (int i = 0; i < n->count; ++i) out += " " + std::to_string(s.p[i]);
        out += "\n";
    }
    return out;
}

bool StepsFromText(const std::string& text, std::vector<Step>& steps) {
    std::vector<Step> read;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        std::istringstream words(line);
        std::string word;
        words >> word;
        const Name* match = nullptr;
        for (const Name& n : kNames) if (word == n.text) match = &n;
        if (!match) return false;
        Step s;
        s.kind = match->kind;
        for (int i = 0; i < match->count; ++i) {
            std::string number;
            if (!(words >> number)) return false;
            char* end = nullptr;
            const long v = std::strtol(number.c_str(), &end, 10);
            if (end == number.c_str() || *end || v < -100000 || v > 100000) return false;
            s.p[i] = static_cast<int>(v);
        }
        if (words >> word) return false;   // extra words
        read.push_back(s);
    }
    steps = std::move(read);
    return true;
}

std::wstring DescribeStep(const Step& s) {
    wchar_t t[160];
    switch (s.kind) {
        case StepKind::AutoFix: return L"Auto fix";
        case StepKind::Levels: swprintf(t, 160, L"Levels %d / %.2f / %d", s.p[0], s.p[1] / 100.0, s.p[2]); return t;
        case StepKind::HueSat: swprintf(t, 160, L"Hue %d, saturation %d, lightness %d", s.p[0], s.p[1], s.p[2]); return t;
        case StepKind::Straighten: swprintf(t, 160, L"Straighten %.1f degrees", s.p[0] / 10.0); return t;
        case StepKind::Adjust: return L"Adjust (brightness, contrast, colour, filter)";
        case StepKind::Effect: swprintf(t, 160, L"Effect %d", s.p[0]); return t;
        case StepKind::Curves: return L"Curves";
        case StepKind::Sharpen: swprintf(t, 160, L"Sharpen %d%%, radius %.1f, threshold %d", s.p[0], s.p[1] / 10.0, s.p[2]); return t;
        case StepKind::Border: swprintf(t, 160, L"Border %d px", s.p[0]); return t;
        case StepKind::NoiseReduce: swprintf(t, 160, L"Reduce noise %d, keep detail %d", s.p[0], s.p[1]); return t;
        case StepKind::FrameMask:
            swprintf(t, 160, L"Frame mask %s, round %d%%, feather %d",
                     s.p[0] == 0 ? L"rounded" : L"oval", s.p[1], s.p[2]);
            return t;
        case StepKind::Lens: swprintf(t, 160, L"Lens %d, radius %d%%", s.p[0], s.p[1]); return t;
        case StepKind::Uncurve:
            swprintf(t, 160, L"Uncurve page %d%%, spine %s", s.p[0],
                     s.p[1] == 0 ? L"left" : s.p[1] == 1 ? L"right" : s.p[1] == 2 ? L"top" : L"bottom");
            return t;
        case StepKind::BumpMap: swprintf(t, 160, L"Bump map %d degrees, strength %d, depth %d", s.p[0], s.p[1], s.p[2]); return t;
        case StepKind::Invert: return L"Invert colours";
        case StepKind::FlipH: return L"Flip horizontal";
        case StepKind::FlipV: return L"Flip vertical";
        case StepKind::Rotate: swprintf(t, 160, L"Rotate %d degrees", s.p[0] * 90); return t;
        case StepKind::ResizePercent: swprintf(t, 160, L"Resize to %d%%", s.p[0]); return t;
        case StepKind::ResizePixels: swprintf(t, 160, L"Resize to %d x %d px", s.p[0], s.p[1]); return t;
        case StepKind::Crop: swprintf(t, 160, L"Crop %d, %d, %d x %d", s.p[0], s.p[1], s.p[2], s.p[3]); return t;
    }
    return L"?";
}

}  // namespace pr
