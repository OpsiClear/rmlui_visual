#pragma once

#include <rmlui_visual/canvas_types.hpp>
#include <rmlui_visual/polygon2d.hpp>

#include <RmlUi/Core/Colour.h>
#include <RmlUi/Core/Mesh.h>
#include <RmlUi/Core/Rectangle.h>
#include <RmlUi/Core/Vector2.h>

#include <vector>

namespace rmlui_visual {

// Geometry builders in device pixels. Sloped and curved edges get a feather of one pixel: a band that fades to
// transparent, so both renderers draw the same coverage without relying on multisampling. Axis-aligned rectangles are
// snapped to whole pixels instead and drawn hard.

// Half the feather band, in device pixels, on each side of an edge.
inline constexpr float feather_half_width = 0.5f;

// A convex outline, either winding, whose inradius is at least feather_half_width; a thinner one would invert its
// core. The solid core is the outline offset inward by 0.5 px; a ring from there to 0.5 px outward fades to
// transparent, covering one pixel of edge.
void add_feathered_fill(Rml::Mesh& mesh, const std::vector<Rml::Vector2f>& outline, Rml::ColourbPremultiplied color);
// Offsets a convex outline, outward for a positive distance. Each vertex moves along the normalised sum of its two
// edge normals scaled by 1 / cos(half angle), clamped to 4x, so the band keeps its width at corners.
std::vector<Rml::Vector2f> offset_outline(const std::vector<Rml::Vector2f>& outline, float distance);
// A stroke of width px along points, with a miter at each joint (clamped to 4x). For a width of at least 1 px the core
// is at ±(width / 2 - 0.5) in the full color and the fringe at ±(width / 2 + 0.5) transparent; a thinner stroke has
// its core on the centre line, with the color scaled by the width. An open stroke's ends fade over half a pixel.
void add_feathered_polyline(Rml::Mesh& mesh, const std::vector<Rml::Vector2f>& points, float width,
        Rml::ColourbPremultiplied color, bool closed = false);
// Flattens a cubic Bezier into std::clamp(int(std::ceil(control_polygon_length / 6)), 4, 64) segments, appending
// every point after a.
void flatten_bezier(CanvasPoint a, CanvasPoint b, CanvasPoint c, CanvasPoint d, std::vector<CanvasPoint>& out);
// The segments of a rounded corner of the radius: std::clamp(int(std::ceil(radius / 2)), 2, 12).
int rounded_corner_segments(double radius);
// The outline of a rectangle with corners of the radius, each with rounded_corner_segments(radius) segments; a radius
// of 0 gives the four corners.
std::vector<Rml::Vector2f> rounded_rect_outline(Rml::Rectanglef rect, float radius);
// Edges rounded to whole pixels, no feather.
void add_snapped_rect(Rml::Mesh& mesh, Rml::Rectanglef rect, Rml::ColourbPremultiplied fill);
// A stroke of std::max(1, std::round(width)) px inside the snapped rectangle, filling it when it is thinner than two
// strokes.
void add_snapped_rect_stroke(Rml::Mesh& mesh, Rml::Rectanglef rect, float width, Rml::ColourbPremultiplied color);
// Whole-pixel box or centre. Sample the feather in local coordinates so translating the shape cannot change its ink.
void add_snapped_rounded_rect(Rml::Mesh& mesh, Rml::Rectanglef rect, int radius, int border,
    Rml::ColourbPremultiplied fill, Rml::ColourbPremultiplied stroke);
void add_snapped_diamond(Rml::Mesh& mesh, Rml::Vector2f centre, double half, double width,
    Rml::ColourbPremultiplied fill, Rml::ColourbPremultiplied stroke);
void add_clipped_triangle(Rml::Mesh& mesh, const std::array<Point2D, 3>& triangle,
    double low, double high, Rml::ColourbPremultiplied color);

}
