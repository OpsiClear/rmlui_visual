#include "node_graph_renderer.hpp"
#include "node_graph_theme.hpp"

#include <rmlui_visual/canvas_navigation.hpp>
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

enum class DragMode { None, NodeMove, GroupMove, PortWire, Marquee, MinimapPan };

bool same_view(const CanvasView& a, const CanvasView& b) {
    return std::abs(a.origin.x - b.origin.x) < 1e-6 &&
           std::abs(a.origin.y - b.origin.y) < 1e-6 &&
           a.scale_x == b.scale_x && a.scale_y == b.scale_y;
}

double snap_coord(double v, double grid, bool enabled) {
    if (!enabled || grid <= 1.0) return v;
    const double half = grid * 0.5;
    return std::round(v / half) * half;
}

void sync_moved_node_edges(GraphScene& scene, std::string_view moved_id, double step_dx, double step_dy) {
    const GraphNode* moved = nullptr;
    bool hidden = false;
    for (GraphEdge& e : scene.edges) {
        if (e.waypoints.empty()) continue;
        if (e.src_node != moved_id && e.dst_node != moved_id) {
            // Keep authored routes unless the moved card actually covers a step.
            if (e.style != GraphEdgeStyle::OrthogonalStep) continue;
            if (!moved) {
                moved = find_graph_node(scene, moved_id);
                hidden = is_node_hidden_by_collapsed_group(scene, *moved);
            }
            if (hidden) continue;
            for (std::size_t i = 1; i < e.waypoints.size(); ++i) {
                const auto& p = e.waypoints[i - 1];
                const auto& q = e.waypoints[i];
                if (std::max(p.x, q.x) > moved->x && std::min(p.x, q.x) < moved->x + moved->width &&
                    std::max(p.y, q.y) > moved->y && std::min(p.y, q.y) < moved->y + moved->height) {
                    e.waypoints.clear();
                    break;
                }
            }
            continue;
        }
        if (e.style == GraphEdgeStyle::TimelineStep) {
            if (e.src_node == moved_id) {
                e.waypoints.front().x += step_dx;
                e.waypoints.front().y += step_dy;
            }
            if (e.dst_node == moved_id) {
                e.waypoints.back().x += step_dx;
                e.waypoints.back().y += step_dy;
            }
        } else {
            // Re-route automatically from live node/port anchors so lines stay glued to nodes.
            e.waypoints.clear();
        }
    }
}

void sync_moved_group_edges(GraphScene& scene, std::string_view group_id, double step_dx, double step_dy) {
    for (const std::string& nid : group_descendant_nodes(scene, group_id)) {
        sync_moved_node_edges(scene, nid, step_dx, step_dy);
    }
}

} // namespace

struct NodeGraphView::Impl {
    Canvas canvas;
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
    std::string hovered_id;
    std::string hovered_port_node;
    std::string hovered_port_id;

    RenderOutput render_out;
    GraphZoomLod active_lod = GraphZoomLod::Detail;
    double projected_scale = 0.0;
    float projected_ratio = 0.0f;
    std::size_t seq = 0;

    bool pending_fit = false;
    bool auto_fit_active = false;
    double pending_fit_padding = 44.0;
    bool has_last_grid = false;
    CanvasView last_grid_view{};
    CanvasPoint last_grid_size{};
    CanvasPoint last_view_size{0.0, 0.0};
    GraphGridStyle last_grid_style = GraphGridStyle::Dots;

    DragMode drag_mode = DragMode::None;
    MinimapRect drag_minimap;
    CanvasPoint drag_start_content{};
    GraphScene pre_drag_snapshot;
    std::string drag_group_id;
    GraphPoint drag_group_origin{};
    double drag_group_last_dx = 0.0;
    double drag_group_last_dy = 0.0;
    std::vector<std::pair<std::string, GraphPoint>> drag_initial_pos;
    std::vector<AlignmentGuideLine> active_guides;
    WirePreviewState wire_preview;
    std::string wire_src_node;
    std::string wire_src_port;
    std::string wire_snap_node;
    std::string wire_snap_port;
    MarqueeState marquee;

    std::vector<NodeGraphEvent> pending_events;

    Impl(Rml::Element& parent, std::string id, NodeGraphOptions opts)
        : canvas(parent, std::move(id)), options(std::move(opts)),
          palette(make_node_graph_palette(nullptr, false)) {}

    void push_undo_snapshot(GraphScene snapshot) {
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
        render_decorations_layer(canvas, scene, palette, options, canvas.view(), canvas.view_size(),
                                 wire_preview, marquee, active_guides, selected_set, render_out, seq);
    }

    float pixel_ratio() const {
        const auto* element = canvas.element();
        const auto* context = element ? element->GetContext() : nullptr;
        return context ? context->GetDensityIndependentPixelRatio() : 1.0f;
    }

    void rebuild_scene_layers() {
        const double sc = canvas.view().scale_x;
        active_lod = lod_for_scale(sc, options.forced_lod);
        projected_scale = sc;
        projected_ratio = pixel_ratio();
        has_small_nodes = std::any_of(scene.nodes.begin(), scene.nodes.end(), [sc](const GraphNode& node) {
            return std::min(node.width, node.height) * sc < design::pointer_target;
        });
        render_out = render_scene_layers(canvas, scene, palette, options, active_lod, sc, selected_set, hovered_id,
                                         hovered_port_node, hovered_port_id, seq);
        canvas.set_selection(render_out.selected_canvas_items);
        rebuild_decorations();
    }

    void rebuild_grid(bool force = false) {
        const CanvasPoint vs = canvas.view_size();
        const CanvasView& v = canvas.view();
        if (!force && has_last_grid && same_view(v, last_grid_view) &&
            vs.x == last_grid_size.x && vs.y == last_grid_size.y &&
            options.grid_style == last_grid_style) {
            return;
        }
        render_grid_layer(canvas, palette, options.grid_style, options.grid_step, v.origin, v.scale_x, vs, seq);
        has_last_grid = true;
        last_grid_view = v;
        last_grid_size = vs;
        last_grid_style = options.grid_style;
    }

    void refresh_view() {
        const auto& view = canvas.view();
        const auto size = canvas.view_size();
        const bool first_layout = (last_grid_size.x <= 1.0 || last_grid_size.y <= 1.0) &&
                                  size.x > 1.0 && size.y > 1.0;
        // A line can begin or cease fitting between any two zoom levels, even in the same LOD.
        if (first_layout || view.scale_x != projected_scale || pixel_ratio() != projected_ratio) {
            rebuild_scene_layers();
        } else if (!same_view(view, last_grid_view) || size.x != last_grid_size.x || size.y != last_grid_size.y) {
            rebuild_decorations();
        }
        rebuild_grid();
    }

    void push_selection_event() {
        NodeGraphEvent ev;
        ev.type = NodeGraphEventType::SelectionChanged;
        ev.selection = selected_order;
        if (!selected_order.empty()) ev.node_id = selected_order.front();
        pending_events.push_back(std::move(ev));
    }

    void apply_selection(std::vector<std::string> next_ids, bool emit) {
        selected_order.clear();
        selected_set.clear();
        for (std::string& id : next_ids) {
            if (!id.empty() && selected_set.insert(id).second) {
                selected_order.push_back(std::move(id));
            }
        }
        rebuild_scene_layers();
        if (emit) push_selection_event();
    }

    void set_hovered_target(std::string next_id, std::string next_pnode, std::string next_pid) {
        if (next_id == hovered_id && next_pnode == hovered_port_node && next_pid == hovered_port_id) return;
        hovered_id = std::move(next_id);
        hovered_port_node = std::move(next_pnode);
        hovered_port_id = std::move(next_pid);
        rebuild_scene_layers();
        NodeGraphEvent ev;
        ev.type = NodeGraphEventType::HoverChanged;
        ev.node_id = hovered_id;
        ev.port_id = hovered_port_id;
        pending_events.push_back(std::move(ev));
    }

    // Exact canvas hits (including strokes, sockets and raised cards) always win.
    // Only extend small boxes into empty space, never into a shape's own cutouts.
    std::string nearby_card(CanvasPoint point) const {
        constexpr float target = static_cast<float>(design::pointer_target);
        const auto items = canvas.hit_rect({static_cast<float>(point.x) - target / 2,
                                            static_cast<float>(point.y) - target / 2, target, target});
        double best = std::numeric_limits<double>::infinity();
        const std::string* nearest = nullptr;
        for (const auto& item : items) {
            const auto hit = render_out.item_to_target.find(item);
            if (hit == render_out.item_to_target.end() || hit->second.kind != HitTarget::Kind::Node) continue;
            const auto box = canvas.item_bounds(item);
            if (!box || (box->width >= target && box->height >= target)) continue;
            const double dx = std::max({box->x - point.x, point.x - box->x - box->width, 0.0});
            const double dy = std::max({box->y - point.y, point.y - box->y - box->height, 0.0});
            const auto hit_box = design::surface(box->width, box->height);
            if ((dx == 0 && dy == 0) || 2 * dx > hit_box.hit_width - box->width ||
                2 * dy > hit_box.hit_height - box->height) continue;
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

    std::optional<NearbyPort> find_nearest_port(GraphPoint content_pt, double radius_content,
                                                std::string_view exclude_node) const {
        double best_dist = radius_content;
        std::optional<NearbyPort> best;
        for (const GraphNode& n : scene.nodes) {
            if (n.ports.empty() || (!exclude_node.empty() && n.id == exclude_node) ||
                is_node_hidden_by_collapsed_group(scene, n)) continue;
            for (const GraphPort& p : n.ports) {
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
        const double snap_r = std::max(design::pointer_target / 2, options.port_snap_radius_dp) / scale;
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
                           : ((wire_preview.start_side == GraphPortSide::Top) ? GraphPortSide::Bottom
                                                                              : GraphPortSide::Top));
            return;
        }
        wire_preview.end = near->pos;
        wire_preview.end_side = near->side;
        const PortConnectResult chk =
            can_connect_ports(scene, wire_src_node, wire_src_port, near->node_id, near->port_id);
        if (chk == PortConnectResult::Ok ||
            (options.auto_mutate_connections && chk == PortConnectResult::PortFull)) {
            wire_preview.snap_valid = true;
            wire_snap_node = near->node_id;
            wire_snap_port = near->port_id;
        } else {
            wire_preview.snap_invalid = true;
        }
    }
    void pan_to_minimap_point(CanvasPoint view_pt, const MinimapRect& mm) {
        if (!mm.valid) return;
        const double pad_mm = 7.0;
        const double inner_w = std::max(1.0, mm.screen_w - 2.0 * pad_mm);
        const double inner_h = std::max(1.0, mm.screen_h - 2.0 * pad_mm);
        const double fit_s = std::min(inner_w / std::max(1.0, static_cast<double>(mm.world_bounds.width)),
                                      inner_h / std::max(1.0, static_cast<double>(mm.world_bounds.height)));
        const double ox = mm.screen_x + pad_mm + 0.5 * (inner_w - static_cast<double>(mm.world_bounds.width) * fit_s);
        const double oy = mm.screen_y + pad_mm + 0.5 * (inner_h - static_cast<double>(mm.world_bounds.height) * fit_s);
        const double wx = static_cast<double>(mm.world_bounds.x) + (view_pt.x - ox) / fit_s;
        const double wy = static_cast<double>(mm.world_bounds.y) + (view_pt.y - oy) / fit_s;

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

    GraphPoint snap_node_with_guides(const GraphNode& moved, double cand_x, double cand_y,
                                     const std::unordered_set<std::string>& moved_ids) {
        active_guides.clear();
        double x = snap_coord(cand_x, options.grid_step, options.snap_to_grid && options.live_snap_to_grid);
        double y = snap_coord(cand_y, options.grid_step, options.snap_to_grid && options.live_snap_to_grid);
        if (!options.show_alignment_guides) return {x, y};

        const double thresh = 6.5 / std::max(0.25, canvas.view().scale_x);
        double best_dx = thresh;
        double best_dy = thresh;
        std::optional<AlignmentGuideLine> guide_x;
        std::optional<AlignmentGuideLine> guide_y;
        const double m_cx = x + moved.width * 0.5;
        const double m_cy = y + moved.height * 0.5;

        for (const GraphNode& peer : scene.nodes) {
            if (moved_ids.count(peer.id) > 0u || is_node_hidden_by_collapsed_group(scene, peer)) continue;
            const double p_cx = peer.x + peer.width * 0.5;
            const double p_cy = peer.y + peer.height * 0.5;
            const double min_y = std::min(y, peer.y) - 18.0;
            const double max_y = std::max(y + moved.height, peer.y + peer.height) + 18.0;
            const double min_x = std::min(x, peer.x) - 18.0;
            const double max_x = std::max(x + moved.width, peer.x + peer.width) + 18.0;

            if (const double d = std::abs(x - peer.x); d < best_dx) {
                best_dx = d;
                x = peer.x;
                guide_x = AlignmentGuideLine{true, peer.x, min_y, max_y};
            }
            if (const double d = std::abs(m_cx - p_cx); d < best_dx) {
                best_dx = d;
                x = p_cx - moved.width * 0.5;
                guide_x = AlignmentGuideLine{true, p_cx, min_y, max_y};
            }
            if (const double d = std::abs(y - peer.y); d < best_dy) {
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
        if (guide_x) active_guides.push_back(*guide_x);
        if (guide_y) active_guides.push_back(*guide_y);
        return {x, y};
    }

    void toggle_node_collapsed_impl(std::string_view node_id) {
        GraphNode* target = nullptr;
        for (GraphNode& n : scene.nodes) {
            if (n.id == node_id) {
                target = &n;
                break;
            }
        }
        if (!target || !target->collapsible || target->rows.empty()) return;
        push_undo_snapshot(scene);
        const double old_height = target->height;
        set_node_collapsed(*target, !target->collapsed);
        if (target->height != old_height) sync_moved_node_edges(scene, target->id, 0, 0);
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

NodeGraphView::NodeGraphView(Rml::Element& parent, std::string id, NodeGraphOptions options)
    : impl_(std::make_unique<Impl>(parent, std::move(id), std::move(options))) {
    impl_->rebuild_grid(true);
    impl_->rebuild_scene_layers();
}

NodeGraphView::~NodeGraphView() = default;

void NodeGraphView::set_scene(GraphScene scene) {
    layout_graph_scene(scene);
    impl_->scene = std::move(scene);
    impl_->initial_scene = impl_->scene;
    impl_->undo_stack.clear();
    impl_->redo_stack.clear();
    impl_->selected_order.clear();
    impl_->selected_set.clear();
    impl_->hovered_id.clear();
    impl_->hovered_port_node.clear();
    impl_->hovered_port_id.clear();
    impl_->drag_mode = DragMode::None;
    impl_->active_guides.clear();
    impl_->wire_preview.active = false;
    impl_->marquee.active = false;
    impl_->pending_fit = false;
    impl_->auto_fit_active = false;
    impl_->rebuild_grid(true);
    impl_->rebuild_scene_layers();
}

const GraphScene& NodeGraphView::scene() const { return impl_->scene; }

bool NodeGraphView::edge_visible(const std::string& id) const {
    return impl_->render_out.edge_primary_item.count(id) != 0;
}

void NodeGraphView::set_theme(const Workbench& workbench, bool light_hint) {
    impl_->palette = make_node_graph_palette(&workbench, light_hint);
    impl_->rebuild_grid(true);
    impl_->rebuild_scene_layers();
}

std::uint32_t NodeGraphView::role_rgb(GraphColorRole role) const {
    const auto color = role_color(impl_->palette, role);
    return (std::uint32_t{color[0]} << 16) | (std::uint32_t{color[1]} << 8) | color[2];
}

void NodeGraphView::set_options(NodeGraphOptions options) {
    impl_->options = std::move(options);
    impl_->rebuild_grid(true);
    impl_->rebuild_scene_layers();
}

const NodeGraphOptions& NodeGraphView::options() const { return impl_->options; }

void NodeGraphView::set_grid_style(GraphGridStyle style) {
    if (impl_->options.grid_style == style) return;
    impl_->options.grid_style = style;
    impl_->rebuild_grid(true);
}

void NodeGraphView::set_selection(const std::vector<std::string>& ids) {
    impl_->apply_selection(ids, false);
}

const std::vector<std::string>& NodeGraphView::selection() const { return impl_->selected_order; }
std::string_view NodeGraphView::hovered_id() const { return impl_->hovered_id; }
std::string_view NodeGraphView::hovered_port_node() const { return impl_->hovered_port_node; }
std::string_view NodeGraphView::hovered_port_id() const { return impl_->hovered_port_id; }

void NodeGraphView::fit_view(double padding_dp) {
    const Rect b = compute_graph_bounds(impl_->scene);
    const CanvasPoint vs = impl_->canvas.view_size();
    const bool ready = (vs.x > 40.0 && vs.y > 40.0);
    impl_->pending_fit = !ready;
    impl_->auto_fit_active = true;
    impl_->pending_fit_padding = padding_dp;
    const double vw = ready ? vs.x : 860.0;
    const double vh = ready ? vs.y : 560.0;
    const double bw = std::max(80.0, static_cast<double>(b.width));
    const double bh = std::max(80.0, static_cast<double>(b.height));
    const double pad = std::max(8.0, padding_dp);
    const double scale = std::clamp(std::min((vw - 2.0 * pad) / bw, (vh - 2.0 * pad) / bh), 0.14, 1.35);

    CanvasView v;
    v.scale_x = scale;
    v.scale_y = scale;
    v.origin.x = static_cast<double>(b.x) + bw * 0.5 - 0.5 * (vw / scale);
    v.origin.y = static_cast<double>(b.y) + bh * 0.5 - 0.5 * (vh / scale);
    impl_->canvas.set_view(v);
    if (ready) impl_->last_view_size = vs;

    impl_->refresh_view();
}

void NodeGraphView::restore_view(const CanvasView& view) {
    // Keep projected coordinates within the canvas's whole-pixel range even when zooming in.
    const double limit = 0x1p52 / impl_->nav.max_scale;
    if (!(std::abs(view.origin.x) < limit && std::abs(view.origin.y) < limit) ||
        !std::isfinite(view.scale_x) || view.scale_x <= 0.0 || view.scale_x != view.scale_y) return;

    const double scale = std::clamp(view.scale_x, impl_->nav.min_scale, impl_->nav.max_scale);
    impl_->pending_fit = false;
    impl_->auto_fit_active = false;
    impl_->nav.pan.reset();
    impl_->nav.pan_middle = false;
    impl_->canvas.set_view({view.origin, scale, scale});
    impl_->last_view_size = impl_->canvas.view_size();
    impl_->refresh_view();
}

void NodeGraphView::reset_zoom() {
    impl_->pending_fit = false;
    impl_->auto_fit_active = false;
    const Rect b = compute_graph_bounds(impl_->scene);
    const CanvasPoint vs = impl_->canvas.view_size();
    const double vw = (vs.x > 40.0) ? vs.x : 860.0;
    const double vh = (vs.y > 40.0) ? vs.y : 560.0;
    CanvasView v;
    v.scale_x = 1.0;
    v.scale_y = 1.0;
    v.origin.x = static_cast<double>(b.x) + static_cast<double>(b.width) * 0.5 - vw * 0.5;
    v.origin.y = static_cast<double>(b.y) + static_cast<double>(b.height) * 0.5 - vh * 0.5;
    impl_->canvas.set_view(v);
    if (vs.x > 40.0 && vs.y > 40.0) impl_->last_view_size = vs;
    impl_->refresh_view();
}

void NodeGraphView::zoom_by(double factor) {
    if (!std::isfinite(factor) || factor <= 0.0) return;
    impl_->pending_fit = false;
    impl_->auto_fit_active = false;
    const CanvasPoint vs = impl_->canvas.view_size();
    const CanvasPoint center{std::max(1.0, vs.x) * 0.5, std::max(1.0, vs.y) * 0.5};
    CanvasView v = impl_->canvas.view();
    const double next = std::clamp(v.scale_x * factor, impl_->nav.min_scale, impl_->nav.max_scale);
    const double ratio = (v.scale_x > 0.0) ? (next / v.scale_x) : 1.0;
    v.zoom_x_at(center.x, ratio);
    v.zoom_y_at(center.y, ratio);
    impl_->canvas.set_view(v);
    impl_->refresh_view();
}

bool NodeGraphView::focus_node(std::string_view node_id, double min_scale) {
    const GraphNode* n = find_graph_node(impl_->scene, node_id);
    if (!n) return false;
    impl_->pending_fit = false;
    impl_->auto_fit_active = false;
    const CanvasPoint vs = impl_->canvas.view_size();
    const double vw = (vs.x > 40.0) ? vs.x : 860.0;
    const double vh = (vs.y > 40.0) ? vs.y : 560.0;
    CanvasView v = impl_->canvas.view();
    if (v.scale_x < min_scale) {
        v.scale_x = min_scale;
        v.scale_y = min_scale;
    }
    v.origin.x = (n->x + n->width * 0.5) - 0.5 * (vw / v.scale_x);
    v.origin.y = (n->y + n->height * 0.5) - 0.5 * (vh / v.scale_y);
    impl_->canvas.set_view(v);
    if (vs.x > 40.0 && vs.y > 40.0) impl_->last_view_size = vs;
    impl_->refresh_view();
    return true;
}

bool NodeGraphView::focus_group(std::string_view group_id, double min_scale) {
    const GraphGroup* g = find_graph_group(impl_->scene, group_id);
    if (!g) return false;
    impl_->pending_fit = false;
    impl_->auto_fit_active = false;
    const CanvasPoint vs = impl_->canvas.view_size();
    const double vw = (vs.x > 40.0) ? vs.x : 860.0;
    const double vh = (vs.y > 40.0) ? vs.y : 560.0;
    CanvasView v = impl_->canvas.view();
    const double fit_s = std::min((vw - 96.0) / std::max(80.0, g->width),
                                  (vh - 96.0) / std::max(80.0, g->height));
    v.scale_x = std::clamp(std::max(min_scale, fit_s), 0.20, 1.35);
    v.scale_y = v.scale_x;
    v.origin.x = (g->x + g->width * 0.5) - 0.5 * (vw / v.scale_x);
    v.origin.y = (g->y + g->height * 0.5) - 0.5 * (vh / v.scale_y);
    impl_->canvas.set_view(v);
    if (vs.x > 40.0 && vs.y > 40.0) impl_->last_view_size = vs;
    impl_->refresh_view();
    return true;
}

void NodeGraphView::fit_selection_or_view(double padding_dp) {
    if (impl_->selected_order.empty()) {
        fit_view(padding_dp);
        return;
    }
    double min_x = 1e18, min_y = 1e18, max_x = -1e18, max_y = -1e18;
    for (const std::string& sid : impl_->selected_order) {
        if (const GraphNode* n = find_graph_node(impl_->scene, sid)) {
            if (!is_node_hidden_by_collapsed_group(impl_->scene, *n)) {
                min_x = std::min(min_x, n->x);
                min_y = std::min(min_y, n->y);
                max_x = std::max(max_x, n->x + n->width);
                max_y = std::max(max_y, n->y + n->height);
            }
        } else if (const GraphGroup* g = find_graph_group(impl_->scene, sid)) {
            min_x = std::min(min_x, g->x);
            min_y = std::min(min_y, g->y);
            max_x = std::max(max_x, g->x + g->width);
            max_y = std::max(max_y, g->y + g->height);
        }
    }
    if (min_x > max_x) {
        fit_view(padding_dp);
        return;
    }
    const CanvasPoint vs = impl_->canvas.view_size();
    const double vw = (vs.x > 40.0) ? vs.x : 860.0;
    const double vh = (vs.y > 40.0) ? vs.y : 560.0;
    const double pad = std::max(16.0, padding_dp);
    const double scale = std::clamp(
        std::min((vw - 2.0 * pad) / std::max(80.0, max_x - min_x),
                 (vh - 2.0 * pad) / std::max(80.0, max_y - min_y)),
        0.16, 1.35);
    CanvasView v;
    v.scale_x = scale;
    v.scale_y = scale;
    v.origin.x = 0.5 * (min_x + max_x) - 0.5 * (vw / scale);
    v.origin.y = 0.5 * (min_y + max_y) - 0.5 * (vh / scale);
    impl_->pending_fit = false;
    impl_->auto_fit_active = false;
    impl_->canvas.set_view(v);
    if (vs.x > 40.0 && vs.y > 40.0) impl_->last_view_size = vs;
    impl_->refresh_view();
}

bool NodeGraphView::undo() {
    if (impl_->undo_stack.empty()) return false;
    if (impl_->redo_stack.size() >= 40u) {
        impl_->redo_stack.erase(impl_->redo_stack.begin());
    }
    impl_->redo_stack.push_back(impl_->scene);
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
    if (impl_->redo_stack.empty()) return false;
    if (impl_->undo_stack.size() >= 40u) {
        impl_->undo_stack.erase(impl_->undo_stack.begin());
    }
    impl_->undo_stack.push_back(impl_->scene);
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
    impl_->push_undo_snapshot(impl_->scene);
    impl_->scene = impl_->initial_scene;
    impl_->active_guides.clear();
    impl_->rebuild_scene_layers();
    fit_view(48.0);
}

void NodeGraphView::select_all() {
    std::vector<std::string> ids;
    ids.reserve(impl_->scene.nodes.size());
    for (const GraphNode& n : impl_->scene.nodes) {
        if (!is_node_hidden_by_collapsed_group(impl_->scene, n)) {
            ids.push_back(n.id);
        }
    }
    impl_->apply_selection(std::move(ids), true);
}

void NodeGraphView::toggle_group_collapsed(std::string_view group_id) {
    const GraphGroup* g = find_graph_group(impl_->scene, group_id);
    if (!g || !g->collapsible) return;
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
    impl_->toggle_node_collapsed_impl(node_id);
}

void NodeGraphView::collapse_all_groups(bool collapsed) {
    if (impl_->scene.groups.empty()) return;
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
    for (const GraphEdge& e : impl_->scene.edges) {
        if (e.id != edge_id) continue;
        impl_->pending_fit = false;
        impl_->auto_fit_active = false;
        bool is_bezier = false;
        const auto pts = resolve_edge_polyline(impl_->scene, e, &is_bezier);
        if (pts.empty()) return false;
        GraphPoint m = (is_bezier && pts.size() == 4u)
                           ? cubic_bezier_point({pts[0], pts[1], pts[2], pts[3]}, 0.5)
                           : pts[pts.size() / 2u];
        const CanvasPoint vs = impl_->canvas.view_size();
        const double vw = (vs.x > 40.0) ? vs.x : 860.0;
        const double vh = (vs.y > 40.0) ? vs.y : 560.0;
        CanvasView v = impl_->canvas.view();
        if (v.scale_x < min_scale) {
            v.scale_x = min_scale;
            v.scale_y = min_scale;
        }
        v.origin.x = m.x - 0.5 * (vw / v.scale_x);
        v.origin.y = m.y - 0.5 * (vh / v.scale_y);
        impl_->canvas.set_view(v);
        if (vs.x > 40.0 && vs.y > 40.0) impl_->last_view_size = vs;
        impl_->refresh_view();
        return true;
    }
    return false;
}

GraphZoomLod NodeGraphView::zoom_lod() const { return impl_->active_lod; }
const CanvasView& NodeGraphView::view() const { return impl_->canvas.view(); }
CanvasPoint NodeGraphView::view_size() const { return impl_->canvas.view_size(); }

void NodeGraphView::update() {
    if (impl_->pending_fit && impl_->canvas.view_size().x > 40.0 && impl_->canvas.view_size().y > 40.0) {
        fit_view(impl_->pending_fit_padding);
    }
    const CanvasPoint cur_vs = impl_->canvas.view_size();
    if (cur_vs.x > 40.0 && cur_vs.y > 40.0) {
        if (impl_->last_view_size.x > 40.0 && impl_->last_view_size.y > 40.0 &&
            (std::abs(cur_vs.x - impl_->last_view_size.x) > 1.0 ||
             std::abs(cur_vs.y - impl_->last_view_size.y) > 1.0)) {
            if (impl_->auto_fit_active &&
                (std::abs(cur_vs.x - impl_->last_view_size.x) > 4.0 ||
                 std::abs(cur_vs.y - impl_->last_view_size.y) > 4.0)) {
                fit_view(impl_->pending_fit_padding);
            } else {
                CanvasView v = impl_->canvas.view();
                v.origin.x += (impl_->last_view_size.x - cur_vs.x) / (2.0 * std::max(0.05, v.scale_x));
                v.origin.y += (impl_->last_view_size.y - cur_vs.y) / (2.0 * std::max(0.05, v.scale_y));
                impl_->canvas.set_view(v);
            }
        }
        impl_->last_view_size = cur_vs;
    }
    const CanvasView before_view = impl_->canvas.view();
    auto events = impl_->canvas.take_events();
    std::unordered_map<std::string, HitTarget> snapshot_targets;
    for (CanvasEvent& ev : events) {
        if (impl_->has_small_nodes && ev.item.empty() && !ev.left &&
            (ev.type == CanvasEventType::Move || ev.type == CanvasEventType::Down || ev.type == CanvasEventType::Click)) {
            ev.item = impl_->nearby_card(ev.type == CanvasEventType::Click ? ev.start : ev.view);
        }
        if (ev.item.empty()) continue;
        const auto hit = impl_->render_out.item_to_target.find(ev.item);
        if (hit != impl_->render_out.item_to_target.end()) snapshot_targets.insert(*hit);
    }
    for (const CanvasEvent& ev : events) {
        if (ev.type == CanvasEventType::Move && impl_->drag_mode == DragMode::None && !impl_->nav.pan) {
            if (ev.left || ev.item.empty()) {
                impl_->set_hovered_target({}, {}, {});
            } else {
                const auto hit = snapshot_targets.find(ev.item);
                if (hit == snapshot_targets.end()) {
                    impl_->set_hovered_target({}, {}, {});
                } else if (hit->second.kind == HitTarget::Kind::Port) {
                    impl_->set_hovered_target(hit->second.id, hit->second.id, hit->second.port_id);
                } else {
                    impl_->set_hovered_target(hit->second.id, {}, {});
                }
            }
        }

        if (ev.type == CanvasEventType::Down && ev.button == 0) {
            const auto hit = ev.item.empty() ? snapshot_targets.end() : snapshot_targets.find(ev.item);
            if (hit != snapshot_targets.end() && hit->second.kind == HitTarget::Kind::Minimap) {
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
                hit->second.kind == HitTarget::Kind::Port && impl_->options.allow_port_connect) {
                port_node_id = hit->second.id;
                port_id = hit->second.port_id;
                started_port_wire = true;
            } else if (impl_->options.allow_port_connect && impl_->options.show_ports) {
                // Expanded socket targets must not consume the centre of a small card at fit.
                const double grab_r = design::pointer_target / (2 * impl_->canvas.view().scale_x);
                const auto* card = hit != snapshot_targets.end() && hit->second.kind == HitTarget::Kind::Node
                                     ? find_graph_node(impl_->scene, hit->second.id) : nullptr;
                if (ev.item.empty() || (card && card->width >= 2.0 * grab_r && card->height >= 2.0 * grab_r)) {
                    const auto near = impl_->find_nearest_port({ev.content.x, ev.content.y}, grab_r, {});
                    if (near && (!card || card->id == near->node_id)) {
                        port_node_id = near->node_id;
                        port_id = near->port_id;
                        started_port_wire = true;
                    }
                }
            }
            if (started_port_wire) {
                if (const GraphNode* n = find_graph_node(impl_->scene, port_node_id)) {
                    if (const GraphPort* p = find_graph_port(*n, port_id)) {
                        impl_->drag_mode = DragMode::PortWire;
                        impl_->drag_start_content = ev.content;
                        impl_->wire_src_node = n->id;
                        impl_->wire_src_port = p->id;
                        impl_->wire_preview.active = true;
                        impl_->wire_preview.start = port_world_position(*n, *p);
                        impl_->wire_preview.start_side = p->side;
                        impl_->wire_preview.color = p->custom_color.value_or(role_color(impl_->palette, p->color_role));
                        impl_->update_wire_snap({ev.content.x, ev.content.y});
                        impl_->rebuild_decorations();
                        continue;
                    }
                }
            }
            if (hit != snapshot_targets.end() &&
                hit->second.kind == HitTarget::Kind::Group && impl_->options.allow_group_drag) {
                const GraphGroup* grp = find_graph_group(impl_->scene, hit->second.id);
                if (grp && grp->draggable) {
                    if (!ev.ctrl && !impl_->selected_set.count(grp->id)) {
                        impl_->apply_selection({grp->id}, true);
                    }
                    impl_->pre_drag_snapshot = impl_->scene;
                    impl_->drag_mode = DragMode::GroupMove;
                    impl_->drag_start_content = ev.content;
                    impl_->drag_group_id = grp->id;
                    impl_->drag_group_origin = {grp->x, grp->y};
                    impl_->drag_group_last_dx = 0.0;
                    impl_->drag_group_last_dy = 0.0;
                    continue;
                }
            }
            if (hit != snapshot_targets.end() &&
                hit->second.kind == HitTarget::Kind::Node && impl_->options.allow_node_drag) {
                const GraphNode* n = find_graph_node(impl_->scene, hit->second.id);
                if (n && n->draggable) {
                    if (!ev.ctrl && !impl_->selected_set.count(n->id)) {
                        impl_->apply_selection({n->id}, true);
                    }
                    impl_->pre_drag_snapshot = impl_->scene;
                    impl_->drag_mode = DragMode::NodeMove;
                    impl_->drag_start_content = ev.content;
                    impl_->drag_initial_pos.clear();
                    for (const auto& sid : impl_->selected_order) {
                        if (const GraphNode* sn = find_graph_node(impl_->scene, sid)) {
                            impl_->drag_initial_pos.emplace_back(sid, GraphPoint{sn->x, sn->y});
                        }
                    }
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

        if (ev.type == CanvasEventType::Drag && impl_->drag_mode != DragMode::None) {
            if (impl_->drag_mode == DragMode::MinimapPan) {
                impl_->pan_to_minimap_point(ev.view, impl_->drag_minimap);
                continue;
            }
            if (impl_->drag_mode == DragMode::GroupMove) {
                const double raw_dx = ev.content.x - impl_->drag_start_content.x;
                const double raw_dy = ev.content.y - impl_->drag_start_content.y;
                const double next_gx = snap_coord(impl_->drag_group_origin.x + raw_dx, impl_->options.grid_step,
                                                  impl_->options.snap_to_grid && impl_->options.live_snap_to_grid);
                const double next_gy = snap_coord(impl_->drag_group_origin.y + raw_dy, impl_->options.grid_step,
                                                  impl_->options.snap_to_grid && impl_->options.live_snap_to_grid);
                const double total_dx = next_gx - impl_->drag_group_origin.x;
                const double total_dy = next_gy - impl_->drag_group_origin.y;
                const double step_dx = total_dx - impl_->drag_group_last_dx;
                const double step_dy = total_dy - impl_->drag_group_last_dy;
                translate_group_subtree(impl_->scene, impl_->drag_group_id, step_dx, step_dy);
                sync_moved_group_edges(impl_->scene, impl_->drag_group_id, step_dx, step_dy);
                if (const GraphGroup* g = find_graph_group(impl_->scene, impl_->drag_group_id)) {
                    if (!g->parent_group_id.empty()) {
                        refit_group_bounds(impl_->scene, g->parent_group_id);
                    }
                }
                impl_->drag_group_last_dx = total_dx;
                impl_->drag_group_last_dy = total_dy;
                impl_->rebuild_scene_layers();
                continue;
            }
            if (impl_->drag_mode == DragMode::NodeMove) {
                const double dx = ev.content.x - impl_->drag_start_content.x;
                const double dy = ev.content.y - impl_->drag_start_content.y;
                std::unordered_set<std::string> moved_set;
                for (const auto& [sid, _] : impl_->drag_initial_pos) moved_set.insert(sid);
                std::unordered_set<std::string> parent_groups;
                impl_->active_guides.clear();
                for (const auto& [sid, origin] : impl_->drag_initial_pos) {
                    for (GraphNode& node : impl_->scene.nodes) {
                        if (node.id == sid) {
                            GraphPoint next_pt{origin.x + dx, origin.y + dy};
                            if (impl_->drag_initial_pos.size() == 1u) {
                                next_pt = impl_->snap_node_with_guides(node, next_pt.x, next_pt.y, moved_set);
                            } else if (impl_->options.snap_to_grid && impl_->options.live_snap_to_grid) {
                                next_pt.x = snap_coord(next_pt.x, impl_->options.grid_step, true);
                                next_pt.y = snap_coord(next_pt.y, impl_->options.grid_step, true);
                            }
                            const double step_dx = next_pt.x - node.x;
                            const double step_dy = next_pt.y - node.y;
                            node.x = next_pt.x;
                            node.y = next_pt.y;
                            sync_moved_node_edges(impl_->scene, node.id, step_dx, step_dy);
                            if (!node.parent_group_id.empty()) parent_groups.insert(node.parent_group_id);
                            break;
                        }
                    }
                }
                for (const std::string& pgid : parent_groups) {
                    refit_group_bounds(impl_->scene, pgid);
                }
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
            impl_->drag_mode = DragMode::None;
            impl_->active_guides.clear();
            if (ended == DragMode::MinimapPan) {
                continue;
            }
            if (ended == DragMode::GroupMove) {
                if (ev.cancelled) {
                    impl_->scene = std::move(impl_->pre_drag_snapshot);
                } else if (std::hypot(impl_->drag_group_last_dx, impl_->drag_group_last_dy) > 1.0) {
                    impl_->push_undo_snapshot(std::move(impl_->pre_drag_snapshot));
                    NodeGraphEvent gev;
                    gev.type = NodeGraphEventType::GroupMoved;
                    gev.group_id = impl_->drag_group_id;
                    gev.delta = {impl_->drag_group_last_dx, impl_->drag_group_last_dy};
                    impl_->pending_events.push_back(std::move(gev));
                }
                impl_->drag_group_id.clear();
                impl_->rebuild_scene_layers();
                continue;
            }
            if (ended == DragMode::NodeMove) {
                const double total_dx = ev.content.x - impl_->drag_start_content.x;
                const double total_dy = ev.content.y - impl_->drag_start_content.y;
                if (ev.cancelled) {
                    impl_->scene = std::move(impl_->pre_drag_snapshot);
                } else if (std::hypot(total_dx, total_dy) > 1.0) {
                    impl_->push_undo_snapshot(std::move(impl_->pre_drag_snapshot));
                    std::unordered_set<std::string> moved_set;
                    for (const auto& [sid, _] : impl_->drag_initial_pos) moved_set.insert(sid);
                    std::unordered_set<std::string> parent_groups;
                    for (const auto& [sid, origin] : impl_->drag_initial_pos) {
                        for (GraphNode& node : impl_->scene.nodes) {
                            if (node.id == sid) {
                                GraphPoint next_pt{
                                    snap_coord(origin.x + total_dx, impl_->options.grid_step,
                                               impl_->options.snap_to_grid),
                                    snap_coord(origin.y + total_dy, impl_->options.grid_step,
                                               impl_->options.snap_to_grid),
                                };
                                if (impl_->drag_initial_pos.size() == 1u) {
                                    next_pt = impl_->snap_node_with_guides(node, next_pt.x, next_pt.y, moved_set);
                                    impl_->active_guides.clear();
                                }
                                const double step_dx = next_pt.x - node.x;
                                const double step_dy = next_pt.y - node.y;
                                node.x = next_pt.x;
                                node.y = next_pt.y;
                                sync_moved_node_edges(impl_->scene, node.id, step_dx, step_dy);
                                if (!node.parent_group_id.empty()) parent_groups.insert(node.parent_group_id);
                                NodeGraphEvent mev;
                                mev.type = NodeGraphEventType::NodeMoved;
                                mev.node_id = node.id;
                                mev.delta = {node.x - origin.x, node.y - origin.y};
                                impl_->pending_events.push_back(std::move(mev));
                                break;
                            }
                        }
                    }
                    for (const std::string& pgid : parent_groups) {
                        refit_group_bounds(impl_->scene, pgid);
                    }
                }
                impl_->drag_initial_pos.clear();
                impl_->rebuild_scene_layers();
                continue;
            }
            if (ended == DragMode::PortWire) {
                impl_->wire_preview.active = false;
                if (!ev.cancelled) {
                    impl_->update_wire_snap({ev.content.x, ev.content.y});
                    if (impl_->wire_preview.snap_valid && !impl_->wire_snap_node.empty()) {
                        std::string created_edge_id;
                        if (impl_->options.auto_mutate_connections) {
                            impl_->push_undo_snapshot(impl_->scene);
                            if (const auto eid = connect_ports(impl_->scene, impl_->wire_src_node, impl_->wire_src_port,
                                                               impl_->wire_snap_node, impl_->wire_snap_port)) {
                                created_edge_id = *eid;
                                impl_->rebuild_scene_layers();
                            }
                        }
                        if (!impl_->options.auto_mutate_connections || !created_edge_id.empty()) {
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
                        const double dist = std::hypot(ev.content.x - impl_->drag_start_content.x,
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
                    for (const GraphNode& n : impl_->scene.nodes) {
                        if (is_node_hidden_by_collapsed_group(impl_->scene, n)) continue;
                        if (n.x + n.width >= x0 && n.x <= x1 && n.y + n.height >= y0 && n.y <= y1) {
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

        if (ev.type == CanvasEventType::Key) {
            if (ev.key == CanvasKey::Escape) {
                if (!impl_->selected_order.empty()) impl_->apply_selection({}, true);
                continue;
            }
            if (ev.key == CanvasKey::Home) {
                fit_selection_or_view(48.0);
                continue;
            }
            if ((ev.key == CanvasKey::Left || ev.key == CanvasKey::Right ||
                 ev.key == CanvasKey::Up || ev.key == CanvasKey::Down) &&
                !impl_->selected_order.empty()) {
                const double step = std::max(6.0, impl_->options.grid_step) * (ev.shift ? 1.0 : 0.5);
                const double ndx = (ev.key == CanvasKey::Left) ? -step
                                                               : ((ev.key == CanvasKey::Right) ? step : 0.0);
                const double ndy = (ev.key == CanvasKey::Up) ? -step
                                                             : ((ev.key == CanvasKey::Down) ? step : 0.0);
                impl_->push_undo_snapshot(impl_->scene);
                std::unordered_set<std::string> parent_groups;
                for (const std::string& sid : impl_->selected_order) {
                    if (find_graph_group(impl_->scene, sid)) {
                        translate_group_subtree(impl_->scene, sid, ndx, ndy);
                        sync_moved_group_edges(impl_->scene, sid, ndx, ndy);
                    } else {
                        for (GraphNode& n : impl_->scene.nodes) {
                            if (n.id == sid && n.draggable) {
                                n.x += ndx;
                                n.y += ndy;
                                sync_moved_node_edges(impl_->scene, n.id, ndx, ndy);
                                if (!n.parent_group_id.empty()) parent_groups.insert(n.parent_group_id);
                                break;
                            }
                        }
                    }
                }
                for (const std::string& pgid : parent_groups) {
                    refit_group_bounds(impl_->scene, pgid);
                }
                impl_->rebuild_scene_layers();
                continue;
            }
            if ((ev.key == CanvasKey::Delete || ev.key == CanvasKey::Backspace) &&
                impl_->options.allow_port_connect && !impl_->selected_order.empty()) {
                bool any_removed = false;
                std::vector<std::string> keep;
                GraphScene snap_before = impl_->scene;
                for (const std::string& sid : impl_->selected_order) {
                    const bool is_edge = std::any_of(impl_->scene.edges.begin(), impl_->scene.edges.end(),
                                                     [&](const GraphEdge& e) { return e.id == sid; });
                    if (is_edge) {
                        if (!impl_->options.auto_mutate_connections || disconnect_edge(impl_->scene, sid)) {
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

        if (ev.type == CanvasEventType::Click || ev.type == CanvasEventType::Activate) {
            if (ev.item.empty()) {
                if (!impl_->selected_order.empty()) {
                    impl_->apply_selection({}, true);
                }
                continue;
            }
            const auto hit = snapshot_targets.find(ev.item);
            if (hit == snapshot_targets.end()) continue;
            const std::string& target_id = hit->second.id;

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
            if (ev.clicks >= 2 && hit->second.kind == HitTarget::Kind::Node) {
                NodeGraphEvent dev;
                dev.type = NodeGraphEventType::NodeDoubleClicked;
                dev.node_id = target_id;
                dev.selection = impl_->selected_order;
                impl_->pending_events.push_back(std::move(dev));
                continue;
            }

            if (ev.ctrl) {
                std::vector<std::string> next = impl_->selected_order;
                const auto it = std::find(next.begin(), next.end(), target_id);
                if (it != next.end()) next.erase(it);
                else next.push_back(target_id);
                impl_->apply_selection(std::move(next), true);
            } else if (impl_->selected_order.size() != 1u || impl_->selected_order.front() != target_id) {
                impl_->apply_selection({target_id}, true);
            }
        }
    }

    impl_->refresh_view();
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
Canvas& NodeGraphView::canvas() { return impl_->canvas; }
const Canvas& NodeGraphView::canvas() const { return impl_->canvas; }

} // namespace rmlui_visual
