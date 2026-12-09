#pragma once

#include <array>
#include <vector>

namespace rmlui_visual {

struct Point2D {
    double x = 0.0;
    double y = 0.0;
};

struct Polygon2D {
    std::vector<Point2D> outer;
    std::vector<std::vector<Point2D>> holes;
};

double signed_area_2d(const std::vector<Point2D>& ring);
void normalize_ring_winding(std::vector<Point2D>& ring, bool counterclockwise = true);
std::vector<std::array<Point2D, 3>> triangulate_polygon2d(const Polygon2D& polygon);
// Ring edges are included. Polygon hole edges are excluded.
bool point_in_ring_2d(Point2D point, const std::vector<Point2D>& ring);
bool point_in_polygon2d(Point2D point, const Polygon2D& polygon);
double distance_to_polyline_2d(Point2D point, const std::vector<Point2D>& line, bool closed = false);

} // namespace rmlui_visual
