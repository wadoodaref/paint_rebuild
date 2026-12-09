#include "../core/retouch.h"
#include "../core/gradient.h"
#include "tool.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <queue>
#include <string>
#include <vector>

namespace pr {

void CPaintTool::OnCancel() {
    if (drawing_) RestoreOriginal();
    drawing_ = false;
    modified_ = false;
    selection_ = Rect{};
}

void CPaintTool::BeginStroke() {
    patch_ = PixelPatch{};
    patch_.rect = Rect{0, 0, context_.image.width(), context_.image.height()};
    patch_.CaptureBefore(context_.image);
    drawing_ = true;
    modified_ = false;
}

void CPaintTool::RestoreOriginal() {
    patch_.Revert(context_.image);
}

void CPaintTool::EndStroke(OperationKind kind) {
    patch_.CaptureAfter(context_.image);
    if (!patch_.Empty()) {
        auto op = std::make_unique<PatchOperation>(kind, std::move(patch_));
        const std::string name = ToolName(kind_);
        op->SetLabel(std::wstring(name.begin(), name.end()));   // History list shows the tool, e.g. "Oil brush"
        context_.stock.Commit(std::move(op));
        modified_ = true;
    }
    drawing_ = false;
}

CStrokeTool::CStrokeTool(ToolContext& context, PaintToolKind kind, bool useBackground,
                         bool square, bool airbrush)
    : CPaintTool(context, kind), useBackground_(useBackground), square_(square),
      airbrush_(airbrush) {}

namespace {

void BlendPixel(Image& image, Point p, Color c, double alphaScale) {
    const double a = (Alpha(c) / 255.0) * std::max(0.0, std::min(1.0, alphaScale));
    if (a <= 0.0) return;
    if (a >= 0.999) {
        image.SetPixel(p, WithAlpha(c, 255));
        return;
    }
    const Color dst = image.GetPixel(p);
    const auto mix = [a](std::uint8_t s, std::uint8_t d) -> std::uint8_t {
        return static_cast<std::uint8_t>(std::lround(s * a + d * (1.0 - a)));
    };
    image.SetPixel(p, MakeColor(mix(Red(c), Red(dst)), mix(Green(c), Green(dst)),
                                mix(Blue(c), Blue(dst)), std::max(Alpha(dst), static_cast<std::uint8_t>(std::lround(a * 255)))));
}

std::uint32_t Hash2D(int x, int y, std::uint32_t seed) {
    std::uint32_t h = static_cast<std::uint32_t>(x) * 374761393u +
                      static_cast<std::uint32_t>(y) * 668265263u + seed * 1442695041u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

}  // namespace

void CStrokeTool::Stamp(const Point& p) {
    const int radius = static_cast<int>(std::max(1u, thickness_) / 2u);
    const Color c = useBackground_ ? context_.background : context_.foreground;
    const double baseAlpha = opacity_;

    for (int dy = -radius; dy <= radius; ++dy) {
        for (int dx = -radius; dx <= radius; ++dx) {
            if (kind_ == PaintToolKind::Calligraphic) {
                if (std::abs(dx - dy) > std::max(1, radius / 2)) continue;
            } else if (kind_ == PaintToolKind::CalligraphyBrush) {
                if (std::abs(dx + dy) > std::max(1, radius / 2)) continue;
            } else if (!square_ && dx * dx + dy * dy > radius * radius + radius) {
                continue;
            }

            const Point pt{p.x + dx, p.y + dy};
            const std::uint32_t h = Hash2D(pt.x, pt.y, static_cast<std::uint32_t>(p.x * 31 + p.y));
            double alpha = baseAlpha;
            if (airbrush_ || kind_ == PaintToolKind::Airbrush) {
                if ((h % 100u) > 28u) continue;
                alpha *= 0.65;
            } else if (kind_ == PaintToolKind::SprayCan) {
                // Sparse, soft-edged speckle: dense in the middle, thin at the rim.
                const double dist = std::sqrt(static_cast<double>(dx * dx + dy * dy)) /
                                    std::max(1, radius + 1);
                if ((h % 1000u) > static_cast<std::uint32_t>(220.0 * (1.0 - 0.7 * dist))) continue;
                alpha = std::min(1.0, alpha * 0.9);
            } else if (kind_ == PaintToolKind::PixelPen) {
                alpha = (Alpha(c) / 255.0 > 0.0) ? 1.0 : 0.0;  // hard edge, never blended
            } else if (kind_ == PaintToolKind::Crayon) {
                if ((h % 100u) > 58u) continue;
            } else if (kind_ == PaintToolKind::NaturalPencil) {
                if ((h % 100u) > 72u) continue;
                alpha *= 0.85;
            } else if (kind_ == PaintToolKind::Marker) {
                alpha *= 0.65;
            } else if (kind_ == PaintToolKind::Watercolor) {
                const double dist = std::sqrt(static_cast<double>(dx * dx + dy * dy)) /
                                    std::max(1, radius + 1);
                alpha *= 0.45 * (1.0 - 0.5 * dist);
            } else if (kind_ == PaintToolKind::OilBrush) {
                const double dist = std::sqrt(static_cast<double>(dx * dx + dy * dy)) /
                                    std::max(1, radius + 1);
                alpha *= (1.0 - 0.35 * dist);
            }
            if (useBackground_ && context_.eraseToClear) {
                if (pt.x < 0 || pt.y < 0 || pt.x >= context_.image.width() ||
                    pt.y >= context_.image.height())
                    continue;
                const Color dst = context_.image.GetPixel(pt);
                const double keep = 1.0 - std::max(0.0, std::min(1.0, alpha));
                const int a = static_cast<int>(std::lround(Alpha(dst) * keep));
                context_.image.SetPixel(pt, a == 0 ? MakeColor(0, 0, 0, 0)
                                                   : WithAlpha(dst, static_cast<std::uint8_t>(a)));
                continue;
            }
            BlendPixel(context_.image, pt, c, alpha);
        }
    }
}

void CStrokeTool::DrawSegment(const Point& from, const Point& to) {
    int x0 = from.x;
    int y0 = from.y;
    const int x1 = to.x;
    const int y1 = to.y;
    const int dx = std::abs(x1 - x0);
    const int dy = -std::abs(y1 - y0);
    const int sx = x0 < x1 ? 1 : -1;
    const int sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        Stamp(Point{x0, y0});
        if (x0 == x1 && y0 == y1) break;
        const int e2 = 2 * err;
        if (e2 >= dy) {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y0 += sy;
        }
    }
}

void CStrokeTool::OnStylusDown(const Point& p) {
    BeginStroke();
    start_ = last_ = p;
    Stamp(p);
}

void CStrokeTool::OnStylusMove(const Point& p) {
    if (!drawing_) return;
    DrawSegment(last_, p);
    last_ = p;
}

void CStrokeTool::OnStylusUp(const Point& p) {
    if (!drawing_) return;
    if (p.x != last_.x || p.y != last_.y) DrawSegment(last_, p);
    EndStroke(OperationKind::Stroke);
}

void RetouchTool::Dab(const Point& p) {
    Image& img = context_.image;
    const int w = img.width(), h = img.height();
    const int radius = RadiusFor(thickness_);
    const double strength = std::max(0.0, std::min(1.0, opacity_));
    const int blur = std::max(1, std::min(6, radius / 6));
    const CloneState* clone = context_.clone;
    for (int y = std::max(0, p.y - radius); y <= std::min(h - 1, p.y + radius); ++y)
        for (int x = std::max(0, p.x - radius); x <= std::min(w - 1, p.x + radius); ++x) {
            const double d = std::sqrt(static_cast<double>((x - p.x) * (x - p.x) + (y - p.y) * (y - p.y)));
            if (d > radius) continue;
            // Full strength in the middle, fading over the outer 40% (Spot heal marks a hard disc).
            const double soft = kind_ == PaintToolKind::SpotHeal ? 1.0 : std::min(1.0, (radius - d) / (0.4 * radius));
            const int weight = static_cast<int>(std::lround(255.0 * soft * (kind_ == PaintToolKind::SpotHeal ? 1.0 : strength)));
            const std::size_t i = static_cast<std::size_t>(y) * w + x;
            if (weight <= cover_[i]) continue;
            const Point at{x, y};
            const Color original = before_->GetPixel(at);
            Color changed = original;
            switch (kind_) {
                case PaintToolKind::CloneStamp: {
                    const Point from{x + clone->offset.x, y + clone->offset.y};
                    if (from.x < 0 || from.y < 0 || from.x >= w || from.y >= h) continue;
                    changed = before_->GetPixel(from);
                    break;
                }
                case PaintToolKind::SpotHeal:   // only a preview tint; healed on release
                    changed = MixByCoverage(original, MakeColor(128, 128, 128, 255), 128);
                    break;
                case PaintToolKind::RedEye: changed = FixRedEyePixel(original); break;
                case PaintToolKind::BlurBrush: changed = BlurredPixel(*before_, at, blur); break;
                case PaintToolKind::SharpenBrush: changed = SharpenedPixel(*before_, at); break;
                case PaintToolKind::LightenBrush: changed = LightenPixel(original); break;
                default: changed = DarkenPixel(original); break;
            }
            cover_[i] = static_cast<std::uint8_t>(weight);
            img.SetPixel(at, MixByCoverage(original, changed, weight));
        }
}

void RetouchTool::Segment(const Point& from, const Point& to) {
    // Dabs a quarter radius apart overlap enough to leave an even stroke.
    const double length = std::hypot(static_cast<double>(to.x - from.x), static_cast<double>(to.y - from.y));
    const int steps = std::max(1, static_cast<int>(length / std::max(1, RadiusFor(thickness_) / 4)));
    for (int i = 1; i <= steps; ++i)
        Dab(Point{from.x + static_cast<int>(std::lround((to.x - from.x) * static_cast<double>(i) / steps)),
                  from.y + static_cast<int>(std::lround((to.y - from.y) * static_cast<double>(i) / steps))});
}

void RetouchTool::OnStylusDown(const Point& p) {
    if (kind_ == PaintToolKind::CloneStamp) {
        CloneState* clone = context_.clone;
        if (!clone || !clone->hasSource) return;   // nothing to copy from yet
        if (!clone->hasOffset) {
            clone->offset = Point{clone->source.x - p.x, clone->source.y - p.y};
            clone->hasOffset = true;
        }
    }
    BeginStroke();
    before_ = std::make_unique<Image>(context_.image);
    cover_.assign(static_cast<std::size_t>(context_.image.width()) * context_.image.height(), 0);
    previous_ = p;
    Dab(p);
}

void RetouchTool::OnStylusMove(const Point& p) {
    if (!drawing_) return;
    Segment(previous_, p);
    previous_ = p;
}

void RetouchTool::OnStylusUp(const Point& p) {
    if (!drawing_) return;
    if (p.x != previous_.x || p.y != previous_.y) Segment(previous_, p);
    if (kind_ == PaintToolKind::SpotHeal) {
        RestoreOriginal();   // drop the preview tint
        HealSpot(context_.image, cover_);
    }
    before_.reset();
    cover_.clear();
    EndStroke(OperationKind::Stroke);
}

void RetouchTool::OnCancel() {
    CPaintTool::OnCancel();
    before_.reset();
    cover_.clear();
}

void GradientTool::Paint(const Point& to) {
    RestoreOriginal();
    const GradientShape shape = kind_ == PaintToolKind::GradientRadial ? GradientShape::Radial
                                : kind_ == PaintToolKind::GradientReflected ? GradientShape::Reflected
                                                                            : GradientShape::Linear;
    FillGradient(context_.image, start_, to, context_.foreground, context_.background, shape, opacity_,
                 context_.limit);
}

void GradientTool::OnStylusDown(const Point& p) {
    BeginStroke();
    start_ = p;
}

void GradientTool::OnStylusMove(const Point& p) {
    if (drawing_) Paint(p);
}

void GradientTool::OnStylusUp(const Point& p) {
    if (!drawing_) return;
    Paint(p);
    EndStroke(OperationKind::Stroke);
}

void StampTool::Place(const Point& p) {
    const Image* src = context_.stamp.get();
    if (!src || src->width() <= 0 || src->height() <= 0) return;
    Image& dst = context_.image;
    if (kind_ == PaintToolKind::TextureBrush) {
        const int radius = std::max(10, static_cast<int>(thickness_) * 4);
        for (int dy = -radius; dy <= radius; ++dy) {
            for (int dx = -radius; dx <= radius; ++dx) {
                if (dx * dx + dy * dy > radius * radius) continue;
                const Point pt{p.x + dx, p.y + dy};
                if (pt.x < 0 || pt.y < 0 || pt.x >= dst.width() || pt.y >= dst.height()) continue;
                const int tx = ((pt.x % src->width()) + src->width()) % src->width();
                const int ty = ((pt.y % src->height()) + src->height()) % src->height();
                BlendPixel(dst, pt, src->GetPixel(Point{tx, ty}), opacity_);
            }
        }
        return;
    }
    // Picture stamp: scale to fit a square of `side`, centred on p.
    const int side = std::max(48, static_cast<int>(thickness_) * 16);
    const double scale = static_cast<double>(side) / std::max(src->width(), src->height());
    const int w = std::max(1, static_cast<int>(std::lround(src->width() * scale)));
    const int h = std::max(1, static_cast<int>(std::lround(src->height() * scale)));
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const Point pt{p.x - w / 2 + x, p.y - h / 2 + y};
            if (pt.x < 0 || pt.y < 0 || pt.x >= dst.width() || pt.y >= dst.height()) continue;
            const int sx = std::min(src->width() - 1, static_cast<int>(x / scale));
            const int sy = std::min(src->height() - 1, static_cast<int>(y / scale));
            BlendPixel(dst, pt, src->GetPixel(Point{sx, sy}), opacity_);
        }
    }
}

void StampTool::Walk(const Point& from, const Point& to) {
    const double len = std::hypot(static_cast<double>(to.x - from.x), static_cast<double>(to.y - from.y));
    if (kind_ == PaintToolKind::TextureBrush) {   // dense: a dab every 2 px keeps the stroke solid
        const int steps = std::max(1, static_cast<int>(len / 2.0));
        for (int i = 1; i <= steps; ++i)
            Place(Point{from.x + (to.x - from.x) * i / steps, from.y + (to.y - from.y) * i / steps});
        return;
    }
    const double spacing = std::max(8.0, std::max(48, static_cast<int>(thickness_) * 16) * 0.7);
    if (len <= 0.0) return;
    double pos = spacing - carry_;
    while (pos <= len) {
        const double t = pos / len;
        Place(Point{static_cast<int>(std::lround(from.x + (to.x - from.x) * t)),
                    static_cast<int>(std::lround(from.y + (to.y - from.y) * t))});
        pos += spacing;
    }
    carry_ = len - (pos - spacing);
}

void StampTool::OnStylusDown(const Point& p) {
    BeginStroke();
    start_ = last_ = p;
    carry_ = 0.0;
    Place(p);
}

void StampTool::OnStylusMove(const Point& p) {
    if (!drawing_) return;
    Walk(last_, p);
    last_ = p;
}

void StampTool::OnStylusUp(const Point& p) {
    if (!drawing_) return;
    if (p.x != last_.x || p.y != last_.y) Walk(last_, p);
    EndStroke(OperationKind::Stroke);
}

namespace {
int ColorDistance(Color a, Color b) {
    return std::abs(static_cast<int>(Red(a)) - static_cast<int>(Red(b))) +
           std::abs(static_cast<int>(Green(a)) - static_cast<int>(Green(b))) +
           std::abs(static_cast<int>(Blue(a)) - static_cast<int>(Blue(b)));
}
}  // namespace

void FloodTool::OnStylusDown(const Point& p) {
    if (p.x < 0 || p.y < 0 || p.x >= context_.image.width() || p.y >= context_.image.height())
        return;
    BeginStroke();
    const Color target = context_.image.GetPixel(p);
    const Color replacement = context_.foreground;
    const Image* tile = context_.fillTexture && context_.fillTexture->width() > 0 && context_.fillTexture->height() > 0
                            ? context_.fillTexture.get() : nullptr;
    const int limit = static_cast<int>(std::lround(tolerance_));
    if (!tile && ColorDistance(target, replacement) == 0) {
        drawing_ = false;
        return;
    }
    std::vector<std::uint8_t> visited(
        static_cast<std::size_t>(context_.image.width()) * context_.image.height(), 0);
    std::queue<Point> pending;
    pending.push(p);
    visited[static_cast<std::size_t>(p.y) * context_.image.width() + p.x] = 1;
    while (!pending.empty()) {
        const Point current = pending.front();
        pending.pop();
        context_.image.SetPixel(current, tile ? tile->GetPixel(Point{current.x % tile->width(), current.y % tile->height()}) : replacement);
        const Point neighbours[4] = {
            Point{current.x + 1, current.y}, Point{current.x - 1, current.y},
            Point{current.x, current.y + 1}, Point{current.x, current.y - 1}};
        for (const auto& n : neighbours) {
            if (n.x < 0 || n.y < 0 || n.x >= context_.image.width() ||
                n.y >= context_.image.height())
                continue;
            const std::size_t index =
                static_cast<std::size_t>(n.y) * context_.image.width() + n.x;
            if (visited[index]) continue;
            if (ColorDistance(context_.image.GetPixel(n), target) > limit) continue;
            visited[index] = 1;
            pending.push(n);
        }
    }
    EndStroke(OperationKind::FloodFill);
}

void PickColorTool::OnStylusDown(const Point& p) {
    context_.foreground = context_.image.GetPixel(p);
    modified_ = false;
}

void CLineTool::OnStylusDown(const Point& p) {
    BeginStroke();
    start_ = last_ = p;
}

void CLineTool::OnStylusMove(const Point& p) {
    if (!drawing_) return;
    RestoreOriginal();
    const int radius = static_cast<int>(std::max(1u, thickness_) / 2u);
    // Preview uses a simple Bresenham + square stamp; final draw is identical.
    int x0 = start_.x;
    int y0 = start_.y;
    const int dx = std::abs(p.x - x0);
    const int dy = -std::abs(p.y - y0);
    const int sx = x0 < p.x ? 1 : -1;
    const int sy = y0 < p.y ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        for (int oy = -radius; oy <= radius; ++oy)
            for (int ox = -radius; ox <= radius; ++ox)
                context_.image.SetPixel(Point{x0 + ox, y0 + oy}, context_.foreground);
        if (x0 == p.x && y0 == p.y) break;
        const int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

void CLineTool::OnStylusUp(const Point& p) {
    if (!drawing_) return;
    RestoreOriginal();
    const int radius = static_cast<int>(std::max(1u, thickness_) / 2u);
    int x0 = start_.x;
    int y0 = start_.y;
    const int dx = std::abs(p.x - x0);
    const int dy = -std::abs(p.y - y0);
    const int sx = x0 < p.x ? 1 : -1;
    const int sy = y0 < p.y ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        for (int oy = -radius; oy <= radius; ++oy)
            for (int ox = -radius; ox <= radius; ++ox)
                context_.image.SetPixel(Point{x0 + ox, y0 + oy}, context_.foreground);
        if (x0 == p.x && y0 == p.y) break;
        const int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
    EndStroke(OperationKind::Stroke);
}

CRectTool::CRectTool(ToolContext& context, PaintToolKind kind, bool filled, ShapeKind shape)
    : CPaintTool(context, kind), filled_(filled), shape_(shape) {}

void CRectTool::DrawShape() {
    rect_ = NormalizeRect(Rect{start_.x, start_.y, last_.x - start_.x, last_.y - start_.y});
    const Rect r = rect_;
    pr::DrawShape(context_.image, r, shape_, context_.foreground, filled_,
                  static_cast<int>(std::max(1u, thickness_)), context_.background,
                  outlineStyle_, fillStyle_);
}

void CRectTool::Redraw() {
    RestoreOriginal();
    const Rect r = rect_;
    pr::DrawShape(context_.image, r, shape_, context_.foreground, filled_,
                  static_cast<int>(std::max(1u, thickness_)), context_.background,
                  outlineStyle_, fillStyle_, angle_);
}

Point CRectTool::Unrotated(const Point& p) const {
    if (angle_ == 0.0) return p;
    const double cx = rect_.x + rect_.w / 2.0, cy = rect_.y + rect_.h / 2.0;
    const double c = std::cos(angle_), s = std::sin(angle_), dx = p.x - cx, dy = p.y - cy;
    return Point{static_cast<int>(std::lround(cx + dx * c + dy * s)),
                 static_cast<int>(std::lround(cy - dx * s + dy * c))};
}

int CRectTool::HitHandle(const Point& at) const {
    if (!editing_) return 0;
    const Point p = Unrotated(at);
    const int tol = std::max(1, static_cast<int>(6 / scale_));
    const int l = rect_.x, r = rect_.x + rect_.w, t = rect_.y, b = rect_.y + rect_.h;
    const int cx = (l + r) / 2, cy = (t + b) / 2;
    const Point pts[8] = {{l, cy}, {r, cy}, {cx, t}, {cx, b}, {l, t}, {r, t}, {l, b}, {r, b}};
    for (int i = 0; i < 8; ++i)
        if (std::abs(pts[i].x - p.x) <= tol && std::abs(pts[i].y - p.y) <= tol) return i + 1;
    return 0;
}

void CRectTool::Commit() {
    if (!editing_) return;
    editing_ = false;
    drag_ = Drag::None;
    EndStroke(OperationKind::FillRectangle);
}

void CRectTool::OnCancel() {
    if (editing_) RestoreOriginal();
    editing_ = false;
    drag_ = Drag::None;
    CPaintTool::OnCancel();
}

void CRectTool::OnKeyDown(unsigned virtualKey) {
    if (!editing_) return;
    if (virtualKey == 13) Commit();   // Enter
}

void CRectTool::OnStylusDown(const Point& p) {
    if (editing_) {
        handle_ = HitHandle(p);
        const Point local = Unrotated(p);
        const bool inside = local.x >= rect_.x && local.x < rect_.x + rect_.w &&
                            local.y >= rect_.y && local.y < rect_.y + rect_.h;
        if (handle_ != 0 || inside) {
            drag_ = handle_ != 0 ? Drag::Resize : Drag::Move;
            grab_ = p;
            rectAtGrab_ = rect_;
            return;
        }
        Commit();   // a click away from the shape settles it and starts the next one
    }
    angle_ = 0.0;
    BeginStroke();
    start_ = last_ = p;
}

void CRectTool::OnStylusMove(const Point& p) {
    if (editing_ && drag_ != Drag::None) {
        const int dx = p.x - grab_.x, dy = p.y - grab_.y;
        Rect r = rectAtGrab_;
        if (drag_ == Drag::Move) {
            r.x += dx;
            r.y += dy;
        } else {
            // The pointer's movement as seen along the shape's own sides.
            const double c = std::cos(angle_), s = std::sin(angle_);
            const int lx = static_cast<int>(std::lround(dx * c + dy * s));
            const int ly = static_cast<int>(std::lround(-dx * s + dy * c));
            int l = r.x, t = r.y, rt = r.x + r.w, b = r.y + r.h;
            if (handle_ == 1 || handle_ == 5 || handle_ == 7) l += lx;
            if (handle_ == 2 || handle_ == 6 || handle_ == 8) rt += lx;
            if (handle_ == 3 || handle_ == 5 || handle_ == 6) t += ly;
            if (handle_ == 4 || handle_ == 7 || handle_ == 8) b += ly;
            r = NormalizeRect(Rect{l, t, rt - l, b - t});
            if (angle_ != 0.0) {   // keep the opposite side where it is on screen
                const double ox = rectAtGrab_.x + rectAtGrab_.w / 2.0, oy = rectAtGrab_.y + rectAtGrab_.h / 2.0;
                const double mx = r.x + r.w / 2.0 - ox, my = r.y + r.h / 2.0 - oy;
                r.x = static_cast<int>(std::lround(ox + mx * c - my * s - r.w / 2.0));
                r.y = static_cast<int>(std::lround(oy + mx * s + my * c - r.h / 2.0));
            }
        }
        rect_ = r;
        Redraw();
        modified_ = true;
        return;
    }
    if (!drawing_) return;
    RestoreOriginal();
    last_ = p;
    DrawShape();
}

void CRectTool::OnStylusUp(const Point& p) {
    if (editing_ && drag_ != Drag::None) {
        drag_ = Drag::None;
        return;
    }
    if (!drawing_) return;
    RestoreOriginal();
    last_ = p;
    DrawShape();
    if (rect_.w < 2 && rect_.h < 2) {   // a plain click: nothing to edit
        EndStroke(OperationKind::FillRectangle);
        return;
    }
    drawing_ = false;
    editing_ = true;   // stays live until Enter, a click elsewhere, or any other command
}

void SelectionTool::OnStylusDown(const Point& p) {
    inverted_ = false;
    start_ = last_ = p;
    selection_ = Rect{p.x, p.y, 0, 0};
}

void SelectionTool::OnStylusMove(const Point& p) {
    last_ = p;
    int dx = p.x - start_.x;
    int dy = p.y - start_.y;
    if (aspectW_ > 0 && aspectH_ > 0 && (dx != 0 || dy != 0)) {
        const int adx = std::abs(dx);
        const int ady = std::abs(dy);
        if (adx * aspectH_ > ady * aspectW_) {
            dy = (dx == 0 ? 0 : (dx < 0 ? -1 : 1)) * (adx * aspectH_ / aspectW_);
            if (dy == 0) dy = (p.y >= start_.y ? 1 : -1);
        } else {
            dx = (dy == 0 ? 0 : (dy < 0 ? -1 : 1)) * (ady * aspectW_ / aspectH_);
            if (dx == 0) dx = (p.x >= start_.x ? 1 : -1);
        }
        // keep sign
        if (p.x < start_.x) dx = -std::abs(dx); else dx = std::abs(dx);
        if (p.y < start_.y) dy = -std::abs(dy); else dy = std::abs(dy);
        // The locked box must not grow past the canvas: shrink both sides together at an edge.
        const int w = context_.image.width(), h = context_.image.height();
        if (start_.x >= 0 && start_.y >= 0 && start_.x <= w && start_.y <= h) {
            const int sx = dx < 0 ? -1 : 1, sy = dy < 0 ? -1 : 1;
            const int roomX = dx < 0 ? start_.x : w - start_.x;
            const int roomY = dy < 0 ? start_.y : h - start_.y;
            if (std::abs(dx) > roomX) { dx = sx * roomX; dy = sy * (roomX * aspectH_ / aspectW_); }
            if (std::abs(dy) > roomY) { dy = sy * roomY; dx = sx * (roomY * aspectW_ / aspectH_); }
        }
    }
    selection_ = NormalizeRect(Rect{start_.x, start_.y, dx, dy});
}

void SelectionTool::OnStylusUp(const Point& p) {
    OnStylusMove(p);
    modified_ = !Empty(selection_);
}

std::vector<Rect> SelectionTool::SelectionRects() const {
    if (!inverted_ || Empty(selection_)) return {selection_};
    const int w = context_.image.width();
    const int h = context_.image.height();
    std::vector<Rect> regions;
    auto add = [&](Rect r) { if (!Empty(r)) regions.push_back(r); };
    add(Rect{0, 0, w, selection_.y});
    add(Rect{0, selection_.y + selection_.h, w, h - (selection_.y + selection_.h)});
    add(Rect{0, selection_.y, selection_.x, selection_.h});
    add(Rect{selection_.x + selection_.w, selection_.y,
             w - (selection_.x + selection_.w), selection_.h});
    return regions;
}

void SelectionTool::InvertSelection() {
    if (Empty(selection_)) {
        selection_ = Rect{0, 0, context_.image.width(), context_.image.height()};
        inverted_ = false;
    } else {
        inverted_ = !inverted_;
    }
    modified_ = true;
}

void SelectionTool::OnCancel() {
    CPaintTool::OnCancel();
    inverted_ = false;
}

void FreeFormSelectionTool::OnStylusDown(const Point& p) {
    points_.clear();
    points_.push_back(p);
    start_ = last_ = p;
    selection_ = Rect{p.x, p.y, 0, 0};
}

void FreeFormSelectionTool::OnStylusMove(const Point& p) {
    points_.push_back(p);
    last_ = p;
    int minX = points_[0].x, maxX = points_[0].x;
    int minY = points_[0].y, maxY = points_[0].y;
    for (const auto& pt : points_) {
        minX = std::min(minX, pt.x);
        maxX = std::max(maxX, pt.x);
        minY = std::min(minY, pt.y);
        maxY = std::max(maxY, pt.y);
    }
    selection_ = Rect{minX, minY, maxX - minX, maxY - minY};
}

void FreeFormSelectionTool::OnStylusUp(const Point& p) {
    OnStylusMove(p);
    modified_ = !Empty(selection_);
}

bool FreeFormSelectionTool::InSelection(const Point& p) const {
    return points_.size() >= 3 && PointInPolygon(p, points_);
}

namespace {
// Rectangle drags count as a rectangle once the pointer moved this far
// (Chebyshev distance); anything shorter stays the quick click flood.
constexpr int kRectDragThreshold = 3;
// The rectangle flood is constrained to the rectangle expanded by this
// many px, so a loosely drawn rectangle still catches the subject's edge.
constexpr int kRectMargin = 4;
// Sobel magnitude (luminance 0..255) that counts as a hard edge, and the
// radius within which a mask boundary snaps to one.
constexpr double kStrongEdge = 64.0;
constexpr int kSnapRadius = 2;
}  // namespace

double LuminanceGradient(const Image& img, int x, int y) {
    const int w = img.width(), h = img.height();
    if (w <= 0 || h <= 0) return 0.0;
    auto lum = [&](int xx, int yy) {
        xx = std::max(0, std::min(w - 1, xx));
        yy = std::max(0, std::min(h - 1, yy));
        const Color c = img.GetPixel(Point{xx, yy});
        return 0.299 * Red(c) + 0.587 * Green(c) + 0.114 * Blue(c);
    };
    const double gx = (lum(x + 1, y - 1) + 2.0 * lum(x + 1, y) + lum(x + 1, y + 1)) -
                      (lum(x - 1, y - 1) + 2.0 * lum(x - 1, y) + lum(x - 1, y + 1));
    const double gy = (lum(x - 1, y + 1) + 2.0 * lum(x, y + 1) + lum(x + 1, y + 1)) -
                      (lum(x - 1, y - 1) + 2.0 * lum(x, y - 1) + lum(x + 1, y - 1));
    return std::sqrt(gx * gx + gy * gy);
}

void RefineMaskEdges(const Image& img, std::vector<std::uint8_t>& mask, int w, int h) {
    if (w <= 0 || h <= 0 || mask.size() != static_cast<std::size_t>(w) * h) return;
    std::vector<double> grad(static_cast<std::size_t>(w) * h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            grad[static_cast<std::size_t>(y) * w + x] = LuminanceGradient(img, x, y);
    // Work from a snapshot: every removal is judged on the incoming mask.
    // A weak-gradient boundary pixel only snaps along its own boundary
    // normal: for each in-image unselected neighbour (the outside
    // direction), the strong edge must lie inward along that same axis.
    // A strong edge sideways must not eat the boundary: e.g. a mask pixel
    // on the image's top row has no gradient of its own, but the vertical
    // edge two pixels away is perpendicular to its boundary, not its edge.
    // Likewise a pixel on the image border (unselected neighbours only
    // outside the image) has no outside direction and is left alone.
    const Point dirs[4] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    std::vector<std::uint8_t> next = mask;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            if (!mask[static_cast<std::size_t>(y) * w + x]) continue;
            if (grad[static_cast<std::size_t>(y) * w + x] >= kStrongEdge) continue;
            bool shrink = false;
            for (const Point& d : dirs) {
                const int ox = x + d.x, oy = y + d.y;
                if (ox < 0 || oy < 0 || ox >= w || oy >= h) continue;
                if (mask[static_cast<std::size_t>(oy) * w + ox]) continue;
                for (int step = 1; step <= kSnapRadius; ++step) {
                    const int ix = x - d.x * step, iy = y - d.y * step;
                    if (ix < 0 || iy < 0 || ix >= w || iy >= h) break;
                    if (!mask[static_cast<std::size_t>(iy) * w + ix]) break;
                    if (grad[static_cast<std::size_t>(iy) * w + ix] >= kStrongEdge) {
                        shrink = true;
                        break;
                    }
                }
                if (shrink) break;
            }
            // Shrink-only: move the boundary inward only when the strong edge
            // is inside the mask. Never grow: expanding would fatten isolated
            // 1 px features (their centre has no gradient, the ring around
            // them is strong) and leak past real edges.
            if (shrink) next[static_cast<std::size_t>(y) * w + x] = 0;
        }
    }
    mask = std::move(next);
}

void FillHoleDiffusion(Image& img, const std::vector<std::uint8_t>& hole, int w, int h) {
    if (w <= 0 || h <= 0 || hole.size() != static_cast<std::size_t>(w) * h) return;
    if (img.width() != w || img.height() != h) return;
    const auto idx = [&](int x, int y) { return static_cast<std::size_t>(y) * w + x; };
    std::vector<std::uint8_t> filled(static_cast<std::size_t>(w) * h, 0);
    std::vector<std::uint8_t> queued(static_cast<std::size_t>(w) * h, 0);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            filled[idx(x, y)] = hole[idx(x, y)] ? 0 : 1;
    std::queue<Point> pending;
    auto tryQueue = [&](int x, int y) {
        if (x < 0 || y < 0 || x >= w || y >= h) return;
        if (!hole[idx(x, y)] || filled[idx(x, y)] || queued[idx(x, y)]) return;
        queued[idx(x, y)] = 1;
        pending.push(Point{x, y});
    };
    // Seed with hole pixels touching already-filled (surrounding) pixels.
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            if (!hole[idx(x, y)]) continue;
            const Point nb[4] = {{x + 1, y}, {x - 1, y}, {x, y + 1}, {x, y - 1}};
            for (const Point& n : nb)
                if (n.x >= 0 && n.y >= 0 && n.x < w && n.y < h && filled[idx(n.x, n.y)])
                    tryQueue(x, y);
        }
    while (!pending.empty()) {
        const Point c = pending.front();
        pending.pop();
        long sr = 0, sg = 0, sb = 0;
        int n = 0;
        const Point nb[4] = {{c.x + 1, c.y}, {c.x - 1, c.y}, {c.x, c.y + 1}, {c.x, c.y - 1}};
        for (const Point& p : nb) {
            if (p.x < 0 || p.y < 0 || p.x >= w || p.y >= h) continue;
            if (!filled[idx(p.x, p.y)]) continue;
            const Color col = img.GetPixel(p);
            sr += Red(col); sg += Green(col); sb += Blue(col);
            ++n;
        }
        if (n == 0) continue;   // unreachable: a queued pixel always has a filled neighbour
        img.SetPixel(c, MakeColor(static_cast<int>(sr / n), static_cast<int>(sg / n),
                                  static_cast<int>(sb / n), 255));
        filled[idx(c.x, c.y)] = 1;
        for (const Point& p : nb) tryQueue(p.x, p.y);
    }
}

void MagicSelectTool::FloodFrom(const Point& seed, const Rect& bounds) {
    Image& img = context_.image;
    // Default tolerance so a bare click on a photo selects something useful.
    const int limit = static_cast<int>(std::lround(tolerance_ > 0.0 ? tolerance_ : 40.0));
    const Color target = img.GetPixel(seed);
    std::vector<std::uint8_t> visited(mask_.size(), 0);
    std::vector<Point> stack{seed};
    visited[static_cast<std::size_t>(seed.y) * w_ + seed.x] = 1;
    const std::uint8_t value = (mode_ == Mode::Subtract) ? 0 : 1;
    while (!stack.empty()) {
        const Point c = stack.back();
        stack.pop_back();
        mask_[static_cast<std::size_t>(c.y) * w_ + c.x] = value;
        const Point nb[4] = {{c.x + 1, c.y}, {c.x - 1, c.y}, {c.x, c.y + 1}, {c.x, c.y - 1}};
        for (const Point& n : nb) {
            if (n.x < bounds.x || n.y < bounds.y || n.x >= bounds.x + bounds.w ||
                n.y >= bounds.y + bounds.h)
                continue;
            const std::size_t nIdx = static_cast<std::size_t>(n.y) * w_ + n.x;
            if (visited[nIdx]) continue;
            if (ColorDistance(img.GetPixel(n), target) > limit) continue;
            visited[nIdx] = 1;
            stack.push_back(n);
        }
    }
    // Snap the flood's boundary to nearby hard edges, then recount.
    RefineMaskEdges(img, mask_, w_, h_);
    Recompute();
    modified_ = count_ > 0;
}

void MagicSelectTool::FloodInRect(const Rect& r) {
    Image& img = context_.image;
    const Rect norm = NormalizeRect(r);
    if (Empty(norm)) return;
    // Seed at the rectangle centre; the flood is constrained to the
    // rectangle expanded by kRectMargin px (clipped to the image), so an
    // object outside the rectangle can never leak in.
    const Rect expanded{norm.x - kRectMargin, norm.y - kRectMargin,
                        norm.w + 2 * kRectMargin, norm.h + 2 * kRectMargin};
    const Rect bounds = Intersect(expanded, Rect{0, 0, img.width(), img.height()});
    if (Empty(bounds)) return;
    const Point seed{norm.x + norm.w / 2, norm.y + norm.h / 2};
    if (seed.x < 0 || seed.y < 0 || seed.x >= img.width() || seed.y >= img.height()) return;
    if (mode_ == Mode::Replace) std::fill(mask_.begin(), mask_.end(), 0);
    FloodFrom(seed, bounds);
}

void MagicSelectTool::OnStylusDown(const Point& p) {
    Image& img = context_.image;
    if (p.x < 0 || p.y < 0 || p.x >= img.width() || p.y >= img.height()) return;
    if (w_ != img.width() || h_ != img.height() || mask_.empty()) {
        w_ = img.width(); h_ = img.height();
        mask_.assign(static_cast<std::size_t>(w_) * h_, 0);
        count_ = 0;
    }
    // Refine phase: with a mask already present and a refine brush armed,
    // paint into the mask instead of flooding. (The UI arms it from the
    // Select menu; Shift = Add, Ctrl = Remove while armed.)
    if (refine_ != RefineMode::Off && count_ > 0) {
        refining_ = true;
        lastRefine_ = p;
        RefineStroke(p, p, RefineRadius(), refine_ == RefineMode::Add);
        return;
    }
    soft_.clear();   // flooding works on a hard mask
    external_ = false;
    anchor_ = p;
    rect_ = Rect{p.x, p.y, 0, 0};
    draggingRect_ = true;
    rectDrag_ = false;
    // Quick path: a plain click (no drag) flood-fills from the clicked pixel.
    if (mode_ == Mode::Replace) std::fill(mask_.begin(), mask_.end(), 0);
    FloodFrom(p, Rect{0, 0, img.width(), img.height()});
}

void MagicSelectTool::OnStylusMove(const Point& p) {
    if (refining_) {
        RefineStroke(lastRefine_, p, RefineRadius(), refine_ == RefineMode::Add);
        lastRefine_ = p;
        return;
    }
    if (!draggingRect_) return;
    if (std::max(std::abs(p.x - anchor_.x), std::abs(p.y - anchor_.y)) < kRectDragThreshold)
        return;   // still a click so far
    rectDrag_ = true;
    rect_ = NormalizeRect(Rect{anchor_.x, anchor_.y, p.x - anchor_.x, p.y - anchor_.y});
    // Re-run the flood seeded at the rectangle centre, constrained to it.
    FloodInRect(rect_);
}

void MagicSelectTool::OnStylusUp(const Point& p) {
    if (refining_) {
        refining_ = false;
        return;
    }
    if (!draggingRect_) return;
    draggingRect_ = false;
    if (rectDrag_) {
        // Final rectangle, with the release point.
        rect_ = NormalizeRect(Rect{anchor_.x, anchor_.y, p.x - anchor_.x, p.y - anchor_.y});
        FloodInRect(rect_);
    }
    rectDrag_ = false;
    // A plain click keeps the quick-path flood from OnStylusDown.
}

int MagicSelectTool::RefineRadius() const {
    return std::max(1, static_cast<int>(thickness_) / 2);
}

void MagicSelectTool::PaintMaskDisc(const Point& c, int radius, std::uint8_t value) {
    if (mask_.empty() || radius < 0) return;
    soft_.clear();
    const int r2 = radius * radius;
    for (int y = c.y - radius; y <= c.y + radius; ++y)
        for (int x = c.x - radius; x <= c.x + radius; ++x) {
            if (x < 0 || y < 0 || x >= w_ || y >= h_) continue;
            const int dx = x - c.x, dy = y - c.y;
            if (dx * dx + dy * dy > r2) continue;
            mask_[static_cast<std::size_t>(y) * w_ + x] = value;
        }
}

void MagicSelectTool::RefineAdd(const Point& p, int radius) {
    PaintMaskDisc(p, radius, 1);
    Recompute();
    modified_ = count_ > 0;
}

void MagicSelectTool::RefineRemove(const Point& p, int radius) {
    PaintMaskDisc(p, radius, 0);
    Recompute();
    modified_ = count_ > 0;
}

void MagicSelectTool::RefineStroke(const Point& from, const Point& to, int radius, bool add) {
    const int steps = std::max(std::abs(to.x - from.x), std::abs(to.y - from.y));
    for (int i = 0; i <= steps; ++i) {
        const double t = steps == 0 ? 0.0 : static_cast<double>(i) / steps;
        const Point at{static_cast<int>(std::lround(from.x + (to.x - from.x) * t)),
                       static_cast<int>(std::lround(from.y + (to.y - from.y) * t))};
        PaintMaskDisc(at, radius, add ? 1 : 0);
    }
    Recompute();
    modified_ = count_ > 0;
}

void MagicSelectTool::AutofillBackground(Image& img) {
    // Neighbour-average diffusion from the hole boundary inward. This is NOT
    // Paint 3D's content-aware fill: no reference data for that algorithm
    // exists in the repo, so the hole is rebuilt from surrounding pixels.
    if (mask_.empty() || img.width() != w_ || img.height() != h_) return;
    // The selection edge is refined inwards, so a rim of the cut object's own
    // anti-aliased pixels stays outside the mask. Grow the hole by 3 px so the
    // diffusion starts from real background instead of smearing that rim inside.
    constexpr int kGrow = 3;
    std::vector<std::uint8_t> grown(mask_.size(), 0);
    for (int y = 0; y < h_; ++y)
        for (int x = 0; x < w_; ++x) {
            if (!mask_[static_cast<std::size_t>(y) * w_ + x]) continue;
            for (int dy = -kGrow; dy <= kGrow; ++dy)
                for (int dx = -kGrow; dx <= kGrow; ++dx) {
                    const int nx = x + dx, ny = y + dy;
                    if (nx >= 0 && ny >= 0 && nx < w_ && ny < h_)
                        grown[static_cast<std::size_t>(ny) * w_ + nx] = 1;
                }
        }
    FillHoleDiffusion(img, grown, w_, h_);
}

void MagicSelectTool::FeatherCutout(Image& content, int offsetX, int offsetY) {
    if (mask_.empty() || content.width() <= 0 || content.height() <= 0) return;
    // Distance-to-outside for mask pixels: 0 = outside, 1 = edge ring,
    // 2 = next ring. Breadth-first from all outside pixels, capped at 2.
    std::vector<int> dist(static_cast<std::size_t>(w_) * h_, -1);
    std::queue<Point> pending;
    for (int y = 0; y < h_; ++y)
        for (int x = 0; x < w_; ++x)
            if (!mask_[static_cast<std::size_t>(y) * w_ + x]) {
                dist[static_cast<std::size_t>(y) * w_ + x] = 0;
                pending.push(Point{x, y});
            }
    while (!pending.empty()) {
        const Point c = pending.front();
        pending.pop();
        const int d = dist[static_cast<std::size_t>(c.y) * w_ + c.x];
        if (d >= 2) continue;
        const Point nb[4] = {{c.x + 1, c.y}, {c.x - 1, c.y}, {c.x, c.y + 1}, {c.x, c.y - 1}};
        for (const Point& n : nb) {
            if (n.x < 0 || n.y < 0 || n.x >= w_ || n.y >= h_) continue;
            if (dist[static_cast<std::size_t>(n.y) * w_ + n.x] >= 0) continue;
            dist[static_cast<std::size_t>(n.y) * w_ + n.x] = d + 1;
            pending.push(n);
        }
    }
    for (int cy = 0; cy < content.height(); ++cy)
        for (int cx = 0; cx < content.width(); ++cx) {
            const int mx = cx + offsetX, my = cy + offsetY;
            if (mx < 0 || my < 0 || mx >= w_ || my >= h_) continue;
            const int d = dist[static_cast<std::size_t>(my) * w_ + mx];
            if (d < 1 || d > 2) continue;
            const Color col = content.GetPixel(Point{cx, cy});
            if (Alpha(col) == 0) continue;
            const double factor = d == 1 ? 0.5 : 0.8;
            content.SetPixel(Point{cx, cy},
                             WithAlpha(col, static_cast<std::uint8_t>(
                                                std::lround(Alpha(col) * factor))));
        }
}

void MagicSelectTool::Recompute() {
    outlineDirty_ = true;
    int minX = w_, minY = h_, maxX = -1, maxY = -1;
    count_ = 0;
    for (int y = 0; y < h_; ++y)
        for (int x = 0; x < w_; ++x)
            if (mask_[static_cast<std::size_t>(y) * w_ + x]) {
                ++count_;
                minX = std::min(minX, x); maxX = std::max(maxX, x);
                minY = std::min(minY, y); maxY = std::max(maxY, y);
            }
    selection_ = count_ > 0 ? Rect{minX, minY, maxX - minX + 1, maxY - minY + 1} : Rect{};
}

void MagicSelectTool::InvertSelection() {
    if (mask_.empty()) return;
    if (!soft_.empty()) {
        for (std::size_t i = 0; i < soft_.size(); ++i) {
            soft_[i] = static_cast<std::uint8_t>(255 - soft_[i]);
            mask_[i] = soft_[i] ? 1 : 0;
        }
    } else {
        for (auto& m : mask_) m = m ? 0 : 1;
    }
    Recompute();
    modified_ = count_ > 0;
}

void MagicSelectTool::SetMask(int width, int height, std::vector<std::uint8_t> mask) {
    if (width <= 0 || height <= 0 || mask.size() != static_cast<std::size_t>(width) * height) return;
    w_ = width;
    h_ = height;
    mask_ = std::move(mask);
    soft_.clear();
    draggingRect_ = false;
    rectDrag_ = false;
    rect_ = Rect{};
    refining_ = false;
    Recompute();
    modified_ = count_ > 0;
}

void MagicSelectTool::SetSoftMask(int width, int height, const std::vector<std::uint8_t>& coverage,
                                  bool external) {
    if (width <= 0 || height <= 0 || coverage.size() != static_cast<std::size_t>(width) * height) return;
    std::vector<std::uint8_t> hard(coverage.size());
    bool partial = false;
    for (std::size_t i = 0; i < coverage.size(); ++i) {
        hard[i] = coverage[i] ? 1 : 0;
        if (coverage[i] != 0 && coverage[i] != 255) partial = true;
    }
    SetMask(width, height, std::move(hard));
    if (partial) soft_ = coverage;
    external_ = external;
    outlineDirty_ = true;
}

std::vector<std::uint8_t> MagicSelectTool::SoftMask() const {
    if (!soft_.empty()) return soft_;
    std::vector<std::uint8_t> out(mask_.size());
    for (std::size_t i = 0; i < mask_.size(); ++i) out[i] = mask_[i] ? 255 : 0;
    return out;
}

int MagicSelectTool::Coverage(const Point& p) const {
    if (!InSelection(p)) return 0;
    return soft_.empty() ? 255 : soft_[static_cast<std::size_t>(p.y) * w_ + p.x];
}

bool MagicSelectTool::InSelection(const Point& p) const {
    if (p.x < 0 || p.y < 0 || p.x >= w_ || p.y >= h_) return false;
    return mask_[static_cast<std::size_t>(p.y) * w_ + p.x] != 0;
}

const std::vector<Point>& MagicSelectTool::Outline() const {
    if (!outlineDirty_) return outline_;
    outlineDirty_ = false;
    std::vector<Point>& out = outline_;
    out.clear();
    auto sel = [&](int x, int y) {
        if (x < 0 || y < 0 || x >= w_ || y >= h_) return false;
        const std::size_t i = static_cast<std::size_t>(y) * w_ + x;
        return soft_.empty() ? mask_[i] != 0 : soft_[i] >= 128;
    };
    for (int y = selection_.y; y < selection_.y + selection_.h; ++y)
        for (int x = selection_.x; x < selection_.x + selection_.w; ++x)
            if (sel(x, y) && (!sel(x - 1, y) || !sel(x + 1, y) || !sel(x, y - 1) || !sel(x, y + 1)))
                out.push_back(Point{x, y});
    return outline_;
}

void MagicSelectTool::OnCancel() {
    CPaintTool::OnCancel();
    outlineDirty_ = true;
    std::fill(mask_.begin(), mask_.end(), 0);
    soft_.clear();
    external_ = false;
    count_ = 0;
    selection_ = Rect{};
    draggingRect_ = false;
    rectDrag_ = false;
    rect_ = Rect{};
    refining_ = false;
}

void FreeFormSelectionTool::OnCancel() {
    CPaintTool::OnCancel();
    points_.clear();
}

namespace {
void DrawSegmentThick(Image& img, Point a, Point b, Color c, int thickness) {
    const int radius = std::max(0, (thickness - 1) / 2);
    int x0 = a.x, y0 = a.y;
    const int dx = std::abs(b.x - x0), dy = -std::abs(b.y - y0);
    const int sx = x0 < b.x ? 1 : -1, sy = y0 < b.y ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        for (int oy = -radius; oy <= radius; ++oy)
            for (int ox = -radius; ox <= radius; ++ox)
                img.SetPixel(Point{x0 + ox, y0 + oy}, c);
        if (x0 == b.x && y0 == b.y) break;
        const int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}
}  // namespace

void CBezierTool::DrawCurve() {
    const int t = static_cast<int>(std::max(1u, thickness_));
    if (stage_ == 0) {
        DrawSegmentThick(context_.image, p0_, p1_, context_.foreground, t);
        return;
    }
    const int steps = 48;
    Point prev = p0_;
    for (int i = 1; i <= steps; ++i) {
        const double u = static_cast<double>(i) / steps;
        const double v = 1.0 - u;
        const double x = v * v * v * p0_.x + 3 * v * v * u * c1_.x +
                         3 * v * u * u * c2_.x + u * u * u * p1_.x;
        const double y = v * v * v * p0_.y + 3 * v * v * u * c1_.y +
                         3 * v * u * u * c2_.y + u * u * u * p1_.y;
        const Point cur{static_cast<int>(std::lround(x)), static_cast<int>(std::lround(y))};
        DrawSegmentThick(context_.image, prev, cur, context_.foreground, t);
        prev = cur;
    }
}

void CBezierTool::OnStylusDown(const Point& p) {
    if (stage_ == 0) {
        BeginStroke();
        p0_ = p1_ = c1_ = c2_ = p;
    } else if (stage_ == 1) {
        c1_ = c2_ = p;
        RestoreOriginal();
        DrawCurve();
    } else {
        c2_ = p;
        RestoreOriginal();
        DrawCurve();
    }
}

void CBezierTool::OnStylusMove(const Point& p) {
    if (!drawing_) return;
    if (stage_ == 0) { p1_ = p; c1_ = p0_; c2_ = p1_; }
    else if (stage_ == 1) { c1_ = p; c2_ = p; }
    else { c2_ = p; }
    RestoreOriginal();
    DrawCurve();
}

void CBezierTool::OnStylusUp(const Point& p) {
    if (!drawing_) return;
    OnStylusMove(p);
    if (stage_ < 2) {
        ++stage_;
    } else {
        stage_ = 0;
        EndStroke(OperationKind::Stroke);
    }
}

void CBezierTool::OnCancel() {
    stage_ = 0;
    CPaintTool::OnCancel();
}

void CPaintPolygonTool::DrawPolygon(bool close) {
    if (vertices_.empty()) return;
    const int t = static_cast<int>(std::max(1u, thickness_));
    for (std::size_t i = 0; i + 1 < vertices_.size(); ++i)
        DrawSegmentThick(context_.image, vertices_[i], vertices_[i + 1], context_.foreground, t);
    if (close && vertices_.size() >= 2)
        DrawSegmentThick(context_.image, vertices_.back(), vertices_.front(), context_.foreground, t);
    else if (!close)
        DrawSegmentThick(context_.image, vertices_.back(), previewEnd_, context_.foreground, t);
}

void CPaintPolygonTool::CommitPolygon() {
    RestoreOriginal();
    DrawPolygon(true);
    vertices_.clear();
    EndStroke(OperationKind::Stroke);
}

void CPaintPolygonTool::OnStylusDown(const Point& p) {
    if (vertices_.empty()) {
        BeginStroke();
        vertices_.push_back(p);
        previewEnd_ = p;
        return;
    }
    if (vertices_.size() >= 3 &&
        std::abs(p.x - vertices_.front().x) <= 5 &&
        std::abs(p.y - vertices_.front().y) <= 5) {
        CommitPolygon();
        return;
    }
    vertices_.push_back(p);
    previewEnd_ = p;
    RestoreOriginal();
    DrawPolygon(false);
}

void CPaintPolygonTool::OnStylusMove(const Point& p) {
    if (!drawing_ || vertices_.empty()) return;
    previewEnd_ = p;
    RestoreOriginal();
    DrawPolygon(false);
}

void CPaintPolygonTool::OnStylusUp(const Point& p) {
    if (!drawing_ || vertices_.empty()) return;
    if (vertices_.size() == 1 && (p.x != vertices_[0].x || p.y != vertices_[0].y))
        vertices_.push_back(p);
    previewEnd_ = p;
    RestoreOriginal();
    DrawPolygon(false);
}

void CPaintPolygonTool::OnKeyDown(unsigned virtualKey) {
    if (drawing_ && vertices_.size() >= 3 && virtualKey == 13)  // VK_RETURN
        CommitPolygon();
}

void CPaintPolygonTool::OnCancel() {
    vertices_.clear();
    CPaintTool::OnCancel();
}

void ZoomTool::OnStylusDown(const Point&) {
    zoom_ = zoom_ >= 8 ? 1 : zoom_ * 2;
    modified_ = true;
}

void TextTool::OnStylusDown(const Point& p) {
    // GAP: glyph layout happens in the Win32 stage (DirectWrite); the headless
    // model records the text frame rect only.
    selection_ = Rect{p.x, p.y, 40, 20};
    modified_ = true;
}

std::unique_ptr<CPaintTool> CreateAutoShapeTool(ToolContext& context, ShapeKind shape, bool filled) {
    auto tool = std::make_unique<CRectTool>(context, PaintToolKind::AutoShape, filled);
    tool->SetShape(shape);
    return tool;
}

bool PointInPolygon(const Point& p, const std::vector<Point>& polygon) {
    if (polygon.size() < 3) return false;
    bool inside = false;
    for (std::size_t i = 0, j = polygon.size() - 1; i < polygon.size(); j = i++) {
        const Point& a = polygon[i];
        const Point& b = polygon[j];
        if ((a.y > p.y) != (b.y > p.y)) {
            const double xAtY = static_cast<double>(b.x - a.x) *
                                    static_cast<double>(p.y - a.y) /
                                    static_cast<double>(b.y - a.y) +
                                static_cast<double>(a.x);
            if (static_cast<double>(p.x) < xAtY) inside = !inside;
        }
    }
    return inside;
}

std::unique_ptr<CPaintTool> CreatePaintTool(ToolContext& context, PaintToolKind kind, bool filled) {
    switch (kind) {
        case PaintToolKind::Pencil:
            return std::make_unique<CStrokeTool>(context, kind, false);
        case PaintToolKind::Brush:
            return std::make_unique<CStrokeTool>(context, kind, false, false, false);
        case PaintToolKind::Airbrush:
            return std::make_unique<CStrokeTool>(context, kind, false, false, true);
        case PaintToolKind::Calligraphic:
        case PaintToolKind::CalligraphyBrush:
            return std::make_unique<CStrokeTool>(context, kind, false, true, false);
        case PaintToolKind::OilBrush:
        case PaintToolKind::Watercolor:
        case PaintToolKind::NaturalPencil:
            return std::make_unique<CStrokeTool>(context, kind, false, false, false);
        case PaintToolKind::SprayCan:
            return std::make_unique<CStrokeTool>(context, kind, false, false, false);
        case PaintToolKind::PixelPen:
        case PaintToolKind::Marker:
        case PaintToolKind::Crayon:
            return std::make_unique<CStrokeTool>(context, kind, false, true, false);
        case PaintToolKind::PictureStamp:
        case PaintToolKind::TextureBrush:
            return std::make_unique<StampTool>(context, kind);
        case PaintToolKind::Eraser:
            return std::make_unique<CStrokeTool>(context, kind, true, true, false);
        case PaintToolKind::CloneStamp:
        case PaintToolKind::SpotHeal:
        case PaintToolKind::RedEye:
        case PaintToolKind::BlurBrush:
        case PaintToolKind::SharpenBrush:
        case PaintToolKind::LightenBrush:
        case PaintToolKind::DarkenBrush:
            return std::make_unique<RetouchTool>(context, kind);
        case PaintToolKind::GradientLinear:
        case PaintToolKind::GradientRadial:
        case PaintToolKind::GradientReflected:
            return std::make_unique<GradientTool>(context, kind);
        case PaintToolKind::FloodFill:
            return std::make_unique<FloodTool>(context);
        case PaintToolKind::PickColor:
            return std::make_unique<PickColorTool>(context);
        case PaintToolKind::Line:
            return std::make_unique<CLineTool>(context);
        case PaintToolKind::Curve:
            return std::make_unique<CBezierTool>(context);
        case PaintToolKind::Polygon:
            return std::make_unique<CPaintPolygonTool>(context, filled);
        case PaintToolKind::Rectangle:
            return std::make_unique<CRectTool>(context, kind, filled, ShapeKind::Rectangle);
        case PaintToolKind::RoundedRectangle:
            return std::make_unique<CRectTool>(context, kind, filled, ShapeKind::RoundedRectangle);
        case PaintToolKind::AutoShape:
            return std::make_unique<CRectTool>(context, kind, filled);
        case PaintToolKind::Ellipse:
            return std::make_unique<CRectTool>(context, kind, filled, ShapeKind::Ellipse);
        case PaintToolKind::Selection:
            return std::make_unique<SelectionTool>(context);
        case PaintToolKind::FreeFormSelection:
            return std::make_unique<FreeFormSelectionTool>(context);
        case PaintToolKind::MagicSelect:
            return std::make_unique<MagicSelectTool>(context);
        case PaintToolKind::Zoom:
            return std::make_unique<ZoomTool>(context);
        case PaintToolKind::Text:
            return std::make_unique<TextTool>(context);
        case PaintToolKind::Inactive:
        default:
            return nullptr;
    }
}

const char* ToolName(PaintToolKind kind) {
    switch (kind) {
        case PaintToolKind::Pencil: return "Pencil";
        case PaintToolKind::Brush: return "Brush";
        case PaintToolKind::Airbrush: return "Airbrush";
        case PaintToolKind::Calligraphic: return "Calligraphy pen";
        case PaintToolKind::CalligraphyBrush: return "Calligraphy brush";
        case PaintToolKind::OilBrush: return "Oil brush";
        case PaintToolKind::Watercolor: return "Watercolor";
        case PaintToolKind::Marker: return "Marker";
        case PaintToolKind::Crayon: return "Crayon";
        case PaintToolKind::NaturalPencil: return "Natural pencil";
        case PaintToolKind::SprayCan: return "Spray can";
        case PaintToolKind::PixelPen: return "Pixel pen";
        case PaintToolKind::PictureStamp: return "Picture stamp";
        case PaintToolKind::TextureBrush: return "Texture brush";
        case PaintToolKind::Eraser: return "Eraser";
        case PaintToolKind::CloneStamp: return "Clone stamp";
        case PaintToolKind::SpotHeal: return "Spot heal";
        case PaintToolKind::RedEye: return "Red-eye";
        case PaintToolKind::BlurBrush: return "Blur brush";
        case PaintToolKind::SharpenBrush: return "Sharpen brush";
        case PaintToolKind::LightenBrush: return "Lighten brush";
        case PaintToolKind::DarkenBrush: return "Darken brush";
        case PaintToolKind::GradientLinear: return "Linear gradient";
        case PaintToolKind::GradientRadial: return "Radial gradient";
        case PaintToolKind::GradientReflected: return "Reflected gradient";
        case PaintToolKind::FloodFill: return "Fill with color";
        case PaintToolKind::PickColor: return "Color picker";
        case PaintToolKind::Line: return "Line";
        case PaintToolKind::Curve: return "Curve";
        case PaintToolKind::Polygon: return "Polygon";
        case PaintToolKind::Rectangle: return "Rectangle";
        case PaintToolKind::Ellipse: return "Oval";
        case PaintToolKind::RoundedRectangle: return "Rounded rectangle";
        case PaintToolKind::AutoShape: return "Auto shape";
        case PaintToolKind::Text: return "Text";
        case PaintToolKind::Selection: return "Select";
        case PaintToolKind::FreeFormSelection: return "Free-form select";
        case PaintToolKind::MagicSelect: return "Magic select";
        case PaintToolKind::Zoom: return "Magnifier";
        case PaintToolKind::Inactive: return "Inactive";
        default: return "Unknown";
    }
}

}  // namespace pr
