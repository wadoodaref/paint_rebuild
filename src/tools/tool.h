// Tool layer. Mirrors the observed CPaintTool surface in PaintTools.dll
// (REA ev_2771fce7cf12cd28...): OnStylusDown/Move/Up, OnKeyDown, OnCancel,
// OnClear, GetThickness/SetThickness, tolerance/opacity attributes, IsDrawing,
// HasBeenModified, Kind/Id. Tool names follow the exported classes.
#pragma once

#include <memory>
#include <vector>

#include "../core/attributes.h"
#include "../core/color.h"
#include "../core/geometry.h"
#include "../core/image.h"
#include "../core/operation.h"
#include "../core/shapes.h"

namespace pr {

enum class PaintToolKind {
    Pencil,
    Brush,
    Airbrush,
    Calligraphic,
    OilBrush,
    Watercolor,
    Marker,
    Crayon,
    NaturalPencil,
    SprayCan,
    PixelPen,
    PictureStamp,   // stamps a picture along the stroke
    TextureBrush,   // paints through a tiling texture
    Eraser,
    FloodFill,
    PickColor,
    Line,
    Curve,
    Polygon,
    Rectangle,
    Ellipse,
    RoundedRectangle,
    AutoShape,
    Text,
    Selection,
    FreeFormSelection,
    Zoom,
    MagicSelect,
    CalligraphyBrush,   // nib at "/"; Calligraphic is the pen, nib at "\"
    CloneStamp,         // retouch tools (Advanced mode), keep these together
    SpotHeal,
    RedEye,
    BlurBrush,
    SharpenBrush,
    LightenBrush,
    DarkenBrush,
    GradientLinear,     // gradient tools (Advanced mode), keep these together
    GradientRadial,
    GradientReflected,
    Inactive
};

// Clone stamp source, owned by the caller so it survives tool changes. The offset is
// fixed by the first stroke after the source is set, so later strokes stay aligned.
struct CloneState {
    bool hasSource = false;
    bool hasOffset = false;
    Point source{};
    Point offset{};     // source pixel = painted pixel + offset
    void SetSource(const Point& p) { source = p; hasSource = true; hasOffset = false; }
};

struct ToolContext {
    Image& image;
    COperationStock& stock;
    CAttributeStore& attributes;
    Color foreground = palette::Black();
    Color background = palette::White();
    bool eraseToClear = false;   // eraser makes pixels see-through (upper layer, transparent canvas)
    CloneState* clone = nullptr;
    const std::vector<std::uint8_t>* limit = nullptr;   // gradient: area it may touch, one value per pixel
    std::shared_ptr<const Image> stamp;   // picture stamp / texture tile used by PictureStamp, TextureBrush
    std::shared_ptr<const Image> fillTexture;   // when set, the Fill tool repeats this tile instead of the colour

    ToolContext(Image& imageRef, COperationStock& stockRef, CAttributeStore& attributesRef,
                Color foregroundColor = palette::Black(), Color backgroundColor = palette::White())
        : image(imageRef), stock(stockRef), attributes(attributesRef),
          foreground(foregroundColor), background(backgroundColor) {}
};

class CPaintTool {
public:
    CPaintTool(ToolContext& context, PaintToolKind kind)
        : context_(context), kind_(kind) {}
    virtual ~CPaintTool() = default;

    virtual PaintToolKind Kind() const { return kind_; }
    int Id() const { return static_cast<int>(kind_); }

    unsigned GetThickness() const { return thickness_; }
    void SetThickness(unsigned value) { thickness_ = value; }
    double GetTolerance() const { return tolerance_; }
    void SetTolerance(double value) { tolerance_ = value; }
    double GetOpacity() const { return opacity_; }
    void SetOpacity(double value) { opacity_ = value; }

    bool IsDrawing() const { return drawing_; }
    bool HasBeenModified() const { return modified_; }
    const Rect& SelectionRect() const { return selection_; }
    // Mask-style selection: an inverted selection is the image minus the
    // rectangle, represented as up to four regions (REA InvertSelection).
    virtual std::vector<Rect> SelectionRects() const { return {selection_}; }
    virtual void InvertSelection() {}
    // Mask selections (free-form polygon, magic select): cut/copy/delete/
    // effects must only touch pixels for which InSelection() is true.
    virtual bool HasMask() const { return false; }
    virtual bool InSelection(const Point& /*p*/) const { return true; }
    virtual bool SelectionInverted() const { return false; }
    // 0..255: how strongly a pixel is selected (below 255 only on soft-edged masks).
    virtual int Coverage(const Point& p) const { return InSelection(p) ? 255 : 0; }

    virtual void OnStylusDown(const Point& p) = 0;
    virtual void OnStylusMove(const Point& p) = 0;
    virtual void OnStylusUp(const Point& p) = 0;
    virtual void OnKeyDown(unsigned /*virtualKey*/) {}
    // REA: shape outline/fill brush styles (None/Color/Crayon/Marker/Oil/
    // NaturalPencil/Watercolour). Only shape tools override this.
    virtual void SetShapeStyles(ShapeBrushStyle /*outline*/, ShapeBrushStyle /*fill*/) {}
    virtual void OnCancel();
    // Editable shapes: a shape stays live (move / resize handles) after the mouse is released.
    // EditRect() is its box (empty when nothing is being edited); Commit() makes it permanent.
    virtual Rect EditRect() const { return Rect{}; }
    virtual double EditAngle() const { return 0.0; }   // radians, clockwise on screen
    virtual void SetEditAngle(double /*radians*/) {}
    virtual void Commit() {}
    virtual void SetViewScale(double /*pixelsPerImagePixel*/) {}
    virtual void OnClear() {}
    virtual void StartPreview() { previewing_ = true; }
    virtual void EndPreview() { previewing_ = false; }

protected:
    void BeginStroke();                 // capture the original pixels
    void RestoreOriginal();             // for shape previews
    void EndStroke(OperationKind kind); // capture final pixels + commit

    ToolContext& context_;
    PaintToolKind kind_;
    unsigned thickness_ = 1;
    double tolerance_ = 0.0;
    double opacity_ = 1.0;
    bool drawing_ = false;
    bool modified_ = false;
    bool previewing_ = false;
    Point start_{};
    Point last_{};
    Rect selection_{};
    PixelPatch patch_{};
};

// A stamp-based drawing tool (pencil, brush, airbrush, calligraphic, eraser).
class CStrokeTool : public CPaintTool {
public:
    CStrokeTool(ToolContext& context, PaintToolKind kind, bool useBackground,
                bool square = false, bool airbrush = false);
    void OnStylusDown(const Point& p) override;
    void OnStylusMove(const Point& p) override;
    void OnStylusUp(const Point& p) override;

protected:
    bool useBackground_ = false;
    bool square_ = false;
    bool airbrush_ = false;
    void Stamp(const Point& p);
    void DrawSegment(const Point& from, const Point& to);
};

// Picture stamp (spaced copies of an image along the stroke) and Texture brush (a round brush
// that reveals a tiling texture, anchored to the canvas so strokes line up).
class StampTool : public CPaintTool {
public:
    StampTool(ToolContext& context, PaintToolKind kind) : CPaintTool(context, kind) {}
    void OnStylusDown(const Point& p) override;
    void OnStylusMove(const Point& p) override;
    void OnStylusUp(const Point& p) override;

private:
    void Place(const Point& p);
    void Walk(const Point& from, const Point& to);
    double carry_ = 0.0;   // distance since the last picture stamp
};

class FloodTool : public CPaintTool {
public:
    explicit FloodTool(ToolContext& context) : CPaintTool(context, PaintToolKind::FloodFill) {}
    void OnStylusDown(const Point& p) override;
    void OnStylusMove(const Point&) override {}
    void OnStylusUp(const Point&) override {}
};

class PickColorTool : public CPaintTool {
public:
    explicit PickColorTool(ToolContext& context) : CPaintTool(context, PaintToolKind::PickColor) {}
    void OnStylusDown(const Point& p) override;
    void OnStylusMove(const Point&) override {}
    void OnStylusUp(const Point&) override {}
};

class CLineTool : public CPaintTool {
public:
    explicit CLineTool(ToolContext& context) : CPaintTool(context, PaintToolKind::Line) {}
    void OnStylusDown(const Point& p) override;
    void OnStylusMove(const Point& p) override;
    void OnStylusUp(const Point& p) override;
};

// 3-step cubic Bezier curve tool (PaintTools.dll CBezierTool analog):
// step 0 = drag endpoints p0->p1, step 1 = set c1, step 2 = set c2 & commit.
class CBezierTool : public CPaintTool {
public:
    explicit CBezierTool(ToolContext& context) : CPaintTool(context, PaintToolKind::Curve) {}
    void OnStylusDown(const Point& p) override;
    void OnStylusMove(const Point& p) override;
    void OnStylusUp(const Point& p) override;
    void OnCancel() override;

private:
    int stage_ = 0;
    Point p0_{}, p1_{}, c1_{}, c2_{};
    void DrawCurve();
};

// Multi-vertex polygon tool (PaintTools.dll CPaintPolygonTool analog).
class CPaintPolygonTool : public CPaintTool {
public:
    explicit CPaintPolygonTool(ToolContext& context, bool filled = false)
        : CPaintTool(context, PaintToolKind::Polygon), filled_(filled) {}
    void OnStylusDown(const Point& p) override;
    void OnStylusMove(const Point& p) override;
    void OnStylusUp(const Point& p) override;
    void OnKeyDown(unsigned virtualKey) override;
    void OnCancel() override;

private:
    bool filled_ = false;
    std::vector<Point> vertices_;
    Point previewEnd_{};
    void DrawPolygon(bool close);
    void CommitPolygon();
};

class CRectTool : public CPaintTool {
public:
    CRectTool(ToolContext& context, PaintToolKind kind, bool filled,
              ShapeKind shape = ShapeKind::Rectangle);
    void SetShape(ShapeKind shape) { shape_ = shape; }
    void SetShapeStyles(ShapeBrushStyle outline, ShapeBrushStyle fill) override {
        outlineStyle_ = outline;
        fillStyle_ = fill;
    }
    void OnStylusDown(const Point& p) override;
    void OnStylusMove(const Point& p) override;
    void OnStylusUp(const Point& p) override;
    void OnKeyDown(unsigned virtualKey) override;
    void OnCancel() override;
    Rect EditRect() const override { return editing_ ? rect_ : Rect{}; }
    double EditAngle() const override { return angle_; }
    void SetEditAngle(double radians) override {
        if (!editing_) return;
        angle_ = radians;
        Redraw();
        modified_ = true;
    }
    void Commit() override;
    void SetViewScale(double scale) override { scale_ = scale > 0 ? scale : 1.0; }
    // 1..8 = left, right, top, bottom, top-left, top-right, bottom-left, bottom-right (as the selection handles).
    int HitHandle(const Point& p) const;

private:
    enum class Drag { None, Move, Resize };
    bool editing_ = false;
    Drag drag_ = Drag::None;
    int handle_ = 0;
    double scale_ = 1.0;
    Rect rect_{};
    Rect rectAtGrab_{};
    double angle_ = 0.0;
    Point Unrotated(const Point& p) const;   // `p` in the shape's own, unturned frame
    Point grab_{};
    void Redraw();
    bool filled_;
    ShapeKind shape_ = ShapeKind::Rectangle;
    ShapeBrushStyle outlineStyle_ = ShapeBrushStyle::Color;
    ShapeBrushStyle fillStyle_ = ShapeBrushStyle::Color;
    void DrawShape();
};

// Round soft brush that changes the pixels already there. Every result is computed from
// the picture as it was when the stroke began, so going over a pixel twice in one
// stroke does not stack. Strength follows the tool opacity.
// Drag from where the gradient starts to where it ends; the picture shows it live and a
// release makes it permanent (one undo step). Colour 1 is the start, colour 2 the end.
class GradientTool : public CPaintTool {
public:
    GradientTool(ToolContext& context, PaintToolKind kind) : CPaintTool(context, kind) {}
    static bool Handles(PaintToolKind kind) {
        return kind >= PaintToolKind::GradientLinear && kind <= PaintToolKind::GradientReflected;
    }
    void OnStylusDown(const Point& p) override;
    void OnStylusMove(const Point& p) override;
    void OnStylusUp(const Point& p) override;

private:
    void Paint(const Point& to);
    Point start_{};
};

class RetouchTool : public CPaintTool {
public:
    RetouchTool(ToolContext& context, PaintToolKind kind) : CPaintTool(context, kind) {}
    static bool Handles(PaintToolKind kind) {
        return kind >= PaintToolKind::CloneStamp && kind <= PaintToolKind::DarkenBrush;
    }
    static int RadiusFor(unsigned thickness) { return 8 + 2 * static_cast<int>(thickness); }
    void OnStylusDown(const Point& p) override;
    void OnStylusMove(const Point& p) override;
    void OnStylusUp(const Point& p) override;
    void OnCancel() override;

private:
    void Dab(const Point& p);
    void Segment(const Point& from, const Point& to);
    std::unique_ptr<Image> before_;
    std::vector<std::uint8_t> cover_;   // strongest brush weight so far, per pixel
    Point previous_{};
};

class SelectionTool : public CPaintTool {
public:
    explicit SelectionTool(ToolContext& context) : CPaintTool(context, PaintToolKind::Selection) {}
    void OnStylusDown(const Point& p) override;
    void OnStylusMove(const Point& p) override;
    void OnStylusUp(const Point& p) override;
    void OnCancel() override;
    std::vector<Rect> SelectionRects() const override;
    void InvertSelection() override;
    bool SelectionInverted() const override { return inverted_; }
    void SetAspectRatio(int w, int h) { aspectW_ = w; aspectH_ = h; }

private:
    bool inverted_ = false;
    int aspectW_ = 0;
    int aspectH_ = 0;
};

class FreeFormSelectionTool : public CPaintTool {
public:
    explicit FreeFormSelectionTool(ToolContext& context)
        : CPaintTool(context, PaintToolKind::FreeFormSelection) {}
    void OnStylusDown(const Point& p) override;
    void OnStylusMove(const Point& p) override;
    void OnStylusUp(const Point& p) override;
    void OnCancel() override;
    const std::vector<Point>& Points() const { return points_; }
    bool HasMask() const override { return points_.size() >= 3; }
    bool InSelection(const Point& p) const override;

private:
    std::vector<Point> points_;
};

// Magic select: click selects the connected region whose colour is within
// `tolerance` (sum of channel differences) of the clicked pixel. Shift adds to
// the selection, Ctrl subtracts. InvertSelection() flips the mask over the
// whole image (select the background, invert -> the subject).
//
// Phase 1 upgrade:
//  - Rectangle-first flow: drag a rectangle and the flood is seeded at its
//    centre, constrained to the rectangle expanded by a small margin. A plain
//    click (no drag) keeps the old quick flood from the clicked pixel.
//  - Edge refinement: after a flood the mask boundary is snapped to nearby
//    strong Sobel edges (RefineMaskEdges, shrink-only so 1 px features are
//    not fattened).
//  - Refine brushes: with a refine mode armed (menu, or Shift = Add /
//    Ctrl = Remove while armed) strokes paint directly into the mask.
//  - Background autofill: when the cutout is lifted, the hole is filled by
//    neighbour-average diffusion from its boundary inward, and the cutout
//    edge gets a 1-2 px alpha feather. This is NOT Paint 3D's content-aware
//    fill: no reference data for that algorithm exists in the repo.
class MagicSelectTool : public CPaintTool {
public:
    explicit MagicSelectTool(ToolContext& context)
        : CPaintTool(context, PaintToolKind::MagicSelect) {}
    enum class Mode { Replace, Add, Subtract };
    enum class RefineMode { Off, Add, Remove };
    void SetMode(Mode mode) { mode_ = mode; }
    void SetRefineMode(RefineMode mode) { refine_ = mode; }
    RefineMode GetRefineMode() const { return refine_; }
    bool RefineEnabled() const { return refine_ != RefineMode::Off; }
    void SetAutofill(bool on) { autofill_ = on; }
    bool Autofill() const { return autofill_; }
    void OnStylusDown(const Point& p) override;
    void OnStylusMove(const Point& p) override;
    void OnStylusUp(const Point& p) override;
    void OnCancel() override;
    void InvertSelection() override;
    // Takes over a mask built elsewhere (image-sized, 1 = selected), e.g. an inverted free-form shape.
    void SetMask(int width, int height, std::vector<std::uint8_t> mask);
    // 8-bit mask made outside this tool (feather, combine, load). `external` marks one
    // that did not come from a magic flood, so lifting it must not auto-fill the hole.
    void SetSoftMask(int width, int height, const std::vector<std::uint8_t>& coverage,
                     bool external);
    std::vector<std::uint8_t> SoftMask() const;
    bool IsSoft() const { return !soft_.empty(); }
    bool IsExternal() const { return external_; }
    int Coverage(const Point& p) const override;
    bool HasMask() const override { return count_ > 0; }
    bool InSelection(const Point& p) const override;
    int SelectedPixels() const { return count_; }
    // Boundary pixels (for drawing the marching outline).
    const std::vector<Point>& Outline() const;
    // Rectangle-first flow: the rectangle of the drag in progress (empty
    // until the drag moves far enough to count as a rectangle).
    void SetRect(const Rect& r) { rect_ = NormalizeRect(r); }
    const Rect& DragRect() const { return rect_; }
    bool IsDraggingRect() const { return rectDrag_; }
    // Refine brushes: paint a round brush of `radius` px into the mask
    // (Add = set 1, Remove = set 0). RefineRadius() follows the tool
    // thickness. RefineStroke walks the segment so a fast drag leaves no gaps.
    void RefineAdd(const Point& p, int radius);
    void RefineRemove(const Point& p, int radius);
    void RefineStroke(const Point& from, const Point& to, int radius, bool add);
    int RefineRadius() const;
    // Background autofill (neighbour diffusion, NOT content-aware fill):
    // fills the masked hole in `img` from its boundary inward. `img` must be
    // the same size as the mask.
    void AutofillBackground(Image& img);
    // 1-2 px alpha feather on the outer rings of the lifted cutout `content`,
    // whose top-left sits at (offsetX, offsetY) in mask coordinates.
    void FeatherCutout(Image& content, int offsetX, int offsetY);
    const std::vector<std::uint8_t>& Mask() const { return mask_; }
    int MaskWidth() const { return w_; }
    int MaskHeight() const { return h_; }

private:
    void Recompute();
    // Flood from `seed`, staying inside `bounds` (inclusive-exclusive rect);
    // refines the resulting mask boundary, then recomputes count/outline.
    void FloodFrom(const Point& seed, const Rect& bounds);
    // Centre-seeded flood constrained to `r` expanded by kRectMargin px.
    void FloodInRect(const Rect& r);
    void PaintMaskDisc(const Point& c, int radius, std::uint8_t value);
    Mode mode_ = Mode::Replace;
    RefineMode refine_ = RefineMode::Off;
    bool autofill_ = true;
    std::vector<std::uint8_t> mask_;   // image-sized, 1 = selected
    std::vector<std::uint8_t> soft_;   // 0..255 coverage; empty = hard edge
    bool external_ = false;
    int w_ = 0, h_ = 0;
    int count_ = 0;
    mutable std::vector<Point> outline_;
    mutable bool outlineDirty_ = true;
    // Rectangle drag state (anchor = press point, rect_ = drag so far).
    bool draggingRect_ = false;
    bool rectDrag_ = false;
    Point anchor_{};
    Rect rect_{};
    // Refine stroke state.
    bool refining_ = false;
    Point lastRefine_{};
};

class ZoomTool : public CPaintTool {
public:
    explicit ZoomTool(ToolContext& context) : CPaintTool(context, PaintToolKind::Zoom) {}
    void OnStylusDown(const Point& p) override;
    void OnStylusMove(const Point&) override {}
    void OnStylusUp(const Point&) override {}
    int ZoomFactor() const { return zoom_; }

private:
    int zoom_ = 1;
};

class TextTool : public CPaintTool {
public:
    explicit TextTool(ToolContext& context) : CPaintTool(context, PaintToolKind::Text) {}
    void OnStylusDown(const Point& p) override;
    void OnStylusMove(const Point&) override {}
    void OnStylusUp(const Point&) override {}
};

// Ray-casting containment for mask-style (free-form) selections.
bool PointInPolygon(const Point& p, const std::vector<Point>& polygon);

// Sobel gradient magnitude of luminance at (x, y); the image border is
// clamped, so the gradient at an edge pixel only sees real neighbours.
double LuminanceGradient(const Image& img, int x, int y);

// Snaps mask boundary pixels to the nearest strong Sobel edge within 2 px.
// Shrink-only: a weak-gradient boundary pixel is removed only when the
// nearest strong edge lies inside the mask; the mask never grows, so
// isolated 1 px features and flood overshoot past an edge are trimmed
// without fattening anything. Pure function, no UI.
void RefineMaskEdges(const Image& img, std::vector<std::uint8_t>& mask, int w, int h);

// Fills hole pixels (hole == 1) in `img` by iterative neighbour-average
// diffusion from the hole boundary inward: each hole pixel takes the mean
// of its already-filled neighbours, so a hole in a flat area comes out
// exactly the surrounding colour. This is neighbour diffusion, NOT Paint
// 3D's content-aware fill (no reference data for that exists in the repo).
// `img` must be w x h; a hole covering the whole image is left as is.
//
// Telea-style fast-marching inpainting was tried as a replacement on
// 2026-12-04 (scratch harness, same holes) and REJECTED on measurements:
// on a vertical edge straddling the hole it blended more than diffusion
// (edge pixel came out (134,0,66) vs diffusion's pure red), and on a
// diagonal edge it kept fewer pixels sharp (17/36 vs diffusion's 21/36).
// Diffusion stays; revisit only with a larger-hole benchmark, not on
// small cutout holes where diffusion already continues edges well.
void FillHoleDiffusion(Image& img, const std::vector<std::uint8_t>& hole, int w, int h);

std::unique_ptr<CPaintTool> CreatePaintTool(ToolContext& context, PaintToolKind kind, bool filled = false);
std::unique_ptr<CPaintTool> CreateAutoShapeTool(ToolContext& context, ShapeKind shape, bool filled = false);
const char* ToolName(PaintToolKind kind);

}  // namespace pr
