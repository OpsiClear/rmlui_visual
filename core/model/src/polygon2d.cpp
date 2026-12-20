#include "polygon2d_validation.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace rmlui_visual {
namespace {

using Ring = std::vector<Point2D>;

bool finite(Point2D p) {
    return std::isfinite(p.x) && std::isfinite(p.y);
}

bool same(Point2D a, Point2D b) {
    return a.x == b.x && a.y == b.y;
}

long double cross(Point2D a, Point2D b, Point2D c) {
    return (static_cast<long double>(b.x) - a.x) * (static_cast<long double>(c.y) - a.y) -
        (static_cast<long double>(b.y) - a.y) * (static_cast<long double>(c.x) - a.x);
}

bool on_segment(Point2D p, Point2D a, Point2D b) {
    return cross(a, b, p) == 0 && p.x >= std::min(a.x, b.x) && p.x <= std::max(a.x, b.x) &&
        p.y >= std::min(a.y, b.y) && p.y <= std::max(a.y, b.y);
}

bool intersects(Point2D a, Point2D b, Point2D c, Point2D d) {
    if (std::max(a.x, b.x) < std::min(c.x, d.x) || std::min(a.x, b.x) > std::max(c.x, d.x) ||
        std::max(a.y, b.y) < std::min(c.y, d.y) || std::min(a.y, b.y) > std::max(c.y, d.y))
        return false;
    const auto abc = cross(a, b, c), abd = cross(a, b, d);
    const auto cda = cross(c, d, a), cdb = cross(c, d, b);
    if (abc == 0 && on_segment(c, a, b)) return true;
    if (abd == 0 && on_segment(d, a, b)) return true;
    if (cda == 0 && on_segment(a, c, d)) return true;
    if (cdb == 0 && on_segment(b, c, d)) return true;
    return ((abc > 0 && abd < 0) || (abc < 0 && abd > 0)) &&
        ((cda > 0 && cdb < 0) || (cda < 0 && cdb > 0));
}

template<class Predicate>
bool any_edge(const Ring& ring, Predicate predicate) {
    for (std::size_t i = 0; i < ring.size(); ++i)
        if (predicate(ring[i], ring[(i + 1) % ring.size()])) return true;
    return false;
}

bool clean(Ring& ring, bool ccw) {
    if (!std::all_of(ring.begin(), ring.end(), finite)) return false;
    ring.erase(std::unique(ring.begin(), ring.end(), same), ring.end());
    if (ring.size() > 1 && same(ring.front(), ring.back())) ring.pop_back();
    for (bool changed = true; changed && ring.size() >= 3;) {
        changed = false;
        for (std::size_t i = 0; ring.size() >= 3 && i < ring.size();) {
            const auto n = ring.size();
            if (on_segment(ring[i], ring[(i + n - 1) % n], ring[(i + 1) % n])) {
                ring.erase(ring.begin() + i);
                if (i == 0 || i >= ring.size()) changed = true;
                else --i;
            } else {
                ++i;
            }
        }
    }
    if (ring.size() < 3) return false;
    const auto area = signed_area_2d(ring);
    if (!std::isfinite(area) || area == 0) return false;
    const auto n = ring.size();
    for (std::size_t i = 0; i < n; ++i) {
        const auto next = (i + 1) % n;
        if (cross(ring[i], ring[next], ring[(i + 2) % n]) == 0) return false;
        for (auto j = i + 2; j < n; ++j) {
            if ((j + 1) % n == i) continue;
            if (intersects(ring[i], ring[next], ring[j], ring[(j + 1) % n])) return false;
        }
    }
    normalize_ring_winding(ring, ccw);
    return true;
}

bool rings_intersect(const Ring& a, const Ring& b) {
    return any_edge(a, [&](Point2D p, Point2D q) {
        return any_edge(b, [&](Point2D r, Point2D s) { return intersects(p, q, r, s); });
    });
}

bool blocks_bridge(Point2D a, Point2D b, Point2D c, Point2D d) {
    if (!intersects(a, b, c, d)) return false;
    // Shared endpoints are valid unless the two segments overlap.
    if (same(a, c) || same(a, d) || same(b, c) || same(b, d)) {
        return cross(a, b, c) == 0 && cross(a, b, d) == 0 &&
            ((!same(c, a) && !same(c, b) && on_segment(c, a, b)) ||
             (!same(d, a) && !same(d, b) && on_segment(d, a, b)) ||
             (!same(a, c) && !same(a, d) && on_segment(a, c, d)) ||
             (!same(b, c) && !same(b, d) && on_segment(b, c, d)) ||
             ((same(a, c) || same(a, d)) && (same(b, c) || same(b, d))));
    }
    return true;
}

bool bridge_hole(Ring& perimeter, const Ring& hole, const Polygon2D& polygon) {
    // Search all visible vertex pairs. Favor short bridges, keeping ring order for ties.
    std::size_t outer_index = 0, hole_index = 0;
    double best = std::numeric_limits<double>::infinity();
    double best_sq = std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i < perimeter.size(); ++i) {
        for (std::size_t j = 0; j < hole.size(); ++j) {
            const auto a = perimeter[i], b = hole[j];
            const double dx = a.x - b.x, dy = a.y - b.y;
            const double dist_sq = dx * dx + dy * dy;
            if (dist_sq > best_sq) continue;
            const auto distance = std::hypot(dx, dy);
            if (distance >= best) continue;
            const auto blocked = [&](Point2D c, Point2D d) { return blocks_bridge(a, b, c, d); };
            if (any_edge(perimeter, blocked) ||
                std::any_of(polygon.holes.begin(), polygon.holes.end(),
                    [&](const Ring& ring) { return any_edge(ring, blocked); })) continue;
            if (!point_in_polygon2d({a.x * 0.5 + b.x * 0.5, a.y * 0.5 + b.y * 0.5}, polygon)) continue;
            // A repeated bridge endpoint has multiple wedges. Use the copy whose
            // interior wedge contains the new segment.
            const auto prev = perimeter[(i + perimeter.size() - 1) % perimeter.size()];
            const auto next = perimeter[(i + 1) % perimeter.size()];
            const bool left_in = cross(prev, a, b) >= 0;
            const bool left_out = cross(a, next, b) >= 0;
            if (cross(prev, a, next) > 0 ? !(left_in && left_out) : !(left_in || left_out)) continue;
            best = distance;
            best_sq = dist_sq;
            outer_index = i;
            hole_index = j;
        }
    }
    if (!std::isfinite(best)) return false;
    Ring walk;
    for (std::size_t i = 0; i <= hole.size(); ++i) walk.push_back(hole[(hole_index + i) % hole.size()]);
    walk.push_back(perimeter[outer_index]);
    perimeter.insert(perimeter.begin() + outer_index + 1, walk.begin(), walk.end());
    return true;
}

} // namespace

double signed_area_2d(const std::vector<Point2D>& ring) {
    long double area = 0;
    for (std::size_t i = 2; i < ring.size(); ++i) area += cross(ring.front(), ring[i - 1], ring[i]);
    return static_cast<double>(area * 0.5);
}

void normalize_ring_winding(std::vector<Point2D>& ring, bool counterclockwise) {
    const auto area = signed_area_2d(ring);
    if ((counterclockwise && area < 0) || (!counterclockwise && area > 0))
        std::reverse(ring.begin(), ring.end());
}

bool point_in_ring_2d(Point2D point, const std::vector<Point2D>& ring) {
    if (ring.size() < 3 || !finite(point)) return false;
    bool inside = false;
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const auto a = ring[i], b = ring[(i + 1) % ring.size()];
        if (!finite(a) || !finite(b)) return false;
        if (on_segment(point, a, b)) return true;
        if ((a.y > point.y) != (b.y > point.y) && (cross(a, b, point) > 0) == (b.y > a.y))
            inside = !inside;
    }
    return inside;
}

bool point_in_polygon2d(Point2D point, const Polygon2D& polygon) {
    return point_in_ring_2d(point, polygon.outer) && std::none_of(polygon.holes.begin(), polygon.holes.end(),
        [&](const Ring& hole) { return point_in_ring_2d(point, hole); });
}

bool detail::prepare_polygon2d(Polygon2D& domain) {
    if (!clean(domain.outer, true)) return false;
    for (std::size_t i = 0; i < domain.holes.size(); ++i) {
        auto& hole = domain.holes[i];
        if (!clean(hole, false) || !point_in_ring_2d(hole.front(), domain.outer) ||
            rings_intersect(hole, domain.outer)) return false;
        for (std::size_t j = 0; j < i; ++j) {
            const auto& other = domain.holes[j];
            if (rings_intersect(hole, other) || point_in_ring_2d(hole.front(), other) ||
                point_in_ring_2d(other.front(), hole)) return false;
        }
    }
    return true;
}

std::vector<std::array<Point2D, 3>> triangulate_polygon2d(const Polygon2D& polygon) {
    auto domain = polygon;
    if (!detail::prepare_polygon2d(domain)) return {};
    // Start with the rightmost holes so an unconnected hole cannot obstruct
    // the route from the current hole's rightmost vertex to the perimeter.
    const auto rightmost = [](const Ring& ring) {
        return std::max_element(ring.begin(), ring.end(),
            [](Point2D a, Point2D b) { return a.x < b.x; })->x;
    };
    std::stable_sort(domain.holes.begin(), domain.holes.end(),
        [&](const Ring& a, const Ring& b) { return rightmost(a) > rightmost(b); });
    auto ring = domain.outer;
    for (const auto& hole : domain.holes)
        if (!bridge_hole(ring, hole, domain)) return {};

    std::vector<std::array<Point2D, 3>> triangles;
    while (ring.size() > 3) {
        bool clipped = false;
        for (std::size_t i = 0; i < ring.size(); ++i) {
            const auto n = ring.size();
            const auto a = ring[(i + n - 1) % n], b = ring[i], c = ring[(i + 1) % n];
            if (on_segment(b, a, c) && !same(a, c) &&
                    std::count_if(ring.begin(), ring.end(), [&](Point2D p) { return same(p, b); }) == 1) {
                ring.erase(ring.begin() + i);
                clipped = true;
                break;
            }
            if (cross(a, b, c) <= 0) continue;
            const double min_x = std::min({a.x, b.x, c.x}), max_x = std::max({a.x, b.x, c.x});
            const double min_y = std::min({a.y, b.y, c.y}), max_y = std::max({a.y, b.y, c.y});
            const auto contains = [&](Point2D p) {
                if (p.x < min_x || p.x > max_x || p.y < min_y || p.y > max_y) return false;
                return !same(p, a) && !same(p, b) && !same(p, c) &&
                    cross(a, b, p) >= 0 && cross(b, c, p) >= 0 && cross(c, a, p) >= 0;
            };
            if (std::any_of(ring.begin(), ring.end(), contains)) continue;
            triangles.push_back({a, b, c});
            ring.erase(ring.begin() + i);
            clipped = true;
            break;
        }
        if (!clipped) return {};
    }
    const auto last = cross(ring[0], ring[1], ring[2]);
    if (last < 0) return {};
    if (last > 0) triangles.push_back({ring[0], ring[1], ring[2]});
    return triangles;
}

double distance_to_polyline_2d(Point2D point, const std::vector<Point2D>& line, bool closed) {
    double distance = std::numeric_limits<double>::infinity();
    if (line.empty() || !finite(point)) return distance;
    const auto segment = [&](Point2D a, Point2D b) {
        if (!finite(a) || !finite(b)) return;
        const double dx = b.x - a.x, dy = b.y - a.y;
        const double length = std::hypot(dx, dy);
        const double ux = length > 0 ? dx / length : 0;
        const double uy = length > 0 ? dy / length : 0;
        const double px = point.x - a.x, py = point.y - a.y;
        const double t = std::clamp(px * ux + py * uy, 0.0, length);
        distance = std::min(distance, std::hypot(px - t * ux, py - t * uy));
    };
    if (line.size() == 1 || closed) segment(line.back(), line.front());
    for (std::size_t i = 1; i < line.size(); ++i) segment(line[i - 1], line[i]);
    return distance;
}

} // namespace rmlui_visual
