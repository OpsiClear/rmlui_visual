#include "node_graph_routing.hpp"

#include <rmlui_visual/visual_layout.hpp>

#include <algorithm>
#include <cmath>

namespace rmlui_visual {
namespace {

// A step can cross a narrow card between any two curve samples. Its
// axis-aligned segment bounds are exact, including for a reversed or
// zero-length leg.
template <std::size_t N>
bool step_hits_node(const std::array<GraphPoint, N> &points,
                    const GraphNode &node) {
  const GraphBox box{node.x, node.y, node.width, node.height};
  for (std::size_t i = 1; i < points.size(); ++i) {
    const auto &p = points[i - 1];
    const auto &q = points[i];
    if (box.overlaps(std::min(p.x, q.x), std::min(p.y, q.y),
                     std::abs(q.x - p.x), std::abs(q.y - p.y)))
      return true;
  }
  return false;
}

} // namespace

RoutingScene::RoutingScene(const GraphScene &scene, bool raw_endpoints) {
  nodes.reserve(scene.nodes.size());
  by_id.reserve(scene.nodes.size());
  edges.reserve(scene.edges.size());
  for (const auto &n : scene.nodes) {
    if (!is_node_hidden_by_collapsed_group(scene, n))
      add_node(n);
    else if (raw_endpoints)
      by_id.emplace(n.id, &n);
  }
}

void RoutingScene::add_node(const GraphNode &node) {
  nodes.emplace_back(node);
  by_id.emplace(node.id, &node);
}

const GraphNode *RoutingScene::find(std::string_view id) const {
  const auto it = by_id.find(id);
  return it == by_id.end() ? nullptr : it->second;
}

GraphPortSide opposite_side(GraphPortSide s) {
  switch (s) {
  case GraphPortSide::Left:
    return GraphPortSide::Right;
  case GraphPortSide::Right:
    return GraphPortSide::Left;
  case GraphPortSide::Top:
    return GraphPortSide::Bottom;
  case GraphPortSide::Bottom:
    return GraphPortSide::Top;
  }
  return GraphPortSide::Left;
}

void resolve_edge_anchors(const RoutingScene &scene, const GraphEdge &edge,
                          GraphPoint &out_a, GraphPortSide &out_sa,
                          GraphPoint &out_b, GraphPortSide &out_sb) {
  const GraphNode *src = scene.find(edge.src_node);
  const GraphNode *dst = scene.find(edge.dst_node);
  const GraphPort *sp = (src && !edge.src_port.empty())
                            ? find_graph_port(*src, edge.src_port)
                            : nullptr;
  const GraphPort *dp = (dst && !edge.dst_port.empty())
                            ? find_graph_port(*dst, edge.dst_port)
                            : nullptr;

  out_sa = GraphPortSide::Right;
  out_sb = GraphPortSide::Left;
  const bool actor = (src && src->style == NodeCardStyle::ActorFigure) ||
                     (dst && dst->style == NodeCardStyle::ActorFigure);
  if (src && dst && (actor || (!sp && !dp))) {
    const double scx = src->x + src->width * 0.5;
    const double scy = src->y + src->height * 0.5;
    const double dcx = dst->x + dst->width * 0.5;
    const double dcy = dst->y + dst->height * 0.5;
    const double dx = dcx - scx;
    const double dy = dcy - scy;
    if (actor || std::abs(dy) < 0.55 * (src->height + dst->height)) {
      out_sa = (dx >= 0.0) ? GraphPortSide::Right : GraphPortSide::Left;
      out_sb = opposite_side(out_sa);
    } else if (dy >= 0.0) {
      out_sa = GraphPortSide::Bottom;
      out_sb = GraphPortSide::Top;
    } else if (std::abs(dy) > 1.8 * (src->height + dst->height)) {
      double min_x = src->x, max_x = src->x + src->width;
      for (const GraphNode &n : scene.nodes) {
        min_x = std::min(min_x, n.x);
        max_x = std::max(max_x, n.x + n.width);
      }
      const double scene_mid_x = 0.5 * (min_x + max_x);
      const bool route_right =
          (scx >= scene_mid_x) && (dcx >= scene_mid_x - 80.0);
      out_sa = route_right ? GraphPortSide::Right : GraphPortSide::Left;
      out_sb = out_sa;
    } else {
      out_sa = GraphPortSide::Top;
      out_sb = GraphPortSide::Bottom;
    }
  }
  if (sp)
    out_sa = sp->side;
  if (dp)
    out_sb = dp->side;
  if (src)
    out_a = sp ? port_world_position(*src, *sp)
               : node_anchor_position(*src, out_sa);
  if (dst)
    out_b = dp ? port_world_position(*dst, *dp)
               : node_anchor_position(*dst, out_sb);
}

std::vector<GraphPoint>
round_corridor_polyline(const std::vector<GraphPoint> &corners, double radius) {
  if (corners.size() <= 2u)
    return corners;
  std::vector<GraphPoint> dedup;
  dedup.reserve(corners.size());
  for (const GraphPoint &p : corners) {
    if (dedup.empty() ||
        std::hypot(p.x - dedup.back().x, p.y - dedup.back().y) > 1.0) {
      dedup.push_back(p);
    }
  }
  if (dedup.size() <= 2u)
    return dedup;
  std::vector<GraphPoint> out;
  out.push_back(dedup.front());
  for (std::size_t i = 1u; i + 1u < dedup.size(); ++i) {
    const GraphPoint prev = dedup[i - 1u];
    const GraphPoint curr = dedup[i];
    const GraphPoint next = dedup[i + 1u];
    const double l1 = std::hypot(curr.x - prev.x, curr.y - prev.y);
    const double l2 = std::hypot(next.x - curr.x, next.y - curr.y);
    if (l1 < 2.0 || l2 < 2.0) {
      out.push_back(curr);
      continue;
    }
    const double r = std::min({radius, l1 * 0.45, l2 * 0.45});
    const GraphPoint q0{curr.x + (prev.x - curr.x) * (r / l1),
                        curr.y + (prev.y - curr.y) * (r / l1)};
    const GraphPoint q2{curr.x + (next.x - curr.x) * (r / l2),
                        curr.y + (next.y - curr.y) * (r / l2)};
    out.push_back(q0);
    for (int s = 1; s <= 4; ++s) {
      const double t = static_cast<double>(s) / 4.0;
      const double u = 1.0 - t;
      out.push_back({
          u * u * q0.x + 2.0 * u * t * curr.x + t * t * q2.x,
          u * u * q0.y + 2.0 * u * t * curr.y + t * t * q2.y,
      });
    }
  }
  out.push_back(dedup.back());
  return out;
}

std::vector<GraphPoint> route_edge_from_anchors(
    const RoutingScene &scene, const GraphEdge &edge, GraphPoint a,
    GraphPortSide sa, GraphPoint b, GraphPortSide sb, bool *out_bezier,
    std::size_t lane_idx, double bidir_bend,
    const std::vector<std::array<double, 4>> *group_hdr_boxes) {
  if (out_bezier)
    *out_bezier = false;
  if (edge.style == GraphEdgeStyle::Straight) {
    return {a, b};
  }
  if (edge.style == GraphEdgeStyle::TimelineStep) {
    const double mid_x = 0.5 * (a.x + b.x);
    return {a, {mid_x, a.y}, {mid_x, b.y}, b};
  }
  const bool step = edge.style == GraphEdgeStyle::OrthogonalStep;
  const bool vertical = sa == GraphPortSide::Top || sa == GraphPortSide::Bottom;
  const double lane_off =
      static_cast<double>(lane_idx % 5u) * 9.0 + (bidir_bend > 0.0 ? 8.0 : 0.0);
  const double gutter = design::outer_gap + lane_off;
  auto through = [&](double axis) {
    if (vertical)
      return std::array<GraphPoint, 4>{a, GraphPoint{a.x, axis},
                                       GraphPoint{b.x, axis}, b};
    return std::array<GraphPoint, 4>{a, GraphPoint{axis, a.y},
                                     GraphPoint{axis, b.y}, b};
  };
  auto outside = [&](double lo, double hi) {
    return through(sa == GraphPortSide::Right || sa == GraphPortSide::Bottom
                       ? hi + gutter
                       : lo - gutter);
  };
  auto step_points = [](const auto &route) {
    std::vector<GraphPoint> points;
    points.reserve(route.size());
    for (const auto &p : route) {
      if (points.empty() || p.x != points.back().x || p.y != points.back().y)
        points.push_back(p);
    }
    return points;
  };
  bool bypass_ends = false;
  std::array<GraphPoint, 4> curve;
  if (step) {
    const double from = vertical ? a.y : a.x;
    const double to = vertical ? b.y : b.x;
    if (sa == sb) {
      curve = outside(std::min(from, to), std::max(from, to));
      bypass_ends = vertical ? a.x == b.x : a.y == b.y;
    } else if (sb == opposite_side(sa)) {
      curve = through((from + to) * 0.5);
      bypass_ends = sa == GraphPortSide::Right || sa == GraphPortSide::Bottom
                        ? from >= to
                        : from <= to;
    } else {
      const GraphPoint elbow =
          vertical ? GraphPoint{a.x, b.y} : GraphPoint{b.x, a.y};
      curve = {a, elbow, elbow, b};
      const bool forward =
          sa == GraphPortSide::Right || sa == GraphPortSide::Bottom;
      const bool backward =
          sb == GraphPortSide::Right || sb == GraphPortSide::Bottom;
      const double across = vertical ? a.x - b.x : a.y - b.y;
      bypass_ends = (forward ? from >= to : from <= to) ||
                    (backward ? across <= 0 : across >= 0);
    }
  } else {
    curve = route_smooth_bezier(a, sa, b, sb);
  }
  if (!step && std::abs(bidir_bend) > 0.5) {
    const double dx = b.x - a.x;
    const double dy = b.y - a.y;
    const double len = std::hypot(dx, dy);
    if (len > 12.0) {
      const double nx = -dy / len;
      const double ny = dx / len;
      curve[1].x += nx * bidir_bend;
      curve[1].y += ny * bidir_bend;
      curve[2].x += nx * bidir_bend;
      curve[2].y += ny * bidir_bend;
    }
  }
  bool hit_obstacle = false;
  double obs_x0 = 1e18;
  double obs_y0 = 1e18;
  double obs_x1 = -1e18;
  double obs_y1 = -1e18;
  auto obstacle = [&](const GraphNode &node) {
    return node.id != edge.src_node && node.id != edge.dst_node;
  };
  auto include = [&](const GraphNode &node) {
    hit_obstacle = true;
    obs_x0 = std::min(obs_x0, node.x);
    obs_y0 = std::min(obs_y0, node.y);
    obs_x1 = std::max(obs_x1, node.x + node.width);
    obs_y1 = std::max(obs_y1, node.y + node.height);
  };
  auto clear_step = [&](const auto &route) {
    bool clear = true;
    for (const GraphNode &node : scene.nodes) {
      if (step_hits_node(route, node) && obstacle(node)) {
        include(node);
        clear = false;
      }
    }
    return clear;
  };
  if (bypass_ends) {
    // Back-facing ports need a corridor outside both terminals, even without a
    // third card.
    include(*scene.find(edge.src_node));
    include(*scene.find(edge.dst_node));
  } else if (step) {
    clear_step(curve);
  } else {
    constexpr double kPad = 14.0;
    for (int ti = 1; ti <= 9; ++ti) {
      const GraphPoint pt =
          cubic_bezier_point(curve, static_cast<double>(ti) * 0.1);
      for (const GraphNode &node : scene.nodes) {
        if (pt.x >= node.x - kPad && pt.x <= node.x + node.width + kPad &&
            pt.y >= node.y - kPad && pt.y <= node.y + node.height + kPad &&
            obstacle(node))
          include(node);
      }
    }
  }
  if (!hit_obstacle) {
    if (step)
      return step_points(curve);
    if (out_bezier)
      *out_bezier = true;
    return {curve.begin(), curve.end()};
  }
  auto hits_group_hdr = [&](double y, double x0, double x1) -> bool {
    if (!group_hdr_boxes)
      return false;
    const double lo = std::min(x0, x1);
    const double hi = std::max(x0, x1);
    for (const auto &hb : *group_hdr_boxes) {
      if (y >= hb[1] - 6.0 && y <= hb[1] + hb[3] + 6.0 && hi >= hb[0] &&
          lo <= hb[0] + hb[2]) {
        return true;
      }
    }
    return false;
  };
  if (!bypass_ends && sa == sb && (step || !vertical)) {
    const auto route = vertical ? outside(std::min({a.y, b.y, obs_y0}),
                                          std::max({a.y, b.y, obs_y1}))
                                : outside(std::min({a.x, b.x, obs_x0}),
                                          std::max({a.x, b.x, obs_x1}));
    if (!step)
      return round_corridor_polyline({route.begin(), route.end()}, 14.0);
    if (clear_step(route))
      return step_points(route);
  }
  std::vector<GraphPoint> corners;
  if (step || sb == opposite_side(sa)) {
    const double clearance = gutter + (step ? 0.0 : 2 * design::stroke);
    auto exit_point = [&](GraphPoint p, GraphPortSide side) {
      const bool along_y =
          side == GraphPortSide::Top || side == GraphPortSide::Bottom;
      const bool forward =
          side == GraphPortSide::Bottom || side == GraphPortSide::Right;
      double reach =
          along_y && !step ? design::outer_gap + lane_off : clearance;
      // Leave room to turn before a card dragged close to a terminal.
      if (step) {
        for (const GraphNode &n : scene.nodes) {
          if (along_y ? (p.x <= n.x || p.x >= n.x + n.width)
                      : (p.y <= n.y || p.y >= n.y + n.height))
            continue;
          const double gap = along_y
                                 ? (forward ? n.y - p.y : p.y - n.y - n.height)
                                 : (forward ? n.x - p.x : p.x - n.x - n.width);
          if (gap >= 0 && gap < 2 * reach && (bypass_ends || obstacle(n)))
            reach = gap / 2;
        }
      }
      (along_y ? p.y : p.x) += forward ? reach : -reach;
      return p;
    };
    const GraphPoint first = exit_point(a, sa);
    const GraphPoint last = exit_point(b, sb);
    auto corridor = [&](double axis) {
      const GraphPoint p =
          vertical ? GraphPoint{axis, first.y} : GraphPoint{first.x, axis};
      const GraphPoint q =
          vertical ? GraphPoint{axis, last.y} : GraphPoint{last.x, axis};
      return std::array<GraphPoint, 6>{a, first, p, q, last, b};
    };
    auto cost = [&](double axis) {
      if (vertical)
        return std::abs(first.x - axis) + std::abs(last.x - axis);
      return std::abs(first.y - axis) + std::abs(last.y - axis) +
             (hits_group_hdr(axis, first.x, last.x) ? 260.0 : 0.0);
    };
    // If both lanes run through more cards, widen to include those cards.
    // Only repeat when a new obstacle extends the corridor envelope.
    const double &lower = vertical ? obs_x0 : obs_y0;
    const double &upper = vertical ? obs_x1 : obs_y1;
    for (;;) {
      const double lo = lower, hi = upper;
      double near_axis = lo - clearance, far_axis = hi + clearance;
      if (cost(far_axis) < cost(near_axis))
        std::swap(near_axis, far_axis);
      const auto route = corridor(near_axis);
      if (!step) {
        corners.assign(route.begin(), route.end());
        break;
      }
      if (clear_step(route))
        return step_points(route);
      const auto other = corridor(far_axis);
      if (clear_step(other))
        return step_points(other);
      if (lo == lower && hi == upper)
        return step_points(route);
    }
  } else {
    const double mid_x = 0.5 * (a.x + b.x);
    const double top_y = obs_y0 - 22.0;
    const double bot_y = obs_y1 + 22.0;
    const double top_cost = std::abs(a.y - top_y) + std::abs(b.y - top_y) +
                            (hits_group_hdr(top_y, a.x, b.x) ? 260.0 : 0.0);
    const double bot_cost = std::abs(a.y - bot_y) + std::abs(b.y - bot_y) +
                            (hits_group_hdr(bot_y, a.x, b.x) ? 260.0 : 0.0);
    const double cy = (top_cost <= bot_cost) ? top_y : bot_y;
    corners = {a, {mid_x, cy}, b};
  }
  return round_corridor_polyline(corners, 14.0);
}

std::vector<SpreadEdgeAnchors>
compute_spread_anchors(const RoutingScene &scene) {
  std::vector<SpreadEdgeAnchors> out(scene.edges.size());
  struct SlotRef {
    std::size_t edge_idx = 0;
    bool is_src = true;
    double other_coord = 0.0;
    std::string_view edge_id;
  };
  std::unordered_map<std::string_view, std::vector<SlotRef>> buckets[4];

  for (std::size_t ei = 0u; ei < scene.edges.size(); ++ei) {
    const GraphEdge &e = scene.edges[ei].edge;
    if (e.waypoints.size() >= 2u || e.src_node == e.dst_node)
      continue;
    const GraphNode *src = scene.find(e.src_node);
    const GraphNode *dst = scene.find(e.dst_node);
    if (!src || !dst)
      continue;
    SpreadEdgeAnchors &ea = out[ei];
    resolve_edge_anchors(scene, e, ea.a, ea.sa, ea.b, ea.sb);
    ea.valid = true;

    const bool explicit_src =
        !e.src_port.empty() && find_graph_port(*src, e.src_port) != nullptr;
    const bool explicit_dst =
        !e.dst_port.empty() && find_graph_port(*dst, e.dst_port) != nullptr;
    const double scx = src->x + src->width * 0.5;
    const double scy = src->y + src->height * 0.5;
    const double dcx = dst->x + dst->width * 0.5;
    const double dcy = dst->y + dst->height * 0.5;

    if (!explicit_src) {
      const bool horiz =
          (ea.sa == GraphPortSide::Left || ea.sa == GraphPortSide::Right);
      buckets[static_cast<int>(ea.sa)][e.src_node].push_back(
          SlotRef{ei, true, horiz ? dcy : dcx, e.id});
    }
    if (!explicit_dst) {
      const bool horiz =
          (ea.sb == GraphPortSide::Left || ea.sb == GraphPortSide::Right);
      buckets[static_cast<int>(ea.sb)][e.dst_node].push_back(
          SlotRef{ei, false, horiz ? scy : scx, e.id});
    }
  }

  for (int side_i = 0; side_i < 4; ++side_i) {
    const GraphPortSide side = static_cast<GraphPortSide>(side_i);
    for (auto &[nid, list] : buckets[side_i]) {
      const GraphNode *node = scene.find(nid);
      if (!node || list.empty())
        continue;
      std::sort(list.begin(), list.end(),
                [](const SlotRef &lhs, const SlotRef &rhs) {
                  if (std::abs(lhs.other_coord - rhs.other_coord) > 1e-4) {
                    return lhs.other_coord < rhs.other_coord;
                  }
                  if (lhs.is_src != rhs.is_src)
                    return lhs.is_src;
                  return lhs.edge_id < rhs.edge_id;
                });
      const std::size_t k = list.size();
      for (std::size_t idx = 0u; idx < k; ++idx) {
        const double t = (k == 1u)
                             ? 0.5
                             : (0.10 + 0.80 * (static_cast<double>(idx) /
                                               static_cast<double>(k - 1u)));
        const GraphPoint pt = node_anchor_position(*node, side, t);
        if (list[idx].is_src)
          out[list[idx].edge_idx].a = pt;
        else
          out[list[idx].edge_idx].b = pt;
      }
    }
  }
  return out;
}

std::vector<GraphPoint> self_loop(const GraphNode &node) {
  const double rx = node.x + node.width;
  const double cy = node.y + node.height * 0.5;
  const double delta = std::min(0.25, design::line_box(design::body) /
                                          (2 * std::max(1.0, node.height)));
  return {
      node_anchor_position(node, GraphPortSide::Right, 0.5 - delta),
      {rx + 56.0, cy - 42.0},
      {rx + 56.0, cy + 42.0},
      node_anchor_position(node, GraphPortSide::Right, 0.5 + delta),
  };
}

} // namespace rmlui_visual
