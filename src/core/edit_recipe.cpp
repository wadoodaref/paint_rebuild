#include "edit_recipe.h"

#include <algorithm>
#include <cstdio>
#include <cwchar>

#include "jpeg_lossless.h"

namespace pr {
namespace {

// Forward map of a point in a w*h image through rotate(cw) -> flipH -> flipV.
Point MapPoint(Point p, int w, int h, int rot, bool fh, bool fv) {
    int nw = w, nh = h;
    Point q = p;
    switch (rot) {
        case 90:  q = Point{h - 1 - p.y, p.x}; nw = h; nh = w; break;
        case 180: q = Point{w - 1 - p.x, h - 1 - p.y}; break;
        case 270: q = Point{p.y, w - 1 - p.x}; nw = h; nh = w; break;
        default: break;
    }
    if (fh) q.x = nw - 1 - q.x;
    if (fv) q.y = nh - 1 - q.y;
    return q;
}

struct State { int rot; bool fh, fv; };

// Compose: apply `base` first, then `op`. Identified by probing a
// non-symmetric 3x2 grid; D4 is closed so a match always exists.
State Compose(const State& base, const State& op) {
    const Point probes[] = {{0, 0}, {1, 0}, {0, 1}};
    const bool swapped = (base.rot == 90 || base.rot == 270);
    const int bw = swapped ? 2 : 3, bh = swapped ? 3 : 2;
    Point out[3];
    for (int i = 0; i < 3; ++i) {
        const Point m = MapPoint(probes[i], 3, 2, base.rot, base.fh, base.fv);
        out[i] = MapPoint(m, bw, bh, op.rot, op.fh, op.fv);
    }
    for (int rot : {0, 90, 180, 270})
        for (int fh = 0; fh < 2; ++fh)
            for (int fv = 0; fv < 2; ++fv) {
                bool ok = true;
                for (int i = 0; i < 3 && ok; ++i) {
                    const Point t = MapPoint(probes[i], 3, 2, rot, fh != 0, fv != 0);
                    ok = (t.x == out[i].x && t.y == out[i].y);
                }
                if (ok) return State{rot, fh != 0, fv != 0};
            }
    return base;
}

}  // namespace

EditRecipe EditRecipe::ForSource(const Size& source) {
    EditRecipe r;
    r.source = source;
    r.crop = Rect{0, 0, source.w, source.h};
    return r;
}

EditRecipe RecipeForExifOrientation(const Size& rawSize, int orientation) {
    EditRecipe r = EditRecipe::ForSource(rawSize);
    switch (orientation) {
        case 2: r.AddFlipH(); break;
        case 3: r.AddRotate(2); break;
        case 4: r.AddFlipV(); break;
        case 5: r.AddRotate(1); r.AddFlipH(); break;   // transpose
        case 6: r.AddRotate(1); break;
        case 7: r.AddRotate(3); r.AddFlipH(); break;   // transverse
        case 8: r.AddRotate(3); break;
        default: break;
    }
    return r;
}

int InverseExifOrientation(int orientation) {
    return orientation == 6 ? 8 : (orientation == 8 ? 6 : orientation);
}

bool EditRecipe::IsIdentity() const {
    return rotation == 0 && !flipH && !flipV && crop.x == 0 && crop.y == 0 &&
           crop.w == source.w && crop.h == source.h;
}

Size EditRecipe::ViewSize() const {
    return (rotation == 90 || rotation == 270) ? Size{crop.h, crop.w} : Size{crop.w, crop.h};
}

void EditRecipe::AddRotate(int quarterTurnsClockwise) {
    const int q = ((quarterTurnsClockwise % 4) + 4) % 4;
    if (q == 0) return;
    const State s = Compose(State{rotation, flipH, flipV}, State{q * 90, false, false});
    rotation = s.rot; flipH = s.fh; flipV = s.fv;
}

void EditRecipe::AddFlipH() {
    const State s = Compose(State{rotation, flipH, flipV}, State{0, true, false});
    rotation = s.rot; flipH = s.fh; flipV = s.fv;
}

void EditRecipe::AddFlipV() {
    const State s = Compose(State{rotation, flipH, flipV}, State{0, false, true});
    rotation = s.rot; flipH = s.fh; flipV = s.fv;
}

Rect EditRecipe::ViewToSourceRect(const Rect& v) const {
    const Size vs = ViewSize();
    // Analytic inverse of the map: undo flipV, flipH, then the rotation.
    auto invert = [&](Point p) {
        if (flipV) p.y = vs.h - 1 - p.y;
        if (flipH) p.x = vs.w - 1 - p.x;
        switch (rotation) {
            case 90:  return Point{p.y, crop.h - 1 - p.x};
            case 180: return Point{crop.w - 1 - p.x, crop.h - 1 - p.y};
            case 270: return Point{crop.w - 1 - p.y, p.x};
            default:  return p;
        }
    };
    const Point a = invert(Point{v.x, v.y});
    const Point b = invert(Point{v.x + v.w - 1, v.y + v.h - 1});
    const int x0 = std::min(a.x, b.x), x1 = std::max(a.x, b.x);
    const int y0 = std::min(a.y, b.y), y1 = std::max(a.y, b.y);
    return Rect{crop.x + x0, crop.y + y0, x1 - x0 + 1, y1 - y0 + 1};
}

bool EditRecipe::AddCrop(const Rect& viewRect) {
    const Size vs = ViewSize();
    const int x0 = std::max(0, viewRect.x), y0 = std::max(0, viewRect.y);
    const int x1 = std::min(vs.w, viewRect.x + viewRect.w);
    const int y1 = std::min(vs.h, viewRect.y + viewRect.h);
    if (x1 <= x0 || y1 <= y0) return false;
    crop = ViewToSourceRect(Rect{x0, y0, x1 - x0, y1 - y0});
    return true;
}

std::unique_ptr<Image> EditRecipe::Apply(const Image& src) const {
    const Rect c = crop;
    if (c.x < 0 || c.y < 0 || c.w <= 0 || c.h <= 0 ||
        c.x + c.w > src.width() || c.y + c.h > src.height())
        return nullptr;
    const Size vs = ViewSize();
    auto out = Image::Create(vs);
    const std::uint32_t* s = src.Bitmap();
    std::uint32_t* d = out->Bitmap();
    for (int y = 0; y < c.h; ++y) {
        for (int x = 0; x < c.w; ++x) {
            const Point m = MapPoint(Point{x, y}, c.w, c.h, rotation, flipH, flipV);
            d[static_cast<std::size_t>(m.y) * vs.w + m.x] =
                s[static_cast<std::size_t>(c.y + y) * src.width() + (c.x + x)];
        }
    }
    out->RefreshTransparency();
    return out;
}

bool ApplyRecipeToJpeg(const std::wstring& srcPath, const std::wstring& dstPath,
                       const EditRecipe& recipe, EditRecipe* actual) {
    if (!IsJpegFile(srcPath)) return false;
    const bool needCrop = !(recipe.crop.x == 0 && recipe.crop.y == 0 &&
                            recipe.crop.w == recipe.source.w && recipe.crop.h == recipe.source.h);
    const bool needXf = recipe.rotation != 0 || recipe.flipH || recipe.flipV;
    if (!needCrop && !needXf) return false;  // caller byte-copies the original

    EditRecipe done = recipe;
    const std::wstring stage = dstPath + L".stage";
    std::wstring current = srcPath;
    if (needCrop) {
        Rect applied{};
        const std::wstring out = needXf ? stage : dstPath;
        if (!JpegLosslessCrop(current, out, recipe.crop, &applied)) return false;
        done.crop = applied;
        current = out;
    }
    bool ok = true;
    if (needXf)
        ok = JpegLosslessTransform(current, dstPath, recipe.rotation, recipe.flipH, recipe.flipV);
    if (needCrop && needXf) _wremove(stage.c_str());
    if (!ok) return false;
    if (actual) *actual = done;
    return true;
}

}  // namespace pr
