#include <rmlui_visual/viewport2d_overlay.hpp>
#include "polygon2d_validation.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <stdexcept>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace rmlui_visual {
namespace {

using Kind = Viewport2DGeometryKind;
constexpr std::size_t geometry_limit = 1024 * 1024;
constexpr std::size_t ellipse_vertices = 64;
constexpr double max_coordinate = 0x1p52; // Beyond this, view coordinates lose whole pixels.

void spend(std::size_t& remaining, std::uint64_t amount) {
    if (amount > remaining) throw std::invalid_argument("Viewport overlay exceeds painting limits");
    remaining -= static_cast<std::size_t>(amount);
}

void spend_geometry(std::size_t& remaining, const Viewport2DGeometry& geometry) {
    spend(remaining, geometry.points.size());
    spend(remaining, geometry.holes.size());
    for (const auto& hole : geometry.holes) spend(remaining, hole.size());
    if (geometry.kind == Kind::Ellipse) spend(remaining, ellipse_vertices);
}

bool valid_buffer(const std::vector<std::uint8_t>& rgba, int width, int height) {
    return width > 0 && height > 0 && std::uint64_t{4} * width * height == rgba.size();
}

int lower_pixel(double coordinate, int size) {
    return static_cast<int>(std::clamp(coordinate, 0., double(size)));
}

int upper_pixel(double coordinate, int size) {
    return lower_pixel(std::ceil(coordinate), size);
}

void blend(std::uint8_t* pixel, Rgba8 color, double coverage) {
    const double source = color.a * coverage;
    if (!source) return;
    const double alpha = source + pixel[3] * (1 - source / 255);
    if (alpha < 0.5) return;
    const double weight = source / alpha;
    const auto channel = [weight](int from, int to) {
        return static_cast<std::uint8_t>(from + (to - from) * weight + 0.5);
    };
    pixel[0] = channel(pixel[0], color.r);
    pixel[1] = channel(pixel[1], color.g);
    pixel[2] = channel(pixel[2], color.b);
    pixel[3] = static_cast<std::uint8_t>(alpha + 0.5);
}

const std::array<Point2D, ellipse_vertices>& ellipse_outline() {
    static const auto outline = [] {
        std::array<Point2D, ellipse_vertices> points;
        for (std::size_t i = 0; i < points.size(); ++i) {
            const double angle = i * (6.283185307179586 / points.size());
            points[i] = {0.5 + 0.5 * std::cos(angle), 0.5 + 0.5 * std::sin(angle)};
        }
        return points;
    }();
    return outline;
}

class Painter {
public:
    Painter(std::vector<std::uint8_t>& rgba, int width, int height, const Viewport2DCamera& camera, double scale)
        : rgba_(rgba), width_(width), height_(height), camera_(camera), scale_(scale),
          axis_(Viewport2DCamera{0, 0, 1, camera.rotation_deg}.world_to_view(1, 0, 0, 0)) {}

    void paint(const Viewport2DOverlays& overlays) {
        spend(geometry_, overlays.rasters.size());
        spend(geometry_, overlays.vectors.size());
        for (const auto& layer : overlays.rasters) if (!layer.above_vectors) raster(layer);
        for (const auto& item : overlays.vectors) vector_item(item);
        for (const auto& layer : overlays.rasters) if (layer.above_vectors) raster(layer);
    }

private:
    Point2D project(Point2D p) const {
        const double dx = (p.x - camera_.center_x) * camera_.zoom;
        const double dy = (p.y - camera_.center_y) * camera_.zoom;
        const Point2D q{dx * axis_.x - dy * axis_.y + width_ * 0.5, dx * axis_.y + dy * axis_.x + height_ * 0.5};
        if (!(std::abs(q.x) <= max_coordinate && std::abs(q.y) <= max_coordinate))
            throw std::invalid_argument("Invalid viewport overlay projection");
        return q;
    }

    void raster(const Viewport2DRasterOverlay& layer) {
        const auto& b = layer.bounds;
        const double w = (b.max_x - b.min_x) * camera_.zoom, h = (b.max_y - b.min_y) * camera_.zoom;
        if (!layer.rgba || layer.rgba.get() == &rgba_ || !valid_buffer(*layer.rgba, layer.width, layer.height) ||
                !(layer.opacity >= 0 && layer.opacity <= 1 && w > 0 && h > 0 && std::isfinite(w) && std::isfinite(h)))
            throw std::invalid_argument("Invalid viewport raster overlay");
        if (!layer.opacity) return;
        const auto a = project({b.min_x, b.min_y}), c = project({b.max_x, b.min_y});
        const auto d = project({b.min_x, b.max_y}), e = project({b.max_x, b.max_y});
        const int left = lower_pixel(std::min({a.x, c.x, d.x, e.x}), width_);
        const int right = upper_pixel(std::max({a.x, c.x, d.x, e.x}), width_);
        const int top = lower_pixel(std::min({a.y, c.y, d.y, e.y}), height_);
        const int bottom = upper_pixel(std::max({a.y, c.y, d.y, e.y}), height_);
        if (left == right || top == bottom) return;
        spend(work_, (right - left) * (bottom - top));
        const double sx = layer.width / w, sy = layer.height / h;
        if (!std::isfinite(sx) || !std::isfinite(sy)) throw std::invalid_argument("Invalid viewport raster scale");
        for (int y = top; y < bottom; ++y) {
            const double dy = y + 0.5 - a.y;
            for (int x = left; x < right; ++x) {
                const double dx = x + 0.5 - a.x;
                const double u = dx * axis_.x + dy * axis_.y, v = dy * axis_.x - dx * axis_.y;
                if (u < 0 || u >= w || v < 0 || v >= h) continue;
                const int ix = std::min(layer.width - 1, static_cast<int>(u * sx));
                const int iy = std::min(layer.height - 1, static_cast<int>(v * sy));
                const auto* p = layer.rgba->data() + 4 * (std::size_t(iy) * layer.width + ix);
                blend(rgba_.data() + 4 * (y * width_ + x), {p[0], p[1], p[2], p[3]}, layer.opacity);
            }
        }
    }

    // Integrate horizontal spans exactly and sample vertically. Accumulating just
    // the span endpoints lets translucent shapes blend once per covered pixel.
    template<class Sample>
    void rows(double top, double bottom, Rgba8 color, Sample sample) {
        constexpr int samples = 4;
        const int begin = lower_pixel(top, height_), end = upper_pixel(bottom, height_);
        if (begin == end) return;
        spend(work_, (end - begin) * samples);
        if (delta_.empty()) delta_.resize(width_ + 2);
        for (int y = begin; y < end; ++y) {
            int left = width_, right = 0;
            const auto step = [&](double x, double sign) {
                const int i = static_cast<int>(x);
                delta_[i] += sign * (1 - (x - i));
                delta_[i + 1] += sign * (x - i);
            };
            const auto span = [&](double a, double b) {
                a = std::max(0., a);
                b = std::min(double(width_), b);
                if (a >= b) return;
                left = std::min(left, int(a));
                right = std::max(right, int(std::ceil(b)));
                step(a, 1);
                step(b, -1);
            };
            const double start = std::max(top, double(y));
            const double stride = (std::min(bottom, double(y + 1)) - start) / samples;
            for (int i = 0; i < samples; ++i) sample(start + (i + 0.5) * stride, span);
            if (left >= right) continue;
            spend(work_, right - left);
            double coverage = 0;
            for (int x = left; x < right; ++x) {
                coverage += delta_[x];
                delta_[x] = 0;
                blend(rgba_.data() + 4 * (y * width_ + x), color, std::clamp(coverage * stride, 0., 1.));
            }
            delta_[right] = delta_[right + 1] = 0;
        }
    }

    void marker(Point2D p, double radius, bool diamond, Rgba8 color) {
        if (p.x + radius <= 0 || p.x - radius >= width_) return;
        rows(p.y - radius, p.y + radius, color, [&](double y, const auto& span) {
            const double dy = std::abs(y - p.y);
            const double dx = diamond ? radius - dy : std::sqrt(std::max(0., radius * radius - dy * dy));
            span(p.x - dx, p.x + dx);
        });
    }

    void edge(Point2D a, Point2D b) {
        if (a.y > b.y) std::swap(a, b);
        if (a.y < b.y && a.y < height_ && b.y > 0) edges_.push_back({a, b});
    }

    void fill(Rgba8 color) {
        if (edges_.empty()) return;
        std::sort(edges_.begin(), edges_.end(), [](const Edge& a, const Edge& b) { return a.from.y < b.from.y; });
        double bottom = 0;
        for (const auto& e : edges_) bottom = std::max(bottom, e.to.y);
        std::size_t first = 0, last = 0;
        rows(edges_.front().from.y, bottom, color, [&](double y, const auto& span) {
            while (last < edges_.size() && edges_[last].from.y <= y) ++last;
            spend(work_, (last - first) * 4);
            crossings_.clear();
            // Retire edges in place; only the unvisited suffix needs to stay sorted.
            for (auto i = first; i < last; ++i) {
                const auto& e = edges_[i];
                if (e.to.y <= y) {
                    edges_[i] = edges_[first++];
                    continue;
                }
                const double t = (y - e.from.y) / (e.to.y - e.from.y);
                crossings_.push_back(e.from.x + t * (e.to.x - e.from.x));
            }
            // Even-odd spans subtract polygon holes regardless of ring winding.
            std::sort(crossings_.begin(), crossings_.end());
            for (std::size_t i = 1; i < crossings_.size(); i += 2) span(crossings_[i - 1], crossings_[i]);
        });
        edges_.clear();
    }

    void stroke(Point2D a, Point2D b, double half, Rgba8 color) {
        if (std::max(a.x, b.x) + half <= 0 || std::min(a.x, b.x) - half >= width_ ||
                std::max(a.y, b.y) + half <= 0 || std::min(a.y, b.y) - half >= height_) return;
        const double length = std::hypot(b.x - a.x, b.y - a.y);
        if (!length) return;
        const double nx = (a.y - b.y) / length * half, ny = (b.x - a.x) / length * half;
        const Point2D p{a.x + nx, a.y + ny}, q{a.x - nx, a.y - ny};
        const Point2D r{b.x + nx, b.y + ny}, s{b.x - nx, b.y - ny};
        edge(p, q);
        edge(q, s);
        edge(s, r);
        edge(r, p);
        fill(color);
    }

    void vector_item(const Viewport2DVectorItem& item) {
        const auto& geometry = item.geometry;
        const auto& points = geometry.points;
        spend_geometry(geometry_, geometry);
        const auto interior = item.selected ? item.selected_fill : item.fill;
        const auto border = item.selected ? item.selected_stroke : item.stroke;
        const double radius = item.radius_px * scale_, width = item.stroke_px * scale_;
        if (!(radius >= 0 && radius <= max_coordinate && width >= 0 && width <= max_coordinate))
            throw std::invalid_argument("Invalid viewport vector style");
        const auto kind = geometry.kind;
        if (kind == Kind::Point || kind == Kind::Points) {
            const auto color = interior.a ? interior : border;
            if (radius && color.a)
                for (auto p : points) marker(project(p), radius, kind == Kind::Point, color);
            return;
        }
        const bool closed = kind != Kind::Polyline;
        if (points.size() < 2 || ((!closed || !interior.a) && (!border.a || !width))) return;
        const bool validate = closed && interior.a && (kind == Kind::Polygon || !geometry.holes.empty());
        if (validate) {
            // The triangulator's world-space ring checks compare pairs of edges.
            std::uint64_t n = kind == Kind::Rect ? 4 : kind == Kind::Ellipse ? ellipse_vertices : points.size();
            for (const auto& hole : geometry.holes) n += hole.size();
            spend(work_, n * n);
            domain_.outer.clear();
        }
        path_.clear();
        const auto vertex = [&](Point2D p) {
            path_.push_back(project(p));
            if (validate) domain_.outer.push_back(p);
        };
        if (kind == Kind::Rect || kind == Kind::Ellipse) {
            const auto a = points[0], b = points[1];
            if (kind == Kind::Rect) {
                for (auto p : {a, Point2D{b.x, a.y}, b, Point2D{a.x, b.y}}) vertex(p);
            } else {
                for (const auto p : ellipse_outline())
                    vertex({a.x + (b.x - a.x) * p.x, a.y + (b.y - a.y) * p.y});
            }
        } else {
            for (auto p : points) vertex(p);
        }
        const auto outer = path_.size();
        for (const auto& hole : geometry.holes) for (auto p : hole) path_.push_back(project(p));
        const auto segments = [&](const auto& visit) {
            std::size_t start = 0;
            const auto ring = [&](std::size_t count, bool loop) {
                for (std::size_t i = 1; i < count; ++i) visit(path_[start + i - 1], path_[start + i]);
                if (loop && count > 1) visit(path_[start + count - 1], path_[start]);
                start += count;
            };
            ring(outer, closed);
            for (const auto& hole : geometry.holes) ring(hole.size(), true);
        };
        if (validate) domain_.holes = geometry.holes;
        if (closed && interior.a && outer >= 3 && (!validate || detail::prepare_polygon2d(domain_))) {
            segments([&](Point2D a, Point2D b) { edge(a, b); });
            fill(interior);
        }
        if (width && border.a) segments([&](Point2D a, Point2D b) { stroke(a, b, width * 0.5, border); });
    }

    struct Edge { Point2D from, to; };
    std::vector<std::uint8_t>& rgba_;
    int width_, height_;
    const Viewport2DCamera& camera_;
    double scale_;
    Point2D axis_;
    std::size_t geometry_ = geometry_limit, work_ = 64 * 1024 * 1024;
    Polygon2D domain_;
    std::vector<Point2D> path_;
    std::vector<Edge> edges_;
    std::vector<double> crossings_, delta_;
};

} // namespace

Viewport2DOverlays snapshot_viewport2d_overlays(const Viewport2DState& state) {
    Viewport2DOverlays snapshot;
    if (state.vectors.empty()) return snapshot;
    std::size_t geometry = geometry_limit, items = 64 * 1024;
    spend(geometry, state.vectors.size());
    spend(items, state.layers.size());
    std::unordered_map<std::string_view, double> layers;
    if (!state.layers.empty()) layers.reserve(state.layers.size());
    for (const auto& layer : state.layers)
        layers.emplace(layer.id, layer.visible && layer.opacity > 0 ? std::min(1., layer.opacity) : 0.);
    for (const auto& item : state.vectors) {
        const auto layer = layers.find(item.layer_id);
        const double opacity = layer == layers.end() ? 1 : layer->second;
        if (!opacity) continue;
        spend(items, 1);
        spend_geometry(geometry, item.geometry);
        const auto attenuate = [opacity](Rgba8 color) {
            color.a = static_cast<std::uint8_t>(color.a * opacity + 0.5);
            return color;
        };
        auto& copy = snapshot.vectors.emplace_back();
        copy.geometry.kind = item.geometry.kind;
        copy.geometry.points = item.geometry.points;
        copy.geometry.holes = item.geometry.holes;
        copy.fill = attenuate(item.fill);
        copy.stroke = attenuate(item.stroke);
        copy.selected_fill = attenuate(item.selected_fill);
        copy.selected_stroke = attenuate(item.selected_stroke);
        // Markers choose their paint before opacity. A faint fill rounding to
        // transparent must not reveal an otherwise unused, brighter stroke.
        if (item.geometry.kind == Kind::Point || item.geometry.kind == Kind::Points) {
            if (item.fill.a && !copy.fill.a) copy.stroke.a = 0;
            if (item.selected_fill.a && !copy.selected_fill.a) copy.selected_stroke.a = 0;
        }
        copy.stroke_px = item.stroke_px;
        copy.radius_px = item.radius_px;
        copy.selected = item.selected;
        copy.hit_testable = item.hit_testable;
    }
    return snapshot;
}

void composite_viewport2d_overlays(std::vector<std::uint8_t>& rgba, int width, int height,
        const Viewport2DCamera& camera, const Viewport2DOverlays& overlays, double pixel_scale) {
    if (!valid_buffer(rgba, width, height) || width > 8192 || height > 8192 || width * height > 16 * 1024 * 1024)
        throw std::invalid_argument("Invalid viewport overlay target");
    if (!(std::isfinite(camera.center_x) && std::isfinite(camera.center_y) && std::isfinite(camera.rotation_deg) &&
            camera.zoom > 0 && std::isfinite(camera.zoom) && pixel_scale > 0 && std::isfinite(pixel_scale)))
        throw std::invalid_argument("Invalid viewport overlay transform");
    Painter(rgba, width, height, camera, pixel_scale).paint(overlays);
}

} // namespace rmlui_visual
