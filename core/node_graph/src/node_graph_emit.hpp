#pragma once

#include "node_graph_renderer.hpp"
#include "node_graph_routing.hpp"

#include <rmlui_visual/visual_layout.hpp>

#include <RmlUi/Core/FontEngineInterface.h>
#include <RmlUi/Core/Types.h>

#include <algorithm>
#include <array>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace rmlui_visual {

inline constexpr double kTwoPi = 6.28318530717958647692;
inline constexpr std::size_t kNoItem = std::numeric_limits<std::size_t>::max();

struct GraphFont {
  double line;
  double pixels_per_unit;
  float size;
  bool bold;
  mutable Rml::FontFaceHandle face = 0;
};

struct GraphHeading {
  const GraphFont *font;
  std::string_view text;
  double advance;
};

struct GraphRowInk {
  const GraphRow *row;
  design::Metric cells;
  double pad;
};

struct GraphDetail {
  GraphZoomLod lod;
  double scale;
  double dp;
  design::Projection layout;
  Rml::Element *element;
  double ratio;
  GraphFont small;
  GraphFont detail_floor;
  GraphFont body;
  GraphFont title;
  mutable Rml::String family;

  // Reuse measured cells across cards in this scene. Canvas caches the
  // projected font slots.
  std::vector<GraphRowInk> rows;
  bool identity_visible = false;
  std::size_t title_item = kNoItem;
  std::size_t tag_item = kNoItem;

  GraphDetail(const Canvas &canvas, GraphZoomLod level, double zoom);

  GraphFont font(double size, bool bold) const {
    return {(size + design::leading) * dp, scale * ratio,
            static_cast<float>(size), bold};
  }
  bool compact() const { return lod >= GraphZoomLod::Overview; }
  bool summary() const { return lod >= GraphZoomLod::Standard; }
  bool full() const { return lod == GraphZoomLod::Detail; }
  // A reserved band needs room for the ink and its two strokes, not leading.
  double band_line() const { return (small.size + 2 * design::stroke) * dp; }

  double width(std::string_view text, const GraphFont &f) const;
  bool readable(std::string_view text, double w, const GraphFont &f,
                int minimum = 3, double measured = -1) const;
  GraphHeading fit_title(std::string_view text, double w, double h, bool group,
                         std::string_view alternative = {},
                         double compact_width = 0) const;
};

inline CanvasPoint to_cp(GraphPoint p) { return {p.x, p.y}; }

inline float scale_stroke(double dp, double scale) {
  return static_cast<float>(design::project_stroke(dp, scale));
}

inline float outline_stroke(bool selected, bool hovered, double scale) {
  const float weight = (selected  ? 2.0f
                        : hovered ? 1.5f
                                  : 1.0f) *
                       static_cast<float>(design::stroke);
  return std::max(weight, scale_stroke(weight, scale));
}

inline float scale_radius(double dp, double scale) {
  return static_cast<float>(design::project_radius(dp, scale));
}

inline float scale_dash(double dp, double scale) {
  return static_cast<float>(design::project_dash(dp, scale));
}

inline GraphSeverity diagnostic_level(std::string_view severity) {
  if (severity == "error")
    return GraphSeverity::Error;
  if (severity == "warning")
    return GraphSeverity::Warning;
  return GraphSeverity::Info;
}

inline bool has_top_port(const GraphNode &n, const NodeGraphOptions &opts) {
  return opts.show_ports &&
         std::any_of(n.ports.begin(), n.ports.end(), [](const GraphPort &p) {
           return p.side == GraphPortSide::Top;
         });
}

inline void own_label(RenderOutput &out, std::string_view id, LabelLayer layer,
                      std::size_t item,
                      GraphLabelKind kind = GraphLabelKind::Title) {
  if (item != kNoItem)
    out.label_runs.push_back({std::string(id), layer, item, kind});
}

std::string format_eyebrow_label(std::string_view tag);
std::string make_node_monogram(std::string_view tag, std::string_view title);
std::string single_line(std::string_view sv);
std::string_view caption_quantity(std::string_view text);

class LayerEmit {
public:
  LayerEmit(std::vector<CanvasItem> &out, std::size_t &seq, char tag)
      : out_(out), seq_(seq), tag_(tag) {}

  // Canvas compares press IDs across frames to recognize a double-click. The
  // interactive surface must survive hover, selection and a change of paint
  // layer.
  void next_hit(char kind, const std::string &id) {
    hit_id_ = kind;
    hit_id_ += ':';
    hit_id_ += id;
  }

  std::string add_rect(double x, double y, double w, double h,
                       std::optional<Color> fill, std::optional<Color> stroke,
                       float stroke_dp = 1.4f, float radius_dp = 0.0f,
                       bool hit = false, std::string accessible = {},
                       std::optional<Color> sel_fill = std::nullopt,
                       std::optional<Color> sel_stroke = std::nullopt);

  void add_block(CanvasPoint low, CanvasPoint high, Color color,
                 double stroke_dp);

  std::string add_poly(std::vector<CanvasPoint> pts, std::optional<Color> fill,
                       std::optional<Color> stroke, float stroke_dp = 1.5f,
                       bool hit = false, std::string accessible = {},
                       std::optional<Color> sel_fill = std::nullopt,
                       std::optional<Color> sel_stroke = std::nullopt);

  std::string add_line(std::vector<CanvasPoint> pts, Color stroke,
                       float stroke_dp = 1.5f, bool hit = false,
                       std::optional<Color> sel_stroke = std::nullopt,
                       float dash_dp = 0.0f, float gap_dp = 0.0f);

  std::string add_bezier(CanvasPoint p0, CanvasPoint p1, CanvasPoint p2,
                         CanvasPoint p3, Color stroke, float stroke_dp = 1.6f,
                         bool hit = false,
                         std::optional<Color> sel_stroke = std::nullopt,
                         float dash_dp = 0.0f, float gap_dp = 0.0f);

  std::string add_marker(CanvasPoint center, float size_dp,
                         std::optional<Color> fill, std::optional<Color> stroke,
                         float stroke_dp = 1.3f, bool hit = false,
                         std::string accessible = {},
                         std::optional<Color> sel_fill = std::nullopt,
                         std::optional<Color> sel_stroke = std::nullopt);

  std::size_t add_text(double x, double cy, double w, std::string_view text,
                       Color color, const GraphFont &font,
                       CanvasTextAlign align = CanvasTextAlign::Left);

  std::string add_ellipse_poly(double cx, double cy, double rx, double ry,
                               std::size_t segments, std::optional<Color> fill,
                               std::optional<Color> stroke, float stroke_dp,
                               bool hit = false, std::string accessible = {},
                               std::optional<Color> sel_fill = std::nullopt,
                               std::optional<Color> sel_stroke = std::nullopt);

private:
  std::string next_id(bool hit = false) {
    if (hit && !hit_id_.empty())
      return std::exchange(hit_id_, {});
    ++seq_;
    return std::string(1, tag_) + ":" + std::to_string(seq_);
  }

  std::vector<CanvasItem> &out_;
  std::size_t &seq_;
  char tag_;
  std::string hit_id_;
};

void emit_end_marker(LayerEmit &lb, CanvasPoint from, CanvasPoint to,
                     GraphMarker kind, Color color, Color bg, float size,
                     float pen = 1.6f, double wing = 0.5, bool cased = false);

void emit_node_shadow(LayerEmit &lb, double x, double y, double w, double h,
                      float rad, const NodeGraphPalette &pal, double scale,
                      bool enabled);

std::string draw_toggle(LayerEmit &lb, const GraphDetail &d,
                        const NodeGraphPalette &pal, double right, double cy,
                        bool collapsed, const std::string &title);

double draw_badge(LayerEmit &lb, const GraphDetail &d,
                  const NodeGraphPalette &pal, std::string_view label,
                  double right, double cy, double available,
                  bool dimmed = false);

struct GroupFocus {
  const std::unordered_set<std::string_view> &group_ids;
  const std::unordered_set<std::string_view> &focus_groups;
  std::unordered_map<std::string_view, std::string_view> parents;
  std::size_t max_depth = 0;

  bool contains(std::string_view id) const;
};

struct GroupsLayerResult {
  std::vector<CanvasItem> items;
  std::vector<std::array<double, 4>> header_boxes;
  std::vector<GraphBox> placed_edge_labels;
};

struct GuidesLayerResult {
  std::vector<CanvasItem> items;
  std::vector<GraphBox> tick_labels;
};

struct EdgesLayerResult {
  std::vector<CanvasItem> edge_items;
  std::vector<CanvasItem> active_edge_items;
  std::vector<CanvasItem> lane_items;
  std::vector<GraphNode> proxies;
  std::unordered_set<std::string_view> focus_neighbors;
  bool has_node_focus = false;
  bool dense_graph = false;
};

struct CardsLayerResult {
  std::vector<CanvasItem> node_items;
  std::vector<CanvasItem> active_node_items;
};

GroupsLayerResult build_groups_layer(
    const GraphScene &scene, const NodeGraphPalette &pal,
    const NodeGraphOptions &opts, const GraphDetail &d, double scale,
    const std::unordered_set<std::string> &selected_ids,
    std::string_view hovered_id, RenderOutput &out, std::size_t &seq);

GuidesLayerResult build_guides_layer(
    const GraphScene &scene,
    const std::unordered_map<std::string_view, const GraphNode *> &node_id_set,
    const NodeGraphPalette &pal, const GraphDetail &d, double scale,
    const std::vector<std::array<double, 4>> &group_hdr_boxes,
    RenderOutput &out, std::size_t &seq);

EdgesLayerResult build_edges_layer(
    const GraphScene &scene, RoutingScene &vis_scene, const GroupFocus &focus,
    const std::vector<std::array<double, 4>> &group_hdr_boxes,
    std::vector<GraphBox> &placed_edge_labels, const NodeGraphPalette &pal,
    const NodeGraphOptions &opts, const GraphDetail &d, double scale,
    const std::unordered_set<std::string> &selected_ids,
    std::string_view hovered_id, RenderOutput &out, std::size_t &seq);

CardsLayerResult build_cards_layer(
    const GraphScene &scene,
    const std::unordered_map<std::string_view, const GraphNode *> &node_id_set,
    const GroupFocus &focus, const EdgesLayerResult &edges,
    const NodeGraphPalette &pal, const NodeGraphOptions &opts, GraphDetail &d,
    const std::unordered_set<std::string> &selected_ids,
    std::string_view hovered_id, std::string_view hovered_port_node,
    std::string_view hovered_port_id, RenderOutput &out, std::size_t &seq);

std::vector<CanvasItem> build_decorations_layer(
    const Canvas &canvas, const GraphScene &scene, const NodeGraphPalette &pal,
    const NodeGraphOptions &opts, const GraphDetail &d, const CanvasView &view,
    CanvasPoint view_size, const WirePreviewState &wire,
    const MarqueeState &marquee, const std::vector<AlignmentGuideLine> &guides,
    const std::unordered_set<std::string> &selected_ids, bool allow_minimap,
    RenderOutput &out, std::size_t &seq);

} // namespace rmlui_visual
