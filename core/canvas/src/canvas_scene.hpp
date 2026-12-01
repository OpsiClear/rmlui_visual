#pragma once

#include <rmlui_visual/canvas.hpp>

#include "canvas_text.hpp"
#include "canvas_theme.hpp"

#include <RmlUi/Core/Colour.h>
#include <RmlUi/Core/Geometry.h>
#include <RmlUi/Core/Texture.h>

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
    // The largest extent in dp that an item draws past its points: half a marker, a stroke's miter.
    double extent_dp = 0;
    // The distinct color IDs of its items.
    std::vector<std::string> colors;
    // Whether the layer holds Text items, whose tiles a font change drops, and their largest size_dp.
    bool text = false;
    double text_dp = 0;
    bool warned = false;
    std::unordered_map<TileKey, Tile, TileKeyHash> tiles;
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
    void set_selection(std::vector<std::string> ids);
    // The element's font family, size, style or weight changed.
    void fonts_changed();
    // The document's style sheets or the element's properties changed.
    void styles_changed();
    // Releases every tile's geometry, which belongs to the element's render manager.
    void drop_tiles();
    // Draws the visible tiles of every layer, building those that are missing.
    void render(Rml::Element& element, const CanvasView& view, CanvasStats& stats, const std::string& canvas_id);
};

}
