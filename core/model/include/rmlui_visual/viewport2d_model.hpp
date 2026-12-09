#pragma once

#include <rmlui_visual/polygon2d.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace rmlui_visual {

struct Rgba8 {
    std::uint8_t r = 0, g = 0, b = 0, a = 255;
    bool operator==(const Rgba8& other) const;
    bool operator!=(const Rgba8& other) const { return !(*this == other); }
};

enum class TilePixelFormat { RGBA8, R8, R16UInt, R32F, R8UInt, R16Label };

struct TileCoord2D {
    int level = 0, tx = 0, ty = 0, plane_z = 0, plane_t = 0;
    bool operator==(const TileCoord2D& other) const;
    bool operator!=(const TileCoord2D& other) const { return !(*this == other); }
    bool operator<(const TileCoord2D& other) const;
};

struct TileData2D {
    std::uint32_t width = 0, height = 0, stride_bytes = 0;
    TilePixelFormat format = TilePixelFormat::RGBA8;
    std::uint64_t revision = 0;
    std::vector<std::uint8_t> pixels;
};

struct Viewport2DBounds {
    double min_x = 0, min_y = 0, max_x = 0, max_y = 0;
};

struct Viewport2DCamera {
    double center_x = 0, center_y = 0, zoom = 1.0, rotation_deg = 0.0;
    int plane_z = 0, plane_t = 0;

    // Positive rotation is clockwise with view y increasing downwards.
    Point2D world_to_view(double wx, double wy, double vw, double vh) const;
    Point2D view_to_world(double vx, double vy, double vw, double vh) const;
    void zoom_at(double vx, double vy, double vw, double vh, double factor);
    void pan(double dx_view, double dy_view);
    void fit_bounds(const Viewport2DBounds& bounds, double vw, double vh, double padding = 0);
};

struct Viewport2DChannelLut {
    std::string id, label;
    double min_val = 0.0, max_val = 1.0, gamma = 1.0, opacity = 1.0;
    Rgba8 tint{255, 255, 255, 255};
    bool visible = true;
};

enum class Viewport2DBlendMode { Normal, Additive };
enum class Viewport2DLayerKind { Pyramid, LabelMask, Vector };

struct Viewport2DLayerSpec {
    std::string id, label;
    Viewport2DLayerKind kind = Viewport2DLayerKind::Pyramid;
    bool visible = true;
    double opacity = 1.0;
    Viewport2DBlendMode blend = Viewport2DBlendMode::Normal;
    double width = 0, height = 0, pixel_size = 1.0;
    int tile_size = 256;
    std::vector<double> level_scales;
    int max_level = 0;
    std::vector<Viewport2DChannelLut> channels;
    std::vector<Rgba8> palette;
    double outline_width_px = 1.0;
    std::string tile_url_template;
    std::uint64_t revision = 1;
};

enum class Viewport2DTool { Select, Rect, Ellipse, Polygon, Polyline, Points, Brush, VertexEdit, Measure };
enum class Viewport2DGeometryKind { Point, Points, Rect, Ellipse, Polygon, Polyline };

struct Viewport2DGeometry {
    Viewport2DGeometryKind kind = Viewport2DGeometryKind::Polygon;
    std::vector<Point2D> points;
    std::vector<std::vector<Point2D>> holes;
    std::string label;
};

struct Viewport2DVectorItem {
    std::string id, layer_id, label;
    Viewport2DGeometry geometry;
    Rgba8 fill{0, 0, 0, 0}, stroke{255, 255, 255, 255};
    Rgba8 selected_fill{255, 200, 0, 64}, selected_stroke{255, 220, 0, 255};
    float stroke_px = 1.5f, radius_px = 4.0f;
    bool selected = false, hit_testable = true;
};

struct Viewport2DState {
    std::string view_id;
    std::uint64_t revision = 0;
    Viewport2DCamera camera;
    Viewport2DTool active_tool = Viewport2DTool::Select;
    std::string unit_name = "um";
    double units_per_world = 1.0;
    std::vector<Viewport2DLayerSpec> layers;
    std::vector<Viewport2DVectorItem> vectors;
};

struct PlannedTile2D {
    int level = 0, tx = 0, ty = 0;
    double distance2 = 0.0;
};

// The layer dimensions are in full-resolution pixels. Each scale is the
// downsampling factor for the level at that index, regardless of list order.
// Without a list, level l uses 2^l. Pick the coarsest level whose pixels cover
// at most one device pixel, falling back to the finest. Equal scales favor the
// lower index. Intersect the rotated view bounds with the layer's half-open
// extent, then order tiles by squared world distance to the camera and (level, ty, tx).
std::vector<PlannedTile2D> plan_pyramid_tiles(const Viewport2DCamera& cam, const Viewport2DLayerSpec& layer,
    double view_w, double view_h, float dpr = 1.0f);

} // namespace rmlui_visual
