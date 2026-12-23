#include "node_graph_overlay.hpp"
#include "node_graph_renderer.hpp"
#include "node_graph_theme.hpp"

#include <rmlui_visual/canvas_navigation.hpp>
#include <rmlui_visual/locale.hpp>
#include <rmlui_visual/node_graph.hpp>

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_set>
#include <utility>

namespace rmlui_visual {
namespace {

enum class DragMode {
  None,
  NodeMove,
  GroupMove,
  PortWire,
  Marquee,
  MinimapPan
};

bool same_view(const CanvasView &a, const CanvasView &b) {
  return std::abs(a.origin.x - b.origin.x) < 1e-6 &&
         std::abs(a.origin.y - b.origin.y) < 1e-6 && a.scale_x == b.scale_x &&
         a.scale_y == b.scale_y;
}

// Leave room to zoom out from Fit, even when the whole frame is below the usual
// 10% stop.
double zoom_floor(double fit) {
  return std::clamp(fit * 0.5, canvas_min_scale, 0.1);
}

double snap_coord(double v, double grid, bool enabled) {
  if (!enabled || grid <= 1.0)
    return v;
  const double half = grid * 0.5;
  return std::round(v / half) * half;
}

template <class Point>
CanvasPoint edge_center(const std::vector<Point> &points, bool bezier) {
  if (bezier) {
    const auto p = [&](std::size_t i) {
      return GraphPoint{points[i].x, points[i].y};
    };
    const auto mid = cubic_bezier_point({p(0), p(1), p(2), p(3)}, 0.5);
    return {mid.x, mid.y};
  }
  const auto segment = longest_edge_segment(points);
  if (!segment)
    return {points.back().x, points.back().y};
  const auto a = points[*segment], b = points[*segment + 1];
  return {(a.x + b.x) / 2, (a.y + b.y) / 2};
}

} // namespace

struct NodeGraphView::Impl {
  Canvas canvas;
  NodeGraphOverlay overlay{canvas};
  GraphScene scene;
  GraphScene initial_scene;
  std::vector<GraphScene> undo_stack;
  std::vector<GraphScene> redo_stack;
  bool has_small_nodes = false;
  NodeGraphOptions options;
  NodeGraphPalette palette;
  CanvasNavigation nav = CanvasNavigation::diagram_2d();

  std::vector<std::string> selected_order;
  std::unordered_set<std::string> selected_set;
  std::optional<std::size_t> selected_guide;
  std::optional<std::size_t> hovered_guide;
  std::string hovered_id;
  std::string hovered_port_node;
  std::string hovered_port_id;
  std::string preview_node;
  bool pointer_pressed = false;

  RenderOutput render_out;
  GraphZoomLod active_lod = GraphZoomLod::Detail;
  double projected_scale = 0.0;
  float projected_ratio = 0.0f;
  std::size_t seq = 0;
  std::uint64_t language = 0;

  bool pending_fit = false;
  bool auto_fit_active = false;
  double pending_fit_padding = 44.0;
  bool has_last_grid = false;
  CanvasView last_grid_view{};
  CanvasPoint last_grid_size{};
  float last_grid_ratio = 0.0f;
  CanvasPoint last_view_size{0.0, 0.0};
  GraphGridStyle last_grid_style = GraphGridStyle::Dots;

  DragMode drag_mode = DragMode::None;
  MinimapRect drag_minimap;
  CanvasPoint drag_start_content{};
  std::optional<GraphScene> pre_drag_snapshot;
  std::string drag_id;
  GraphPoint drag_origin{};
  GraphPoint drag_delta{};
  bool saw_drag = false;
  std::vector<std::string> drag_roots;
  std::vector<AlignmentGuideLine> active_guides;
  WirePreviewState wire_preview;
  std::string wire_src_node;
  std::string wire_src_port;
  std::string wire_snap_node;
  std::string wire_snap_port;
  MarqueeState marquee;

  std::vector<NodeGraphEvent> pending_events;

  Impl(Rml::Element &parent, std::string id, NodeGraphOptions opts)
      : canvas(parent, std::move(id)), options(std::move(opts)),
        palette(make_node_graph_palette(nullptr, false)) {
    overlay.listen(inspection_enabled());
  }

  void push_undo_snapshot(GraphScene snapshot) {
    overlay.reset();
    if (undo_stack.size() >= 40u) {
      undo_stack.erase(undo_stack.begin());
    }
    undo_stack.push_back(std::move(snapshot));
    redo_stack.clear();
    NodeGraphEvent hev;
    hev.type = NodeGraphEventType::HistoryChanged;
    pending_events.push_back(std::move(hev));
  }

  void rebuild_decorations() {
    render_decorations_layer(canvas, scene, palette, options, canvas.view(),
                             canvas.view_size(), wire_preview, marquee,
                             active_guides, selected_set, render_out, seq);
  }

  float pixel_ratio() const {
    const auto *element = canvas.element();
    const auto *context = element ? element->GetContext() : nullptr;
    return context ? context->GetDensityIndependentPixelRatio() : 1.0f;
  }

  void rebuild_scene_layers() {
    const double sc = canvas.view().scale_x;
    active_lod = lod_for_scale(sc, options.forced_lod);
    language = language_revision();
    projected_scale = sc;
    projected_ratio = pixel_ratio();
    has_small_nodes = std::any_of(
        scene.nodes.begin(), scene.nodes.end(), [sc](const GraphNode &node) {
          return std::min(node.width, node.height) * sc <
                 design::pointer_target;
        });
    render_out = render_scene_layers(
        canvas, scene, palette, options, active_lod, sc, selected_set,
        hovered_id.empty() ? preview_node : hovered_id, hovered_port_node,
        hovered_port_id, seq);
    canvas.set_selection(render_out.selected_canvas_items);
    rebuild_decorations();
  }

  void rebuild_grid(bool force = false) {
    const CanvasPoint vs = canvas.view_size();
    const CanvasView &v = canvas.view();
    const float ratio = pixel_ratio(); // The marks are whole device pixels.
    if (!force && has_last_grid && same_view(v, last_grid_view) &&
        vs.x == last_grid_size.x && vs.y == last_grid_size.y &&
        ratio == last_grid_ratio && options.grid_style == last_grid_style) {
      return;
    }
    render_grid_layer(canvas, palette, options.grid_style, options.grid_step,
                      v.origin, v.scale_x, vs, seq);
    has_last_grid = true;
    last_grid_view = v;
    last_grid_size = vs;
    last_grid_ratio = ratio;
    last_grid_style = options.grid_style;
  }

  void refresh_view() {
    const auto &view = canvas.view();
    const auto size = canvas.view_size();
    const bool first_layout =
        (last_grid_size.x <= 1.0 || last_grid_size.y <= 1.0) && size.x > 1.0 &&
        size.y > 1.0;
    if (inspection_enabled() &&
        (!same_view(view, last_grid_view) || size.x != last_grid_size.x ||
         size.y != last_grid_size.y || pixel_ratio() != projected_ratio))
      overlay.reset();
    // A line can begin or cease fitting between any two zoom levels, even in
    // the same LOD.
    if (first_layout || view.scale_x != projected_scale ||
        pixel_ratio() != projected_ratio) {
      rebuild_scene_layers();
    } else if (!same_view(view, last_grid_view) || size.x != last_grid_size.x ||
               size.y != last_grid_size.y) {
      rebuild_decorations();
    }
    rebuild_grid();
  }

  bool valid_origin(CanvasPoint origin) const {
    // Keep projected coordinates within the canvas's whole-pixel range even
    // when zooming in.
    const double limit = 0x1p52 / nav.max_scale;
    return std::abs(origin.x) < limit && std::abs(origin.y) < limit;
  }

  bool center_view(CanvasPoint center, double scale) {
    if (!std::isfinite(scale))
      return false;
    scale = std::clamp(scale, canvas_min_scale, nav.max_scale);
    auto size = canvas.view_size();
    if (size.x <= 0 || size.y <= 0)
      size = {860, 560};
    const CanvasPoint origin{center.x - size.x / (2 * scale),
                             center.y - size.y / (2 * scale)};
    if (!valid_origin(origin))
      return false;
    pending_fit = auto_fit_active = false;
    canvas.set_view({origin, scale, scale});
    last_view_size = size;
    refresh_view();
    return true;
  }

  const GraphGroup *collapsed_parent(std::string_view id) const {
    const GraphGroup *proxy = nullptr;
    for (std::size_t i = 0; !id.empty() && i < scene.groups.size(); ++i) {
      const auto *group = find_graph_group(scene, id);
      if (!group)
        break;
      if (group->collapsed)
        proxy = group;
      id = group->parent_group_id;
    }
    return proxy;
  }

  void fit_bounds(CanvasPoint center, double width, double height,
                  double padding, bool whole_scene) {
    if (!(width > 0 && height > 0) || !std::isfinite(padding))
      return;
    const CanvasPoint size = canvas.view_size();
    const bool ready = size.x > 0 && size.y > 0;
    const double vw = ready ? size.x : 860.0;
    const double vh = ready ? size.y : 560.0;
    // In narrow splits leave at least half of each axis for the diagram.
    const double pad =
        std::min(std::max(8.0, padding), 0.25 * std::min(vw, vh));
    const double scale =
        std::clamp(std::min((vw - 2 * pad) / width, (vh - 2 * pad) / height),
                   canvas_min_scale, 1.35);
    const CanvasPoint origin{center.x - 0.5 * vw / scale,
                             center.y - 0.5 * vh / scale};
    if (!valid_origin(origin))
      return;

    pending_fit = !ready;
    auto_fit_active = whole_scene;
    pending_fit_padding = padding;
    nav.min_scale = whole_scene ? zoom_floor(scale)
                                : std::min(nav.min_scale, zoom_floor(scale));
    canvas.set_view({origin, scale, scale});
    if (ready)
      last_view_size = size;
    refresh_view();
  }

  void push_selection_event() {
    NodeGraphEvent ev;
    ev.type = NodeGraphEventType::SelectionChanged;
    ev.selection = selected_order;
    if (!selected_order.empty())
      ev.node_id = selected_order.front();
    ev.guide_index = selected_guide;
    pending_events.push_back(std::move(ev));
  }

  void apply_selection(std::vector<std::string> next_ids, bool emit,
                       std::optional<std::size_t> guide = {}) {
    selected_guide = guide;
    selected_order.clear();
    selected_set.clear();
    for (std::string &id : next_ids) {
      if (!id.empty() && selected_set.insert(id).second) {
        selected_order.push_back(std::move(id));
      }
    }
    rebuild_scene_layers();
    if (emit)
      push_selection_event();
  }

  void set_hovered_target(std::string next_id, std::string next_pnode,
                          std::string next_pid,
                          std::optional<std::size_t> guide = {}) {
    if (next_id != hovered_id || next_pnode != hovered_port_node ||
        next_pid != hovered_port_id) {
      hovered_id = std::move(next_id);
      hovered_port_node = std::move(next_pnode);
      hovered_port_id = std::move(next_pid);
      rebuild_scene_layers();
    } else if (guide == hovered_guide) {
      return;
    }
    hovered_guide = guide;
    NodeGraphEvent ev;
    ev.type = NodeGraphEventType::HoverChanged;
    ev.guide_index = guide;
    ev.node_id = hovered_id;
    ev.port_id = hovered_port_id;
    pending_events.push_back(std::move(ev));
  }

  bool inspection_enabled() const {
    return options.show_node_details || options.show_node_context_menu;
  }

  bool gesture_active() const {
    return pointer_pressed || drag_mode != DragMode::None ||
           nav.pan.has_value() || overlay.dragging();
  }

  const std::string *keyboard_item() const {
    const auto &out = render_out;
    if (const auto item = canvas.focused_item(); !item.empty()) {
      const auto hit = out.item_to_target.find(std::string(item));
      return hit != out.item_to_target.end() &&
                     hit->second.kind == HitTarget::Kind::Node
                 ? &hit->first
                 : nullptr;
    }
    for (const auto &id : selected_order) {
      const auto selected = out.node_primary_item.find(id);
      if (selected != out.node_primary_item.end())
        return &selected->second;
    }
    const auto hovered = out.node_primary_item.find(hovered_id);
    if (hovered != out.node_primary_item.end())
      return &hovered->second;
    const auto size = canvas.view_size();
    const auto &view = canvas.view();
    const auto end = view.to_content(size);
    for (const auto &node : scene.nodes) {
      if (node.x >= end.x || node.y >= end.y ||
          node.x + node.width <= view.origin.x ||
          node.y + node.height <= view.origin.y)
        continue;
      const auto item = out.node_primary_item.find(node.id);
      if (item != out.node_primary_item.end())
        return &item->second;
    }
    return nullptr;
  }

  void focus_item(std::string item, bool step) {
    const auto hit = render_out.item_to_target.find(item);
    if (hit == render_out.item_to_target.end() ||
        hit->second.kind != HitTarget::Kind::Node || !canvas.focus_item(item))
      return;
    auto id = hit->second.id;
    // An explicit arrow step can reveal an off-screen neighbor, but merely
    // entering the editor or inspecting an item never moves its camera.
    if (step) {
      if (const auto box = canvas.item_bounds(item)) {
        const auto size = canvas.view_size();
        const auto shift = [](double start, double width, double extent) {
          const double gap = design::gap * 2;
          if (width + 2 * gap > extent)
            return (extent - width) / 2 - start;
          return std::clamp(start, gap, extent - width - gap) - start;
        };
        const auto dx = shift(box->x, box->width, size.x);
        const auto dy = shift(box->y, box->height, size.y);
        if (dx != 0 || dy != 0) {
          auto next = canvas.view();
          next.pan(dx, dy);
          pending_fit = auto_fit_active = false;
          canvas.set_view(next);
          refresh_view();
        }
      }
    }
    if (options.show_node_details)
      overlay.request_details(id, item, true, options.node_details_delay_ms);
    set_hovered_target(std::move(id), {}, {});
  }

  void step_focus(CanvasKey direction) {
    const auto *item = keyboard_item();
    if (!item)
      return;
    const auto &id = render_out.item_to_target.at(*item).id;
    const auto &nodes = scene.nodes;
    const bool reverse = direction == CanvasKey::Left ||
                         direction == CanvasKey::Up ||
                         direction == CanvasKey::End;
    auto index =
        static_cast<std::size_t>(find_graph_node(scene, id) - nodes.data());
    if (direction == CanvasKey::Home || direction == CanvasKey::End)
      index = reverse ? 0 : nodes.size() - 1;
    // Scene order also reaches overlapping and diagonal cards that have no
    // spatial neighbor. Skip every member hidden by a folded ancestor.
    for (std::size_t count = 0; count < nodes.size(); ++count) {
      index = (index + (reverse ? nodes.size() - 1 : 1)) % nodes.size();
      const auto next = render_out.node_primary_item.find(nodes[index].id);
      if (next != render_out.node_primary_item.end()) {
        focus_item(next->second, true);
        return;
      }
    }
  }

  void keyboard_menu() {
    const auto *item = keyboard_item();
    if (!item)
      return;
    const auto box = canvas.item_bounds(*item);
    if (!box)
      return;
    const auto &node = render_out.item_to_target.at(*item).id;
    overlay.open_menu(node, {box->x + box->width / 2, box->y + box->height / 2},
                      options.node_secondary_action);
  }

  // Exact canvas hits (including strokes, sockets and raised cards) always win.
  // Only extend small boxes into empty space, never into a shape's own cutouts.
  std::string nearby_card(CanvasPoint point) const {
    constexpr float target = static_cast<float>(design::pointer_target);
    const auto items = canvas.hit_rect(
        {static_cast<float>(point.x) - target / 2,
         static_cast<float>(point.y) - target / 2, target, target});
    double best = std::numeric_limits<double>::infinity();
    const std::string *nearest = nullptr;
    for (const auto &item : items) {
      const auto hit = render_out.item_to_target.find(item);
      if (hit == render_out.item_to_target.end() ||
          hit->second.kind != HitTarget::Kind::Node)
        continue;
      const auto box = canvas.item_bounds(item);
      if (!box || (box->width >= target && box->height >= target))
        continue;
      const double dx =
          std::max({box->x - point.x, point.x - box->x - box->width, 0.0});
      const double dy =
          std::max({box->y - point.y, point.y - box->y - box->height, 0.0});
      const auto hit_box = design::surface(box->width, box->height);
      if ((dx == 0 && dy == 0) || 2 * dx > hit_box.hit_width - box->width ||
          2 * dy > hit_box.hit_height - box->height)
        continue;
      const double distance = dx * dx + dy * dy;
      if (distance < best) {
        nearest = &item;
        best = distance;
      } else if (distance == best) {
        nearest = nullptr;
      }
    }
    return nearest ? *nearest : std::string{};
  }

  struct NearbyPort {
    std::string node_id;
    std::string port_id;
    GraphPoint pos;
    GraphPortSide side = GraphPortSide::Left;
  };

  std::optional<NearbyPort>
  find_nearest_port(GraphPoint content_pt, double radius_content,
                    std::string_view exclude_node) const {
    double best_dist = radius_content;
    std::optional<NearbyPort> best;
    for (const GraphNode &n : scene.nodes) {
      if (n.ports.empty() || (!exclude_node.empty() && n.id == exclude_node) ||
          is_node_hidden_by_collapsed_group(scene, n))
        continue;
      for (const GraphPort &p : n.ports) {
        const GraphPoint pos = port_world_position(n, p);
        const double d = std::hypot(pos.x - content_pt.x, pos.y - content_pt.y);
        if (d <= best_dist) {
          best_dist = d;
          best = NearbyPort{n.id, p.id, pos, p.side};
        }
      }
    }
    return best;
  }

  void update_wire_snap(GraphPoint cursor_content) {
    const double scale = canvas.view().scale_x;
    const double snap_r =
        std::max(design::pointer_target / 2, options.port_snap_radius_dp) /
        scale;
    wire_preview.snap_valid = false;
    wire_preview.snap_invalid = false;
    wire_snap_node.clear();
    wire_snap_port.clear();
    const auto near = find_nearest_port(cursor_content, snap_r, wire_src_node);
    if (!near) {
      wire_preview.end = {cursor_content.x, cursor_content.y};
      wire_preview.end_side =
          (wire_preview.start_side == GraphPortSide::Left)
              ? GraphPortSide::Right
              : ((wire_preview.start_side == GraphPortSide::Right)
                     ? GraphPortSide::Left
                     : ((wire_preview.start_side == GraphPortSide::Top)
                            ? GraphPortSide::Bottom
                            : GraphPortSide::Top));
      return;
    }
    wire_preview.end = near->pos;
    wire_preview.end_side = near->side;
    const PortConnectResult chk = can_connect_ports(
        scene, wire_src_node, wire_src_port, near->node_id, near->port_id);
    if (chk == PortConnectResult::Ok || (options.auto_mutate_connections &&
                                         chk == PortConnectResult::PortFull)) {
      wire_preview.snap_valid = true;
      wire_snap_node = near->node_id;
      wire_snap_port = near->port_id;
    } else {
      wire_preview.snap_invalid = true;
    }
  }
  void pan_to_minimap_point(CanvasPoint view_pt, const MinimapRect &mm) {
    if (!mm.valid)
      return;
    const double pad_mm = 7.0;
    const double inner_w = std::max(1.0, mm.screen_w - 2.0 * pad_mm);
    const double inner_h = std::max(1.0, mm.screen_h - 2.0 * pad_mm);
    const double fit_s = std::min(
        inner_w / std::max(1.0, static_cast<double>(mm.world_bounds.width)),
        inner_h / std::max(1.0, static_cast<double>(mm.world_bounds.height)));
    const double ox =
        mm.screen_x + pad_mm +
        0.5 * (inner_w - static_cast<double>(mm.world_bounds.width) * fit_s);
    const double oy =
        mm.screen_y + pad_mm +
        0.5 * (inner_h - static_cast<double>(mm.world_bounds.height) * fit_s);
    const double wx =
        static_cast<double>(mm.world_bounds.x) + (view_pt.x - ox) / fit_s;
    const double wy =
        static_cast<double>(mm.world_bounds.y) + (view_pt.y - oy) / fit_s;

    const CanvasPoint vs = canvas.view_size();
    CanvasView v = canvas.view();
    const double vw = (vs.x > 40.0) ? vs.x : 860.0;
    const double vh = (vs.y > 40.0) ? vs.y : 560.0;
    v.origin.x = wx - 0.5 * (vw / v.scale_x);
    v.origin.y = wy - 0.5 * (vh / v.scale_y);
    auto_fit_active = false;
    pending_fit = false;
    canvas.set_view(v);
  }

  GraphPoint snap_node_with_guides(const GraphNode &moved, double x, double y) {
    const double cand_x = x, cand_y = y;

    const double thresh = 6.5 / std::max(0.25, canvas.view().scale_x);
    double best_dx = thresh;
    double best_dy = thresh;
    std::optional<AlignmentGuideLine> guide_x;
    std::optional<AlignmentGuideLine> guide_y;
    const double m_cx = x + moved.width * 0.5;
    const double m_cy = y + moved.height * 0.5;

    for (const GraphNode &peer : scene.nodes) {
      if (peer.id == moved.id || is_node_hidden_by_collapsed_group(scene, peer))
        continue;
      const double p_cx = peer.x + peer.width * 0.5;
      const double p_cy = peer.y + peer.height * 0.5;
      const double min_y = std::min(y, peer.y) - 18.0;
      const double max_y =
          std::max(y + moved.height, peer.y + peer.height) + 18.0;
      const double min_x = std::min(x, peer.x) - 18.0;
      const double max_x =
          std::max(x + moved.width, peer.x + peer.width) + 18.0;

      if (const double d = std::abs(cand_x - peer.x); d < best_dx) {
        best_dx = d;
        x = peer.x;
        guide_x = AlignmentGuideLine{true, peer.x, min_y, max_y};
      }
      if (const double d = std::abs(m_cx - p_cx); d < best_dx) {
        best_dx = d;
        x = p_cx - moved.width * 0.5;
        guide_x = AlignmentGuideLine{true, p_cx, min_y, max_y};
      }
      if (const double d = std::abs(cand_y - peer.y); d < best_dy) {
        best_dy = d;
        y = peer.y;
        guide_y = AlignmentGuideLine{false, peer.y, min_x, max_x};
      }
      if (const double d = std::abs(m_cy - p_cy); d < best_dy) {
        best_dy = d;
        y = p_cy - moved.height * 0.5;
        guide_y = AlignmentGuideLine{false, p_cy, min_x, max_x};
      }
    }
    if (guide_x)
      active_guides.push_back(*guide_x);
    if (guide_y)
      active_guides.push_back(*guide_y);
    return {x, y};
  }

  bool movable(std::string_view id) const {
    if (const auto *group = find_graph_group(scene, id))
      return options.allow_group_drag && group->draggable;
    const auto *node = find_graph_node(scene, id);
    return node && options.allow_node_drag && node->draggable;
  }

  void begin_move(const CanvasEvent &ev, DragMode mode, const std::string &id,
                  GraphPoint origin) {
    if (!ev.ctrl && !selected_set.count(id))
      apply_selection({id}, true);
    drag_mode = mode;
    drag_start_content = ev.content;
    drag_id = id;
    drag_origin = origin;
    drag_delta = {};
    saw_drag = false;
    drag_roots.clear();
    if (selected_set.count(id)) {
      for (const auto &sid : selected_order) {
        if (movable(sid))
          drag_roots.push_back(sid);
      }
    } else {
      drag_roots.push_back(id);
    }
  }

  void move_selection(CanvasPoint pointer, bool snap) {
    active_guides.clear();
    const double dx = pointer.x - drag_start_content.x,
                 dy = pointer.y - drag_start_content.y;
    GraphPoint next = drag_origin;
    if (dx != 0 || dy != 0) {
      next.x = snap_coord(drag_origin.x + dx, options.grid_step, snap);
      next.y = snap_coord(drag_origin.y + dy, options.grid_step, snap);
      if (drag_mode == DragMode::NodeMove && drag_roots.size() == 1 &&
          options.show_alignment_guides)
        next = snap_node_with_guides(*find_graph_node(scene, drag_id), next.x,
                                     next.y);
    }
    const GraphPoint delta{next.x - drag_origin.x, next.y - drag_origin.y};
    if (delta.x == drag_delta.x && delta.y == drag_delta.y)
      return;
    if (!pre_drag_snapshot)
      pre_drag_snapshot = scene;
    // A detour can temporarily invalidate an authored track. Every preview,
    // including the snapped release, uses the single undo snapshot as origin.
    preview_graph_selection(scene, *pre_drag_snapshot, drag_roots, delta.x,
                            delta.y);
    drag_delta = delta;
  }

  bool moving_selection() const {
    return drag_mode == DragMode::GroupMove || drag_mode == DragMode::NodeMove;
  }

  void end_move(const CanvasEvent *release = nullptr) {
    if (!moving_selection())
      return;
    // The release may be the only sample outside the drag threshold.
    if (release && !release->cancelled &&
        (saw_drag ||
         std::hypot(release->view.x - release->start.x,
                    release->view.y - release->start.y) > canvas_drag_slop))
      move_selection(release->content, options.snap_to_grid);
    if (pre_drag_snapshot) {
      if (!release || release->cancelled) {
        if (drag_delta.x != 0 || drag_delta.y != 0)
          preview_graph_selection(scene, *pre_drag_snapshot, drag_roots, 0, 0);
      } else if (drag_delta.x != 0 || drag_delta.y != 0) {
        push_undo_snapshot(std::move(*pre_drag_snapshot));
        for (const auto &id : drag_roots) {
          if (drag_mode == DragMode::GroupMove && id != drag_id)
            continue;
          NodeGraphEvent moved;
          if (find_graph_group(scene, id)) {
            moved.type = NodeGraphEventType::GroupMoved;
            moved.group_id = id;
          } else {
            moved.type = NodeGraphEventType::NodeMoved;
            moved.node_id = id;
          }
          moved.delta = drag_delta;
          pending_events.push_back(std::move(moved));
        }
      }
      pre_drag_snapshot.reset();
      active_guides.clear();
      rebuild_scene_layers();
    } else if (!active_guides.empty()) {
      active_guides.clear();
      rebuild_decorations();
    }
    drag_roots.clear();
    drag_id.clear();
    drag_mode = DragMode::None;
  }

  void toggle_node_collapsed_impl(std::string_view node_id) {
    GraphNode *target = nullptr;
    for (GraphNode &n : scene.nodes) {
      if (n.id == node_id) {
        target = &n;
        break;
      }
    }
    if (!target || !target->collapsible || target->rows.empty())
      return;
    push_undo_snapshot(scene);
    const double old_height = target->height;
    set_node_collapsed(*target, !target->collapsed);
    if (target->height != old_height)
      sync_moved_node_geometry(scene, *target, 0, 0);
    if (!target->parent_group_id.empty()) {
      refit_group_bounds(scene, target->parent_group_id);
    }
    rebuild_scene_layers();
    NodeGraphEvent ev;
    ev.type = NodeGraphEventType::NodeToggled;
    ev.node_id = target->id;
    pending_events.push_back(std::move(ev));
  }
};

NodeGraphView::NodeGraphView(Rml::Element &parent, std::string id,
                             NodeGraphOptions options)
    : impl_(std::make_unique<Impl>(parent, std::move(id), std::move(options))) {
  impl_->rebuild_grid(true);
  impl_->rebuild_scene_layers();
}

NodeGraphView::~NodeGraphView() = default;

void NodeGraphView::set_scene(GraphScene scene) {
  layout_graph_scene(scene);
  impl_->overlay.reset();
  // Pending clicks and focus returns still name the outgoing scene. A new
  // document may reuse exactly the same item IDs.
  if (impl_->inspection_enabled())
    impl_->canvas.take_events();
  impl_->preview_node.clear();
  impl_->pointer_pressed = false;
  impl_->scene = std::move(scene);
  impl_->initial_scene = impl_->scene;
  impl_->undo_stack.clear();
  impl_->redo_stack.clear();
  impl_->selected_order.clear();
  impl_->selected_set.clear();
  impl_->selected_guide.reset();
  impl_->hovered_guide.reset();
  impl_->hovered_id.clear();
  impl_->hovered_port_node.clear();
  impl_->hovered_port_id.clear();
  impl_->drag_mode = DragMode::None;
  impl_->pre_drag_snapshot.reset();
  impl_->drag_roots.clear();
  impl_->nav.pan.reset();
  impl_->nav.pan_middle = false;
  impl_->canvas.clear_item_focus();
  impl_->active_guides.clear();
  impl_->wire_preview.active = false;
  impl_->marquee.active = false;
  impl_->pending_fit = false;
  impl_->auto_fit_active = false;
  impl_->nav.min_scale = zoom_floor(impl_->canvas.view().scale_x);
  impl_->rebuild_grid(true);
  impl_->rebuild_scene_layers();
}

const GraphScene &NodeGraphView::scene() const { return impl_->scene; }

bool NodeGraphView::edge_visible(const std::string &id) const {
  return impl_->render_out.edge_primary_item.count(id) != 0;
}

void NodeGraphView::set_theme(const Workbench &workbench, bool light_hint) {
  impl_->palette = make_node_graph_palette(&workbench, light_hint);
  impl_->rebuild_grid(true);
  impl_->rebuild_scene_layers();
}

std::uint32_t NodeGraphView::role_rgb(GraphColorRole role) const {
  const auto color = role_color(impl_->palette, role);
  return (std::uint32_t{color[0]} << 16) | (std::uint32_t{color[1]} << 8) |
         color[2];
}

void NodeGraphView::set_options(NodeGraphOptions options) {
  impl_->overlay.reset();
  if (impl_->inspection_enabled() && !options.show_node_details &&
      !options.show_node_context_menu)
    impl_->canvas.clear_item_focus();
  impl_->options = std::move(options);
  impl_->overlay.listen(impl_->inspection_enabled());
  impl_->rebuild_grid(true);
  impl_->rebuild_scene_layers();
}

const NodeGraphOptions &NodeGraphView::options() const {
  return impl_->options;
}

void NodeGraphView::set_grid_style(GraphGridStyle style) {
  if (impl_->options.grid_style == style)
    return;
  impl_->options.grid_style = style;
  impl_->rebuild_grid(true);
}

void NodeGraphView::set_selection(const std::vector<std::string> &ids,
                                  std::optional<std::size_t> guide_index) {
  impl_->apply_selection(ids, false, guide_index);
}

const std::vector<std::string> &NodeGraphView::selection() const {
  return impl_->selected_order;
}
std::string_view NodeGraphView::hovered_id() const { return impl_->hovered_id; }
std::string_view NodeGraphView::hovered_port_node() const {
  return impl_->hovered_port_node;
}
std::string_view NodeGraphView::hovered_port_id() const {
  return impl_->hovered_port_id;
}

void NodeGraphView::set_preview_node(std::string_view node_id) {
  if (impl_->preview_node == node_id)
    return;
  const bool had_preview = !impl_->preview_node.empty();
  impl_->preview_node = node_id;
  if (!impl_->render_out.node_primary_item.count(impl_->preview_node)) {
    impl_->preview_node.clear();
    if (!had_preview)
      return;
  }
  if (impl_->hovered_id.empty())
    impl_->rebuild_scene_layers();
}

bool NodeGraphView::node_menu_open() const {
  return impl_->overlay.menu_open();
}

bool NodeGraphView::node_details_visible() const {
  return impl_->overlay.details_visible();
}

void NodeGraphView::describe_accessibility(AccessibilityFrame &frame,
                                           std::string_view parent,
                                           float framebuffer_scale) const {
  impl_->overlay.describe_accessibility(frame, parent, framebuffer_scale);
}

bool NodeGraphView::handle_accessibility(const AccessibilityRequest &request) {
  if (!impl_->overlay.handle_accessibility(request))
    return false;
  const auto action = request.action;
  if (action != AccessibleAction::Select &&
      action != AccessibleAction::AddSelection &&
      action != AccessibleAction::RemoveSelection)
    return true;
  // Canvas owns item focus, while this view owns semantic selection.
  const auto &targets = impl_->render_out.item_to_target;
  const auto hit = targets.find(std::string(impl_->canvas.focused_item()));
  if (hit == targets.end())
    return false;
  const auto &target = hit->second;
  if (action == AccessibleAction::Select) {
    impl_->apply_selection({target.id}, true, target.guide_index);
  } else if (impl_->selected_set.count(target.id) !=
             static_cast<std::size_t>(action ==
                                      AccessibleAction::AddSelection)) {
    auto next = impl_->selected_order;
    if (action == AccessibleAction::AddSelection)
      next.push_back(target.id);
    else
      next.erase(std::find(next.begin(), next.end(), target.id));
    impl_->apply_selection(std::move(next), true);
  }
  return true;
}

void NodeGraphView::fit_view(double padding_dp) {
  const Rect b = compute_graph_bounds(impl_->scene);
  impl_->fit_bounds({b.x + 0.5 * b.width, b.y + 0.5 * b.height}, b.width,
                    b.height, padding_dp, true);
}

void NodeGraphView::restore_view(const CanvasView &view) {
  if (!impl_->valid_origin(view.origin) || !std::isfinite(view.scale_x) ||
      view.scale_x <= 0.0 || view.scale_x != view.scale_y)
    return;

  // The saved scale may come from a smaller pane, before this one has even been
  // laid out.
  const double scale =
      std::clamp(view.scale_x, canvas_min_scale, impl_->nav.max_scale);
  impl_->nav.min_scale = std::min(impl_->nav.min_scale, zoom_floor(scale));
  impl_->pending_fit = false;
  impl_->auto_fit_active = false;
  impl_->nav.pan.reset();
  impl_->nav.pan_middle = false;
  impl_->canvas.set_view({view.origin, scale, scale});
  impl_->last_view_size = impl_->canvas.view_size();
  impl_->refresh_view();
}

void NodeGraphView::reset_zoom() {
  const Rect b = compute_graph_bounds(impl_->scene);
  impl_->center_view({b.x + 0.5 * b.width, b.y + 0.5 * b.height}, 1.0);
}

void NodeGraphView::zoom_by(double factor) {
  if (!std::isfinite(factor) || factor <= 0.0)
    return;
  impl_->pending_fit = false;
  impl_->auto_fit_active = false;
  auto vs = impl_->canvas.view_size();
  if (vs.x <= 0 || vs.y <= 0)
    vs = impl_->last_view_size;
  const CanvasPoint center{std::max(1.0, vs.x) * 0.5,
                           std::max(1.0, vs.y) * 0.5};
  CanvasView v = impl_->canvas.view();
  const double next = std::clamp(v.scale_x * factor, impl_->nav.min_scale,
                                 impl_->nav.max_scale);
  const double ratio = (v.scale_x > 0.0) ? (next / v.scale_x) : 1.0;
  v.zoom_x_at(center.x, ratio);
  v.zoom_y_at(center.y, ratio);
  impl_->canvas.set_view(v);
  impl_->refresh_view();
}

bool NodeGraphView::zoom_to_node(std::string_view node_id) {
  const auto *node = find_graph_node(impl_->scene, node_id);
  const auto size = impl_->canvas.view_size();
  if (!node || size.x <= 0 || size.y <= 0 || impl_->gesture_active() ||
      is_node_hidden_by_collapsed_group(impl_->scene, *node))
    return false;
  const double pad =
      std::min(design::outer_gap, 0.25 * std::min(size.x, size.y));
  const double scale =
      std::min({std::max(impl_->canvas.view().scale_x, 1.35),
                (size.x - 2 * pad) / std::max(1.0, node->width),
                (size.y - 2 * pad) / std::max(1.0, node->height)});
  if (!impl_->center_view(
          {node->x + node->width / 2, node->y + node->height / 2}, scale))
    return false;
  impl_->nav.min_scale = std::min(impl_->nav.min_scale, zoom_floor(scale));
  return true;
}

bool NodeGraphView::focus_node(std::string_view node_id, double min_scale) {
  const auto *n = find_graph_node(impl_->scene, node_id);
  if (!n || !std::isfinite(min_scale))
    return false;
  if (const auto *proxy = impl_->collapsed_parent(n->parent_group_id))
    return focus_group(proxy->id, min_scale);
  return impl_->center_view({n->x + n->width / 2, n->y + n->height / 2},
                            std::max(impl_->canvas.view().scale_x, min_scale));
}

bool NodeGraphView::focus_group(std::string_view group_id, double min_scale) {
  const auto *g = find_graph_group(impl_->scene, group_id);
  if (!g || !std::isfinite(min_scale))
    return false;
  if (const auto *proxy = impl_->collapsed_parent(g->parent_group_id))
    g = proxy;
  auto size = impl_->canvas.view_size();
  if (size.x <= 0 || size.y <= 0)
    size = {860, 560};
  const double pad = std::min(48.0, 0.25 * std::min(size.x, size.y));
  const double fit = std::min((size.x - 2 * pad) / std::max(80.0, g->width),
                              (size.y - 2 * pad) / std::max(80.0, g->height));
  return impl_->center_view({g->x + g->width / 2, g->y + g->height / 2},
                            std::clamp(std::max(min_scale, fit), 0.20, 1.35));
}

void NodeGraphView::fit_selection_or_view(double padding_dp) {
  if (impl_->selected_order.empty()) {
    fit_view(padding_dp);
    return;
  }
  double min_x = 1e18, min_y = 1e18, max_x = -1e18, max_y = -1e18;
  auto include = [&](double x, double y) {
    min_x = std::min(min_x, x);
    min_y = std::min(min_y, y);
    max_x = std::max(max_x, x);
    max_y = std::max(max_y, y);
  };
  for (const std::string &sid : impl_->selected_order) {
    const GraphGroup *group = nullptr;
    if (const auto *n = find_graph_node(impl_->scene, sid)) {
      group = impl_->collapsed_parent(n->parent_group_id);
      if (!group) {
        include(n->x, n->y);
        include(n->x + n->width, n->y + n->height);
      }
    } else if (const auto *g = find_graph_group(impl_->scene, sid)) {
      group = impl_->collapsed_parent(g->parent_group_id);
      if (!group)
        group = g;
    } else {
      const auto &out = impl_->render_out;
      const auto edge = out.edge_primary_item.find(sid);
      if (edge != out.edge_primary_item.end()) {
        for (const auto &p : (*out.edges)[edge->second].points)
          include(p.x, p.y);
      }
    }
    if (group) {
      include(group->x, group->y);
      include(group->x + group->width, group->y + group->height);
    }
  }
  for (const auto &guide : impl_->scene.guides) {
    if (guide.kind != GraphGuideKind::ActivationBar ||
        !impl_->selected_set.count(guide.node_id) ||
        !impl_->render_out.node_primary_item.count(guide.node_id))
      continue;
    include(guide.x, guide.y);
    include(guide.x + guide.width, guide.y + guide.height);
  }
  if (min_x > max_x) {
    fit_view(padding_dp);
    return;
  }
  impl_->fit_bounds({0.5 * (min_x + max_x), 0.5 * (min_y + max_y)},
                    std::max(80.0, max_x - min_x),
                    std::max(80.0, max_y - min_y), std::max(16.0, padding_dp),
                    false);
}

bool NodeGraphView::undo() {
  impl_->end_move();
  if (impl_->undo_stack.empty())
    return false;
  impl_->overlay.reset();
  if (impl_->redo_stack.size() >= 40u) {
    impl_->redo_stack.erase(impl_->redo_stack.begin());
  }
  impl_->redo_stack.push_back(std::move(impl_->scene));
  impl_->scene = std::move(impl_->undo_stack.back());
  impl_->undo_stack.pop_back();
  impl_->active_guides.clear();
  impl_->rebuild_scene_layers();
  NodeGraphEvent hev;
  hev.type = NodeGraphEventType::HistoryChanged;
  impl_->pending_events.push_back(std::move(hev));
  return true;
}

bool NodeGraphView::redo() {
  impl_->end_move();
  if (impl_->redo_stack.empty())
    return false;
  impl_->overlay.reset();
  if (impl_->undo_stack.size() >= 40u) {
    impl_->undo_stack.erase(impl_->undo_stack.begin());
  }
  impl_->undo_stack.push_back(std::move(impl_->scene));
  impl_->scene = std::move(impl_->redo_stack.back());
  impl_->redo_stack.pop_back();
  impl_->active_guides.clear();
  impl_->rebuild_scene_layers();
  NodeGraphEvent hev;
  hev.type = NodeGraphEventType::HistoryChanged;
  impl_->pending_events.push_back(std::move(hev));
  return true;
}

bool NodeGraphView::can_undo() const { return !impl_->undo_stack.empty(); }
bool NodeGraphView::can_redo() const { return !impl_->redo_stack.empty(); }

void NodeGraphView::reset_layout() {
  impl_->end_move();
  impl_->push_undo_snapshot(impl_->scene);
  impl_->scene = impl_->initial_scene;
  impl_->active_guides.clear();
  impl_->rebuild_scene_layers();
  fit_view(48.0);
}

void NodeGraphView::select_all() {
  std::vector<std::string> ids;
  ids.reserve(impl_->scene.nodes.size());
  for (const GraphNode &n : impl_->scene.nodes) {
    if (!is_node_hidden_by_collapsed_group(impl_->scene, n)) {
      ids.push_back(n.id);
    }
  }
  impl_->apply_selection(std::move(ids), true);
}

void NodeGraphView::toggle_group_collapsed(std::string_view group_id) {
  impl_->end_move();
  const GraphGroup *g = find_graph_group(impl_->scene, group_id);
  if (!g || !g->collapsible)
    return;
  impl_->push_undo_snapshot(impl_->scene);
  const bool next_state = !g->collapsed;
  set_group_collapsed(impl_->scene, group_id, next_state);
  impl_->rebuild_scene_layers();
  NodeGraphEvent ev;
  ev.type = NodeGraphEventType::GroupToggled;
  ev.group_id = std::string(group_id);
  impl_->pending_events.push_back(std::move(ev));
}

void NodeGraphView::toggle_node_collapsed(std::string_view node_id) {
  impl_->end_move();
  impl_->toggle_node_collapsed_impl(node_id);
}

void NodeGraphView::collapse_all_groups(bool collapsed) {
  impl_->end_move();
  if (impl_->scene.groups.empty())
    return;
  impl_->push_undo_snapshot(impl_->scene);
  for (std::size_t i = 0u; i < impl_->scene.groups.size(); ++i) {
    if (impl_->scene.groups[i].collapsible) {
      set_group_collapsed(impl_->scene, impl_->scene.groups[i].id, collapsed);
    }
  }
  impl_->rebuild_scene_layers();
  NodeGraphEvent ev;
  ev.type = NodeGraphEventType::GroupToggled;
  impl_->pending_events.push_back(std::move(ev));
}

bool NodeGraphView::focus_edge(std::string_view edge_id, double min_scale) {
  if (!std::isfinite(min_scale))
    return false;
  const auto &out = impl_->render_out;
  const auto edge = out.edge_primary_item.find(std::string(edge_id));
  const double scale = std::max(impl_->canvas.view().scale_x, min_scale);
  if (edge != out.edge_primary_item.end()) {
    const auto &item = (*out.edges)[edge->second];
    return impl_->center_view(
        edge_center(item.points, item.shape == CanvasShape::Bezier), scale);
  }
  // Hosts may focus a weight-filtered link before selecting it to reveal its
  // stroke.
  for (const auto &candidate : impl_->scene.edges) {
    if (candidate.id != edge_id)
      continue;
    bool bezier = false;
    const auto points = resolve_edge_polyline(impl_->scene, candidate, &bezier);
    return !points.empty() &&
           impl_->center_view(edge_center(points, bezier), scale);
  }
  return false;
}

GraphZoomLod NodeGraphView::zoom_lod() const { return impl_->active_lod; }
const CanvasView &NodeGraphView::view() const { return impl_->canvas.view(); }
CanvasPoint NodeGraphView::view_size() const {
  return impl_->canvas.view_size();
}

void NodeGraphView::update() {
  const CanvasPoint cur_vs = impl_->canvas.view_size();
  if (cur_vs.x > 0 && cur_vs.y > 0) {
    if (impl_->pending_fit) {
      if (impl_->auto_fit_active)
        fit_view(impl_->pending_fit_padding);
      else
        fit_selection_or_view(impl_->pending_fit_padding);
    }
    if (impl_->last_view_size.x > 0 && impl_->last_view_size.y > 0 &&
        (cur_vs.x != impl_->last_view_size.x ||
         cur_vs.y != impl_->last_view_size.y)) {
      if (impl_->auto_fit_active) {
        fit_view(impl_->pending_fit_padding);
      } else {
        CanvasView v = impl_->canvas.view();
        v.origin.x += (impl_->last_view_size.x - cur_vs.x) / (2.0 * v.scale_x);
        v.origin.y += (impl_->last_view_size.y - cur_vs.y) / (2.0 * v.scale_y);
        impl_->canvas.set_view(v);
      }
    }
    impl_->last_view_size = cur_vs;
  }
  if (impl_->inspection_enabled() &&
      (impl_->last_grid_size.x != cur_vs.x ||
       impl_->last_grid_size.y != cur_vs.y ||
       !same_view(impl_->last_grid_view, impl_->canvas.view())))
    impl_->refresh_view();
  if (impl_->language != language_revision()) {
    impl_->overlay.reset();
    impl_->rebuild_scene_layers();
  }
  const CanvasView before_view = impl_->canvas.view();
  const bool returning = impl_->overlay.menu_closed();
  if (returning) {
    if (auto command = impl_->overlay.take_command();
        command &&
        impl_->render_out.node_primary_item.count(command->node_id)) {
      if (command->secondary) {
        NodeGraphEvent action;
        action.type = NodeGraphEventType::NodeSecondaryAction;
        action.node_id = std::move(command->node_id);
        impl_->pending_events.push_back(std::move(action));
      } else {
        zoom_to_node(command->node_id);
      }
    }
  }
  auto events = impl_->canvas.take_events();
  std::unordered_map<std::string, HitTarget> snapshot_targets;
  for (CanvasEvent &ev : events) {
    if (impl_->has_small_nodes && ev.item.empty() && !ev.left &&
        (ev.type == CanvasEventType::Move || ev.type == CanvasEventType::Down ||
         ev.type == CanvasEventType::Click)) {
      ev.item = impl_->nearby_card(ev.type == CanvasEventType::Click ? ev.start
                                                                     : ev.view);
    }
    if (ev.item.empty())
      continue;
    const auto hit = impl_->render_out.item_to_target.find(ev.item);
    if (hit != impl_->render_out.item_to_target.end())
      snapshot_targets.insert(*hit);
  }
  for (std::size_t event_index = 0; event_index < events.size();
       ++event_index) {
    const auto &ev = events[event_index];
    if (ev.type == CanvasEventType::Down)
      impl_->pointer_pressed = true;
    else if (ev.type == CanvasEventType::Up)
      impl_->pointer_pressed = false;

    const auto node_hit = [&]() -> const HitTarget * {
      const auto hit = snapshot_targets.find(ev.item);
      if (hit == snapshot_targets.end() ||
          (hit->second.kind != HitTarget::Kind::Node &&
           hit->second.kind != HitTarget::Kind::Guide))
        return nullptr;
      return &hit->second;
    };
    if (ev.type == CanvasEventType::Click && ev.button != 0) {
      if (ev.button == 1 && impl_->options.show_node_context_menu &&
          !impl_->gesture_active()) {
        if (const auto *target = node_hit())
          impl_->overlay.open_menu(target->id, ev.view,
                                   impl_->options.node_secondary_action);
      }
      continue;
    }
    if (impl_->inspection_enabled()) {
      if (ev.type == CanvasEventType::Focus) {
        if (impl_->overlay.card_active())
          continue;
        if (ev.left) {
          impl_->overlay.clear_details();
          if (!impl_->canvas.focused_item().empty() &&
              !impl_->overlay.menu_open())
            impl_->set_hovered_target({}, {}, {});
        } else if (!returning && !impl_->gesture_active() &&
                   !impl_->overlay.menu_open() &&
                   (event_index + 1 == events.size() ||
                    events[event_index + 1].type != CanvasEventType::Down)) {
          if (const auto *item = impl_->keyboard_item())
            impl_->focus_item(*item, false);
        }
        continue;
      }
      if (ev.type == CanvasEventType::Down ||
          ev.type == CanvasEventType::Wheel ||
          ev.type == CanvasEventType::Drag) {
        impl_->overlay.clear_details();
        if (ev.type == CanvasEventType::Down && ev.button == 0)
          impl_->canvas.clear_item_focus();
      } else if (impl_->options.show_node_details && !impl_->gesture_active() &&
                 (ev.type == CanvasEventType::Move ||
                  (ev.type == CanvasEventType::Click && ev.clicks == 1))) {
        if (const auto *target = node_hit())
          impl_->overlay.request_details(target->id, ev.item, false,
                                         impl_->options.node_details_delay_ms);
        else
          impl_->overlay.leave(ev.left);
      }
    }
    if (ev.type == CanvasEventType::Move &&
        impl_->drag_mode == DragMode::None && !impl_->nav.pan &&
        (!impl_->overlay.dragging() || ev.left)) {
      if (impl_->options.show_node_details && !ev.left)
        impl_->overlay.track_pointer(ev.view);
      if (ev.left || ev.item.empty()) {
        impl_->set_hovered_target({}, {}, {});
      } else {
        const auto hit = snapshot_targets.find(ev.item);
        if (hit == snapshot_targets.end()) {
          impl_->set_hovered_target({}, {}, {});
        } else if (hit->second.kind == HitTarget::Kind::Port) {
          impl_->set_hovered_target(hit->second.id, hit->second.id,
                                    hit->second.port_id);
        } else {
          impl_->set_hovered_target(hit->second.id, {}, {},
                                    hit->second.guide_index);
        }
      }
    }

    if (ev.type == CanvasEventType::Down && ev.button == 0) {
      const auto hit = ev.item.empty() ? snapshot_targets.end()
                                       : snapshot_targets.find(ev.item);
      if (hit != snapshot_targets.end() &&
          hit->second.kind == HitTarget::Kind::Minimap) {
        impl_->drag_mode = DragMode::MinimapPan;
        impl_->drag_minimap = impl_->render_out.minimap;
        impl_->pan_to_minimap_point(ev.view, impl_->drag_minimap);
        continue;
      }
      if (hit != snapshot_targets.end() &&
          (hit->second.kind == HitTarget::Kind::GroupToggle ||
           hit->second.kind == HitTarget::Kind::NodeToggle)) {
        continue;
      }
      bool started_port_wire = false;
      std::string port_node_id;
      std::string port_id;
      if (hit != snapshot_targets.end() &&
          hit->second.kind == HitTarget::Kind::Port &&
          impl_->options.allow_port_connect) {
        port_node_id = hit->second.id;
        port_id = hit->second.port_id;
        started_port_wire = true;
      } else if (impl_->options.allow_port_connect &&
                 impl_->options.show_ports) {
        // Expanded socket targets must not consume the centre of a small card
        // at fit.
        const double grab_r =
            design::pointer_target / (2 * impl_->canvas.view().scale_x);
        const auto *card = hit != snapshot_targets.end() &&
                                   hit->second.kind == HitTarget::Kind::Node
                               ? find_graph_node(impl_->scene, hit->second.id)
                               : nullptr;
        if (ev.item.empty() || (card && card->width >= 2.0 * grab_r &&
                                card->height >= 2.0 * grab_r)) {
          const auto near = impl_->find_nearest_port(
              {ev.content.x, ev.content.y}, grab_r, {});
          if (near && (!card || card->id == near->node_id)) {
            port_node_id = near->node_id;
            port_id = near->port_id;
            started_port_wire = true;
          }
        }
      }
      if (started_port_wire) {
        if (const GraphNode *n = find_graph_node(impl_->scene, port_node_id)) {
          if (const GraphPort *p = find_graph_port(*n, port_id)) {
            impl_->drag_mode = DragMode::PortWire;
            impl_->drag_start_content = ev.content;
            impl_->wire_src_node = n->id;
            impl_->wire_src_port = p->id;
            impl_->wire_preview.active = true;
            impl_->wire_preview.start = port_world_position(*n, *p);
            impl_->wire_preview.start_side = p->side;
            impl_->wire_preview.color = p->custom_color.value_or(
                role_color(impl_->palette, p->color_role));
            impl_->update_wire_snap({ev.content.x, ev.content.y});
            impl_->rebuild_decorations();
            continue;
          }
        }
      }
      if (hit != snapshot_targets.end() &&
          hit->second.kind == HitTarget::Kind::Group &&
          impl_->options.allow_group_drag) {
        const GraphGroup *grp = find_graph_group(impl_->scene, hit->second.id);
        if (grp && grp->draggable) {
          impl_->begin_move(ev, DragMode::GroupMove, grp->id, {grp->x, grp->y});
          continue;
        }
      }
      if (hit != snapshot_targets.end() &&
          hit->second.kind == HitTarget::Kind::Node &&
          impl_->options.allow_node_drag) {
        const GraphNode *n = find_graph_node(impl_->scene, hit->second.id);
        if (n && n->draggable) {
          impl_->begin_move(ev, DragMode::NodeMove, n->id, {n->x, n->y});
          continue;
        }
      }
      if (ev.item.empty() && ev.shift && impl_->options.allow_marquee_select) {
        impl_->drag_mode = DragMode::Marquee;
        impl_->marquee.active = true;
        impl_->marquee.a = {ev.content.x, ev.content.y};
        impl_->marquee.b = {ev.content.x, ev.content.y};
        impl_->rebuild_decorations();
        continue;
      }
    }

    if (ev.type == CanvasEventType::Drag &&
        impl_->drag_mode != DragMode::None) {
      if (impl_->drag_mode == DragMode::MinimapPan) {
        impl_->pan_to_minimap_point(ev.view, impl_->drag_minimap);
        continue;
      }
      if (impl_->moving_selection()) {
        impl_->saw_drag = true;
        // Absolute displacement lets us route only the last queued sample
        // before painting. A release below also supplies its own position.
        if (event_index + 1 < events.size()) {
          const auto next = events[event_index + 1].type;
          if (next == CanvasEventType::Drag || next == CanvasEventType::Up)
            continue;
        }
        impl_->move_selection(ev.content, impl_->options.snap_to_grid &&
                                              impl_->options.live_snap_to_grid);
        impl_->rebuild_scene_layers();
        continue;
      }
      if (impl_->drag_mode == DragMode::PortWire) {
        impl_->update_wire_snap({ev.content.x, ev.content.y});
        impl_->rebuild_decorations();
        continue;
      }
      if (impl_->drag_mode == DragMode::Marquee) {
        impl_->marquee.b = {ev.content.x, ev.content.y};
        impl_->rebuild_decorations();
        continue;
      }
    }

    if (ev.type == CanvasEventType::Up && impl_->drag_mode != DragMode::None) {
      const DragMode ended = impl_->drag_mode;
      if (impl_->moving_selection()) {
        impl_->end_move(&ev);
        continue;
      }
      impl_->drag_mode = DragMode::None;
      impl_->active_guides.clear();
      if (ended == DragMode::MinimapPan)
        continue;
      if (ended == DragMode::PortWire) {
        impl_->wire_preview.active = false;
        if (!ev.cancelled) {
          impl_->update_wire_snap({ev.content.x, ev.content.y});
          if (impl_->wire_preview.snap_valid &&
              !impl_->wire_snap_node.empty()) {
            std::string created_edge_id;
            if (impl_->options.auto_mutate_connections) {
              impl_->push_undo_snapshot(impl_->scene);
              if (const auto eid = connect_ports(
                      impl_->scene, impl_->wire_src_node, impl_->wire_src_port,
                      impl_->wire_snap_node, impl_->wire_snap_port)) {
                created_edge_id = *eid;
                impl_->rebuild_scene_layers();
              }
            }
            if (!impl_->options.auto_mutate_connections ||
                !created_edge_id.empty()) {
              NodeGraphEvent cev;
              cev.type = NodeGraphEventType::EdgeConnected;
              cev.edge_id = created_edge_id;
              cev.node_id = impl_->wire_src_node;
              cev.port_id = impl_->wire_src_port;
              cev.target_node_id = impl_->wire_snap_node;
              cev.target_port_id = impl_->wire_snap_port;
              impl_->pending_events.push_back(std::move(cev));
            }
          } else if (!impl_->wire_preview.snap_invalid) {
            const double dist =
                std::hypot(ev.content.x - impl_->drag_start_content.x,
                           ev.content.y - impl_->drag_start_content.y);
            if (dist > 12.0 / std::max(0.25, impl_->canvas.view().scale_x)) {
              NodeGraphEvent wev;
              wev.type = NodeGraphEventType::WireDroppedOnCanvas;
              wev.node_id = impl_->wire_src_node;
              wev.port_id = impl_->wire_src_port;
              wev.delta = {ev.content.x, ev.content.y};
              impl_->pending_events.push_back(std::move(wev));
            }
          }
        }
        impl_->wire_src_node.clear();
        impl_->wire_src_port.clear();
        impl_->wire_snap_node.clear();
        impl_->wire_snap_port.clear();
        impl_->wire_preview.snap_valid = false;
        impl_->wire_preview.snap_invalid = false;
        impl_->rebuild_decorations();
        continue;
      }
      if (ended == DragMode::Marquee) {
        impl_->marquee.active = false;
        if (!ev.cancelled) {
          const double x0 = std::min(impl_->marquee.a.x, impl_->marquee.b.x);
          const double y0 = std::min(impl_->marquee.a.y, impl_->marquee.b.y);
          const double x1 = std::max(impl_->marquee.a.x, impl_->marquee.b.x);
          const double y1 = std::max(impl_->marquee.a.y, impl_->marquee.b.y);
          std::vector<std::string> enclosed;
          for (const GraphNode &n : impl_->scene.nodes) {
            if (is_node_hidden_by_collapsed_group(impl_->scene, n))
              continue;
            if (n.x + n.width >= x0 && n.x <= x1 && n.y + n.height >= y0 &&
                n.y <= y1) {
              enclosed.push_back(n.id);
            }
          }
          impl_->apply_selection(std::move(enclosed), true);
        } else {
          impl_->rebuild_decorations();
        }
        continue;
      }
    }

    // A step and Enter may both arrive before update(). The canvas captured
    // the old item in that case; activate the focus established by the step.
    if (impl_->inspection_enabled() && !impl_->gesture_active() &&
        ev.key == CanvasKey::Enter &&
        (ev.type == CanvasEventType::Key ||
         ev.type == CanvasEventType::Activate)) {
      if (const auto *item = impl_->keyboard_item()) {
        const auto &target = impl_->render_out.item_to_target.at(*item);
        impl_->overlay.clear_details();
        NodeGraphEvent activation;
        activation.type = NodeGraphEventType::NodeDoubleClicked;
        activation.node_id = target.id;
        activation.selection = impl_->selected_order;
        impl_->pending_events.push_back(std::move(activation));
        continue;
      }
    }

    if (ev.type == CanvasEventType::Key) {
      if (impl_->moving_selection()) {
        if (ev.key == CanvasKey::Escape)
          impl_->end_move();
        continue;
      }
      if (ev.key == CanvasKey::Escape) {
        impl_->overlay.clear_details();
        if (!impl_->selected_order.empty())
          impl_->apply_selection({}, true);
        continue;
      }
      if (ev.key == CanvasKey::Home &&
          !(impl_->inspection_enabled() && ev.ctrl)) {
        fit_selection_or_view(48.0);
        continue;
      }
      const bool arrow = ev.key == CanvasKey::Left ||
                         ev.key == CanvasKey::Right ||
                         ev.key == CanvasKey::Up || ev.key == CanvasKey::Down;
      if (impl_->inspection_enabled() && !impl_->gesture_active() && !ev.alt) {
        if (impl_->options.show_node_context_menu && !ev.ctrl &&
            (ev.key == CanvasKey::Menu ||
             (ev.key == CanvasKey::F10 && ev.shift))) {
          impl_->keyboard_menu();
          continue;
        }
        // Keep plain arrows for nudging a movable selection. Ctrl+Arrow always
        // steps through cards without committing a selection or an edit.
        if (ev.key == CanvasKey::Home || ev.key == CanvasKey::End ||
            (arrow && (ev.ctrl || std::none_of(impl_->selected_order.begin(),
                                               impl_->selected_order.end(),
                                               [&](const auto &id) {
                                                 return impl_->movable(id);
                                               })))) {
          impl_->step_focus(ev.key);
          continue;
        }
        if (ev.key == CanvasKey::Space && !ev.ctrl) {
          if (const auto *item = impl_->keyboard_item()) {
            const auto &hit = impl_->render_out.item_to_target.at(*item);
            impl_->apply_selection({hit.id}, true);
          }
          continue;
        }
      }
      if (arrow && !impl_->selected_order.empty()) {
        impl_->overlay.clear_details();
        const double step =
            std::max(6.0, impl_->options.grid_step) * (ev.shift ? 1.0 : 0.5);
        const double ndx = (ev.key == CanvasKey::Left)
                               ? -step
                               : ((ev.key == CanvasKey::Right) ? step : 0.0);
        const double ndy = (ev.key == CanvasKey::Up)
                               ? -step
                               : ((ev.key == CanvasKey::Down) ? step : 0.0);
        std::vector<std::string> roots;
        for (const auto &id : impl_->selected_order) {
          if (impl_->movable(id))
            roots.push_back(id);
        }
        if (roots.empty())
          continue;
        impl_->push_undo_snapshot(impl_->scene);
        translate_graph_selection(impl_->scene, roots, ndx, ndy);
        impl_->rebuild_scene_layers();
        continue;
      }
      if ((ev.key == CanvasKey::Delete || ev.key == CanvasKey::Backspace) &&
          impl_->options.allow_port_connect && !impl_->selected_order.empty()) {
        bool any_removed = false;
        std::vector<std::string> keep;
        GraphScene snap_before = impl_->scene;
        for (const std::string &sid : impl_->selected_order) {
          const bool is_edge =
              std::any_of(impl_->scene.edges.begin(), impl_->scene.edges.end(),
                          [&](const GraphEdge &e) { return e.id == sid; });
          if (is_edge) {
            if (!impl_->options.auto_mutate_connections ||
                disconnect_edge(impl_->scene, sid)) {
              NodeGraphEvent dev;
              dev.type = NodeGraphEventType::EdgeDisconnected;
              dev.edge_id = sid;
              impl_->pending_events.push_back(std::move(dev));
              any_removed = true;
            }
          } else {
            keep.push_back(sid);
          }
        }
        if (any_removed) {
          if (impl_->options.auto_mutate_connections) {
            impl_->push_undo_snapshot(std::move(snap_before));
          }
          impl_->apply_selection(std::move(keep), true);
        }
        continue;
      }
    }

    if (navigate_canvas(impl_->canvas, impl_->nav, ev)) {
      impl_->auto_fit_active = false;
      continue;
    }

    if (ev.type == CanvasEventType::Click ||
        ev.type == CanvasEventType::Activate) {
      if (ev.item.empty()) {
        if (!impl_->selected_order.empty()) {
          impl_->apply_selection({}, true);
        }
        continue;
      }
      const auto hit = snapshot_targets.find(ev.item);
      if (hit == snapshot_targets.end())
        continue;
      const std::string &target_id = hit->second.id;

      if (hit->second.kind == HitTarget::Kind::GroupToggle) {
        toggle_group_collapsed(target_id);
        continue;
      }
      if (hit->second.kind == HitTarget::Kind::NodeToggle) {
        toggle_node_collapsed(target_id);
        continue;
      }
      if (hit->second.kind == HitTarget::Kind::Minimap) {
        if (ev.type == CanvasEventType::Activate)
          impl_->pan_to_minimap_point(ev.view, impl_->render_out.minimap);
        continue;
      }

      if (ev.clicks >= 2 && hit->second.kind == HitTarget::Kind::Group) {
        toggle_group_collapsed(target_id);
        continue;
      }
      if (ev.clicks >= 2 && (hit->second.kind == HitTarget::Kind::Node ||
                             hit->second.kind == HitTarget::Kind::Guide)) {
        impl_->overlay.clear_details();
        NodeGraphEvent dev;
        dev.type = NodeGraphEventType::NodeDoubleClicked;
        dev.node_id = target_id;
        dev.guide_index = hit->second.guide_index;
        dev.selection = impl_->selected_order;
        impl_->pending_events.push_back(std::move(dev));
        continue;
      }

      if (ev.ctrl) {
        std::vector<std::string> next = impl_->selected_order;
        const auto it = std::find(next.begin(), next.end(), target_id);
        if (it != next.end())
          next.erase(it);
        else
          next.push_back(target_id);
        impl_->apply_selection(std::move(next), true);
      } else if (impl_->selected_order.size() != 1u ||
                 impl_->selected_order.front() != target_id) {
        impl_->apply_selection({target_id}, true, hit->second.guide_index);
      } else if (impl_->selected_guide != hit->second.guide_index) {
        impl_->selected_guide = hit->second.guide_index;
        impl_->push_selection_event();
      }
    }
  }

  impl_->refresh_view();
  if (impl_->inspection_enabled())
    impl_->overlay.update(impl_->scene,
                          impl_->render_out.hover_needs_details ||
                                  impl_->hovered_guide
                              ? std::string_view{}
                              : std::string_view(impl_->hovered_id),
                          impl_->options.show_node_context_menu);
  if (!same_view(before_view, impl_->canvas.view())) {
    NodeGraphEvent vev;
    vev.type = NodeGraphEventType::ViewportChanged;
    impl_->pending_events.push_back(std::move(vev));
  }
}

std::vector<NodeGraphEvent> NodeGraphView::take_events() {
  std::vector<NodeGraphEvent> out;
  out.swap(impl_->pending_events);
  return out;
}

CanvasStats NodeGraphView::stats() const { return impl_->canvas.stats(); }

std::vector<GraphLabel> NodeGraphView::visible_labels() const {
  return drawn_labels(impl_->canvas, impl_->render_out);
}
Canvas &NodeGraphView::canvas() { return impl_->canvas; }
const Canvas &NodeGraphView::canvas() const { return impl_->canvas; }

} // namespace rmlui_visual
