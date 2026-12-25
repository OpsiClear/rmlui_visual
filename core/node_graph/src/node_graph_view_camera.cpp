#include "node_graph_view_impl.hpp"

#include <algorithm>
#include <cmath>

namespace rmlui_visual {
namespace {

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

bool NodeGraphView::Impl::valid_origin(CanvasPoint origin) const {
  // Keep projected coordinates within the canvas's whole-pixel range even
  // when zooming in.
  const double limit = 0x1p52 / nav.max_scale;
  return std::abs(origin.x) < limit && std::abs(origin.y) < limit;
}

bool NodeGraphView::Impl::center_view(CanvasPoint center, double scale) {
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

const GraphGroup *
NodeGraphView::Impl::collapsed_parent(std::string_view id) const {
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

void NodeGraphView::Impl::fit_bounds(CanvasPoint center, double width,
                                     double height, double padding,
                                     bool whole_scene) {
  if (!(width > 0 && height > 0) || !std::isfinite(padding))
    return;
  const CanvasPoint size = canvas.view_size();
  const bool ready = size.x > 0 && size.y > 0;
  const double vw = ready ? size.x : 860.0;
  const double vh = ready ? size.y : 560.0;
  // In narrow splits leave at least half of each axis for the diagram.
  const double pad = std::min(std::max(8.0, padding), 0.25 * std::min(vw, vh));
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

void NodeGraphView::Impl::pan_to_minimap_point(CanvasPoint view_pt,
                                               const MinimapRect &mm) {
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

} // namespace rmlui_visual
