#pragma once

#include <rmlui_visual/polygon2d.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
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
    // Overview source pixels before downsampling: 1 to 67108864, default 4194304.
    std::optional<std::uint64_t> overview_source_pixel_limit = std::nullopt;
    // Full-layer RGBA8 web preview and navigator (level/x/y = 0, same plane and revision).
    // Leave empty to use a bounded pyramid mosaic when available.
    std::string overview_tile_url_template{};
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
    bool selected = false, hit_testable = true, editable = true;
    // Opt in to displaying the item's literal label at this world-space point.
    std::optional<Point2D> label_anchor{};
};

struct Viewport2DLabelBox {
    double x, y, width, height;
};

// One pass per view in priority order (selected first, stable within each group).
// Anchors and returned clipping boxes are in logical pixels from the view's top left.
class Viewport2DLabelLayout {
public:
    static constexpr std::size_t max_labels = 128;

    Viewport2DLabelLayout(double width, double height, double line_height, double dpr = 1);
    std::optional<Viewport2DLabelBox> place(Point2D screen_anchor);
    bool full() const { return count_ == origins_px_.size(); }

private:
    double width_, height_, dpr_;
    double box_width_ = 0, box_height_ = 0, gap_ = 0;
    double pitch_x_px_ = 0, pitch_y_px_ = 0;
    std::array<Point2D, max_labels> origins_px_;
    std::size_t count_ = 0;
};

struct Viewport2DRuler {
    std::string label;
    double pixels = 0;
};

struct Viewport2DScale {
    double x, y;
    std::string unit;

    std::string distance(Point2D delta) const;
    std::string pixel_size(double world_per_pixel = 1) const;
    Viewport2DRuler ruler(double view_width, double zoom, double rotation_deg = 0) const;
};

std::string viewport2d_zoom_percent(double zoom);

struct Viewport2DState {
    std::string view_id;
    std::uint64_t revision = 0;
    Viewport2DCamera camera;
    Viewport2DTool active_tool = Viewport2DTool::Select;
    std::string unit_name = "um";
    double units_per_world = 1.0;
    std::vector<Viewport2DLayerSpec> layers;
    std::vector<Viewport2DVectorItem> vectors;
    bool report_size = false; // Request web resize commands in CSS pixels.
    bool read_only = false;
    std::string empty_message;
    std::string fit_layer_id; // Fit this layer to each viewport until a manual camera takes over.
    bool modified = false;
    // Physical spacing along each world axis. Older clients receive scalar pixels for non-square spacing.
    std::optional<Point2D> microns_per_world{};
    std::string source_scale_caption{}; // Host-provided acquisition scale, never a zoom factor.
    // Opt in from the first publication. Change only for host overrides, not echoes of client navigation.
    std::optional<std::uint32_t> camera_epoch{};

    Viewport2DScale scale() const;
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
