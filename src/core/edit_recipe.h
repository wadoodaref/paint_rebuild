// Non-destructive geometric edit recipe (lossless engine core).
//
// Rotate / flip / crop are all lossless on the source pixels (and on JPEG
// DCT blocks). Instead of re-encoding after every step, the recipe records the
// composed result as ONE crop (in source coordinates) plus ONE of the 8
// rotate/flip states. Any chain of geometric edits therefore stays a single
// lossless operation against the original file.
#pragma once

#include <memory>
#include <string>

#include "geometry.h"
#include "image.h"

namespace pr {

struct EditRecipe {
    Size source;            // original image size
    Rect crop;              // crop rectangle in SOURCE coordinates
    int rotation = 0;       // clockwise degrees: 0, 90, 180, 270 (applied first)
    bool flipH = false;     // then horizontal flip (output space)
    bool flipV = false;     // then vertical flip (output space)

    static EditRecipe ForSource(const Size& source);

    bool IsIdentity() const;
    Size ViewSize() const;                       // size of the edited result

    void AddRotate(int quarterTurnsClockwise);   // in view space; negative = ccw
    void AddFlipH();
    void AddFlipV();
    // Crop in VIEW space. Returns false if the rectangle is empty/outside.
    bool AddCrop(const Rect& viewRect);

    Rect ViewToSourceRect(const Rect& viewRect) const;

    // Pixel-exact reference application (crop, then rotate/flip).
    std::unique_ptr<Image> Apply(const Image& src) const;
};

// The recipe that turns raw pixels into the upright picture for an EXIF
// orientation value (1..8; anything else = identity).
EditRecipe RecipeForExifOrientation(const Size& rawSize, int orientation);
// Orientation that undoes `orientation` (6 <-> 8, every other one is its own inverse).
int InverseExifOrientation(int orientation);

// Lossless JPEG file application: DCT-domain crop then transform.
// The crop is widened to MCU boundaries; `actual` (optional) receives the
// recipe really applied. Returns false if unsupported or nothing to do.
bool ApplyRecipeToJpeg(const std::wstring& srcPath, const std::wstring& dstPath,
                       const EditRecipe& recipe, EditRecipe* actual = nullptr);

}  // namespace pr
