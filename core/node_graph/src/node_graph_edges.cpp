#include "node_graph_emit.hpp"

#include <rmlui_visual/locale.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <unordered_map>
#include <unordered_set>

namespace rmlui_visual {
namespace {

struct EdgeCaption {
  std::string_view id;
  std::string_view text;
  std::vector<GraphPoint> automatic;
  const std::vector<GraphPoint> *authored;
  bool bezier;
  bool abbreviate;
};

struct EdgeCaptionLayout {
  const GraphDetail &d;
  const RoutingScene::Nodes &nodes;
  const std::vector<std::array<double, 4>> &headers;
  std::vector<GraphBox> &occupied;

  // An obstacle expanded by the half-label excludes an open interval of
  // segment parameters. Walk out of overlapping intervals in both directions
  // from the midpoint; even a narrow off-centre opening is a valid slot.
  bool place(GraphPoint a, GraphPoint b, GraphBox &box,
             double clearance) const {
    const double dx = b.x - a.x, dy = b.y - a.y;
    double before = 0.5, after = 0.5;
    auto block = [&](double x, double y, double w, double h, double pad) {
      const double left = x - pad - box.w / 2, right = x + w + pad + box.w / 2;
      const double top = y - pad - box.h / 2, bottom = y + h + pad + box.h / 2;
      if (std::max(a.x, b.x) <= left || std::min(a.x, b.x) >= right ||
          std::max(a.y, b.y) <= top || std::min(a.y, b.y) >= bottom)
        return;
      double enter = -std::numeric_limits<double>::infinity();
      double leave = std::numeric_limits<double>::infinity();
      if (dx != 0) {
        enter = ((dx > 0 ? left : right) - a.x) / dx;
        leave = ((dx > 0 ? right : left) - a.x) / dx;
      }
      if (dy != 0) {
        enter = std::max(enter, ((dy > 0 ? top : bottom) - a.y) / dy);
        leave = std::min(leave, ((dy > 0 ? bottom : top) - a.y) / dy);
      }
      if (enter < before && before < leave)
        before = enter;
      if (enter < after && after < leave)
        after = leave;
    };
    for (;;) {
      const double prev = before, next = after;
      for (const GraphNode &n : nodes)
        block(n.x, n.y, n.width, n.height, clearance);
      for (const auto &h : headers)
        block(h[0], h[1], h[2], h[3], design::inset * d.dp / 2);
      for (const auto &r : occupied)
        block(r.x, r.y, r.w, r.h, design::gap * d.dp);
      if (before < 0 && after > 1)
        return false;
      if (before == prev && after == next)
        break;
    }
    const double t = before >= 0 && (after > 1 || 0.5 - before <= after - 0.5)
                         ? before
                         : after;
    box.x = a.x + t * dx - box.w / 2;
    box.y = a.y + t * dy - box.h / 2;
    return true;
  }

  // Returns the text item, or kNoItem without room for the caption.
  std::size_t paint(const EdgeCaption &label, LayerEmit &layer,
                    const NodeGraphPalette &pal) {
    const auto &pts = label.authored ? *label.authored : label.automatic;
    std::size_t longest = 0;
    if (!label.bezier) {
      const auto segment = longest_edge_segment(pts);
      if (!segment)
        return kNoItem;
      longest = *segment;
    }
    const double pad = design::gap * d.dp;
    const GraphFont *font = &d.body;
    GraphBox box{};
    // A nonzero side sets the box beside the run, clear of its arrowheads.
    auto fit = [&](double width, int side = 0) {
      box.w = width + 2 * pad;
      box.h = font->line + pad;
      auto slot = [&](GraphPoint a, GraphPoint b, GraphPoint along) {
        if (side) {
          const double length = std::hypot(along.x, along.y);
          if (length <= 0)
            return false;
          const double nx = -along.y / length, ny = along.x / length;
          const double reach =
              side * ((std::abs(nx) * box.w + std::abs(ny) * box.h) / 2 +
                      design::inset * d.dp);
          a = {a.x + nx * reach, a.y + ny * reach};
          b = {b.x + nx * reach, b.y + ny * reach};
        }
        return place(a, b, box, side ? pad : 2 * pad);
      };
      if (label.bezier) {
        const std::array<GraphPoint, 4> curve{pts[0], pts[1], pts[2], pts[3]};
        for (double t : {0.50, 0.36, 0.64, 0.26, 0.74, 0.18, 0.82}) {
          const auto p = cubic_bezier_point(curve, t);
          if (slot(p, p, cubic_bezier_tangent(curve, t)))
            return true;
        }
        return false;
      }
      auto run = [&](std::size_t i) {
        const auto a = pts[i], b = pts[i + 1];
        return slot(a, b, {b.x - a.x, b.y - a.y});
      };
      if (run(longest))
        return true;
      for (std::size_t i = 0; i + 1 < pts.size(); ++i) {
        if (i != longest &&
            (pts[i].x != pts[i + 1].x || pts[i].y != pts[i + 1].y) && run(i))
          return true;
      }
      return false;
    };

    // Prefer the whole projected run, then the whole body-floor run, then a
    // whole quantity. Only an explicitly requested caption without one is
    // shortened to the free span, since a cut could lose or alter a number.
    std::string_view text = label.text;
    double inner = d.width(text, *font);
    if (!std::isfinite(inner))
      return kNoItem;
    bool placed = fit(inner);
    if (!placed && font->size > d.small.size) {
      font = &d.small;
      inner = d.width(text, *font);
      if (!std::isfinite(inner))
        return kNoItem;
      placed = fit(inner);
    }
    if (!placed) {
      const auto quantity = caption_quantity(text);
      if (!quantity.empty()) {
        text = quantity;
        inner = d.width(text, *font);
        if (!fit(inner) && !fit(inner, 1) && !fit(inner, -1))
          return kNoItem;
      } else {
        if (!label.abbreviate)
          return kNoItem;
        double low = 0, high = std::ceil(inner * d.scale);
        while (high - low > 1) {
          const double mid = std::floor((low + high) / 2);
          if (fit(mid * d.dp))
            low = mid;
          else
            high = mid;
        }
        if (!d.readable(text, low * d.dp, *font, 3, inner))
          return kNoItem;
        inner = low * d.dp;
        box.w = inner + 2 * pad;
      }
    }
    layer.add_rect(box.x, box.y, box.w, box.h,
                   alpha_color(pal.edge_badge_bg, 255), pal.edge_badge_border,
                   scale_stroke(design::stroke, d.scale),
                   scale_radius(design::radius, d.scale));
    occupied.push_back(box);
    return layer.add_text(box.x + pad, box.y + box.h / 2, inner, text,
                          pal.text_primary, *font, CanvasTextAlign::Center);
  }
};

// At overview scale many routes use the very same straight corridor. Paint its
// union once, with one dash phase, rather than filling the gaps with other
// wires. Keep bends, terminal segments and the original hit paths per edge.
struct EdgeLane {
  bool vertical;
  double axis;
  Color ink;
  float dash, gap;
  double begin, end;

  bool operator<(const EdgeLane &other) const {
    if (vertical != other.vertical)
      return vertical < other.vertical;
    if (axis != other.axis)
      return axis < other.axis;
    if (ink != other.ink)
      return ink < other.ink;
    if (dash != other.dash)
      return dash < other.dash;
    if (gap != other.gap)
      return gap < other.gap;
    return begin < other.begin;
  }

  CanvasPoint at(double t) const {
    return vertical ? CanvasPoint{axis, t} : CanvasPoint{t, axis};
  }
};

// Tile translation is already integral. Centre each one-dp straight
// stroke between grid lines just as on the browser canvas.
double lane_axis(double value, double scale) {
  return (std::floor(value * scale) + 0.5) / scale;
}

std::vector<CanvasItem> build_edge_lanes(std::vector<EdgeLane> &lanes,
                                         std::size_t &seq,
                                         const GraphDetail &d) {
  std::vector<CanvasItem> items;
  if (lanes.empty())
    return items;
  std::sort(lanes.begin(), lanes.end());
  LayerEmit lb(items, seq, 'l');
  for (std::size_t i = 0; i < lanes.size();) {
    auto &run = lanes[i++];
    while (i < lanes.size()) {
      const auto &next = lanes[i];
      if (next.vertical != run.vertical || next.axis != run.axis ||
          next.ink != run.ink || next.dash != run.dash || next.gap != run.gap ||
          next.begin > run.end)
        break;
      run.end = std::max(run.end, next.end);
      ++i;
    }
    run.axis = lane_axis(run.axis, d.scale);
    const double begin = std::floor(run.begin * d.scale + 0.5);
    const double end = std::floor(run.end * d.scale + 0.5);
    // Preserve subpixel runs that would collapse onto one grid line.
    if (begin != end) {
      // The dash length already excludes both feathered caps. Inset
      // equally so the visible dash begins at the snapped grid line.
      const double inset = run.dash > 0 ? 0.25 / d.ratio : 0.0;
      run.begin = (begin + inset) * d.dp;
      run.end = (end - inset) * d.dp;
    }
    lb.add_line({run.at(run.begin), run.at(run.end)}, run.ink, 1.0f, false,
                std::nullopt, run.dash, run.gap);
  }
  return items;
}

std::optional<GraphPoint>
diagnostic_anchor(const std::vector<GraphPoint> &points, bool bezier,
                  double dp) {
  const double minimum = 10 * design::unit * dp;
  if (bezier) {
    const auto a = points.front(), b = points.back();
    if (std::hypot(b.x - a.x, b.y - a.y) < minimum)
      return std::nullopt;
    return cubic_bezier_point({points[0], points[1], points[2], points[3]},
                              0.5);
  }
  const auto segment = longest_edge_segment(points, minimum);
  if (!segment)
    return std::nullopt;
  const auto a = points[*segment], b = points[*segment + 1];
  return GraphPoint{(a.x + b.x) / 2, (a.y + b.y) / 2};
}

} // namespace

EdgesLayerResult build_edges_layer(
    const GraphScene &scene, RoutingScene &vis_scene, const GroupFocus &focus,
    const std::vector<std::array<double, 4>> &group_hdr_boxes,
    std::vector<GraphBox> &placed_edge_labels, const NodeGraphPalette &pal,
    const NodeGraphOptions &opts, const GraphDetail &d, double scale,
    const std::unordered_set<std::string> &selected_ids,
    std::string_view hovered_id, RenderOutput &out, std::size_t &seq) {
  EdgesLayerResult res;
  const double u = d.dp;
  const auto &node_id_set = vis_scene.by_id;

  // 3. Edges layer (order 20): collapsed-group aggregation, weight filter,
  // group boundary highlight & bidir arcs.
  bool reserve_diagnostics =
      d.summary() && std::any_of(vis_scene.nodes.begin(), vis_scene.nodes.end(),
                                 [](const GraphNode &n) {
                                   return !n.diagnostic_severity.empty();
                                 });
  for (const GraphGroup &g : scene.groups) {
    if (g.collapsed && !is_group_hidden_by_ancestor(scene, g.id)) {
      GraphNode proxy;
      proxy.id = g.id;
      proxy.style = NodeCardStyle::SystemBox;
      proxy.x = g.x;
      proxy.y = g.y;
      proxy.width = g.width;
      proxy.height = g.height;
      res.proxies.push_back(std::move(proxy));
    }
  }
  for (const auto &proxy : res.proxies)
    vis_scene.add_node(proxy);

  std::unordered_set<std::string> dir_pair_set;
  const auto add_edge = [&](const GraphEdge &edge) {
    vis_scene.edges.push_back({edge, focus.contains(edge.src_node),
                               focus.contains(edge.dst_node)});
    dir_pair_set.insert(edge.src_node + "\n" + edge.dst_node);
  };
  // References to unordered_map elements survive rehashing.
  std::unordered_map<std::string, GraphEdge> aggregates;
  for (const GraphEdge &e : scene.edges) {
    if (res.proxies.empty() ||
        (node_id_set.count(e.src_node) && node_id_set.count(e.dst_node))) {
      add_edge(e);
      continue;
    }
    const std::string vs = visible_endpoint_for_node(scene, e.src_node);
    const std::string vd = visible_endpoint_for_node(scene, e.dst_node);
    if (vs == e.src_node && vd == e.dst_node) {
      add_edge(e);
      continue;
    }
    if (vs == vd)
      continue;
    auto [entry, inserted] = aggregates.try_emplace(vs + "\n" + vd, e);
    auto &ge = entry->second;
    if (inserted) {
      ge.id = "agg:" + vs + "->" + vd;
      ge.src_node = vs;
      ge.dst_node = vd;
      if (vs != e.src_node)
        ge.src_port.clear();
      if (vd != e.dst_node)
        ge.dst_port.clear();
      ge.waypoints.clear();
      ge.show_label = false;
      if (ge.label.empty())
        ge.label = std::to_string(ge.weight);
      add_edge(ge);
    } else {
      ge.weight += std::max(1u, e.weight);
      ge.highlighted = ge.highlighted || e.highlighted;
      if (diagnostic_level(e.diagnostic_severity) >
          diagnostic_level(ge.diagnostic_severity))
        ge.diagnostic_severity = e.diagnostic_severity;
      ge.label = localize("{count} deps",
                          {{"count", std::to_string(ge.weight)}});
    }
  }

  std::unordered_set<std::string_view> focus_nodes;
  for (const std::string &sid : selected_ids) {
    if (node_id_set.count(sid) > 0u || (focus.group_ids.count(sid) > 0u)) {
      focus_nodes.insert(sid);
    }
  }
  if (!hovered_id.empty() && (node_id_set.count(hovered_id) > 0u ||
                              focus.group_ids.count(hovered_id) > 0u)) {
    focus_nodes.insert(hovered_id);
  }
  res.has_node_focus = !focus_nodes.empty() || !focus.focus_groups.empty();
  res.dense_graph = vis_scene.edges.size() > 24u;
  if (res.has_node_focus) {
    for (const auto &entry : vis_scene.edges) {
      const auto &e = entry.edge;
      if (focus_nodes.count(e.src_node) > 0u)
        res.focus_neighbors.insert(e.dst_node);
      if (focus_nodes.count(e.dst_node) > 0u)
        res.focus_neighbors.insert(e.src_node);
    }
  }

  std::size_t active_edge_count = 0u;
  bool reserve_tips = false;
  for (std::size_t ei = 0u; ei < vis_scene.edges.size(); ++ei) {
    const auto &ent = vis_scene.edges[ei];
    const auto &e = ent.edge;
    const bool is_sel = selected_ids.count(e.id) > 0u;
    const bool is_hov = (!hovered_id.empty() && hovered_id == e.id);
    const bool incident =
        (focus_nodes.count(e.src_node) > 0u) ||
        (focus_nodes.count(e.dst_node) > 0u) ||
        (ent.raw_src_in_focus_grp != ent.raw_dst_in_focus_grp &&
         (ent.raw_src_in_focus_grp || ent.raw_dst_in_focus_grp));
    const bool active = is_sel || is_hov || e.highlighted || incident;
    if (active)
      ++active_edge_count;
    if (d.summary() && !e.diagnostic_severity.empty())
      reserve_diagnostics = true;
    if (d.compact() && !e.label.empty() &&
        (active || (!res.dense_graph && d.summary()) ||
         (e.show_label && e.waypoints.size() >= 2u)))
      reserve_tips = true;
  }

  const auto spread_anchors = compute_spread_anchors(vis_scene);
  std::vector<EdgeLane> lanes;
  std::array<std::vector<EdgeCaption>, 3> captions;
  LayerEmit base_edges(res.edge_items, seq, 'e');
  LayerEmit active_edges(res.active_edge_items, seq, 'f');
  for (std::size_t ei = 0u; ei < vis_scene.edges.size(); ++ei) {
    const auto &ent = vis_scene.edges[ei];
    const auto &e = ent.edge;
    const bool is_sel = selected_ids.count(e.id) > 0u;
    const bool is_hov = (!hovered_id.empty() && hovered_id == e.id);
    const bool is_out = (focus_nodes.count(e.src_node) > 0u) ||
                        (ent.raw_src_in_focus_grp && !ent.raw_dst_in_focus_grp);
    const bool is_in = (focus_nodes.count(e.dst_node) > 0u) ||
                       (ent.raw_dst_in_focus_grp && !ent.raw_src_in_focus_grp);
    const bool incident = is_out || is_in;
    const bool active_edge = is_sel || is_hov || e.highlighted || incident;

    if (opts.min_edge_weight > 1u && !active_edge &&
        e.weight < opts.min_edge_weight) {
      continue;
    }

    const bool has_reverse =
        (e.src_node != e.dst_node) &&
        (dir_pair_set.count(e.dst_node + "\n" + e.src_node) > 0u);
    const double bidir_bend =
        has_reverse ? ((e.src_node < e.dst_node) ? 20.0 : -20.0) : 0.0;

    const auto *authored_path =
        e.waypoints.size() >= 2u ? &e.waypoints : nullptr;
    bool is_bezier =
        e.waypoints.size() == 4u && e.style == GraphEdgeStyle::SmoothBezier;
    std::vector<GraphPoint> automatic;
    if (!authored_path) {
      const auto &anchors = spread_anchors[ei];
      if (anchors.valid) {
        automatic = route_edge_from_anchors(vis_scene, e, anchors.a, anchors.sa,
                                            anchors.b, anchors.sb, &is_bezier,
                                            ei, bidir_bend, &group_hdr_boxes);
      } else if (e.src_node == e.dst_node) {
        if (const auto *node = vis_scene.find(e.src_node)) {
          automatic = self_loop(*node);
          is_bezier = true;
        }
      }
    }
    const auto &pts = authored_path ? *authored_path : automatic;
    if (pts.size() < 2u)
      continue;

    const bool dim = !active_edge && (e.dimmed || res.has_node_focus);
    const float base_w = active_edge       ? (is_sel   ? 2.5f
                                              : is_out ? 2.25f
                                                       : 2.05f)
                         : dim             ? 1.1f
                         : res.dense_graph ? 1.25f
                                           : 1.75f;
    Color base_stroke =
        e.custom_color.value_or((e.color_role == GraphColorRole::Neutral)
                                    ? pal.edge_default
                                    : role_color(pal, e.color_role));
    if (is_sel) {
      base_stroke = pal.card_selected_border;
    } else if (is_hov) {
      base_stroke = mix_color(base_stroke, pal.text_primary, 0.35);
    } else if (e.highlighted) {
      base_stroke = pal.accent;
    } else if (incident) {
      if (e.color_role == GraphColorRole::Neutral) {
        base_stroke = is_out ? pal.blue : pal.amber;
      } else {
        base_stroke = mix_color(base_stroke, pal.text_primary, 0.2);
      }
    } else if (!dim) {
      const auto diagnostic = diagnostic_level(e.diagnostic_severity);
      if (diagnostic != GraphSeverity::Info) {
        base_stroke = severity_color(pal, diagnostic);
        if (d.summary()) {
          if (const auto center = diagnostic_anchor(pts, is_bezier, u))
            out.diagnostic_edges.emplace_back(*center, diagnostic);
        }
      }
    }
    const Color stroke = graph_ink_color(pal, base_stroke);
    const float weight =
        static_cast<float>(std::min(e.weight > 0u ? e.weight - 1u : 0u, 5u));
    const float floor = active_edge ? 2.0f : dim ? 1.0f : 1.25f;
    const float sw = std::max(
        floor, scale_stroke(std::min(base_w + 0.12f * weight, 2.9f), scale));
    const bool overview = res.dense_graph && !d.summary() && !active_edge;
    const bool dotted = e.stroke == GraphEdgeStroke::Dotted;
    const bool patterned = e.stroke != GraphEdgeStroke::Solid;
    // Canvas feathers both ends over half a device pixel. Transfer the
    // extra coverage to the gap without changing the browser's pitch.
    const float caps = static_cast<float>(0.5 / d.ratio);
    const float dash_dp =
        patterned ? std::max(dotted ? 1.5f : 3.0f,
                             scale_dash(dotted ? 2.0f : 6.0f, scale)) -
                        caps
                  : 0.0f;
    const float gap_dp =
        patterned ? std::max(overview ? (dotted ? 3.5f : 4.0f) : 2.0f,
                             scale_dash(dotted ? 3.4f : 4.2f, scale)) +
                        caps
                  : 0.0f;

    // Lift only the paint. Keep crossing hit priority in the original scene
    // order.
    LayerEmit &e_lb = active_edge ? active_edges : base_edges;
    auto path = [&](LayerEmit &layer, Color color, float width, bool hit,
                    bool dashed) {
      const float dash = dashed ? dash_dp : 0.0f;
      const float gap = dashed ? gap_dp : 0.0f;
      if (is_bezier && pts.size() == 4u) {
        return layer.add_bezier(to_cp(pts[0]), to_cp(pts[1]), to_cp(pts[2]),
                                to_cp(pts[3]), color, width, hit, std::nullopt,
                                dash, gap);
      }
      auto section = [&](std::size_t first, std::size_t last) {
        std::vector<CanvasPoint> points;
        points.reserve(last - first + 1);
        for (std::size_t i = first; i <= last; ++i) {
          auto p = to_cp(pts[i]);
          if (overview && !hit) {
            if ((i && pts[i - 1].x == p.x) ||
                (i + 1 < pts.size() && pts[i + 1].x == p.x))
              p.x = lane_axis(p.x, scale);
            if ((i && pts[i - 1].y == p.y) ||
                (i + 1 < pts.size() && pts[i + 1].y == p.y))
              p.y = lane_axis(p.y, scale);
          }
          points.push_back(p);
        }
        return layer.add_line(std::move(points), color, width, hit,
                              std::nullopt, dash, gap);
      };
      std::size_t first = 0;
      if (overview && !hit) {
        for (std::size_t i = 2; i + 1 < pts.size(); ++i) {
          const auto a = pts[i - 1], b = pts[i];
          const bool vertical = a.x == b.x;
          if (vertical == (a.y == b.y))
            continue; // diagonal or zero length
          const double x = vertical ? a.y : a.x, y = vertical ? b.y : b.x;
          lanes.push_back({vertical, vertical ? a.x : a.y, color, dash, gap,
                           std::min(x, y), std::max(x, y)});
          if (i - 1 > first)
            section(first, i - 1);
          first = i;
        }
      }
      return section(first, pts.size() - 1);
    };
    if (opts.show_edge_casing && active_edge) {
      path(e_lb, pal.edge_casing,
           sw + std::max(2.0f, scale_stroke(2.4f, scale)), false, false);
    }
    const bool separate_ink = active_edge || overview;
    if (out.edge_primary_item.emplace(e.id, res.edge_items.size()).second)
      base_edges.next_hit('E', e.id);
    const std::string eid =
        path(base_edges, separate_ink ? alpha_color(stroke, 0) : stroke, sw,
             true, true);
    if (separate_ink)
      path(e_lb, stroke, overview ? 1.0f : sw, false, true);
    out.item_to_target.emplace(eid, HitTarget{HitTarget::Kind::Edge, e.id, {}});
    if (is_sel)
      out.selected_canvas_items.push_back(eid);

    const bool crowded =
        overview ||
        (res.dense_graph && !d.summary() && active_edge_count > 10u &&
         !is_sel && !is_hov && !e.highlighted);
    const double size =
        crowded           ? std::clamp(8.5 * scale, active_edge ? 4.5 : 3.75, 5.5)
        : is_sel          ? 8.5
        : active_edge     ? 7.5
        : res.dense_graph ? 5.5
                          : 6.5;
    const float arrow = static_cast<float>(size / std::min(scale, 1.15));
    auto marker = [&](GraphMarker kind, bool tail, bool socket) {
      const GraphPoint tip = tail ? pts.front() : pts.back();
      if (kind == GraphMarker::None) {
        if (reserve_tips || reserve_diagnostics)
          placed_edge_labels.push_back({tip.x, tip.y, 0, 0});
        return;
      }
      GraphPoint tangent{};
      double length = 0;
      // A cubic's first distinct control point gives its endpoint tangent too.
      for (std::size_t i = 1; i < pts.size(); ++i) {
        const auto &from = pts[tail ? i : pts.size() - 1 - i];
        tangent = {tip.x - from.x, tip.y - from.y};
        length = std::hypot(tangent.x, tangent.y);
        if (length >= 1e-4)
          break;
      }
      if (length < 1e-4)
        return;
      const double pull = socket && opts.show_ports && d.compact()
                              ? (d.summary() ? 8.0 : 4.0)
                              : 1.5;
      const double offset = pull * u / length;
      const CanvasPoint to{tip.x - tangent.x * offset,
                           tip.y - tangent.y * offset};
      if (reserve_tips || reserve_diagnostics) {
        const double r =
            kind == GraphMarker::OpenArrow || kind == GraphMarker::FilledArrow
                ? arrow
                : 2 * arrow;
        placed_edge_labels.push_back({to.x - r, to.y - r, 2 * r, 2 * r});
      }
      const CanvasPoint from{to.x - tangent.x, to.y - tangent.y};
      float pen = scale_stroke(1.6f, scale);
      if (kind == GraphMarker::OpenArrow)
        pen = std::max(pen, !active_edge ? 1.0f : crowded ? 1.25f : 1.6f);
      emit_end_marker(e_lb, from, to, kind, stroke, pal.canvas_bg, arrow, pen,
                      crowded ? 0.4 : 0.5,
                      opts.show_edge_casing && active_edge && !crowded);
    };
    marker(e.head_marker, false, !e.dst_port.empty());
    marker(e.tail_marker, true, !e.src_port.empty());

    if (!reserve_tips || e.label.empty() ||
        (e.style == GraphEdgeStyle::TimelineStep && !e.show_label))
      continue;
    const bool focused =
        is_sel || is_hov || (active_edge && active_edge_count <= 10u);
    const bool authored = e.show_label && e.waypoints.size() >= 2u;
    if (authored || focused ||
        (!res.dense_graph && ((e.show_label && d.summary()) || d.full()))) {
      const auto priority = is_sel || is_hov ? 0 : active_edge ? 1 : 2;
      captions[priority].push_back(
          {e.id, e.label, std::move(automatic), authored_path, is_bezier,
           focused || (e.show_label && !res.dense_graph)});
    }
  }
  // Resolve all terminal marks first. A later wire must not run over text,
  // and the focused caption gets first choice of shared space.
  EdgeCaptionLayout layout{d, vis_scene.nodes, group_hdr_boxes,
                           placed_edge_labels};
  for (const auto &queue : captions) {
    for (const auto &label : queue) {
      const auto item = layout.paint(label, active_edges, pal);
      if (item == kNoItem)
        continue;
      own_label(out, label.id, LabelLayer::Edges, item,
                GraphLabelKind::Caption);
      out.labels.push_back(placed_edge_labels.back());
    }
  }
  res.lane_items = build_edge_lanes(lanes, seq, d);
  // Aggregates live on the stack of this function; clear references before return.
  vis_scene.edges.clear();
  return res;
}

} // namespace rmlui_visual
