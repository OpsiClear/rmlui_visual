#pragma once

#include "node_graph_overlay.hpp"
#include "node_graph_renderer.hpp"
#include "node_graph_theme.hpp"

#include <rmlui_visual/canvas_navigation.hpp>
#include <rmlui_visual/node_graph.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace rmlui_visual {

enum class DragMode {
  None,
  NodeMove,
  GroupMove,
  PortWire,
  Marquee,
  MinimapPan
};

inline bool same_view(const CanvasView &a, const CanvasView &b) {
  return std::abs(a.origin.x - b.origin.x) < 1e-6 &&
         std::abs(a.origin.y - b.origin.y) < 1e-6 && a.scale_x == b.scale_x &&
         a.scale_y == b.scale_y;
}

// Leave room to zoom out from Fit, even when the whole frame is below the usual
// 10% stop.
inline double zoom_floor(double fit) {
  return std::clamp(fit * 0.5, canvas_min_scale, 0.1);
}

inline double snap_coord(double v, double grid, bool enabled) {
  if (!enabled || grid <= 1.0)
    return v;
  const double half = grid * 0.5;
  return std::round(v / half) * half;
}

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

  struct NearbyPort {
    std::string node_id;
    std::string port_id;
    GraphPoint pos;
    GraphPortSide side = GraphPortSide::Left;
  };

  Impl(Rml::Element &parent, std::string id, NodeGraphOptions opts);

  bool inspection_enabled() const {
    return options.show_node_details || options.show_node_context_menu;
  }

  bool gesture_active() const {
    return pointer_pressed || drag_mode != DragMode::None ||
           nav.pan.has_value() || overlay.dragging();
  }

  bool moving_selection() const {
    return drag_mode == DragMode::GroupMove || drag_mode == DragMode::NodeMove;
  }

  // Core / rendering / history (node_graph_view.cpp)
  void push_undo_snapshot(GraphScene snapshot);
  void rebuild_decorations();
  float pixel_ratio() const;
  void rebuild_scene_layers();
  void rebuild_grid(bool force = false);
  void refresh_view();
  void push_selection_event();
  void apply_selection(std::vector<std::string> next_ids, bool emit,
                       std::optional<std::size_t> guide = {});
  void set_hovered_target(std::string next_id, std::string next_pnode,
                          std::string next_pid,
                          std::optional<std::size_t> guide = {});
  void toggle_node_collapsed_impl(std::string_view node_id);

  // Camera / bounds / minimap (node_graph_view_camera.cpp)
  bool valid_origin(CanvasPoint origin) const;
  bool center_view(CanvasPoint center, double scale);
  const GraphGroup *collapsed_parent(std::string_view id) const;
  void fit_bounds(CanvasPoint center, double width, double height,
                  double padding, bool whole_scene);
  void pan_to_minimap_point(CanvasPoint view_pt, const MinimapRect &mm);

  // Input / focus / drag / wire snap (node_graph_view_input.cpp)
  const std::string *keyboard_item() const;
  void focus_item(std::string item, bool step);
  void step_focus(CanvasKey direction);
  void keyboard_menu();
  std::string nearby_card(CanvasPoint point) const;
  std::optional<NearbyPort>
  find_nearest_port(GraphPoint content_pt, double radius_content,
                    std::string_view exclude_node) const;
  void update_wire_snap(GraphPoint cursor_content);
  GraphPoint snap_node_with_guides(const GraphNode &moved, double x, double y);
  bool movable(std::string_view id) const;
  void begin_move(const CanvasEvent &ev, DragMode mode, const std::string &id,
                  GraphPoint origin);
  void move_selection(CanvasPoint pointer, bool snap);
  void end_move(const CanvasEvent *release = nullptr);
};

} // namespace rmlui_visual
