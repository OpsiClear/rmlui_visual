#pragma once

#include <rmlui_visual/canvas.hpp>
#include <rmlui_visual/node_graph_model.hpp>
#include <rmlui_visual/workbench.hpp>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Rml { class Element; }

namespace rmlui_visual {

enum class GraphZoomLod { Micro, Overview, Standard, Detail };

enum class NodeGraphEventType {
    SelectionChanged,
    NodeDoubleClicked,
    NodeMoved,
    GroupMoved,
    GroupToggled,
    NodeToggled,
    EdgeConnected,
    EdgeDisconnected,
    WireDroppedOnCanvas,
    HoverChanged,
    ViewportChanged,
    HistoryChanged
};

struct NodeGraphEvent {
    NodeGraphEventType type = NodeGraphEventType::SelectionChanged;
    std::vector<std::string> selection;
    std::string node_id;
    std::string group_id;
    std::string port_id;
    std::string edge_id;
    std::string target_node_id;
    std::string target_port_id;
    GraphPoint delta;
};

struct NodeGraphOptions {
    GraphGridStyle grid_style = GraphGridStyle::Dots;
    bool allow_node_drag = true;
    bool allow_group_drag = true;
    bool allow_port_connect = true;
    bool auto_mutate_connections = true;
    bool allow_marquee_select = true;
    bool snap_to_grid = true;
    bool live_snap_to_grid = true;
    bool show_alignment_guides = true;
    bool show_minimap = true;
    unsigned min_edge_weight = 1u;
    double grid_step = 24.0;
    double port_snap_radius_dp = 18.0;
    bool show_ports = true;
    bool show_port_add_cue = true;
    bool show_edge_casing = true;
    bool show_shadows = true;
    std::optional<GraphZoomLod> forced_lod;
};

class NodeGraphView {
    struct Impl;
    std::unique_ptr<Impl> impl_;

public:
    NodeGraphView(Rml::Element& parent, std::string id, NodeGraphOptions options = {});
    ~NodeGraphView();
    NodeGraphView(const NodeGraphView&) = delete;
    NodeGraphView& operator=(const NodeGraphView&) = delete;

    void set_scene(GraphScene scene);
    const GraphScene& scene() const;
    // Whether this edge has a stroke in the current scene layers, before viewport clipping.
    bool edge_visible(const std::string& id) const;

    void set_theme(const Workbench& workbench, bool light_hint = false);
    // Opaque 0xRRGGBB for matching the graph's current role colors in companion views.
    std::uint32_t role_rgb(GraphColorRole role) const;
    void set_options(NodeGraphOptions options);
    const NodeGraphOptions& options() const;
    void set_grid_style(GraphGridStyle style);

    void set_selection(const std::vector<std::string>& ids);
    const std::vector<std::string>& selection() const;
    std::string_view hovered_id() const;
    std::string_view hovered_port_node() const;
    std::string_view hovered_port_id() const;

    void fit_view(double padding_dp = 44.0);
    void fit_selection_or_view(double padding_dp = 44.0);
    // Restore a saved uniform view without refitting on layout or changing selection.
    void restore_view(const CanvasView& view);
    void reset_zoom();
    void zoom_by(double factor);
    bool focus_node(std::string_view node_id, double min_scale = design::focus_zoom);
    bool focus_group(std::string_view group_id, double min_scale = 0.60);
    bool focus_edge(std::string_view edge_id, double min_scale = design::focus_zoom);

    bool undo();
    bool redo();
    bool can_undo() const;
    bool can_redo() const;
    void reset_layout();
    void select_all();
    void toggle_group_collapsed(std::string_view group_id);
    void toggle_node_collapsed(std::string_view node_id);
    void collapse_all_groups(bool collapsed);

    GraphZoomLod zoom_lod() const;
    const CanvasView& view() const;
    CanvasPoint view_size() const;

    void update();
    std::vector<NodeGraphEvent> take_events();
    CanvasStats stats() const;

    Canvas& canvas();
    const Canvas& canvas() const;
};

} // namespace rmlui_visual
