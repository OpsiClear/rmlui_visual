#include "canvas_mesh.hpp"

#include <RmlUi/Core/Vertex.h>

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace rmlui_visual {

void add_clipped_triangle(Rml::Mesh& mesh, const std::array<Point2D, 3>& triangle,
        double low, double high, Rml::ColourbPremultiplied color) {
    std::vector<Point2D> points(triangle.begin(), triangle.end()), clipped;
    for (const bool horizontal : {true, false}) {
        const auto coord = [horizontal](Point2D p) { return horizontal ? p.x : p.y; };
        for (const double edge : {low, high}) {
            if (points.empty()) return;
            const auto inside = [&](Point2D p) { return edge == low ? coord(p) >= edge : coord(p) <= edge; };
            clipped.clear();
            auto previous = points.back();
            for (const auto point : points) {
                if (inside(previous) != inside(point)) {
                    const double t = (edge - coord(previous)) / (coord(point) - coord(previous));
                    clipped.push_back(horizontal ? Point2D{edge, previous.y + (point.y - previous.y) * t} :
                        Point2D{previous.x + (point.x - previous.x) * t, edge});
                }
                if (inside(point)) clipped.push_back(point);
                previous = point;
            }
            points.swap(clipped);
        }
    }
    if (points.size() < 3) return;
    const auto base = static_cast<int>(mesh.vertices.size());
    for (const auto p : points) mesh.vertices.push_back({{float(p.x), float(p.y)}, color, {}});
    for (int i = 1; i + 1 < static_cast<int>(points.size()); ++i)
        mesh.indices.insert(mesh.indices.end(), {base, base + i, base + i + 1});
}

namespace {

using Vec = Rml::Vector2f;
using Premultiplied = Rml::ColourbPremultiplied;

inline constexpr float miter_limit = 4;
inline constexpr float pi = 3.14159265358979f;

Premultiplied scaled(Premultiplied color, float factor) {
    const auto channel = [factor](Rml::byte value) { return Rml::byte(std::lround(value * factor)); };
    return {channel(color.red), channel(color.green), channel(color.blue), channel(color.alpha)};
}

// Drops points within a thousandth of a pixel of the previous one, and for a closed outline a last point that repeats
// the first, so every edge has a direction.
std::vector<Vec> distinct(const std::vector<Vec>& points, bool closed) {
    std::vector<Vec> out;
    out.reserve(points.size());
    for (const auto& point : points)
        if (out.empty() || (point - out.back()).SquaredMagnitude() > 1e-6f) out.push_back(point);
    if (closed && out.size() > 1 && (out.back() - out.front()).SquaredMagnitude() <= 1e-6f) out.pop_back();
    return out;
}

// The left-hand normal of the direction from one point to the next, which points out of an outline whose signed area
// (the sum of cross products) is positive.
Vec unit_normal(Vec from, Vec to) {
    const auto direction = (to - from).Normalise();
    return {direction.y, -direction.x};
}

// The offset of a joint between two edges with unit normals a and b, long enough that both edges move by one unit.
Vec miter(Vec a, Vec b) {
    const auto sum = a + b;
    const float length = sum.Magnitude();
    if (length < 1e-4f) return a;
    const auto direction = sum / length;
    return direction * std::min(1 / std::max(direction.DotProduct(a), 1e-6f), miter_limit);
}

void add_vertex(Rml::Mesh& mesh, Vec position, Premultiplied color) {
    mesh.vertices.push_back({position, color, {}});
}

// The quad a, b, c, d in order around its edge.
void add_quad(Rml::Mesh& mesh, std::size_t a, std::size_t b, std::size_t c, std::size_t d) {
    for (const auto index : {a, b, c, a, c, d}) mesh.indices.push_back(static_cast<int>(index));
}

}

std::vector<Vec> offset_outline(const std::vector<Vec>& outline, float distance) {
    auto points = distinct(outline, true);
    const auto n = points.size();
    if (n < 3) return points;
    float area = 0;
    for (std::size_t i = 0; i < n; ++i) {
        const auto& a = points[i];
        const auto& b = points[(i + 1) % n];
        area += a.x * b.y - b.x * a.y;
    }
    const float outward = area >= 0 ? 1.f : -1.f;
    std::vector<Vec> out;
    out.reserve(n);
    for (std::size_t i = 0; i < n; ++i) {
        const auto& previous = points[(i + n - 1) % n];
        const auto& next = points[(i + 1) % n];
        const auto offset = miter(unit_normal(previous, points[i]) * outward, unit_normal(points[i], next) * outward);
        out.push_back(points[i] + offset * distance);
    }
    return out;
}

void add_feathered_fill(Rml::Mesh& mesh, const std::vector<Vec>& outline, Premultiplied color) {
    const auto points = distinct(outline, true);
    const auto n = points.size();
    if (n < 3) return;
    const auto core = offset_outline(points, -feather_half_width);
    const auto fringe = offset_outline(points, feather_half_width);
    const auto base = mesh.vertices.size();
    for (std::size_t i = 0; i < n; ++i) {
        add_vertex(mesh, core[i], color);
        add_vertex(mesh, fringe[i], {0, 0, 0, 0});
    }
    for (std::size_t i = 1; i + 1 < n; ++i)
        for (const auto index : {base, base + 2 * i, base + 2 * (i + 1)})
            mesh.indices.push_back(static_cast<int>(index));
    for (std::size_t i = 0; i < n; ++i) {
        const auto j = (i + 1) % n;
        add_quad(mesh, base + 2 * i, base + 2 * i + 1, base + 2 * j + 1, base + 2 * j);
    }
}

void add_feathered_polyline(Rml::Mesh& mesh, const std::vector<Vec>& points, float width, Premultiplied color,
        bool closed) {
    const auto p = distinct(points, closed);
    const auto n = p.size();
    if (n < 2 || (closed && n < 3) || !(width > 0)) return;
    const float inner = std::max(0.f, width / 2 - feather_half_width), outer = width / 2 + feather_half_width;
    const Premultiplied core = width >= 1 ? color : scaled(color, width), clear{0, 0, 0, 0};
    const auto segments = closed ? n : n - 1;
    std::vector<Vec> normals(segments);
    for (std::size_t k = 0; k < segments; ++k) normals[k] = unit_normal(p[k], p[(k + 1) % n]);
    const auto base = mesh.vertices.size();
    for (std::size_t i = 0; i < n; ++i) {
        Vec offset;
        if (closed) offset = miter(normals[(i + n - 1) % n], normals[i]);
        else if (i == 0) offset = normals.front();
        else if (i == n - 1) offset = normals.back();
        else offset = miter(normals[i - 1], normals[i]);
        add_vertex(mesh, p[i] + offset * outer, clear);
        add_vertex(mesh, p[i] + offset * inner, core);
        add_vertex(mesh, p[i] - offset * inner, core);
        add_vertex(mesh, p[i] - offset * outer, clear);
    }
    for (std::size_t k = 0; k < segments; ++k) {
        const auto a = base + 4 * k, b = base + 4 * ((k + 1) % n);
        for (std::size_t s = 0; s < 3; ++s) add_quad(mesh, a + s, b + s, b + s + 1, a + s + 1);
    }
    if (closed) return;
    // Each end fades over half a pixel along the stroke.
    const auto cap = [&](std::size_t i, Vec outward) {
        const auto end = base + 4 * i, start = mesh.vertices.size();
        for (std::size_t s = 0; s < 4; ++s) add_vertex(mesh, mesh.vertices[end + s].position + outward * 0.5f, clear);
        for (std::size_t s = 0; s < 3; ++s) add_quad(mesh, end + s, start + s, start + s + 1, end + s + 1);
    };
    cap(0, (p[0] - p[1]).Normalise());
    cap(n - 1, (p[n - 1] - p[n - 2]).Normalise());
}

void flatten_bezier(CanvasPoint a, CanvasPoint b, CanvasPoint c, CanvasPoint d, std::vector<CanvasPoint>& out) {
    const auto distance = [](CanvasPoint from, CanvasPoint to) { return std::hypot(to.x - from.x, to.y - from.y); };
    const double length = distance(a, b) + distance(b, c) + distance(c, d);
    const int segments = std::isfinite(length) ? std::clamp(int(std::ceil(std::min(length, 1e6) / 6)), 4, 64) : 64;
    for (int i = 1; i <= segments; ++i) {
        const double t = double(i) / segments, u = 1 - t;
        const double wa = u * u * u, wb = 3 * u * u * t, wc = 3 * u * t * t, wd = t * t * t;
        out.push_back({wa * a.x + wb * b.x + wc * c.x + wd * d.x, wa * a.y + wb * b.y + wc * c.y + wd * d.y});
    }
}

int rounded_corner_segments(double radius) { return std::clamp(int(std::ceil(radius / 2)), 2, 12); }

std::vector<Vec> rounded_rect_outline(Rml::Rectanglef rect, float radius) {
    const float r = std::clamp(radius, 0.f, std::min(rect.Width(), rect.Height()) / 2);
    if (!(r > 0)) return {rect.TopLeft(), rect.TopRight(), rect.BottomRight(), rect.BottomLeft()};
    const int segments = rounded_corner_segments(r);
    const Vec centres[] = {{rect.Right() - r, rect.Top() + r}, {rect.Right() - r, rect.Bottom() - r},
        {rect.Left() + r, rect.Bottom() - r}, {rect.Left() + r, rect.Top() + r}};
    std::vector<Vec> out;
    out.reserve(4 * (segments + 1));
    for (int corner = 0; corner < 4; ++corner)
        for (int s = 0; s <= segments; ++s) {
            const float angle = pi / 2 * (corner - 1 + float(s) / segments);
            out.push_back(centres[corner] + Vec{std::cos(angle), std::sin(angle)} * r);
        }
    return out;
}

void add_snapped_rect(Rml::Mesh& mesh, Rml::Rectanglef rect, Premultiplied fill) {
    const float left = std::round(rect.Left()), top = std::round(rect.Top());
    const float right = std::round(rect.Right()), bottom = std::round(rect.Bottom());
    if (!(right > left) || !(bottom > top)) return;
    const auto base = mesh.vertices.size();
    add_vertex(mesh, {left, top}, fill);
    add_vertex(mesh, {right, top}, fill);
    add_vertex(mesh, {right, bottom}, fill);
    add_vertex(mesh, {left, bottom}, fill);
    add_quad(mesh, base, base + 1, base + 2, base + 3);
}

void add_snapped_rect_stroke(Rml::Mesh& mesh, Rml::Rectanglef rect, float width, Premultiplied color) {
    const float left = std::round(rect.Left()), top = std::round(rect.Top());
    const float right = std::round(rect.Right()), bottom = std::round(rect.Bottom());
    const float s = std::max(1.f, std::round(width));
    if (right - left <= 2 * s || bottom - top <= 2 * s) {
        add_snapped_rect(mesh, Rml::Rectanglef::FromCorners({left, top}, {right, bottom}), color);
        return;
    }
    add_snapped_rect(mesh, Rml::Rectanglef::FromCorners({left, top}, {right, top + s}), color);
    add_snapped_rect(mesh, Rml::Rectanglef::FromCorners({left, bottom - s}, {right, bottom}), color);
    add_snapped_rect(mesh, Rml::Rectanglef::FromCorners({left, top + s}, {left + s, bottom - s}), color);
    add_snapped_rect(mesh, Rml::Rectanglef::FromCorners({right - s, top + s}, {right, bottom - s}), color);
}

}
