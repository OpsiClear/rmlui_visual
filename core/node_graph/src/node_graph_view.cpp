#include "node_graph_view_impl.hpp"

#include <rmlui_visual/locale.hpp>

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>

#include <algorithm>
#include <utility>

namespace rmlui_visual {

NodeGraphView::Impl::Impl(Rml::Element &parent, std::string id,
                          NodeGraphOptions opts)
    : canvas(parent, std::move(id)), options(std::move(opts)),
      palette(make_node_graph_palette(nullptr, false)) {
  overlay.listen(inspection_enabled());
}

void NodeGraphView::Impl::push_undo_snapshot(GraphScene snapshot) {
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

void NodeGraphView::Impl::rebuild_decorations() {
  render_decorations_layer(canvas, scene, palette, options, canvas.view(),
                           canvas.view_size(), wire_preview, marquee,
                           active_guides, selected_set, render_out, seq);
}

float NodeGraphView::Impl::pixel_ratio() const {
  const auto *element = canvas.element();
  const auto *context = element ? element->GetContext() : nullptr;
  return context ? context->GetDensityIndependentPixelRatio() : 1.0f;
}

void NodeGraphView::Impl::rebuild_scene_layers() {
  const double sc = canvas.view().scale_x;
  active_lod = lod_for_scale(sc, options.forced_lod);
  language = language_revision();
  projected_scale = sc;
  projected_ratio = pixel_ratio();
  has_small_nodes = std::any_of(
      scene.nodes.begin(), scene.nodes.end(), [sc](const GraphNode &node) {
        return std::min(node.width, node.height) * sc < design::pointer_target;
      });
  render_out = render_scene_layers(
      canvas, scene, palette, options, active_lod, sc, selected_set,
      hovered_id.empty() ? preview_node : hovered_id, hovered_port_node,
      hovered_port_id, seq);
  canvas.set_selection(render_out.selected_canvas_items);
  rebuild_decorations();
}

void NodeGraphView::Impl::rebuild_grid(bool force) {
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

void NodeGraphView::Impl::refresh_view() {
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

void NodeGraphView::Impl::push_selection_event() {
  NodeGraphEvent ev;
  ev.type = NodeGraphEventType::SelectionChanged;
  ev.selection = selected_order;
  if (!selected_order.empty())
    ev.node_id = selected_order.front();
  ev.guide_index = selected_guide;
  pending_events.push_back(std::move(ev));
}

void NodeGraphView::Impl::apply_selection(std::vector<std::string> next_ids,
                                          bool emit,
                                          std::optional<std::size_t> guide) {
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

void NodeGraphView::Impl::set_hovered_target(std::string next_id,
                                             std::string next_pnode,
                                             std::string next_pid,
                                             std::optional<std::size_t> guide) {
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

void NodeGraphView::Impl::toggle_node_collapsed_impl(std::string_view node_id) {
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

GraphZoomLod NodeGraphView::zoom_lod() const { return impl_->active_lod; }
const CanvasView &NodeGraphView::view() const { return impl_->canvas.view(); }
CanvasPoint NodeGraphView::view_size() const {
  return impl_->canvas.view_size();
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
