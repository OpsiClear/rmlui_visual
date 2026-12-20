#pragma once

#include <rmlui_visual/canvas_types.hpp>
#include <rmlui_visual/polygon2d.hpp>

#include "canvas_text.hpp"
#include "canvas_theme.hpp"

#include <RmlUi/Core/Colour.h>
#include <RmlUi/Core/Geometry.h>
#include <RmlUi/Core/Rectangle.h>
#include <RmlUi/Core/Texture.h>
#include <RmlUi/Core/Vector2.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Rml {
class Element;
class RenderManager;
}

namespace rmlui_visual {

// A rectangle in content coordinates, edges included.
struct ContentRect {
    double left = 0, top = 0, right = 0, bottom = 0;
};

// What any item may draw past its extent_dp, in device pixels: the feather, a feathered miter, an end cap and a
// snapped edge.
inline constexpr double canvas_fixed_extent_px = 4;

// Test hook: the items LayerIndex::query() examined, each once per query.
inline std::size_t canvas_index_visits = 0;
// Test hook: the IDs CanvasScene::set_selection() sorted.
inline std::size_t canvas_selection_sorted = 0;
// Test hook: the widget items CanvasScene::widget_items() examined.
inline std::size_t canvas_widget_visits = 0;
// Test hook: the accessible items CanvasScene::neighbor() examined.
inline std::size_t canvas_neighbor_visits = 0;

// Where the canvas's pixels are. A content point p is at scene pixel S(p) = (p.x * sx, p.y * sy), and scene pixel q at
// framebuffer pixel q + base: every tile moves by that one whole-pixel translation.
struct CanvasPlacement {
    double ratio = 1, sx = 1, sy = 1, base_x = 0, base_y = 0;
    // The content box's offset in framebuffer pixels.
    Rml::Vector2f offset;
    // The content box, rounded to whole pixels, clipped by the element's ancestors: where the canvas draws.
    Rml::Rectanglei clip;

    // View dp to framebuffer pixels and back.
    CanvasPoint framebuffer(CanvasPoint view) const {
        return {offset.x + view.x * ratio, offset.y + view.y * ratio};
    }
    CanvasPoint view(CanvasPoint framebuffer) const {
        return {(framebuffer.x - offset.x) / ratio, (framebuffer.y - offset.y) / ratio};
    }
    bool visible(CanvasPoint framebuffer) const {
        return framebuffer.x >= clip.Left() && framebuffer.x < clip.Right() && framebuffer.y >= clip.Top() &&
            framebuffer.y < clip.Bottom();
    }
};

// None while the element has no context or no content, or the view is too far out for whole pixels.
std::optional<CanvasPlacement> canvas_placement(Rml::Element& element, const CanvasView& view);

// Maps content to the pixels of one tile: S(p) minus the tile's origin, in doubles.
struct TileSpace {
    double sx = 1, sy = 1, ox = 0, oy = 0, ratio = 1;

    CanvasPoint px(CanvasPoint p) const { return {p.x * sx - ox, p.y * sy - oy}; }
};

// The tile of the placement that holds a scene pixel.
TileSpace tile_at(const CanvasPlacement& placement, CanvasPoint scene);

// A rectangle in pixels. A point is inside when left <= x < right and top <= y < bottom, so a whole-pixel box holds
// exactly the pixel columns and rows it covers.
struct PixelBox {
    double left = 0, top = 0, right = 0, bottom = 0;
};

// Hit testing with the drawing's own geometry, in the tile's pixels: whether the point q is on the item, or within
// slop_px of a marker or a line.
bool hits_item(const TileSpace& space, const CanvasItem& item, CanvasPoint q, double slop_px);
// The pixels the item draws over, in the tile's pixels.
PixelBox item_pixel_box(const TileSpace& space, const CanvasItem& item);

// A uniform grid of g x g buckets over a layer's content bounds, g = std::clamp(int(std::sqrt(n / 4.0)), 1, 256).
// Each item is in every bucket its bounds meet, except that an item meeting more than large_item_buckets buckets
// goes in a list every query reads, so identical or very long items cannot multiply the index.
struct LayerIndex {
    static constexpr std::size_t large_item_buckets = 32;

    std::vector<ContentRect> bounds;
    ContentRect extent;
    int g = 1;
    std::vector<std::vector<std::uint32_t>> buckets;
    std::vector<std::uint32_t> large;
    mutable std::vector<std::uint32_t> stamps;
    mutable std::uint32_t stamp = 0;

    void build(const std::vector<CanvasItem>& items);
    // The items whose bounds meet r, in ascending order.
    void query(const ContentRect& r, std::vector<std::size_t>& out) const;
};

// One tile's geometry in tile-local device pixels.
struct Tile {
    Rml::Geometry shapes;
    // Glyph meshes per atlas texture, drawn above the shapes.
    std::vector<std::pair<Rml::Texture, Rml::Geometry>> text;
    // Each text pixel size the tile used, with the face's atlas version its meshes belong to.
    std::vector<std::pair<int, int>> uses;
    // The items past canvas_max_mesh_vertices, reported each frame the tile is drawn.
    std::size_t dropped = 0;
    // The text lookups of the build that took the nearest kept size, reported each frame the tile is drawn.
    std::size_t fallbacks = 0;
    // How far past the tile its item query reached, in device pixels.
    double grow = 0;
};

struct TileKey {
    std::int64_t i = 0, j = 0;
    bool operator==(const TileKey& other) const { return i == other.i && j == other.j; }
};

struct TileKeyHash {
    std::size_t operator()(const TileKey& key) const {
        return std::hash<std::int64_t>()(key.i) ^ (std::hash<std::int64_t>()(key.j) * 0x9e3779b97f4a7c15ull);
    }
};

struct SceneLayer {
    int order = 0;
    CanvasLayer items;
    LayerIndex index;
    // Item ID to position, viewing the IDs of items.
    std::unordered_map<std::string_view, std::size_t> positions;
    std::unordered_map<std::size_t, std::vector<std::array<Point2D, 3>>> polygon_triangles;
    // The largest extent in dp that an item draws past its points: half a marker, a stroke's miter.
    double extent_dp = 0;
    // The distinct color IDs of its items.
    std::vector<std::string> colors;
    // The positions of its widget items.
    std::vector<std::size_t> widgets;
    // Whether the layer holds Text items, whose tiles a font change drops, and their largest size_dp.
    bool text = false;
    double text_dp = 0;
    bool warned = false;
    std::unordered_map<TileKey, Tile, TileKeyHash> tiles;
};

// An accessible item for keyboard steps: its points' bounds, half a Marker's size, its centre and drawing position.
struct NeighborEntry {
    ContentRect bounds;
    double marker_dp = 0;
    CanvasPoint centre;
    std::size_t draw = 0;
    const std::string* id = nullptr;
};

// Every layer's accessible items by centre y, then centre x, then drawing order, with the largest half height of their
// bounds and the largest half marker, which bound how far a row's centres spread, and the first and last by top, then
// left, then drawing order.
struct NeighborOrder {
    std::vector<NeighborEntry> entries;
    std::unordered_map<std::string_view, std::size_t> positions;
    double half_height = 0, marker_dp = 0;
    std::size_t first = 0, last = 0;
};

// Test hook: the build passes a frame runs before it leaves tiles whose font atlas keeps changing to the next frame.
inline int canvas_build_passes = 3;

// The layers of one canvas and their retained tiles.
class CanvasScene {
    std::map<std::string, SceneLayer, std::less<>> layers_;
    std::vector<std::string> selection_;
    // The state the built tiles belong to; a change drops them all.
    Rml::RenderManager* manager_ = nullptr;
    double ratio_ = 0, scale_x_ = 0, scale_y_ = 0;
    CanvasTheme theme_;
    std::vector<std::size_t> found_;
    CanvasText text_;
    // Set when the element's font properties changed, which also follows RmlUi releasing its font faces.
    bool fonts_changed_ = false;
    bool font_warned_ = false;
    // Set when the document's style sheets or the element's properties changed, so variables that read nothing are read
    // again.
    bool styles_changed_ = true;
    // Built when a step first needs it after a layer change.
    mutable std::optional<NeighborOrder> neighbors_;

    // How far past a tile its item query reaches, in device pixels.
    double grow_px(const SceneLayer& layer) const;
    void drop_item_tiles(SceneLayer& layer, std::size_t position);
    void drop_text_tiles();
    // Drops the text tiles whose item query reached less far than their layer now needs.
    void drop_short_text_tiles();
    // Drops the tiles whose text belongs to an atlas that changed since they were built; false when none changed.
    bool drop_stale_text();
    void build(Rml::RenderManager& manager, SceneLayer& layer, TileKey key, Tile& tile, CanvasStats& stats,
            const std::string& canvas_id);

public:
    void set_layer(std::string_view name, int order, CanvasLayer items);
    bool remove_layer(std::string_view name);
    void set_selection(const std::vector<std::string>& ids);
    // The element's font family, size, style or weight changed.
    void fonts_changed();
    // The document's style sheets or the element's properties changed.
    void styles_changed();
    // Releases every tile's geometry, which belongs to the element's render manager.
    void drop_tiles();
    // Draws the visible tiles of every layer, building those that are missing.
    void render(Rml::Element& element, const CanvasView& view, CanvasStats& stats, const std::string& canvas_id);

    // The layers in drawing order: ascending order, then name.
    std::vector<const SceneLayer*> drawing_order() const;
    const CanvasItem* find(std::string_view id) const;
    // The items of the layer that holds the item; null for an unknown ID.
    CanvasLayer layer_items(std::string_view id) const;
    // The item's points' bounds in content coordinates.
    const ContentRect* content_bounds(std::string_view id) const;
    // The topmost hit-testable item at a framebuffer point inside the placement's clip, or null.
    const CanvasItem* hit(const CanvasPlacement& placement, CanvasPoint framebuffer) const;
    // The hit-testable items whose pixels meet a framebuffer rectangle, edges included, in drawing order.
    std::vector<std::string> hit_rect(const CanvasPlacement& placement, const PixelBox& framebuffer) const;
    // The item's pixels in the framebuffer.
    PixelBox item_box(const CanvasPlacement& placement, const CanvasItem& item) const;
    // The items with an accessible name whose pixels meet the placement's clip with some area, in drawing order, with
    // those pixels clipped to it.
    std::vector<std::pair<const CanvasItem*, PixelBox>> accessible_items(const CanvasPlacement& placement) const;
    bool selected(std::string_view id) const;
    // The widget items whose content bounds meet the rectangle, in drawing order.
    std::vector<const CanvasItem*> widget_items(const ContentRect& rect) const;
    // Whether any layer holds a widget item.
    bool has_widget_items() const;
    const NeighborOrder& neighbor_order() const;
    std::optional<std::string> neighbor(std::string_view from, CanvasKey direction, const CanvasView& view) const;
};

}
