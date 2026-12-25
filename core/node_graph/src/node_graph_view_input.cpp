#include "node_graph_view_impl.hpp"

#include <rmlui_visual/locale.hpp>

#include <algorithm>
#include <cmath>
#include <limits>

namespace rmlui_visual {

const std::string *NodeGraphView::Impl::keyboard_item() const {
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

void NodeGraphView::Impl::focus_item(std::string item, bool step) {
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

void NodeGraphView::Impl::step_focus(CanvasKey direction) {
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

void NodeGraphView::Impl::keyboard_menu() {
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
std::string NodeGraphView::Impl::nearby_card(CanvasPoint point) const {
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

std::optional<NodeGraphView::Impl::NearbyPort>
NodeGraphView::Impl::find_nearest_port(GraphPoint content_pt,
                                       double radius_content,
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

void NodeGraphView::Impl::update_wire_snap(GraphPoint cursor_content) {
  const double scale = canvas.view().scale_x;
  const double snap_r =
      std::max(design::pointer_target / 2, options.port_snap_radius_dp) / scale;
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
  if (chk == PortConnectResult::Ok ||
      (options.auto_mutate_connections && chk == PortConnectResult::PortFull)) {
    wire_preview.snap_valid = true;
    wire_snap_node = near->node_id;
    wire_snap_port = near->port_id;
  } else {
    wire_preview.snap_invalid = true;
  }
}

GraphPoint NodeGraphView::Impl::snap_node_with_guides(const GraphNode &moved,
                                                      double x, double y) {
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
    const double max_x = std::max(x + moved.width, peer.x + peer.width) + 18.0;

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

bool NodeGraphView::Impl::movable(std::string_view id) const {
  if (const auto *group = find_graph_group(scene, id))
    return options.allow_group_drag && group->draggable;
  const auto *node = find_graph_node(scene, id);
  return node && options.allow_node_drag && node->draggable;
}

void NodeGraphView::Impl::begin_move(const CanvasEvent &ev, DragMode mode,
                                     const std::string &id, GraphPoint origin) {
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

void NodeGraphView::Impl::move_selection(CanvasPoint pointer, bool snap) {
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

void NodeGraphView::Impl::end_move(const CanvasEvent *release) {
  if (!moving_selection())
    return;
  // The release may be the only sample outside the drag threshold.
  if (release && !release->cancelled &&
      (saw_drag || std::hypot(release->view.x - release->start.x,
                              release->view.y - release->start.y) >
                       canvas_drag_slop))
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

} // namespace rmlui_visual
