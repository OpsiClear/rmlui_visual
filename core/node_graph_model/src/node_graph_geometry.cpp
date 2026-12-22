#include <rmlui_visual/font_advances.hpp>
#include <rmlui_visual/locale.hpp>
#include <rmlui_visual/node_graph_model.hpp>
#include <rmlui_visual/workbench_policy.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <unordered_map>
#include <unordered_set>

namespace rmlui_visual {
namespace {

namespace d = design;

bool title_only(NodeCardStyle style) {
  return style == NodeCardStyle::TimingBand ||
         style == NodeCardStyle::ActorFigure ||
         style == NodeCardStyle::UseCaseOval ||
         style == NodeCardStyle::Diamond || style == NodeCardStyle::Lollipop ||
         style == NodeCardStyle::LifelineBox ||
         style == NodeCardStyle::FlowProcess ||
         style == NodeCardStyle::FlowIO ||
         style == NodeCardStyle::FlowSubprocess ||
         style == NodeCardStyle::FlowStore;
}

bool has_sections(const GraphNode &n) {
  return !title_only(n.style) && n.style != NodeCardStyle::Frame &&
         n.style != NodeCardStyle::Hexagon &&
         n.style != NodeCardStyle::Node3D &&
         n.style != NodeCardStyle::CompactPill &&
         n.style != NodeCardStyle::ArtifactDoc &&
         !(n.style == NodeCardStyle::SystemBox && n.rows.empty());
}

bool has_inline_tag(const GraphNode &n) {
  return !n.header_tag.empty() && !title_only(n.style) &&
         n.style != NodeCardStyle::PackageFolder &&
         n.style != NodeCardStyle::Frame;
}

double top_affordance(NodeCardStyle style) {
  switch (style) {
  case NodeCardStyle::ActorFigure:
    return d::actor_height;
  case NodeCardStyle::Lollipop:
    return d::lollipop_height;
  case NodeCardStyle::PackageFolder:
    return d::folder_tab_height;
  case NodeCardStyle::Frame:
    return d::title + d::leading;
  case NodeCardStyle::Node3D:
    return d::inset - d::unit / 2;
  default:
    return 0;
  }
}

double tag_width(const std::string &tag) {
  if (tag.find_first_of("abcdefghijklmnopqrstuvwxyz_") == std::string::npos)
    return d::text_width(tag, d::body);
  std::string label = tag;
  for (char &c : label) {
    if (c == '_')
      c = ' ';
    else if (c >= 'a' && c <= 'z')
      c = static_cast<char>(c - 'a' + 'A');
  }
  return d::text_width(label, d::body);
}

auto card_metrics(const GraphNode &n) {
  const bool support = !title_only(n.style);
  const bool tag = has_inline_tag(n);
  const bool subtitle = support && !n.subtitle.empty();
  const double toggle = support && n.collapsible && !n.rows.empty()
                            ? d::pointer_target + d::gap
                            : 0;
  double title_width = d::text_width(n.title, d::title, true) + toggle;
  double support_width =
      std::max(tag ? tag_width(n.header_tag) : 0.0,
               subtitle ? d::text_width(n.subtitle, d::body) : 0.0);
  int rows = 0, split = 0;
  int section = 0;
  if (support && !n.collapsed) {
    for (const GraphRow &row : n.rows) {
      if (row.key.empty() && row.value.empty())
        continue;
      if (rows && !split && section != row.section)
        split = rows;
      section = row.section;
      ++rows;
      const double width = d::metric_width(d::text_width(row.key, d::body),
                                           d::text_width(row.value, d::body));
      support_width = std::max(support_width, width);
    }
  }
  // Only indexed sockets own a row. Normalized anchors attach to the existing
  // card.
  std::array<int, 4> slots{};
  for (const GraphPort &port : n.ports) {
    if (port.slot_index < 0)
      continue;
    ++slots[static_cast<std::size_t>(port.side)];
    if (!n.collapsed &&
        (port.side == GraphPortSide::Left || port.side == GraphPortSide::Right))
      title_width = std::max(title_width,
                             2 * (d::text_width(port.name, d::body) + d::gap));
  }
  const auto side_slots =
      std::max(slots[static_cast<int>(GraphPortSide::Left)],
               slots[static_cast<int>(GraphPortSide::Right)]);
  const auto end_slots =
      std::max(slots[static_cast<int>(GraphPortSide::Top)],
               slots[static_cast<int>(GraphPortSide::Bottom)]);
  const double depth = top_affordance(n.style);
  double extra = 0;
  if (n.style == NodeCardStyle::Hexagon)
    extra = 2 * d::body;
  else if (n.style == NodeCardStyle::FlowIO ||
           n.style == NodeCardStyle::FlowSubprocess)
    extra = 2 * d::inset;
  else if (n.style == NodeCardStyle::Node3D)
    extra = depth;
  else if (n.style == NodeCardStyle::ArtifactDoc)
    extra = d::inset;
  else if (n.style == NodeCardStyle::SystemBox && n.rows.empty())
    extra = d::gap;
  auto size = d::card_size(title_width + extra, support_width + extra, rows,
                           tag, subtitle, has_sections(n), split,
                           support ? d::text_width(n.badge, d::body) : 0);
  if (n.style == NodeCardStyle::PackageFolder && !n.header_tag.empty())
    size.width = std::max(
        size.width, d::surface_width(d::text_width(n.header_tag, d::body)));
  if (n.style == NodeCardStyle::Diamond ||
      n.style == NodeCardStyle::UseCaseOval) {
    const double t = d::line_box(d::title) / size.height;
    const double span =
        n.style == NodeCardStyle::Diamond ? 1 - t : std::sqrt(1 - t * t);
    size.width = std::min(d::card_max_width, d::grid_ceil(size.width / span));
  }
  size.width =
      std::max(size.width, end_slots * d::pointer_target + 2 * d::inset);
  size.height += depth;
  if (!n.collapsed)
    size.height += side_slots * d::pointer_target;
  return size;
}

bool fixed_geometry(const GraphScene &scene) {
  for (const auto &e : scene.edges)
    if (!e.waypoints.empty() || e.style == GraphEdgeStyle::TimelineStep)
      return true;
  for (const auto &n : scene.nodes)
    if (n.style == NodeCardStyle::TimingBand ||
        n.style == NodeCardStyle::LifelineBox)
      return true;
  for (const auto &group : scene.groups)
    if (group.kind == GraphGroupKind::TimingLane)
      return true;
  for (const auto &g : scene.guides)
    if (g.kind == GraphGuideKind::Lifeline ||
        g.kind == GraphGuideKind::StateGuide ||
        g.kind == GraphGuideKind::TimeTick ||
        g.kind == GraphGuideKind::TimeAxis ||
        g.kind == GraphGuideKind::ActivationBar)
      return true;
  return false;
}

auto frame_metrics(const GraphGroup &group) {
  double label = d::text_width(group.title, d::body);
  if (!group.tag.empty())
    label += d::text_width(group.tag, d::body) + d::text_width(" ", d::body);
  return d::frame_tab(label);
}

auto group_metrics(const GraphGroup &group, std::size_t count) {
  const double name = d::text_width(group.title, d::title, true);
  const double badge =
      count ? d::text_width(std::to_string(count), d::body) : 0;
  return d::group_size(name, badge, group.collapsible);
}

// Follow the actual outline, not the corners of the rectangular content box.
GraphPoint perimeter(const GraphNode &n, GraphPortSide side, double t) {
  const bool horizontal =
      side == GraphPortSide::Left || side == GraphPortSide::Right;
  const double w = n.width, h = n.height;
  if (n.style == NodeCardStyle::ActorFigure && horizontal) {
    // The caption can be much wider than the figure; connections meet the hand.
    return {n.x + w / 2 + (side == GraphPortSide::Left ? -16.0 : 16.0),
            n.y + 36.0};
  }
  const double extent = horizontal ? w : h;
  const double distance = std::abs(2 * t - 1);
  double cut = 0;
  if (n.style == NodeCardStyle::Diamond)
    cut = extent * distance / 2;
  else if (n.style == NodeCardStyle::UseCaseOval)
    cut = extent * (1 - std::sqrt(1 - distance * distance)) / 2;
  else if (n.style == NodeCardStyle::FlowIO) {
    const double slant = std::min(d::inset, w / 2);
    if (horizontal)
      cut = slant * (side == GraphPortSide::Left ? 1 - t : t);
    else if (slant > 0)
      cut = h * std::max(0.0, 1 - w * (side == GraphPortSide::Top ? t : 1 - t) /
                                      slant);
  } else if (n.style == NodeCardStyle::Hexagon) {
    const double bevel = std::min(d::body, w / 2);
    cut = horizontal
              ? bevel * distance
              : (bevel > 0
                     ? h / 2 * std::max(0.0, 1 - w * std::min(t, 1 - t) / bevel)
                     : 0);
  } else if (n.style == NodeCardStyle::PackageFolder) {
    const double tab = std::min(d::folder_tab_height, h);
    if (horizontal)
      return {n.x + (side == GraphPortSide::Right ? w : 0),
              n.y + tab + (h - tab) * t};
    if (side == GraphPortSide::Top &&
        t * w > d::folder_tab_width(w, d::text_width(n.header_tag, d::body)))
      cut = tab;
  }
  if (horizontal)
    return {n.x + (side == GraphPortSide::Left ? cut : w - cut), n.y + h * t};
  return {n.x + w * t, n.y + (side == GraphPortSide::Top ? cut : h - cut)};
}

template <class Expand>
void include_guide(const GraphGuide &guide, Expand expand) {
  expand(guide.x, guide.y);
  if (guide.kind == GraphGuideKind::ActivationBar) {
    // A bar owns a rectangle, not a line back to the unused second endpoint.
    expand(guide.x + guide.width, guide.y + guide.height);
    return;
  }
  expand(guide.x2, guide.y2);
  if (guide.kind == GraphGuideKind::InitialNode ||
      guide.kind == GraphGuideKind::FinalNode) {
    const bool initial = guide.kind == GraphGuideKind::InitialNode;
    const double x = initial ? guide.x : guide.x2,
                 y = initial ? guide.y : guide.y2;
    const double radius = initial ? 8.0 : 10.0;
    const double rx = std::max(radius, guide.width / 2),
                 ry = std::max(radius, guide.height / 2);
    expand(x - rx, y - ry);
    expand(x + rx, y + ry);
  } else if (guide.kind == GraphGuideKind::StateGuide && !guide.label.empty()) {
    expand(guide.x - (guide.width > 0 ? guide.width : 148.0),
           guide.y - guide.height / 2);
    expand(guide.x, guide.y + guide.height / 2);
  }
}

GraphPoint side_tangent(GraphPortSide side) {
  switch (side) {
  case GraphPortSide::Left:
    return {-1.0, 0.0};
  case GraphPortSide::Right:
    return {1.0, 0.0};
  case GraphPortSide::Top:
    return {0.0, -1.0};
  case GraphPortSide::Bottom:
    return {0.0, 1.0};
  }
  return {1.0, 0.0};
}

} // namespace

void size_graph_node(GraphNode &node) {
  const auto size = card_metrics(node);
  node.width = size.width;
  node.height = size.height;
}

void set_node_collapsed(GraphNode &node, bool collapsed) {
  if (node.collapsed == collapsed || node.rows.empty())
    return;
  node.collapsed = collapsed;
  if (collapsed) {
    node.expanded_height = node.height;
    node.height = std::min(node.height, card_metrics(node).height);
  } else {
    node.height = node.expanded_height > 0 ? node.expanded_height
                                           : card_metrics(node).height;
  }
}

void layout_graph_scene(GraphScene &scene) {
  if (!scene.groups.empty())
    assign_groups_by_containment(scene);
  if ((!scene.intrinsic_sizing && !scene.separate_rows) ||
      fixed_geometry(scene))
    return;
  if (scene.intrinsic_sizing) {
    for (auto &node : scene.nodes)
      size_graph_node(node);
  }
  if (scene.nodes.size() > 1) {
    // Sort indices only: IDs, paint order and attachment references remain
    // stable.
    std::vector<std::size_t> order(scene.nodes.size());
    std::iota(order.begin(), order.end(), 0u);
    std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
      const auto &lhs = scene.nodes[a];
      const auto &rhs = scene.nodes[b];
      if (lhs.y != rhs.y)
        return lhs.y < rhs.y;
      if (lhs.x != rhs.x)
        return lhs.x < rhs.x;
      return a < b;
    });
    for (std::size_t i = 1; i < order.size(); ++i) {
      auto &node = scene.nodes[order[i]];
      const double old_y = node.y;
      for (std::size_t j = 0; j < i; ++j) {
        const auto &prev = scene.nodes[order[j]];
        if (node.x < prev.x + prev.width + d::inset &&
            prev.x < node.x + node.width + d::inset)
          node.y = std::max(node.y, prev.y + prev.height + d::outer_gap);
      }
      if (node.y != old_y && !scene.guides.empty())
        sync_moved_node_geometry(scene, node, 0, node.y - old_y);
    }
  }
  for (const auto &group : scene.groups) {
    if (group.auto_fit)
      refit_group_bounds(scene, group.id);
  }
}

Rect group_header_bounds(const GraphGroup &group) {
  double width = group.width, height = group.header_height;
  if (group.kind == GraphGroupKind::Frame) {
    const auto tab = frame_metrics(group);
    width = std::min(width, tab.width);
    height = tab.height;
  }
  return {static_cast<float>(group.x), static_cast<float>(group.y),
          static_cast<float>(width),
          static_cast<float>(std::min(group.height, height))};
}

GraphPoint node_anchor_position(const GraphNode &node, GraphPortSide side,
                                double offset) {
  const bool horizontal =
      side == GraphPortSide::Left || side == GraphPortSide::Right;
  const double length = horizontal ? node.height : node.width;
  // Even a very short side must retain distinct slots for parallel links.
  const double margin =
      std::min(0.25, (2 * d::radius + d::gap) / std::max(1.0, length));
  return perimeter(node, side, std::clamp(offset, margin, 1 - margin));
}

GraphPoint port_world_position(const GraphNode &node, const GraphPort &port) {
  if (port.slot_index < 0)
    return perimeter(node, port.side, std::clamp(port.offset, 0.05, 0.95));
  int count = 0;
  for (const auto &candidate : node.ports) {
    if (candidate.side == port.side && candidate.slot_index >= 0)
      ++count;
  }
  const int n = std::max(1, count);
  const int idx = std::clamp(port.slot_index, 0, n - 1);
  if (port.side == GraphPortSide::Left || port.side == GraphPortSide::Right) {
    static const auto p = d::projection(d::focus_zoom);
    const double tab =
        node.style == NodeCardStyle::PackageFolder ? d::folder_tab_height : 0;
    const double height = std::max(0.0, node.height - tab);
    const double header = top_affordance(node.style) - tab + p.title_height +
                          d::gap + (has_inline_tag(node) ? p.line_height : 0) +
                          (node.subtitle.empty() ? 0 : p.line_height) +
                          (has_sections(node) ? p.section_gap : 0);
    const double top =
        std::min(header, std::max(0.0, height - n * d::pointer_target));
    const double step = std::min(d::pointer_target, (height - top) / n);
    const double t = height > 0 ? (top + (idx + 0.5) * step) / height : 0.5;
    return perimeter(node, port.side, t);
  }
  const double pad = std::min(d::inset, node.width / (n + 1));
  const double x = pad + (node.width - 2 * pad) * (idx + 1) / (n + 1);
  return perimeter(node, port.side, node.width > 0 ? x / node.width : 0.5);
}

std::array<GraphPoint, 4> route_smooth_bezier(GraphPoint a,
                                              GraphPortSide side_a,
                                              GraphPoint b,
                                              GraphPortSide side_b) {
  const double dx = b.x - a.x;
  const double dy = b.y - a.y;
  const double dist = std::hypot(dx, dy);
  const GraphPoint ta = side_tangent(side_a);
  const GraphPoint tb = side_tangent(side_b);

  double tension = std::clamp(dist * 0.44, 34.0, 175.0);
  // Widen handle tension when endpoints oppose normal flow (loop-back wires).
  const double alignment = dx * ta.x + dy * ta.y;
  if (alignment < -12.0) {
    tension = std::clamp(90.0 + std::abs(dy) * 0.25 + dist * 0.18, 70.0, 220.0);
  }

  const GraphPoint c1{a.x + ta.x * tension, a.y + ta.y * tension};
  const GraphPoint c2{b.x + tb.x * tension, b.y + tb.y * tension};
  return {a, c1, c2, b};
}

GraphPoint cubic_bezier_point(const std::array<GraphPoint, 4> &curve,
                              double t) {
  const double s = std::clamp(t, 0.0, 1.0);
  const double u = 1.0 - s;
  const double wa = u * u * u;
  const double wb = 3.0 * u * u * s;
  const double wc = 3.0 * u * s * s;
  const double wd = s * s * s;
  return {
      wa * curve[0].x + wb * curve[1].x + wc * curve[2].x + wd * curve[3].x,
      wa * curve[0].y + wb * curve[1].y + wc * curve[2].y + wd * curve[3].y,
  };
}

GraphPoint cubic_bezier_tangent(const std::array<GraphPoint, 4> &curve,
                                double t) {
  const double s = std::clamp(t, 0.0, 1.0);
  const double u = 1.0 - s;
  const double wa = 3.0 * u * u;
  const double wb = 6.0 * u * s;
  const double wc = 3.0 * s * s;
  return {
      wa * (curve[1].x - curve[0].x) + wb * (curve[2].x - curve[1].x) +
          wc * (curve[3].x - curve[2].x),
      wa * (curve[1].y - curve[0].y) + wb * (curve[2].y - curve[1].y) +
          wc * (curve[3].y - curve[2].y),
  };
}

Rect compute_graph_bounds(const GraphScene &scene) {
  if (scene.nodes.empty() && scene.groups.empty() && scene.edges.empty() &&
      scene.guides.empty()) {
    return {0.f, 0.f, static_cast<float>(std::max(120.0, scene.width)),
            static_cast<float>(std::max(120.0, scene.height))};
  }
  double min_x = std::numeric_limits<double>::infinity();
  double min_y = std::numeric_limits<double>::infinity();
  double max_x = -std::numeric_limits<double>::infinity();
  double max_y = -std::numeric_limits<double>::infinity();
  auto expand = [&](double x, double y) {
    min_x = std::min(min_x, x);
    min_y = std::min(min_y, y);
    max_x = std::max(max_x, x);
    max_y = std::max(max_y, y);
  };
  for (const auto &g : scene.groups) {
    if (is_group_hidden_by_ancestor(scene, g.id))
      continue;
    expand(g.x, g.y);
    expand(g.x + g.width, g.y + g.height);
  }
  for (const auto &n : scene.nodes) {
    if (is_node_hidden_by_collapsed_group(scene, n))
      continue;
    expand(n.x, n.y);
    expand(n.x + n.width, n.y + n.height);
  }
  const bool collapsed =
      std::any_of(scene.groups.begin(), scene.groups.end(),
                  [](const GraphGroup &group) { return group.collapsed; });
  auto hidden = [&](std::string_view id) {
    const auto *node = find_graph_node(scene, id);
    return node && is_node_hidden_by_collapsed_group(scene, *node);
  };
  for (const auto &e : scene.edges) {
    // A collapsed endpoint is redrawn from a proxy, not the stored route.
    if (e.waypoints.empty() ||
        (collapsed && (hidden(e.src_node) || hidden(e.dst_node))))
      continue;
    for (const auto &p : e.waypoints)
      expand(p.x, p.y);
  }
  for (const auto &g : scene.guides) {
    if (collapsed && is_guide_hidden_by_collapsed_group(scene, g))
      continue;
    include_guide(g, expand);
  }
  if (!std::isfinite(min_x)) {
    return {0.f, 0.f, 120.f, 120.f};
  }
  return {
      static_cast<float>(min_x),
      static_cast<float>(min_y),
      static_cast<float>(std::max(120.0, max_x - min_x)),
      static_cast<float>(std::max(120.0, max_y - min_y)),
  };
}

const GraphNode *find_graph_node(const GraphScene &scene, std::string_view id) {
  for (const auto &n : scene.nodes) {
    if (n.id == id)
      return &n;
  }
  return nullptr;
}

const GraphPort *find_graph_port(const GraphNode &node,
                                 std::string_view port_id) {
  for (const auto &p : node.ports) {
    if (p.id == port_id)
      return &p;
  }
  return nullptr;
}

const GraphGroup *find_graph_group(const GraphScene &scene,
                                   std::string_view id) {
  for (const auto &g : scene.groups) {
    if (g.id == id)
      return &g;
  }
  return nullptr;
}

GraphGroup *find_graph_group_mut(GraphScene &scene, std::string_view id) {
  for (auto &g : scene.groups) {
    if (g.id == id)
      return &g;
  }
  return nullptr;
}

namespace {

using IdSet = std::unordered_set<std::string_view>;

void include_nested_groups(const GraphScene &scene, IdSet &groups,
                           bool expanded_only = false) {
  if (groups.empty())
    return;
  // A parent normally paints before its children. Repeat only for out-of-order
  // links.
  std::size_t previous;
  do {
    previous = groups.size();
    for (const auto &g : scene.groups) {
      if ((!expanded_only || !g.collapsed) && !g.parent_group_id.empty() &&
          groups.count(g.parent_group_id))
        groups.insert(g.id);
    }
  } while (groups.size() != previous && groups.size() < scene.groups.size());
}

} // namespace

std::vector<std::string> group_descendant_groups(const GraphScene &scene,
                                                 std::string_view group_id) {
  IdSet active{group_id};
  include_nested_groups(scene, active);
  std::vector<std::string> result;
  result.reserve(active.size() - 1);
  for (const auto &g : scene.groups) {
    if (g.id != group_id && active.count(g.id))
      result.push_back(g.id);
  }
  return result;
}

std::vector<std::string> group_descendant_nodes(const GraphScene &scene,
                                                std::string_view group_id) {
  IdSet active_groups{group_id};
  include_nested_groups(scene, active_groups);
  std::vector<std::string> out;
  for (const auto &n : scene.nodes) {
    if (!n.parent_group_id.empty() &&
        active_groups.count(n.parent_group_id) > 0u) {
      out.push_back(n.id);
    }
  }
  return out;
}

bool is_group_hidden_by_ancestor(const GraphScene &scene,
                                 std::string_view group_id) {
  const GraphGroup *g = find_graph_group(scene, group_id);
  if (!g)
    return false;
  std::unordered_set<std::string> seen;
  seen.emplace(g->id);
  std::string cur = g->parent_group_id;
  while (!cur.empty() && seen.insert(cur).second) {
    const GraphGroup *anc = find_graph_group(scene, cur);
    if (!anc)
      break;
    if (anc->collapsed)
      return true;
    cur = anc->parent_group_id;
  }
  return false;
}

bool is_node_hidden_by_collapsed_group(const GraphScene &scene,
                                       const GraphNode &node) {
  if (node.parent_group_id.empty())
    return false;
  std::unordered_set<std::string> seen;
  std::string cur = node.parent_group_id;
  while (!cur.empty() && seen.insert(cur).second) {
    const GraphGroup *anc = find_graph_group(scene, cur);
    if (!anc)
      break;
    if (anc->collapsed)
      return true;
    cur = anc->parent_group_id;
  }
  return false;
}

bool is_guide_hidden_by_collapsed_group(const GraphScene &scene,
                                        const GraphGuide &guide) {
  if (guide.node_id.empty())
    return false;
  const auto *node = find_graph_node(scene, guide.node_id);
  return node && is_node_hidden_by_collapsed_group(scene, *node);
}

std::string visible_endpoint_for_node(const GraphScene &scene,
                                      std::string_view node_id) {
  const GraphNode *n = find_graph_node(scene, node_id);
  if (!n || n->parent_group_id.empty())
    return std::string(node_id);
  std::unordered_set<std::string> seen;
  std::string highest_collapsed;
  std::string cur = n->parent_group_id;
  while (!cur.empty() && seen.insert(cur).second) {
    const GraphGroup *anc = find_graph_group(scene, cur);
    if (!anc)
      break;
    if (anc->collapsed) {
      highest_collapsed = anc->id;
    }
    cur = anc->parent_group_id;
  }
  return highest_collapsed.empty() ? std::string(node_id) : highest_collapsed;
}

namespace {

bool covers_step(const GraphNode &node, const GraphEdge &edge) {
  for (std::size_t i = 1; i < edge.waypoints.size(); ++i) {
    const auto &p = edge.waypoints[i - 1];
    const auto &q = edge.waypoints[i];
    if (std::max(p.x, q.x) > node.x &&
        std::min(p.x, q.x) < node.x + node.width &&
        std::max(p.y, q.y) > node.y &&
        std::min(p.y, q.y) < node.y + node.height)
      return true;
  }
  return false;
}

template <class Moves, class Blocks>
void sync_attachments(GraphScene &scene, const GraphScene &origin, double dx,
                      double dy, bool restore, Moves moves, Blocks blocks) {
  for (std::size_t i = 0; i < origin.guides.size(); ++i) {
    const auto &before = origin.guides[i];
    if (before.node_id.empty() || !moves(before.node_id))
      continue;
    auto &guide = scene.guides[i];
    guide.x = before.x + dx;
    guide.y = before.y + dy;
    if (guide.kind != GraphGuideKind::ActivationBar) {
      guide.x2 = before.x2 + dx;
      guide.y2 = before.y2 + dy;
    }
  }
  const auto translate = [=](GraphPoint p) {
    return GraphPoint{p.x + dx, p.y + dy};
  };
  for (std::size_t i = 0; i < origin.edges.size(); ++i) {
    const auto &edge = origin.edges[i];
    if (edge.waypoints.empty())
      continue;
    auto &points = scene.edges[i].waypoints;
    const bool src = moves(edge.src_node);
    const bool dst = moves(edge.dst_node);
    // A zero-displacement preview restores the gesture, unlike a card resize
    // which needs new anchors even for its loops.
    if (restore) {
      if (src || dst || points.empty())
        points = edge.waypoints;
      continue;
    }
    const bool both = src && dst && (dx != 0 || dy != 0);
    const bool one = !both && (src || dst);
    const auto routable = [&] {
      return find_graph_node(origin, edge.src_node) &&
             find_graph_node(origin, edge.dst_node);
    };
    const bool preserve_end =
        one && (edge.style == GraphEdgeStyle::TimelineStep || !routable());
    const bool blocked = !src && !dst &&
                         edge.style == GraphEdgeStyle::OrthogonalStep &&
                         blocks(edge) && routable();
    switch (d::route_update(both, one, preserve_end, blocked)) {
    case 1:
      std::transform(edge.waypoints.begin(), edge.waypoints.end(),
                     points.begin(), translate);
      break;
    case 2:
      points.clear();
      break;
    case 3:
      if (src)
        points.front() = translate(edge.waypoints.front());
      else
        points.back() = translate(edge.waypoints.back());
      break;
    default:
      // A previous preview may have covered this track. Its points were
      // cleared, not reauthored, so recover them only when the obstacle leaves.
      if (points.empty())
        points = edge.waypoints;
      break;
    }
  }
}

using MovingNodes = std::unordered_map<std::string_view, const GraphNode *>;

void translate_members(GraphScene &scene, const GraphScene &origin,
                       IdSet &groups, MovingNodes &nodes, double dx, double dy) {
  include_nested_groups(origin, groups);
  const bool restore = dx == 0 && dy == 0;
  IdSet parents;
  for (std::size_t i = 0; i < origin.groups.size(); ++i) {
    const auto &before = origin.groups[i];
    auto &g = scene.groups[i];
    if (!groups.count(g.id)) {
      if (restore && g.auto_fit && !g.collapsed) {
        g.x = before.x;
        g.y = before.y;
        g.width = before.width;
        g.height = before.height;
        g.header_height = before.header_height;
        g.expanded_width = before.expanded_width;
        g.expanded_height = before.expanded_height;
      }
      continue;
    }
    g.x = before.x + dx;
    g.y = before.y + dy;
    if (!g.parent_group_id.empty() && !groups.count(g.parent_group_id))
      parents.insert(g.parent_group_id);
  }
  for (std::size_t i = 0; i < origin.nodes.size(); ++i) {
    const auto &before = origin.nodes[i];
    auto &n = scene.nodes[i];
    if (!n.parent_group_id.empty() && groups.count(n.parent_group_id)) {
      nodes.emplace(n.id, &n);
    } else if (nodes.count(n.id)) {
      if (!n.parent_group_id.empty())
        parents.insert(n.parent_group_id);
    } else {
      continue;
    }
    n.x = before.x + dx;
    n.y = before.y + dy;
  }
  sync_attachments(
      scene, origin, dx, dy, restore,
      [&](std::string_view id) { return nodes.count(id) || groups.count(id); },
      [&](const GraphEdge &edge) {
        for (const auto &entry : nodes) {
          const auto &node = *entry.second;
          if (covers_step(node, edge) &&
              !is_node_hidden_by_collapsed_group(scene, node))
            return true;
        }
        return false;
      });
  // Never refit a moved container from its visible subset: hidden descendants
  // moved too. At zero, retain even a deliberately oversized authored parent.
  if (!restore) {
    for (const auto id : parents)
      refit_group_bounds(scene, id);
  }
}

} // namespace

void translate_graph_selection(GraphScene &scene,
                               const std::vector<std::string> &ids, double dx,
                               double dy) {
  if (dx != 0 || dy != 0)
    preview_graph_selection(scene, scene, ids, dx, dy);
}

void preview_graph_selection(GraphScene &scene, const GraphScene &origin,
                             const std::vector<std::string> &ids, double dx,
                             double dy) {
  if (ids.empty())
    return;
  IdSet groups;
  MovingNodes nodes;
  for (const auto &id : ids) {
    if (const auto *group = find_graph_group(origin, id)) {
      if (group->draggable)
        groups.insert(group->id);
    } else if (const auto *node = find_graph_node(scene, id)) {
      if (node->draggable)
        nodes.emplace(node->id, node);
    }
  }
  if (!groups.empty() || !nodes.empty())
    translate_members(scene, origin, groups, nodes, dx, dy);
}

void translate_group_subtree(GraphScene &scene, std::string_view group_id,
                             double dx, double dy) {
  if ((dx == 0 && dy == 0) || !find_graph_group(scene, group_id))
    return;
  IdSet groups{group_id};
  MovingNodes nodes;
  translate_members(scene, scene, groups, nodes, dx, dy);
}

void sync_moved_node_geometry(GraphScene &scene, const GraphNode &node,
                              double dx, double dy) {
  sync_attachments(
      scene, scene, dx, dy, false,
      [&](std::string_view id) { return id == node.id; },
      [&](const GraphEdge &edge) {
        return covers_step(node, edge) &&
               !is_node_hidden_by_collapsed_group(scene, node);
      });
}

void refit_group_bounds(GraphScene &scene, std::string_view group_id) {
  if (group_id.empty())
    return;
  const bool authored = std::any_of(
      scene.edges.begin(), scene.edges.end(),
      [](const GraphEdge &edge) { return edge.waypoints.size() >= 2; });
  std::unordered_set<std::string> seen;
  std::string cur = std::string(group_id);
  while (!cur.empty() && seen.insert(cur).second) {
    GraphGroup *grp = find_graph_group_mut(scene, cur);
    if (!grp)
      break;
    if (grp->collapsed || !grp->auto_fit) {
      cur = grp->parent_group_id;
      continue;
    }
    double min_x = std::numeric_limits<double>::infinity();
    double min_y = std::numeric_limits<double>::infinity();
    double max_x = -std::numeric_limits<double>::infinity();
    double max_y = -std::numeric_limits<double>::infinity();
    auto expand = [&](double x, double y) {
      min_x = std::min(min_x, x);
      min_y = std::min(min_y, y);
      max_x = std::max(max_x, x);
      max_y = std::max(max_y, y);
    };
    // Measure visibility relative to this group. It may itself be inside a
    // folded parent.
    IdSet open{grp->id};
    include_nested_groups(scene, open, true);
    bool folded = false;
    for (const auto &child : scene.groups) {
      if (!open.count(child.parent_group_id))
        continue;
      folded |= child.collapsed;
      expand(child.x, child.y);
      expand(child.x + child.width, child.y + child.height);
    }
    IdSet all, visible;
    if (folded) {
      all = open;
      include_nested_groups(scene, all);
    }
    std::size_t count = 0;
    for (const auto &n : scene.nodes) {
      if (!open.count(n.parent_group_id)) {
        if (folded && all.count(n.parent_group_id))
          ++count;
        continue;
      }
      ++count;
      expand(n.x, n.y);
      expand(n.x + n.width, n.y + n.height);
      if (authored || !scene.guides.empty())
        visible.insert(n.id);
    }
    for (const auto &guide : scene.guides) {
      if (!guide.node_id.empty() && visible.count(guide.node_id))
        include_guide(guide, expand);
    }
    if (std::isfinite(min_x)) {
      // Keep internal tracks, not links crossing the container boundary.
      if (authored) {
        for (const auto &edge : scene.edges) {
          if (edge.waypoints.size() < 2 || !visible.count(edge.src_node) ||
              !visible.count(edge.dst_node))
            continue;
          for (const auto &p : edge.waypoints)
            expand(p.x, p.y);
        }
      }
      if (grp->kind == GraphGroupKind::Frame) {
        const auto tab = frame_metrics(*grp);
        grp->header_height = tab.height;
        grp->width =
            std::max(tab.width, d::grid_ceil(max_x - min_x + 2 * d::inset));
        grp->height = tab.height + d::grid_ceil(max_y - min_y + 2 * d::inset);
      } else {
        const auto header = group_metrics(*grp, count);
        const double pad = std::max(d::inset, grp->padding);
        grp->header_height = std::max(header.height, grp->header_height);
        grp->width = std::max(header.width, max_x - min_x + 2 * pad);
        grp->height = max_y - min_y + grp->header_height + d::inset + pad;
      }
      grp->x = (min_x + max_x - grp->width) / 2;
      grp->y = min_y - grp->header_height - d::inset;
      grp->expanded_width = grp->width;
      grp->expanded_height = grp->height;
    }
    cur = grp->parent_group_id;
  }
}

void set_group_collapsed(GraphScene &scene, std::string_view group_id,
                         bool collapsed) {
  GraphGroup *grp = find_graph_group_mut(scene, group_id);
  if (!grp || grp->collapsed == collapsed)
    return;
  if (collapsed) {
    const std::size_t count = group_descendant_nodes(scene, grp->id).size();
    const auto header = group_metrics(*grp, count);
    const auto label = localize(count == 1 ? message("{count} item collapsed")
                                           : message("{count} items collapsed"),
                                {{"count", std::to_string(count)}});
    grp->expanded_width = grp->width;
    grp->expanded_height = grp->height;
    grp->collapsed = true;
    grp->width =
        std::max(header.width, d::surface_width(d::text_width(label, d::body)));
    grp->height = std::max(grp->header_height, header.height) +
                  d::line_box(d::body) + 2 * d::gap;
    grp->x += (grp->expanded_width - grp->width) / 2;
    refit_group_bounds(scene, grp->parent_group_id);
  } else {
    grp->collapsed = false;
    if (grp->expanded_width > 0) {
      grp->x += (grp->width - grp->expanded_width) / 2;
      grp->width = grp->expanded_width;
    }
    if (grp->expanded_height > 0)
      grp->height = grp->expanded_height;
    refit_group_bounds(scene, grp->id);
  }
}

void assign_groups_by_containment(GraphScene &scene) {
  // In an authored hierarchy a blank parent means top level, even when boxes
  // overlap.
  const auto linked = [](const auto &item) {
    return !item.parent_group_id.empty();
  };
  if (std::any_of(scene.groups.begin(), scene.groups.end(), linked) ||
      std::any_of(scene.nodes.begin(), scene.nodes.end(), linked))
    return;
  for (auto &n : scene.nodes) {
    const double cx = n.x + n.width * 0.5;
    const double cy = n.y + n.height * 0.5;
    double best_area = std::numeric_limits<double>::infinity();
    std::string best_id;
    for (const auto &g : scene.groups) {
      if (cx >= g.x && cx <= g.x + g.width && cy >= g.y &&
          cy <= g.y + g.height) {
        const double area = g.width * g.height;
        if (area < best_area) {
          best_area = area;
          best_id = g.id;
        }
      }
    }
    if (!best_id.empty()) {
      n.parent_group_id = std::move(best_id);
    }
  }
}

} // namespace rmlui_visual
