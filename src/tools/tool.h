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
    Inactive
};

struct ToolContext {
    Image& image;
    COperationStock& stock;
    CAttributeStore& attributes;
    Color foreground = palette::Black();
    Color background = palette::White();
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
    virtual void Commit() {}
    virtual void SetViewScale(int /*pixelsPerImagePixel*/) {}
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
    void Commit() override;
    void SetViewScale(int scale) override { scale_ = scale < 1 ? 1 : scale; }
    // 1..8 = left, right, top, bottom, top-left, top-right, bottom-left, bottom-right (as the selection handles).
    int HitHandle(const Point& p) const;

private:
    enum class Drag { None, Move, Resize };
    bool editing_ = false;
    Drag drag_ = Drag::None;
    int handle_ = 0;
    int scale_ = 1;
    Rect rect_{};
    Rect rectAtGrab_{};
    Point grab_{};
    void Redraw();
    bool filled_;
    ShapeKind shape_ = ShapeKind::Rectangle;
    ShapeBrushStyle outlineStyle_ = ShapeBrushStyle::Color;
    ShapeBrushStyle fillStyle_ = ShapeBrushStyle::Color;
    void DrawShape();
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
class MagicSelectTool : public CPaintTool {
public:
    explicit MagicSelectTool(ToolContext& context)
        : CPaintTool(context, PaintToolKind::MagicSelect) {}
    enum class Mode { Replace, Add, Subtract };
    void SetMode(Mode mode) { mode_ = mode; }
    void OnStylusDown(const Point& p) override;
    void OnStylusMove(const Point&) override {}
    void OnStylusUp(const Point&) override {}
    void OnCancel() override;
    void InvertSelection() override;
    // Takes over a mask built elsewhere (image-sized, 1 = selected), e.g. an inverted free-form shape.
    void SetMask(int width, int height, std::vector<std::uint8_t> mask);
    bool HasMask() const override { return count_ > 0; }
    bool InSelection(const Point& p) const override;
    int SelectedPixels() const { return count_; }
    // Boundary pixels (for drawing the marching outline).
    const std::vector<Point>& Outline() const;

private:
    void Recompute();
    Mode mode_ = Mode::Replace;
    std::vector<std::uint8_t> mask_;   // image-sized, 1 = selected
    int w_ = 0, h_ = 0;
    int count_ = 0;
    mutable std::vector<Point> outline_;
    mutable bool outlineDirty_ = true;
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

std::unique_ptr<CPaintTool> CreatePaintTool(ToolContext& context, PaintToolKind kind, bool filled = false);
std::unique_ptr<CPaintTool> CreateAutoShapeTool(ToolContext& context, ShapeKind shape, bool filled = false);
const char* ToolName(PaintToolKind kind);

}  // namespace pr
