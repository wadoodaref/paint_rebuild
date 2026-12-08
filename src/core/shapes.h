// Auto-shape factory. Mirrors BasePaint.dll ShapeFactory exports (REA
// ev_4c7ccd8f...): rectangle, rounded rectangle, ellipse, triangle, diamond,
// pentagon, hexagon, 4/5/6-pointed stars, heart, lightning, four arrows and
// three callouts. Fresh geometry code, no Microsoft assets.
#pragma once

#include <vector>

#include "color.h"
#include "geometry.h"
#include "image.h"

namespace pr {

enum class ShapeKind {
    Rectangle,
    RoundedRectangle,
    Ellipse,
    Triangle,
    RightTriangle,
    Diamond,
    Pentagon,
    Hexagon,
    FivePointedStar,
    FourPointedStar,
    SixPointedStar,
    Heart,
    Lightning,
    LeftArrow,
    RightArrow,
    UpArrow,
    DownArrow,
    CloudCallout,
    OvalCallout,
    RoundedRectangularCallout
};

std::vector<Point> ShapePoints(ShapeKind kind, const Rect& bounds);
const char* ShapeName(ShapeKind kind);

// REA: PaintUI.ImageToolbarViewModel exposes SetShapeOutline*/SetShapeFill*
// for None/Color/Crayon/Marker/Oil/NaturalPencil/Watercolour. These are our
// clean-room rendering counterparts; none of the source assets are copied.
enum class ShapeBrushStyle {
    None,
    Color,
    Crayon,
    Marker,
    Oil,
    NaturalPencil,
    Watercolor
};

// Draws an outline and optionally fills the interior. The outline uses
// Bresenham segments; the fill uses an even-odd scanline rule. Brush styles
// use deterministic coordinate noise so undo/redo reproduces exact pixels.
void DrawShape(Image& image, const Rect& bounds, ShapeKind kind, Color color, bool filled,
               int thickness = 1, Color fillColor = MakeColor(0, 0, 0, 0),
               ShapeBrushStyle outlineStyle = ShapeBrushStyle::Color,
               ShapeBrushStyle fillStyle = ShapeBrushStyle::Color,
               double radians = 0.0);   // turns the outline about the centre of `bounds`

}  // namespace pr
