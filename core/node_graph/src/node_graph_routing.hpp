#pragma once

#include "node_graph_renderer.hpp"

#include <array>
#include <functional>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace rmlui_visual {

// Route against the live geometry, not copies of every card, port, row and
// authored path on each preview. Only folded proxies and aggregates need
// owners.
struct RoutingScene {
  using Nodes = std::vector<std::reference_wrapper<const GraphNode>>;
  struct Entry {
    const GraphEdge &edge;
    bool raw_src_in_focus_grp = false;
    bool raw_dst_in_focus_grp = false;
  };

  Nodes nodes;
  std::unordered_map<std::string_view, const GraphNode *> by_id;
  std::vector<Entry> edges;

  explicit RoutingScene(const GraphScene &scene, bool raw_endpoints = false);

  void add_node(const GraphNode &node);
  const GraphNode *find(std::string_view id) const;
};

struct SpreadEdgeAnchors {
  GraphPoint a{};
  GraphPortSide sa = GraphPortSide::Right;
  GraphPoint b{};
  GraphPortSide sb = GraphPortSide::Left;
  bool valid = false;
};

GraphPortSide opposite_side(GraphPortSide s);

void resolve_edge_anchors(const RoutingScene &scene, const GraphEdge &edge,
                          GraphPoint &out_a, GraphPortSide &out_sa,
                          GraphPoint &out_b, GraphPortSide &out_sb);

std::vector<GraphPoint>
round_corridor_polyline(const std::vector<GraphPoint> &corners, double radius);

std::vector<GraphPoint> route_edge_from_anchors(
    const RoutingScene &scene, const GraphEdge &edge, GraphPoint a,
    GraphPortSide sa, GraphPoint b, GraphPortSide sb, bool *out_bezier,
    std::size_t lane_idx = 0u, double bidir_bend = 0.0,
    const std::vector<std::array<double, 4>> *group_hdr_boxes = nullptr);

std::vector<SpreadEdgeAnchors>
compute_spread_anchors(const RoutingScene &scene);

std::vector<GraphPoint> self_loop(const GraphNode &node);

} // namespace rmlui_visual
