#pragma once

#include "node_graph_theme.hpp"

#include <rmlui_visual/node_graph.hpp>

#include <array>
#include <cmath>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace rmlui_visual {

struct HitTarget {
  enum class Kind {
    Node,
    Edge,
    Port,
    Group,
    GroupToggle,
    NodeToggle,
    Guide,
    Minimap
  };
  Kind kind = Kind::Node;
  std::string id;
  std::string port_id;
  std::optional<std::size_t> guide_index{};
};

struct AlignmentGuideLine {
  bool vertical = true;
  double coord = 0.0;
  double span_a = 0.0;
  double span_b = 0.0;
};

struct MinimapRect {
  bool valid = false;
  double screen_x = 0.0;
  double screen_y = 0.0;
  double screen_w = 0.0;
  double screen_h = 0.0;
  Rect world_bounds{};
};

struct WirePreviewState {
  bool active = false;
  GraphPoint start;
  GraphPortSide start_side = GraphPortSide::Right;
  GraphPoint end;
  GraphPortSide end_side = GraphPortSide::Left;
  Color color{};
  bool snap_valid = false;
  bool snap_invalid = false;
};

struct MarqueeState {
  bool active = false;
  GraphPoint a;
  GraphPoint b;
};

// Captions and camera focus use the same run, even before zoom makes the
// caption visible. As on the web, the first segment wins ties.
template <class Point>
std::optional<std::size_t>
longest_edge_segment(const std::vector<Point> &points, double minimum = 0) {
  std::optional<std::size_t> segment;
  double longest = 0;
  for (std::size_t i = 1; i < points.size(); ++i) {
    const double length = std::hypot(points[i].x - points[i - 1].x,
                                     points[i].y - points[i - 1].y);
    if (length >= minimum && length > longest) {
      longest = length;
      segment = i - 1;
    }
  }
  return segment;
}

struct GraphBox {
  double x, y, w, h;

  bool overlaps(double left, double top, double width, double height,
                double gap = 0.0) const {
    return x < left + width + gap && x + w + gap > left &&
           y < top + height + gap && y + h + gap > top;
  }
};

enum class LabelLayer { Groups, Edges, Nodes, ActiveNodes };

// A label by position in its retained layer.
struct LabelRun {
  std::string id;
  LabelLayer layer;
  std::size_t item;
  GraphLabelKind kind;
};

struct RenderOutput {
  std::vector<LabelRun> label_runs;
  std::array<CanvasLayer, 4> label_layers; // Indexed by LabelLayer.
  // World bounds of text outside the cards and group header bands.
  std::vector<GraphBox> labels;
  std::unordered_map<std::string, HitTarget> item_to_target;
  std::unordered_map<std::string, std::string> node_primary_item;
  CanvasLayer edges;
  std::unordered_map<std::string, std::size_t> edge_primary_item;
  std::vector<std::string> selected_canvas_items;
  // Visible, undimmed candidates. Decorations give authored labels first choice
  // of space.
  std::vector<std::size_t> diagnostic_nodes;
  std::vector<std::pair<GraphPoint, GraphSeverity>> diagnostic_edges;
  std::vector<GraphBox> diagnostic_obstacles;
  MinimapRect minimap;
  bool hover_needs_details = true;
  std::vector<GraphPoint> resolved_edge_points(const GraphScene &scene,
                                               const GraphEdge &edge) const;
};

GraphZoomLod lod_for_scale(double scale, std::optional<GraphZoomLod> forced);

void render_grid_layer(Canvas &canvas, const NodeGraphPalette &pal,
                       GraphGridStyle style, double base_step,
                       CanvasPoint view_origin, double scale,
                       CanvasPoint view_size, std::size_t &seq);

RenderOutput render_scene_layers(
    Canvas &canvas, const GraphScene &scene, const NodeGraphPalette &pal,
    const NodeGraphOptions &opts, GraphZoomLod lod, double scale,
    const std::unordered_set<std::string> &selected_ids,
    std::string_view hovered_id, std::string_view hovered_port_node,
    std::string_view hovered_port_id, std::size_t &seq);

void render_decorations_layer(
    Canvas &canvas, const GraphScene &scene, const NodeGraphPalette &pal,
    const NodeGraphOptions &opts, const CanvasView &view, CanvasPoint view_size,
    const WirePreviewState &wire, const MarqueeState &marquee,
    const std::vector<AlignmentGuideLine> &guides,
    const std::unordered_set<std::string> &selected_ids, RenderOutput &out,
    std::size_t &seq);

std::vector<GraphLabel> drawn_labels(const Canvas &canvas,
                                     const RenderOutput &out);

std::vector<GraphPoint> resolve_edge_polyline(const GraphScene &scene,
                                              const GraphEdge &edge,
                                              bool *out_bezier);

} // namespace rmlui_visual
