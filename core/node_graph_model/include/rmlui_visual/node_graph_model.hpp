#pragma once

#include <rmlui_visual/accessibility.hpp>
#include <rmlui_visual/visual_layout.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rmlui_visual {

using GraphColor = std::array<std::uint8_t, 4>;

enum class GraphColorRole {
  Neutral,
  Accent,
  Blue,
  Indigo,
  Cyan,
  Teal,
  Green,
  Amber,
  Orange,
  Red,
  Purple,
  Pink
};

enum class NodeCardStyle {
  WorkflowCard,
  CompactPill,
  DocumentCard,
  PackageFolder,
  SystemBox,
  ActorFigure,
  UseCaseOval,
  Node3D,
  ArtifactDoc,
  Diamond,
  Hexagon,
  Frame,
  TimingBand,
  Lollipop,
  StateBox,
  PartBox,
  LifelineBox,
  FlowProcess,
  FlowIO,
  FlowSubprocess,
  FlowStore
};

enum class NodeExecutionState {
  Idle,
  Running,
  Success,
  Warning,
  Error,
  Skipped
};
enum class GraphSeverity { Info, Warning, Error, Gap };
enum class GraphPortSide { Left, Right, Top, Bottom };
enum class GraphPortKind { Input, Output, Bidirectional };
enum class GraphEdgeStyle {
  SmoothBezier,
  OrthogonalStep,
  Straight,
  TimelineStep
};
enum class GraphEdgeStroke { Solid, Dashed, Dotted };
enum class GraphMarker {
  None,
  FilledArrow,
  OpenArrow,
  HollowTriangle,
  FilledDiamond,
  HollowDiamond,
  CirclePlus,
  Socket,
  Dot
};
enum class GraphGroupKind { Backdrop, Frame, Swimlane, Boundary, TimingLane };
enum class GraphGuideKind {
  Lifeline,
  StateGuide,
  TimeTick,
  TimeAxis,
  ActivationBar,
  InitialNode,
  FinalNode,
  CommArrow
};
enum class GraphGridStyle { Dots, Lines, Cross, None };

struct GraphPoint {
  double x = 0, y = 0;
};

struct GraphPort {
  std::string id;
  std::string name;
  GraphPortSide side = GraphPortSide::Left;
  GraphPortKind kind = GraphPortKind::Input;
  std::string type_tag;
  GraphColorRole color_role = GraphColorRole::Blue;
  std::optional<GraphColor> custom_color;
  // Normalized offset [0, 1] along the side when slot_index < 0; otherwise an
  // indexed slot.
  double offset = 0.5;
  int slot_index = -1;
  bool connected = false;
  bool multi = false;
};

struct GraphRow {
  // Section 0: summary/meta; 1: attributes/inputs; 2: operations/outputs.
  int section = 1;
  std::string key;
  std::string value;
  std::string badge;
  GraphColorRole color_role = GraphColorRole::Neutral;
};

struct GraphNode {
  std::string id;
  std::string title;
  std::string subtitle;
  std::string header_tag;
  std::string badge;
  NodeCardStyle style = NodeCardStyle::WorkflowCard;
  GraphColorRole color_role = GraphColorRole::Blue;
  std::optional<GraphColor> custom_accent;
  double x = 0, y = 0;
  double width = 220, height = 112;
  std::vector<GraphPort> ports;
  std::vector<GraphRow> rows;
  bool collapsed = false;
  bool collapsible = false;
  bool stacked = false;
  NodeExecutionState execution_state = NodeExecutionState::Idle;
  std::string callout_badge;
  GraphSeverity callout_severity = GraphSeverity::Info;
  std::string parent_group_id;
  bool draggable = true;
  bool dimmed = false;
  bool highlighted = false;
  std::string accessible_name;
  // Tint the ordinary card surface with the resolved accent, not the selection.
  bool tint_surface = false;
  // Stored with the scene so undo/redo can restore an authored expanded box
  // exactly.
  double expanded_height = 0;
  // Optional, paint-only alternatives. Sizing and accessibility use the
  // original strings.
  std::string compact_title;
  std::string compact_subtitle;
  // Paint only: "error", "warning", or empty. Independent of authored callouts.
  std::string diagnostic_severity;
  // Additional plain text for inspection, never measured into the card.
  std::string full_description{};
};

struct GraphEdge {
  std::string id;
  std::string src_node;
  std::string src_port;
  std::string dst_node;
  std::string dst_port;
  std::string label;
  bool show_label = false;
  GraphEdgeStyle style = GraphEdgeStyle::SmoothBezier;
  GraphEdgeStroke stroke = GraphEdgeStroke::Solid;
  GraphMarker head_marker = GraphMarker::FilledArrow;
  GraphMarker tail_marker = GraphMarker::None;
  GraphColorRole color_role = GraphColorRole::Neutral;
  std::optional<GraphColor> custom_color;
  unsigned weight = 1;
  // When nonempty, overrides automatic port routing with explicit polyline or
  // 4-point Bezier geometry.
  std::vector<GraphPoint> waypoints;
  bool highlighted = false;
  bool dimmed = false;
  // Paint only: "error", "warning", or empty. Does not reveal filtered edges.
  std::string diagnostic_severity;
};

struct GraphGroup {
  std::string id;
  std::string title;
  std::string tag;
  std::string parent_group_id;
  GraphGroupKind kind = GraphGroupKind::Backdrop;
  GraphColorRole color_role = GraphColorRole::Neutral;
  double x = 0, y = 0;
  double width = 0, height = 0;
  double header_height = design::group_size(0, 0, false).height;
  double padding = design::outer_gap;
  double expanded_width = 0.0;
  double expanded_height = 0.0;
  bool dashed_border = false;
  bool draggable = true;
  bool collapsible = true;
  bool collapsed = false;
  bool auto_fit = true;
};

struct GraphGuide {
  GraphGuideKind kind = GraphGuideKind::Lifeline;
  std::string label;
  double x = 0, y = 0;
  double x2 = 0, y2 = 0;
  double width = 0, height = 0;
  GraphColorRole color_role = GraphColorRole::Neutral;
  // Attached guides move and hide with their node. Bars use width/height, not
  // x2/y2.
  std::string node_id;
};

struct GraphScene {
  std::string title;
  std::vector<GraphNode> nodes;
  std::vector<GraphEdge> edges;
  std::vector<GraphGroup> groups;
  std::vector<GraphGuide> guides;
  double width = 1200, height = 800;
  double grid_spacing = design::outer_gap;
  // Opt into measured cards and collision separation before automatic routing.
  // With neither flag, positions and dimensions are authored. A timeline or any
  // authored route locks the scene even when these options are requested.
  bool intrinsic_sizing = false;
  bool separate_rows = false; // Separation only, retaining authored sizes.
};

// Model-space operations. NodeGraphView calls layout_graph_scene once on
// install, never on zoom, selection or DPR changes. size_graph_node sizes a
// single new card.
void size_graph_node(GraphNode &node);
void layout_graph_scene(GraphScene &scene);
void set_node_collapsed(GraphNode &node, bool collapsed);
Rect group_header_bounds(const GraphGroup &group);
GraphPoint port_world_position(const GraphNode &node, const GraphPort &port);
GraphPoint node_anchor_position(const GraphNode &node, GraphPortSide side,
                                double offset = 0.5);
std::array<GraphPoint, 4> route_smooth_bezier(GraphPoint a,
                                              GraphPortSide side_a,
                                              GraphPoint b,
                                              GraphPortSide side_b);
GraphPoint cubic_bezier_point(const std::array<GraphPoint, 4> &curve, double t);
GraphPoint cubic_bezier_tangent(const std::array<GraphPoint, 4> &curve,
                                double t);
Rect compute_graph_bounds(const GraphScene &scene);
const GraphNode *find_graph_node(const GraphScene &scene, std::string_view id);
const GraphPort *find_graph_port(const GraphNode &node,
                                 std::string_view port_id);
const GraphGroup *find_graph_group(const GraphScene &scene,
                                   std::string_view id);
GraphGroup *find_graph_group_mut(GraphScene &scene, std::string_view id);

// Hierarchical group container operations (shared by interactive controller and
// layout tests).
std::vector<std::string> group_descendant_nodes(const GraphScene &scene,
                                                std::string_view group_id);
std::vector<std::string> group_descendant_groups(const GraphScene &scene,
                                                 std::string_view group_id);
bool is_group_hidden_by_ancestor(const GraphScene &scene,
                                 std::string_view group_id);
bool is_node_hidden_by_collapsed_group(const GraphScene &scene,
                                       const GraphNode &node);
bool is_guide_hidden_by_collapsed_group(const GraphScene &scene,
                                        const GraphGuide &guide);
std::string visible_endpoint_for_node(const GraphScene &scene,
                                      std::string_view node_id);
// Move the union of selected subtrees, including hidden members and their
// authored routes.
void translate_graph_selection(GraphScene &scene,
                               const std::vector<std::string> &ids, double dx,
                               double dy);
// Apply a total displacement from the gesture snapshot. Keep the same selection
// and scene topology between previews; zero displacement restores the authored
// geometry.
void preview_graph_selection(GraphScene &scene, const GraphScene &origin,
                             const std::vector<std::string> &ids, double dx,
                             double dy);
void translate_group_subtree(GraphScene &scene, std::string_view group_id,
                             double dx, double dy);
// After moving or resizing an individual card, update its attached routes and
// guides.
void sync_moved_node_geometry(GraphScene &scene, const GraphNode &node,
                              double dx, double dy);
void refit_group_bounds(GraphScene &scene, std::string_view group_id);
void set_group_collapsed(GraphScene &scene, std::string_view group_id,
                         bool collapsed);
// Legacy scenes without any parent links can derive node membership from their
// boxes.
void assign_groups_by_containment(GraphScene &scene);

enum class PortConnectResult {
  Ok,
  SameNode,
  IncompatibleDirection,
  IncompatibleType,
  DuplicateEdge,
  PortFull,
  NotFound
};

// Headless n8n-style connector rules and scene graph mutation helpers.
PortConnectResult
can_connect_ports(const GraphScene &scene, std::string_view src_node,
                  std::string_view src_port, std::string_view dst_node,
                  std::string_view dst_port, bool allow_self_loop = false);
std::optional<std::string>
connect_ports(GraphScene &scene, std::string_view src_node,
              std::string_view src_port, std::string_view dst_node,
              std::string_view dst_port, std::string label = {},
              bool replace_single_input = true);
bool disconnect_edge(GraphScene &scene, std::string_view edge_id);
void sync_port_connected_states(GraphScene &scene);
std::vector<std::string> connected_edges_for_node(const GraphScene &scene,
                                                  std::string_view node_id);

// Built-in n8n / ComfyUI-style workflow fixture for SDK tests and stand-alone
// previews.
GraphScene make_sample_workflow_graph();

} // namespace rmlui_visual
