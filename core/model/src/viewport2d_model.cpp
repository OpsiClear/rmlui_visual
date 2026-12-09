#include <rmlui_visual/viewport2d_model.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <tuple>

namespace rmlui_visual {
namespace {

bool positive(double value) {
    return value > 0 && std::isfinite(value);
}

Point2D rotate(double x, double y, double degrees) {
    constexpr double radians_per_degree = 0.01745329251994329577;
    const auto angle = std::remainder(degrees, 360.0) * radians_per_degree;
    const auto cosine = std::cos(angle), sine = std::sin(angle);
    return {x * cosine - y * sine, x * sine + y * cosine};
}

} // namespace

bool Rgba8::operator==(const Rgba8& other) const {
    return std::tie(r, g, b, a) == std::tie(other.r, other.g, other.b, other.a);
}

bool TileCoord2D::operator==(const TileCoord2D& other) const {
    return std::tie(level, tx, ty, plane_z, plane_t) ==
        std::tie(other.level, other.tx, other.ty, other.plane_z, other.plane_t);
}

bool TileCoord2D::operator<(const TileCoord2D& other) const {
    return std::tie(level, tx, ty, plane_z, plane_t) <
        std::tie(other.level, other.tx, other.ty, other.plane_z, other.plane_t);
}

Point2D Viewport2DCamera::world_to_view(double wx, double wy, double vw, double vh) const {
    const auto point = rotate((wx - center_x) * zoom, (wy - center_y) * zoom, rotation_deg);
    return {point.x + vw * 0.5, point.y + vh * 0.5};
}

Point2D Viewport2DCamera::view_to_world(double vx, double vy, double vw, double vh) const {
    const auto point = rotate((vx - vw * 0.5) / zoom, (vy - vh * 0.5) / zoom, -rotation_deg);
    return {center_x + point.x, center_y + point.y};
}

void Viewport2DCamera::zoom_at(double vx, double vy, double vw, double vh, double factor) {
    if (!positive(zoom) || !positive(factor) || !positive(zoom * factor)) return;
    const auto before = view_to_world(vx, vy, vw, vh);
    auto next = *this;
    next.zoom *= factor;
    const auto after = next.view_to_world(vx, vy, vw, vh);
    next.center_x += before.x - after.x;
    next.center_y += before.y - after.y;
    if (std::isfinite(next.center_x) && std::isfinite(next.center_y)) *this = next;
}

void Viewport2DCamera::pan(double dx_view, double dy_view) {
    if (!positive(zoom)) return;
    const auto delta = rotate(dx_view / zoom, dy_view / zoom, -rotation_deg);
    const auto x = center_x - delta.x, y = center_y - delta.y;
    if (!std::isfinite(x) || !std::isfinite(y)) return;
    center_x = x;
    center_y = y;
}

void Viewport2DCamera::fit_bounds(const Viewport2DBounds& bounds, double vw, double vh, double padding) {
    const auto width = bounds.max_x - bounds.min_x, height = bounds.max_y - bounds.min_y;
    const auto w = vw - 2 * padding, h = vh - 2 * padding;
    if (!positive(w) || !positive(h) || !positive(width) || !positive(height) || padding < 0) return;
    const auto a = rotate(width, 0, rotation_deg), b = rotate(0, height, rotation_deg);
    const auto fitted = std::min(w / (std::abs(a.x) + std::abs(b.x)),
        h / (std::abs(a.y) + std::abs(b.y)));
    const auto x = bounds.min_x + width * 0.5, y = bounds.min_y + height * 0.5;
    if (!positive(fitted) || !std::isfinite(x) || !std::isfinite(y)) return;
    center_x = x;
    center_y = y;
    zoom = fitted;
}

std::vector<PlannedTile2D> plan_pyramid_tiles(const Viewport2DCamera& cam, const Viewport2DLayerSpec& layer,
        double view_w, double view_h, float dpr) {
    if (!positive(view_w) || !positive(view_h) || !layer.visible || !positive(layer.width) ||
        !positive(layer.height) || layer.tile_size <= 0 || !positive(cam.zoom) ||
        !positive(layer.pixel_size) || !positive(dpr)) return {};
    const double width = layer.width * layer.pixel_size, height = layer.height * layer.pixel_size;
    if (!positive(width) || !positive(height)) return {};

    const double target = 1.0 / (cam.zoom * dpr * layer.pixel_size);
    double scale = 0;
    int level = 0;
    if (layer.level_scales.empty()) {
        if (layer.max_level < 0) return {};
        constexpr int largest_power = std::numeric_limits<double>::max_exponent - 1;
        const auto power = target >= 1 ? std::ilogb(std::min(target, std::numeric_limits<double>::max())) : 0;
        level = std::min({power, layer.max_level, largest_power});
        scale = std::ldexp(1.0, level);
    } else {
        for (std::size_t i = 0; i < layer.level_scales.size(); ++i) {
            const auto candidate = layer.level_scales[i];
            if (!positive(candidate)) continue;
            const bool fits = candidate <= target;
            const bool better = scale == 0 || (fits ? scale > target || candidate > scale :
                scale > target && candidate < scale);
            if (better) {
                level = static_cast<int>(i);
                scale = candidate;
            }
        }
    }
    const std::array<Point2D, 4> corners{cam.view_to_world(0, 0, view_w, view_h),
        cam.view_to_world(view_w, 0, view_w, view_h), cam.view_to_world(0, view_h, view_w, view_h),
        cam.view_to_world(view_w, view_h, view_w, view_h)};
    Viewport2DBounds bounds{width, height, 0, 0};
    for (const auto p : corners) {
        if (!std::isfinite(p.x) || !std::isfinite(p.y)) return {};
        bounds.min_x = std::min(bounds.min_x, p.x);
        bounds.min_y = std::min(bounds.min_y, p.y);
        bounds.max_x = std::max(bounds.max_x, p.x);
        bounds.max_y = std::max(bounds.max_y, p.y);
    }
    bounds.min_x = std::max(0.0, bounds.min_x);
    bounds.min_y = std::max(0.0, bounds.min_y);
    bounds.max_x = std::min(width, bounds.max_x);
    bounds.max_y = std::min(height, bounds.max_y);
    if (bounds.min_x >= bounds.max_x || bounds.min_y >= bounds.max_y) return {};

    constexpr int cap = 4096;
    const auto max_tile = static_cast<double>(std::numeric_limits<int>::max());
    const auto tile_range = [&](double candidate) {
        const auto span = layer.tile_size * layer.pixel_size * candidate;
        if (!positive(span)) return std::array<double, 4>{0, 0, -1, -1};
        return std::array<double, 4>{std::floor(bounds.min_x / span), std::floor(bounds.min_y / span),
            std::min(max_tile, std::ceil(bounds.max_x / span) - 1),
            std::min(max_tile, std::ceil(bounds.max_y / span) - 1)};
    };
    const auto count = [](const std::array<double, 4>& range) {
        return std::max(0.0, range[2] - range[0] + 1) * std::max(0.0, range[3] - range[1] + 1);
    };
    auto range = tile_range(scale);
    if (count(range) > cap) {
        std::vector<int> candidates;
        if (layer.level_scales.empty()) {
            for (int i = level + 1; i <= std::min(layer.max_level, 1023); ++i) candidates.push_back(i);
        } else {
            for (std::size_t i = 0; i < layer.level_scales.size(); ++i) {
                const auto candidate = layer.level_scales[i];
                if (positive(candidate) && candidate > scale) candidates.push_back(static_cast<int>(i));
            }
            std::stable_sort(candidates.begin(), candidates.end(), [&](int a, int b) {
                return layer.level_scales[a] < layer.level_scales[b];
            });
        }
        for (const int candidate_level : candidates) {
            const auto candidate = layer.level_scales.empty() ? std::ldexp(1.0, candidate_level) :
                layer.level_scales[candidate_level];
            const auto next = tile_range(candidate);
            if (count(next) == 0) continue;
            scale = candidate;
            level = candidate_level;
            range = next;
            if (count(range) <= cap) break;
        }
    }
    auto [first_x, first_y, last_x, last_y] = range;
    if (first_x > last_x || first_y > last_y) return {};
    const auto span = layer.tile_size * layer.pixel_size * scale;
    if (count(range) > cap) {
        const auto columns = std::min(last_x - first_x + 1, std::max(64.0, std::floor(cap / (last_y - first_y + 1))));
        const auto rows = std::min(last_y - first_y + 1, std::floor(cap / columns));
        first_x = std::clamp(std::floor(cam.center_x / span) - std::floor(columns / 2), first_x, last_x - columns + 1);
        first_y = std::clamp(std::floor(cam.center_y / span) - std::floor(rows / 2), first_y, last_y - rows + 1);
        last_x = first_x + columns - 1;
        last_y = first_y + rows - 1;
    }
    std::vector<PlannedTile2D> result;
    result.reserve(static_cast<std::size_t>((last_x - first_x + 1) * (last_y - first_y + 1)));
    for (auto y = static_cast<std::int64_t>(first_y); y <= last_y; ++y) {
        for (auto x = static_cast<std::int64_t>(first_x); x <= last_x; ++x) {
            const double left = x * span, top = y * span;
            const auto dx = left + std::min(span, width - left) * 0.5 - cam.center_x;
            const auto dy = top + std::min(span, height - top) * 0.5 - cam.center_y;
            result.push_back({level, static_cast<int>(x), static_cast<int>(y), dx * dx + dy * dy});
        }
    }
    std::sort(result.begin(), result.end(), [](const auto& a, const auto& b) {
        return std::tie(a.distance2, a.level, a.ty, a.tx) < std::tie(b.distance2, b.level, b.ty, b.tx);
    });
    return result;
}

} // namespace rmlui_visual
