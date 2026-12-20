#include "canvas_scene.hpp"

#include "canvas_mesh.hpp"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementUtilities.h>
#include <RmlUi/Core/Log.h>
#include <RmlUi/Core/RenderManager.h>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <utility>

namespace rmlui_visual {

namespace {

using Premultiplied = Rml::ColourbPremultiplied;
using Vec = Rml::Vector2f;
// A color to draw with, or none.
using Paint = std::optional<Premultiplied>;

// Past 2^52 device pixels from 0 a double no longer holds whole pixels, so a view there draws nothing.
inline constexpr double max_device_px = 4503599627370496.0;

bool finite(CanvasPoint p) { return std::isfinite(p.x) && std::isfinite(p.y); }

bool point_count_fits(const CanvasItem& item) {
    const auto n = item.points.size();
    switch (item.shape) {
    case CanvasShape::Rect:
    case CanvasShape::RoundedRect:
    case CanvasShape::Text: return n == 2;
    case CanvasShape::Polyline: return n >= 2;
    case CanvasShape::Bezier: return n == 4;
    case CanvasShape::Marker: return n == 1;
    case CanvasShape::Polygon: return n >= 3;
    }
    return false;
}

void validate(const CanvasItem& item) {
    if (!point_count_fits(item)) throw std::invalid_argument("Wrong point count for canvas item: " + item.id);
    for (const auto& point : item.points)
        if (!finite(point)) throw std::invalid_argument("Non-finite value in canvas item: " + item.id);
    for (const auto& ring : item.holes) {
        if (item.shape != CanvasShape::Polygon || ring.size() < 3)
            throw std::invalid_argument("Invalid hole for canvas item: " + item.id);
        for (const auto point : ring)
            if (!finite(point)) throw std::invalid_argument("Non-finite value in canvas item: " + item.id);
    }
    for (const float size :
             {item.style.stroke_dp, item.style.dash_dp, item.style.gap_dp, item.radius_dp, item.size_dp,
                 item.text_inset_dp}) {
        if (!std::isfinite(size)) throw std::invalid_argument("Non-finite value in canvas item: " + item.id);
        if (size < 0) throw std::invalid_argument("Negative size in canvas item: " + item.id);
    }
}

ContentRect item_bounds(const CanvasItem& item) {
    constexpr double inf = std::numeric_limits<double>::infinity();
    ContentRect bounds{inf, inf, -inf, -inf};
    for (const auto& point : item.points) {
        bounds.left = std::min(bounds.left, point.x);
        bounds.top = std::min(bounds.top, point.y);
        bounds.right = std::max(bounds.right, point.x);
        bounds.bottom = std::max(bounds.bottom, point.y);
    }
    return bounds;
}

double item_extent_dp(const CanvasItem& item) {
    switch (item.shape) {
    case CanvasShape::Marker: return item.size_dp / 2.0;
    // A miter reaches four half widths.
    case CanvasShape::Polyline:
    case CanvasShape::Polygon:
    case CanvasShape::Bezier: return 2.0 * item.style.stroke_dp;
    default: return 0;
    }
}

bool meets(const ContentRect& a, const ContentRect& b) {
    return a.left <= b.right && b.left <= a.right && a.top <= b.bottom && b.top <= a.bottom;
}

// The cell of v in a span split into g cells, clamped to the span.
int cell(double v, double low, double high, int g) {
    const double span = high - low;
    if (!(span > 0) || !std::isfinite(span)) return 0;
    const double at = std::floor((v - low) / span * g);
    if (!(at >= 0)) return 0;
    return at > g - 1 ? g - 1 : static_cast<int>(at);
}

Paint paint(Premultiplied color) {
    if (color.alpha == 0) return {};
    return color;
}

Paint literal_color(const Color& color) {
    const auto alpha = color[3];
    const auto channel = [alpha](std::uint8_t value) {
        return static_cast<Rml::byte>((int(value) * alpha + 127) / 255);
    };
    return paint({channel(color[0]), channel(color[1]), channel(color[2]), alpha});
}

Polygon2D polygon(const CanvasItem& item) {
    const auto convert = [](const std::vector<CanvasPoint>& ring) {
        std::vector<Point2D> out;
        out.reserve(ring.size());
        for (const auto p : ring) out.push_back({p.x, p.y});
        return out;
    };
    Polygon2D result{convert(item.points), {}};
    for (const auto& ring : item.holes) result.holes.push_back(convert(ring));
    return result;
}

// Keeps a coordinate within the tile grown by pad, so a shape far larger than the tile keeps float precision. The
// parts that move lie outside the tile's scissor.
float near_tile(double v, double pad) { return static_cast<float>(std::clamp(v, -pad, canvas_tile_px + pad)); }

// The part of the segment from a to b inside the square [low, high]², as parameters along it.
bool clip_segment(CanvasPoint a, CanvasPoint b, double low, double high, double& t0, double& t1) {
    t0 = 0;
    t1 = 1;
    const double start[] = {a.x, a.y}, delta[] = {b.x - a.x, b.y - a.y};
    for (int axis = 0; axis < 2; ++axis) {
        if (!std::isfinite(delta[axis])) return false;
        for (const auto& [p, q] : {std::pair<double, double>{-delta[axis], start[axis] - low},
                 {delta[axis], high - start[axis]}}) {
            if (p == 0) {
                if (q < 0) return false;
                continue;
            }
            const double t = q / p;
            if (p < 0) t0 = std::max(t0, t);
            else t1 = std::min(t1, t);
            if (t0 > t1) return false;
        }
    }
    return true;
}

// A stroke along points in tile pixels, cut to the tile grown by its miter, so far points keep float precision.
void add_clipped_polyline(Rml::Mesh& mesh, const std::vector<CanvasPoint>& points, double width, Premultiplied color) {
    const double pad = 2 * width + 8, low = -pad, high = canvas_tile_px + pad;
    std::vector<Vec> run;
    const auto flush = [&] {
        if (run.size() >= 2) add_feathered_polyline(mesh, run, static_cast<float>(width), color);
        run.clear();
    };
    const auto at = [](CanvasPoint a, CanvasPoint b, double t) {
        return Vec{static_cast<float>(a.x + (b.x - a.x) * t), static_cast<float>(a.y + (b.y - a.y) * t)};
    };
    for (std::size_t k = 0; k + 1 < points.size(); ++k) {
        const auto& a = points[k];
        const auto& b = points[k + 1];
        double t0 = 0, t1 = 1;
        if (!finite(a) || !finite(b) || !clip_segment(a, b, low, high, t0, t1)) {
            flush();
            continue;
        }
        if (run.empty() || t0 > 0) {
            flush();
            run.push_back(at(a, b, t0));
        }
        run.push_back(at(a, b, t1));
        if (t1 < 1) flush();
    }
    flush();
}

// Half pixels round toward the next column or row, including half a pixel before a tile boundary.
double snap_pixel(double v) { return v < 0 ? std::floor(v + 0.5) : std::round(v); }

PixelBox snapped_box(PixelBox box, bool has_width, bool has_height) {
    box = {snap_pixel(box.left), snap_pixel(box.top), snap_pixel(box.right), snap_pixel(box.bottom)};
    if (box.right == box.left && has_width) box.right = box.left + 1;
    if (box.bottom == box.top && has_height) box.bottom = box.top + 1;
    return box;
}

void add_snapped_box(Rml::Mesh& mesh, const PixelBox& box, double stroke_px, Paint fill, Paint stroke) {
    const double width = std::max(1.0, std::round(stroke_px)), pad = width + 4;
    const auto rect = Rml::Rectanglef::FromCorners({near_tile(box.left, pad), near_tile(box.top, pad)},
        {near_tile(box.right, pad), near_tile(box.bottom, pad)});
    if (fill) add_snapped_rect(mesh, rect, *fill);
    if (stroke && stroke_px > 0) add_snapped_rect_stroke(mesh, rect, static_cast<float>(width), *stroke);
}

struct RectPixels {
    PixelBox box;
    double radius = 0;
    bool feathered = false;
};

RectPixels rect_pixels(const TileSpace& space, const CanvasItem& item) {
    const auto& a = item.points[0];
    const auto& b = item.points[1];
    PixelBox box{std::min(a.x, b.x) * space.sx, std::min(a.y, b.y) * space.sy, std::max(a.x, b.x) * space.sx,
        std::max(a.y, b.y) * space.sy};
    // A hairline's distinct content edges can project to the same double. Snap in scene pixels so drawing, picking
    // and bounds agree even when they use different tile origins.
    if (item.pixel_snap) box = snapped_box(box, a.x != b.x, a.y != b.y);
    RectPixels out;
    if (item.shape == CanvasShape::RoundedRect) {
        const double smaller = std::min(box.right - box.left, box.bottom - box.top);
        out.radius = std::min(item.radius_dp * space.ratio, smaller / 2);
        // Feathering insets the outline by half the feather, so the inradius must reach it. The corners' chords lie
        // inside their circle by cos(pi / (4 * segments)). A thinner rectangle draws as a snapped Rect.
        const double pi = 3.14159265358979323846;
        const double reach = out.radius > 0 ? std::cos(pi / (4 * rounded_corner_segments(out.radius))) : 1;
        out.feathered = smaller * reach >= 2 * feather_half_width;
    }
    if (!out.feathered && !item.pixel_snap) box = snapped_box(box, a.x != b.x, a.y != b.y);
    out.box = {box.left - space.ox, box.top - space.oy, box.right - space.ox, box.bottom - space.oy};
    return out;
}

void add_rect(Rml::Mesh& mesh, const RectPixels& shape, bool pixel_snap, double width, Paint fill, Paint stroke) {
    if (!shape.feathered) {
        add_snapped_box(mesh, shape.box, width, fill, stroke);
        return;
    }
    const auto& box = shape.box;
    // Corners within reach of the tile keep their radius after the clamp.
    const double pad = 3 * std::min(shape.radius, 1e6) + std::min(width, 1e6) + 4;
    const auto rect = Rml::Rectanglef::FromCorners({near_tile(box.left, pad), near_tile(box.top, pad)},
        {near_tile(box.right, pad), near_tile(box.bottom, pad)});
    if (!(rect.Width() > 0) || !(rect.Height() > 0)) return;
    const float r = std::min({static_cast<float>(shape.radius), rect.Width() / 2, rect.Height() / 2});
    // Bound the corner work in device pixels; keep subpixel curves and large arcs on the continuous mesh.
    constexpr int max_corner_px = 8;
    if (pixel_snap && r >= 1 && r <= max_corner_px && width <= max_corner_px) {
        add_snapped_rounded_rect(mesh, rect, static_cast<int>(std::round(r)), static_cast<int>(std::round(width)),
            fill.value_or(Premultiplied(0, 0)), stroke.value_or(Premultiplied(0, 0)));
        return;
    }
    const auto outline = rounded_rect_outline(rect, r);
    if (fill) add_feathered_fill(mesh, outline, *fill);
    if (!stroke || !(width > 0)) return;
    const float half = static_cast<float>(width / 2);
    if (2 * half >= rect.Width() || 2 * half >= rect.Height()) add_feathered_fill(mesh, outline, *stroke);
    else add_feathered_polyline(mesh, rounded_rect_outline(rect.Extend(-half), std::max(0.f, r - half)),
        static_cast<float>(width), *stroke, true);
}

// A Marker's diamond in tile pixels, or, under the feather's size, a snapped square of one pixel. The diamond's
// inradius is half its width over the square root of 2, and a square of side twice the inradius has the diamond's
// area; under the feather's half width that square is under a pixel, the area of a diamond at the threshold.
struct MarkerPixels {
    CanvasPoint centre;
    double half = 0, inradius = 0;
    // Whether the marker draws at all.
    bool drawn = false;
    bool snapped = false;
    PixelBox box;
};

MarkerPixels marker_pixels(const TileSpace& space, const CanvasItem& item) {
    MarkerPixels out;
    const auto& p = item.points[0];
    out.centre = item.pixel_snap ? CanvasPoint{snap_pixel(p.x * space.sx) - space.ox,
        snap_pixel(p.y * space.sy) - space.oy} : space.px(p);
    out.half = std::min(item.size_dp * space.ratio / 2, 1e6);
    if (!finite(out.centre) || !(out.half > 0)) return out;
    out.drawn = true;
    out.inradius = out.half / std::sqrt(2.0);
    if (out.inradius < feather_half_width) {
        out.snapped = true;
        out.box = snapped_box({out.centre.x - out.inradius, out.centre.y - out.inradius,
            out.centre.x + out.inradius, out.centre.y + out.inradius}, true, true);
    }
    return out;
}

void add_marker(Rml::Mesh& mesh, const MarkerPixels& marker, bool pixel_snap, double width, Paint fill, Paint stroke) {
    if (!marker.drawn) return;
    const auto& centre = marker.centre;
    if (marker.snapped) {
        add_snapped_box(mesh, marker.box, width, fill, stroke);
        return;
    }
    const double half = marker.half;
    const float x = near_tile(centre.x, half + 4), y = near_tile(centre.y, half + 4);
    // Pixel runs grow with the perimeter. Cover small markers through high DPI, not arbitrarily large diamonds.
    constexpr int max_stepped_half_px = 20;
    if (pixel_snap && half <= max_stepped_half_px) {
        add_snapped_diamond(mesh, {x, y}, half, width, fill.value_or(Premultiplied(0, 0)),
            stroke.value_or(Premultiplied(0, 0)));
        return;
    }
    const float h = static_cast<float>(half);
    const std::vector<Vec> diamond{{x, y - h}, {x + h, y}, {x, y + h}, {x - h, y}};
    if (fill) add_feathered_fill(mesh, diamond, *fill);
    if (!stroke || !(width > 0)) return;
    if (width / 2 >= marker.inradius) add_feathered_fill(mesh, diamond, *stroke);
    else add_feathered_polyline(mesh, offset_outline(diamond, static_cast<float>(-width / 2)),
        static_cast<float>(width), *stroke, true);
}

using TextMeshes = std::vector<std::pair<Rml::Texture, Rml::Mesh>>;

PixelBox text_box(const TileSpace& space, const CanvasItem& item) {
    if (item.pixel_snap) return rect_pixels(space, item).box;
    const auto a = space.px(item.points[0]), b = space.px(item.points[1]);
    return {std::round(std::min(a.x, b.x)), std::min(a.y, b.y), std::max(a.x, b.x), std::max(a.y, b.y)};
}

// One line elided to the rectangle's width and centred on its height, with its left edge and baseline on whole tile
// pixels. A run whose glyphs cannot reach the tile is not generated and looks up no size. False when the family has
// no face.
bool add_text(CanvasText& text, Rml::RenderManager& manager, const TileSpace& space, const CanvasItem& item,
        Premultiplied color, TextMeshes& out, std::vector<std::pair<int, int>>& uses, CanvasStats& stats) {
    auto [left, top, right, bottom] = text_box(space, item);
    if (item.text_inset_dp > 0) {
        const double inset = snap_pixel(item.text_inset_dp * space.ratio);
        left += inset;
        right -= inset;
        if (left >= right) return true;
    }
    // A line's glyphs stay within a font size of the rectangle's middle, and within a quarter of one past the pen's
    // start and end.
    double em = std::clamp(static_cast<double>(item.size_dp) * space.ratio, static_cast<double>(canvas_min_text_px),
        static_cast<double>(canvas_max_text_px));
    if (text.full()) em = std::max(em, static_cast<double>(text.largest_px()));
    const double reach_x = em / 4 + canvas_fixed_extent_px, reach_y = em + canvas_fixed_extent_px;
    const double middle = (top + bottom) / 2;
    if (left > canvas_tile_px + reach_x || right < -reach_x || middle > canvas_tile_px + reach_y || middle < -reach_y)
        return true;
    const auto* size = text.size(item.size_dp, static_cast<float>(space.ratio), stats, item.text_bold);
    if (!size) return false;
    const double baseline = std::round(top + (bottom - top - size->line_height) / 2 + size->ascent);
    const auto line = text.elide(*size, item.text, static_cast<float>(std::min(right - left, max_device_px)));
    if (line.empty()) return true;
    const float run_w = text.width(*size, line);
    double pen_x = left;
    if (item.text_align == CanvasTextAlign::Center) {
        pen_x = std::round(left + std::max(0.0, (right - left) - static_cast<double>(run_w)) * 0.5);
    } else if (item.text_align == CanvasTextAlign::Right) {
        pen_x = std::round(std::max(left, right - static_cast<double>(run_w)));
    }
    if (pen_x + run_w < -reach_x || pen_x > canvas_tile_px + reach_x) return true;
    text.generate(manager, *size, line, {static_cast<float>(pen_x), static_cast<float>(baseline)}, color, out, stats);
    const std::pair<int, int> use{size->key, text.version(size->key)};
    if (std::find(uses.begin(), uses.end(), use) == uses.end()) uses.push_back(use);
    return true;
}

// A line's points in tile pixels, a curve flattened as drawn.
std::vector<CanvasPoint> line_pixels(const TileSpace& space, const CanvasItem& item) {
    std::vector<CanvasPoint> points{space.px(item.points[0])};
    if (item.shape == CanvasShape::Bezier)
        flatten_bezier(points[0], space.px(item.points[1]), space.px(item.points[2]), space.px(item.points[3]), points);
    else for (std::size_t k = 1; k < item.points.size(); ++k) points.push_back(space.px(item.points[k]));
    return points;
}

void add_line(Rml::Mesh& mesh, const TileSpace& space, const CanvasItem& item, Paint stroke) {
    const double width = item.style.stroke_dp * space.ratio;
    if (!stroke || !(width > 0)) return;
    const auto points = line_pixels(space, item);
    const double clipped_width = std::min(width, 1e6);
    if (!(item.style.dash_dp > 0) || !(item.style.gap_dp > 0) || points.size() < 2) {
        add_clipped_polyline(mesh, points, clipped_width, *stroke);
        return;
    }
    const double dash_px = std::max(1.0, item.style.dash_dp * space.ratio);
    const double gap_px = std::max(1.0, item.style.gap_dp * space.ratio);
    bool drawing = true;
    double remaining = dash_px;
    std::vector<CanvasPoint> current{points.front()};
    for (std::size_t k = 1; k < points.size(); ++k) {
        CanvasPoint a = points[k - 1];
        const CanvasPoint b = points[k];
        const double dx = b.x - a.x;
        const double dy = b.y - a.y;
        double seg_len = std::hypot(dx, dy);
        if (seg_len <= 1e-6) continue;
        while (seg_len > remaining) {
            const double t = remaining / seg_len;
            const CanvasPoint split{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
            if (drawing) {
                current.push_back(split);
                if (current.size() >= 2) add_clipped_polyline(mesh, current, clipped_width, *stroke);
                current.clear();
            } else {
                current.clear();
                current.push_back(split);
            }
            a = split;
            seg_len -= remaining;
            drawing = !drawing;
            remaining = drawing ? dash_px : gap_px;
        }
        if (drawing) current.push_back(b);
        remaining -= seg_len;
    }
    if (drawing && current.size() >= 2) add_clipped_polyline(mesh, current, clipped_width, *stroke);
}

bool inside(const PixelBox& box, CanvasPoint q) {
    return q.x >= box.left && q.x < box.right && q.y >= box.top && q.y < box.bottom;
}

double box_distance(const PixelBox& box, CanvasPoint q) {
    const double dx = std::max({box.left - q.x, 0.0, q.x - box.right});
    const double dy = std::max({box.top - q.y, 0.0, q.y - box.bottom});
    return std::hypot(dx, dy);
}

double segment_distance(CanvasPoint q, CanvasPoint a, CanvasPoint b) {
    const double dx = b.x - a.x, dy = b.y - a.y, length = dx * dx + dy * dy;
    const double t = length > 0 ? std::clamp(((q.x - a.x) * dx + (q.y - a.y) * dy) / length, 0.0, 1.0) : 0;
    return std::hypot(q.x - (a.x + dx * t), q.y - (a.y + dy * t));
}

}

std::optional<CanvasPlacement> canvas_placement(Rml::Element& element, const CanvasView& view) {
    auto* context = element.GetContext();
    if (!context) return {};
    const auto size = element.GetBox().GetSize(Rml::BoxArea::Content);
    if (!(size.x > 0) || !(size.y > 0)) return {};
    CanvasPlacement out;
    out.ratio = context->GetDensityIndependentPixelRatio();
    out.sx = view.scale_x * out.ratio;
    out.sy = view.scale_y * out.ratio;
    const double left = view.origin.x * out.sx, top = view.origin.y * out.sy;
    const double margin = canvas_cull_margin * out.ratio;
    if (!(std::abs(left) + size.x + margin < max_device_px) || !(std::abs(top) + size.y + margin < max_device_px))
        return {};
    // The element's own clip, which holds its ancestors' clips, narrowed to the content box, where view coordinates
    // start. It is the scissor RmlUi sets for the element when it draws.
    out.offset = element.GetAbsoluteOffset(Rml::BoxArea::Content);
    out.clip = Rml::Rectanglei::FromCorners(
        {static_cast<int>(std::round(out.offset.x)), static_cast<int>(std::round(out.offset.y))},
        {static_cast<int>(std::round(out.offset.x + size.x)), static_cast<int>(std::round(out.offset.y + size.y))});
    Rml::Rectanglei ancestors;
    if (Rml::ElementUtilities::GetClippingRegion(&element, ancestors, nullptr, true))
        out.clip = out.clip.Intersect(ancestors);
    // Every tile moves by the same whole-pixel translation, rounded once, so neighboring tiles meet exactly.
    out.base_x = std::round(out.offset.x - left);
    out.base_y = std::round(out.offset.y - top);
    return out;
}

TileSpace tile_at(const CanvasPlacement& placement, CanvasPoint scene) {
    const double i = std::floor(scene.x / canvas_tile_px), j = std::floor(scene.y / canvas_tile_px);
    return {placement.sx, placement.sy, i * canvas_tile_px, j * canvas_tile_px, placement.ratio};
}

bool hits_item(const TileSpace& space, const CanvasItem& item, CanvasPoint q, double slop_px) {
    switch (item.shape) {
    case CanvasShape::Polygon:
        return point_in_polygon2d({(q.x + space.ox) / space.sx, (q.y + space.oy) / space.sy}, polygon(item));
    case CanvasShape::Rect:
    case CanvasShape::Text:
    case CanvasShape::RoundedRect: {
        const auto shape = rect_pixels(space, item);
        const auto& box = shape.box;
        if (!inside(box, q)) return false;
        if (!shape.feathered || !(shape.radius > 0)) return true;
        const double r = shape.radius;
        const double cx = std::max(box.left + r, std::min(q.x, box.right - r));
        const double cy = std::max(box.top + r, std::min(q.y, box.bottom - r));
        return std::hypot(q.x - cx, q.y - cy) <= r;
    }
    case CanvasShape::Marker: {
        const auto marker = marker_pixels(space, item);
        const auto& c = marker.centre;
        if (!marker.drawn) return std::hypot(q.x - c.x, q.y - c.y) <= slop_px;
        if (marker.snapped) return inside(marker.box, q) || box_distance(marker.box, q) <= slop_px;
        const double dx = std::abs(q.x - c.x), dy = std::abs(q.y - c.y), h = marker.half;
        // Outside the diamond the nearest point lies on the edge of the point's quadrant.
        return dx + dy <= h || segment_distance({dx, dy}, {h, 0}, {0, h}) <= slop_px;
    }
    case CanvasShape::Polyline:
    case CanvasShape::Bezier: {
        const auto points = line_pixels(space, item);
        const double reach = item.style.stroke_dp * space.ratio / 2 + slop_px;
        for (std::size_t k = 0; k + 1 < points.size(); ++k)
            if (segment_distance(q, points[k], points[k + 1]) <= reach) return true;
        return false;
    }
    }
    return false;
}

PixelBox CanvasScene::item_box(const CanvasPlacement& placement, const CanvasItem& item) const {
    const auto bounds = item_bounds(item);
    const double reach = item_extent_dp(item) * placement.ratio + canvas_fixed_extent_px;
    const auto space = tile_at(placement, {bounds.left * placement.sx - reach, bounds.top * placement.sy - reach});
    const auto box = item_pixel_box(space, item);
    const double x = space.ox + placement.base_x, y = space.oy + placement.base_y;
    return {box.left + x, box.top + y, box.right + x, box.bottom + y};
}

PixelBox item_pixel_box(const TileSpace& space, const CanvasItem& item) {
    switch (item.shape) {
    case CanvasShape::Polygon: {
        const auto bounds = item_bounds(item);
        const auto min = space.px({bounds.left, bounds.top}), max = space.px({bounds.right, bounds.bottom});
        const double half = item.style.stroke_dp * space.ratio * 0.5;
        return {min.x - half, min.y - half, max.x + half, max.y + half};
    }
    case CanvasShape::Rect:
    case CanvasShape::Text:
    case CanvasShape::RoundedRect: return rect_pixels(space, item).box;
    case CanvasShape::Marker: {
        const auto marker = marker_pixels(space, item);
        if (marker.snapped) return marker.box;
        const auto& c = marker.centre;
        const double h = marker.drawn ? marker.half : 0;
        return {c.x - h, c.y - h, c.x + h, c.y + h};
    }
    case CanvasShape::Polyline:
    case CanvasShape::Bezier: {
        constexpr double inf = std::numeric_limits<double>::infinity();
        const double half = item.style.stroke_dp * space.ratio / 2;
        PixelBox box{inf, inf, -inf, -inf};
        for (const auto& p : line_pixels(space, item))
            box = {std::min(box.left, p.x - half), std::min(box.top, p.y - half), std::max(box.right, p.x + half),
                std::max(box.bottom, p.y + half)};
        return box;
    }
    }
    return {};
}

void LayerIndex::build(const std::vector<CanvasItem>& items) {
    constexpr double inf = std::numeric_limits<double>::infinity();
    const auto n = items.size();
    bounds.clear();
    bounds.reserve(n);
    extent = {inf, inf, -inf, -inf};
    for (const auto& item : items) {
        const auto& b = bounds.emplace_back(item_bounds(item));
        extent = {std::min(extent.left, b.left), std::min(extent.top, b.top), std::max(extent.right, b.right),
            std::max(extent.bottom, b.bottom)};
    }
    g = std::clamp(static_cast<int>(std::sqrt(n / 4.0)), 1, 256);
    buckets.assign(static_cast<std::size_t>(g) * g, {});
    large.clear();
    stamps.assign(n, 0);
    stamp = 0;
    for (std::size_t k = 0; k < n; ++k) {
        const auto& b = bounds[k];
        const int c0 = cell(b.left, extent.left, extent.right, g), c1 = cell(b.right, extent.left, extent.right, g);
        const int r0 = cell(b.top, extent.top, extent.bottom, g), r1 = cell(b.bottom, extent.top, extent.bottom, g);
        const auto id = static_cast<std::uint32_t>(k);
        if (static_cast<std::size_t>(c1 - c0 + 1) * static_cast<std::size_t>(r1 - r0 + 1) > large_item_buckets) {
            large.push_back(id);
            continue;
        }
        for (int r = r0; r <= r1; ++r)
            for (int c = c0; c <= c1; ++c) buckets[static_cast<std::size_t>(r) * g + c].push_back(id);
    }
}

void LayerIndex::query(const ContentRect& r, std::vector<std::size_t>& out) const {
    out.clear();
    if (bounds.empty() || !meets(r, extent)) return;
    if (++stamp == 0) {
        std::fill(stamps.begin(), stamps.end(), 0);
        stamp = 1;
    }
    const auto visit = [&](std::uint32_t k) {
        if (stamps[k] == stamp) return;
        stamps[k] = stamp;
        ++canvas_index_visits;
        if (meets(bounds[k], r)) out.push_back(k);
    };
    const int c0 = cell(r.left, extent.left, extent.right, g), c1 = cell(r.right, extent.left, extent.right, g);
    const int r0 = cell(r.top, extent.top, extent.bottom, g), r1 = cell(r.bottom, extent.top, extent.bottom, g);
    for (int row = r0; row <= r1; ++row)
        for (int c = c0; c <= c1; ++c)
            for (const auto k : buckets[static_cast<std::size_t>(row) * g + c]) visit(k);
    for (const auto k : large) visit(k);
    std::sort(out.begin(), out.end());
}

void CanvasScene::set_layer(std::string_view name, int order, CanvasLayer items) {
    if (name.empty()) throw std::invalid_argument("Empty canvas layer name");
    if (!items) throw std::invalid_argument("Null canvas layer: " + std::string(name));
    const auto existing = layers_.find(name);
    if (existing != layers_.end() && existing->second.items == items) {
        existing->second.order = order;
        neighbors_.reset();
        return;
    }
    SceneLayer layer;
    layer.order = order;
    layer.positions.reserve(items->size());
    for (std::size_t k = 0; k < items->size(); ++k) {
        const auto& item = (*items)[k];
        if (item.id.empty()) throw std::invalid_argument("Empty canvas item ID in layer: " + std::string(name));
        if (!layer.positions.emplace(item.id, k).second)
            throw std::invalid_argument("Duplicate canvas item ID: " + item.id);
        for (const auto& [other_name, other] : layers_)
            if (other_name != name && other.positions.count(item.id))
                throw std::invalid_argument("Duplicate canvas item ID: " + item.id);
        validate(item);
        if (item.shape == CanvasShape::Polygon) {
            auto triangles = triangulate_polygon2d(polygon(item));
            if (triangles.empty()) throw std::invalid_argument("Invalid polygon for canvas item: " + item.id);
            layer.polygon_triangles.emplace(k, std::move(triangles));
        }
        layer.extent_dp = std::max(layer.extent_dp, item_extent_dp(item));
        if (item.widget) layer.widgets.push_back(k);
        if (item.shape == CanvasShape::Text) {
            layer.text = true;
            layer.text_dp = std::max(layer.text_dp, static_cast<double>(item.size_dp));
        }
    }
    layer.colors = CanvasTheme::ids(*items);
    theme_.use(layer.colors, existing != layers_.end() ? existing->second.colors : std::vector<std::string>());
    neighbors_.reset();
    layer.index.build(*items);
    layer.items = std::move(items);
    if (existing != layers_.end()) existing->second = std::move(layer);
    else layers_.emplace(std::string(name), std::move(layer));
}

bool CanvasScene::remove_layer(std::string_view name) {
    const auto found = layers_.find(name);
    if (found == layers_.end()) return false;
    theme_.use({}, found->second.colors);
    neighbors_.reset();
    layers_.erase(found);
    return true;
}

// The selection is kept sorted without duplicates, so the same one in that order costs a size check and at most one
// string comparison per ID, with nothing copied or sorted.
void CanvasScene::set_selection(const std::vector<std::string>& selection) {
    if (selection == selection_) return;
    canvas_selection_sorted += selection.size();
    auto ids = selection;
    std::sort(ids.begin(), ids.end());
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
    std::vector<std::string> changed;
    std::set_symmetric_difference(selection_.begin(), selection_.end(), ids.begin(), ids.end(),
        std::back_inserter(changed));
    selection_ = std::move(ids);
    for (const auto& id : changed)
        for (auto& [name, layer] : layers_) {
            const auto found = layer.positions.find(id);
            if (found != layer.positions.end()) drop_item_tiles(layer, found->second);
        }
}

double CanvasScene::grow_px(const SceneLayer& layer) const {
    if (!layer.text) return layer.extent_dp * ratio_ + canvas_fixed_extent_px;
    // Glyphs centred on a rectangle shorter than their line, and ink past an advance, stay within one font size: the
    // size the item asks for, clamped as drawn, or once the sizes are full any kept size it may fall back to.
    double em = std::clamp(layer.text_dp * ratio_, static_cast<double>(canvas_min_text_px),
        static_cast<double>(canvas_max_text_px));
    if (text_.full()) em = std::max(em, static_cast<double>(text_.largest_px()));
    return std::max(layer.extent_dp * ratio_, em) + canvas_fixed_extent_px;
}

void CanvasScene::drop_item_tiles(SceneLayer& layer, std::size_t position) {
    if (layer.tiles.empty()) return;
    const auto& b = layer.index.bounds[position];
    const double sx = scale_x_ * ratio_, sy = scale_y_ * ratio_, grow = grow_px(layer);
    const double i0 = std::floor((b.left * sx - grow) / canvas_tile_px);
    const double i1 = std::floor((b.right * sx + grow) / canvas_tile_px);
    const double j0 = std::floor((b.top * sy - grow) / canvas_tile_px);
    const double j1 = std::floor((b.bottom * sy + grow) / canvas_tile_px);
    for (auto tile = layer.tiles.begin(); tile != layer.tiles.end();) {
        const double i = static_cast<double>(tile->first.i), j = static_cast<double>(tile->first.j);
        if (i >= i0 && i <= i1 && j >= j0 && j <= j1) tile = layer.tiles.erase(tile);
        else ++tile;
    }
}

void CanvasScene::drop_text_tiles() {
    for (auto& [name, layer] : layers_)
        if (layer.text) layer.tiles.clear();
}

void CanvasScene::drop_short_text_tiles() {
    for (auto& [name, layer] : layers_) {
        if (!layer.text) continue;
        const double grow = grow_px(layer);
        for (auto tile = layer.tiles.begin(); tile != layer.tiles.end();) {
            if (tile->second.grow < grow) tile = layer.tiles.erase(tile);
            else ++tile;
        }
    }
}

bool CanvasScene::drop_stale_text() {
    const auto changed = text_.changed_versions();
    if (changed.empty()) return false;
    std::vector<std::pair<int, int>> current;
    for (const int px : changed) current.emplace_back(px, text_.version(px));
    const auto stale = [&](const Tile& tile) {
        for (const auto& [px, version] : tile.uses)
            for (const auto& [changed_px, now] : current)
                if (px == changed_px && version != now) return true;
        return false;
    };
    for (auto& [name, layer] : layers_)
        for (auto tile = layer.tiles.begin(); tile != layer.tiles.end();) {
            if (stale(tile->second)) tile = layer.tiles.erase(tile);
            else ++tile;
        }
    return true;
}

void CanvasScene::fonts_changed() { fonts_changed_ = true; }

void CanvasScene::styles_changed() { styles_changed_ = true; }

void CanvasScene::drop_tiles() {
    for (auto& [name, layer] : layers_) layer.tiles.clear();
    manager_ = nullptr;
}

void CanvasScene::build(Rml::RenderManager& manager, SceneLayer& layer, TileKey key, Tile& tile, CanvasStats& stats,
        const std::string& canvas_id) {
    const TileSpace space{scale_x_ * ratio_, scale_y_ * ratio_, static_cast<double>(key.i) * canvas_tile_px,
        static_cast<double>(key.j) * canvas_tile_px, ratio_};
    const double grow = grow_px(layer);
    tile.grow = grow;
    layer.index.query({(space.ox - grow) / space.sx, (space.oy - grow) / space.sy,
        (space.ox + canvas_tile_px + grow) / space.sx, (space.oy + canvas_tile_px + grow) / space.sy}, found_);
    ++stats.tiles_built;
    const auto fallbacks = stats.text_size_fallbacks;
    Rml::Mesh mesh;
    TextMeshes text;
    std::vector<std::pair<std::size_t, std::size_t>> text_sizes;
    const auto& items = *layer.items;
    for (std::size_t k = 0; k < found_.size(); ++k) {
        const auto& item = items[found_[k]];
        const bool selected = std::binary_search(selection_.begin(), selection_.end(), item.id);
        const auto& style = item.style;
        const auto resolve = [&](const std::string& id, const std::string& selected_id,
                const std::optional<Color>& literal, const std::optional<Color>& selected_literal) {
            if (selected && selected_literal) return literal_color(*selected_literal);
            if (selected && !selected_id.empty()) return paint(theme_.color(selected_id));
            if (literal) return literal_color(*literal);
            return paint(theme_.color(id));
        };
        const auto fill = resolve(style.fill, style.selected_fill, style.fill_rgba, style.selected_fill_rgba);
        const auto stroke = resolve(style.stroke, style.selected_stroke, style.stroke_rgba, style.selected_stroke_rgba);
        // High contrast: a filled shape takes the contrastBorder outline, a selected one the
        // contrastActiveBorder outline, inside its edge and over its own stroke.
        const bool outlined = item.shape == CanvasShape::Rect || item.shape == CanvasShape::RoundedRect ||
            item.shape == CanvasShape::Marker;
        Paint outline;
        if (outlined && selected) outline = theme_.contrast_active_border();
        if (outlined && !outline && fill) outline = theme_.contrast_border();
        const auto vertices = mesh.vertices.size(), indices = mesh.indices.size();
        text_sizes.clear();
        for (const auto& [texture, part] : text) text_sizes.emplace_back(part.vertices.size(), part.indices.size());
        const auto stroke_px = [&](double dp) {
            const double width = dp * space.ratio;
            return item.pixel_snap && width > 0 ? std::max(1.0, width) : width;
        };
        switch (item.shape) {
        case CanvasShape::Rect:
        case CanvasShape::RoundedRect: {
            const auto shape = rect_pixels(space, item);
            add_rect(mesh, shape, item.pixel_snap, stroke ? stroke_px(style.stroke_dp) : 0, fill, stroke);
            if (outline) add_rect(mesh, shape, item.pixel_snap, stroke_px(canvas_contrast_outline), {}, outline);
            break;
        }
        case CanvasShape::Marker: {
            const auto marker = marker_pixels(space, item);
            add_marker(mesh, marker, item.pixel_snap, stroke ? stroke_px(style.stroke_dp) : 0, fill, stroke);
            if (outline) add_marker(mesh, marker, item.pixel_snap, stroke_px(canvas_contrast_outline), {}, outline);
            break;
        }
        case CanvasShape::Polyline:
        case CanvasShape::Bezier: add_line(mesh, space, item, stroke); break;
        case CanvasShape::Polygon: {
            const auto shape = polygon(item);
            if (fill) {
                for (auto triangle : layer.polygon_triangles.at(found_[k])) {
                    for (auto& p : triangle) {
                        const auto pixel = space.px({p.x, p.y});
                        p = {pixel.x, pixel.y};
                    }
                    add_clipped_triangle(mesh, triangle, -1, canvas_tile_px + 1, *fill);
                }
            }
            if (stroke && style.stroke_dp > 0) {
                const auto outline_ring = [&](const std::vector<Point2D>& ring) {
                    std::vector<CanvasPoint> pixels;
                    pixels.reserve(ring.size() + 1);
                    for (const auto p : ring) pixels.push_back(space.px({p.x, p.y}));
                    const auto width = std::min(1e6, style.stroke_dp * space.ratio);
                    const auto pad = 2 * width + 8;
                    const auto outside = std::find_if(pixels.begin(), pixels.end(), [pad](CanvasPoint p) {
                        return p.x < -pad || p.y < -pad || p.x > canvas_tile_px + pad || p.y > canvas_tile_px + pad;
                    });
                    if (outside == pixels.end()) {
                        std::vector<Vec> points;
                        points.reserve(pixels.size());
                        for (const auto p : pixels) points.push_back({float(p.x), float(p.y)});
                        add_feathered_polyline(mesh, points, float(width), *stroke, true);
                    } else {
                        std::rotate(pixels.begin(), outside, pixels.end());
                        pixels.push_back(pixels.front());
                        add_clipped_polyline(mesh, pixels, width, *stroke);
                    }
                };
                outline_ring(shape.outer);
                for (const auto& hole : shape.holes) outline_ring(hole);
            }
            break;
        }
        case CanvasShape::Text:
            if (!fill || item.text.empty()) break;
            if (add_text(text_, manager, space, item, *fill, text, tile.uses, stats)) break;
            if (!font_warned_)
                Rml::Log::Message(Rml::Log::LT_WARNING, "Canvas text has no font face: %s", canvas_id.c_str());
            font_warned_ = true;
            break;
        }
        // Each mesh, the shapes and every texture's glyphs, stays within the cap.
        const bool over = mesh.vertices.size() > canvas_max_mesh_vertices ||
            std::any_of(text.begin(), text.end(), [](const auto& entry) {
                return entry.second.vertices.size() > canvas_max_mesh_vertices;
            });
        if (over) {
            mesh.vertices.resize(vertices);
            mesh.indices.resize(indices);
            text.resize(text_sizes.size());
            for (std::size_t t = 0; t < text.size(); ++t) {
                text[t].second.vertices.resize(text_sizes[t].first);
                text[t].second.indices.resize(text_sizes[t].second);
            }
            tile.dropped = found_.size() - k;
            if (!layer.warned)
                Rml::Log::Message(Rml::Log::LT_WARNING, "Canvas tile exceeds the vertex limit: %s", canvas_id.c_str());
            layer.warned = true;
            break;
        }
        ++stats.items_built;
    }
    tile.fallbacks = stats.text_size_fallbacks - fallbacks;
    stats.vertices_built += mesh.vertices.size();
    if (!mesh.vertices.empty()) tile.shapes = manager.MakeGeometry(std::move(mesh));
    for (auto& [texture, part] : text) {
        stats.vertices_built += part.vertices.size();
        tile.text.emplace_back(texture, manager.MakeGeometry(std::move(part)));
    }
}

void CanvasScene::render(Rml::Element& element, const CanvasView& view, CanvasStats& stats,
        const std::string& canvas_id) {
    auto* context = element.GetContext();
    if (!context) return;
    auto& manager = context->GetRenderManager();
    const double ratio = context->GetDensityIndependentPixelRatio();
    const bool new_manager = &manager != manager_;
    if (new_manager || ratio != ratio_ || view.scale_x != scale_x_ || view.scale_y != scale_y_) {
        drop_tiles();
        manager_ = &manager;
        ratio_ = ratio;
        scale_x_ = view.scale_x;
        scale_y_ = view.scale_y;
    }
    // Every color in use is read each frame, from the element as the frame styled it, so a theme sheet swap, a
    // customization or a host's own variable reaches every tile, built or not, before any draws.
    const bool styles_changed = std::exchange(styles_changed_, false);
    if (theme_.refresh(element, stats.colors_resolved, styles_changed))
        for (auto& [name, layer] : layers_) layer.tiles.clear();
    // RmlUi releases its font faces only after dirtying every element's font size, so a font change also covers a
    // face handle that no longer exists.
    if (new_manager || fonts_changed_) text_.clear();
    if (text_.use(element, static_cast<float>(ratio)) || new_manager || fonts_changed_) {
        drop_text_tiles();
        font_warned_ = false;
    }
    fonts_changed_ = false;
    stats.text_sizes = text_.sizes();
    if (layers_.empty()) return;
    const auto placement = canvas_placement(element, view);
    if (!placement) return;
    // Only tiles meeting the clip, grown by the margin, are visible. A tile at (i, j) draws at base + (i, j) * tile.
    const auto canvas_clip = manager.GetScissorRegion();
    const auto& clip = placement->clip;
    if (clip.Width() <= 0 || clip.Height() <= 0) return;
    const double base_x = placement->base_x, base_y = placement->base_y, tile = canvas_tile_px;
    const double margin = canvas_cull_margin * ratio;
    const auto first = [tile](double at) { return static_cast<std::int64_t>(std::floor(at / tile)); };
    const auto i0 = first(clip.Left() - base_x - margin), i1 = first(clip.Right() - base_x + margin);
    const auto j0 = first(clip.Top() - base_y - margin), j1 = first(clip.Bottom() - base_y + margin);
    stats.visible_tiles = static_cast<std::size_t>((i1 - i0 + 1) * (j1 - j0 + 1));
    std::vector<SceneLayer*> order;
    for (auto& [name, layer] : layers_) order.push_back(&layer);
    std::stable_sort(order.begin(), order.end(), [](const SceneLayer* a, const SceneLayer* b) {
        return a->order < b->order;
    });
    // Every tile is built before any is drawn. Generating a string with new glyphs regenerates its face's atlas and
    // releases the old textures, so tiles built against them are dropped and built again; one that is still stale
    // after the passes waits for the next frame, which the canvas asks its context for, instead of drawing a released
    // texture.
    bool full = text_.full();
    for (int pass = 0; pass < canvas_build_passes; ++pass) {
        for (auto* layer : order)
            for (auto j = j0; j <= j1; ++j)
                for (auto i = i0; i <= i1; ++i) {
                    const auto [found, inserted] = layer->tiles.try_emplace(TileKey{i, j});
                    if (inserted) build(manager, *layer, found->first, found->second, stats, canvas_id);
                }
        bool again = drop_stale_text();
        // Tiles built before the sizes filled up reached only as far as their items' own sizes.
        if (!full && text_.full()) {
            drop_short_text_tiles();
            again = true;
        }
        full = text_.full();
        if (!again) break;
    }
    drop_stale_text();
    stats.text_sizes = text_.sizes();
    stats.text_size_fallbacks = 0;
    for (auto* layer : order) {
        for (auto j = j0; j <= j1; ++j)
            for (auto i = i0; i <= i1; ++i) {
                const Rml::Vector2i at{static_cast<int>(base_x + static_cast<double>(i) * tile),
                    static_cast<int>(base_y + static_cast<double>(j) * tile)};
                const auto region = Rml::Rectanglei::FromPositionSize(at, Rml::Vector2i(static_cast<int>(tile)));
                if (!region.Intersects(clip)) continue;
                const auto found = layer->tiles.find(TileKey{i, j});
                if (found == layer->tiles.end()) {
                    ++stats.deferred_tiles;
                    continue;
                }
                const auto& built = found->second;
                stats.dropped_items += built.dropped;
                stats.text_size_fallbacks += built.fallbacks;
                if (!built.shapes && built.text.empty()) continue;
                manager.SetScissorRegion(region.Intersect(clip));
                if (built.shapes) {
                    built.shapes.Render(Rml::Vector2f(at));
                    ++stats.draws;
                }
                for (const auto& [texture, geometry] : built.text) {
                    geometry.Render(Rml::Vector2f(at), texture);
                    ++stats.draws;
                }
            }
        for (auto tile_entry = layer->tiles.begin(); tile_entry != layer->tiles.end();) {
            const auto& key = tile_entry->first;
            if (key.i < i0 - 2 || key.i > i1 + 2 || key.j < j0 - 2 || key.j > j1 + 2)
                tile_entry = layer->tiles.erase(tile_entry);
            else ++tile_entry;
        }
    }
    manager.SetScissorRegion(canvas_clip);
    if (stats.deferred_tiles > 0) context->RequestNextUpdate(0);
}

}
