#pragma once

#include <rmlui_visual/node_graph_model.hpp>
#include <rmlui_visual/workbench.hpp>

#include <cstdint>

namespace rmlui_visual {

struct NodeGraphPalette {
    bool light = false;
    Color canvas_bg{};
    Color grid_dot{};
    Color grid_major_dot{};
    Color grid_line{};
    Color grid_major_line{};
    Color shadow_near{};
    Color shadow_far{};
    Color card_bg{};
    Color card_header_tint{};
    Color card_alt_bg{};
    Color card_selected_bg{};
    Color card_hover_border{};
    Color card_border{};
    Color card_rule{};
    Color card_selected_border{};
    Color group_bg{};
    Color group_header_bg{};
    Color group_tab_bg{};
    Color group_border{};
    Color alignment_guide{};
    Color guide_line{};
    Color edge_default{};
    Color edge_muted{};
    Color edge_accent{};
    Color edge_casing{};
    Color edge_badge_bg{};
    Color edge_badge_border{};
    Color text_primary{};
    Color text_secondary{};
    Color text_quiet{};
    Color text_link{};
    Color text_muted{};
    Color accent{};
    Color blue{};
    Color indigo{};
    Color cyan{};
    Color teal{};
    Color green{};
    Color amber{};
    Color orange{};
    Color red{};
    Color purple{};
    Color pink{};
    Color port_ring{};
    Color marquee_fill{};
    Color marquee_border{};
    double ink_luminance_limit = 0;
    double tint_luminance_limit = 0;
    double text_luminance_limit = 0;
};

Color mix_color(Color a, Color b, double t);
Color alpha_color(Color c, std::uint8_t a);
Color role_color(const NodeGraphPalette& palette, GraphColorRole role);
Color tint_surface_color(const NodeGraphPalette& palette, Color accent);
Color graph_ink_color(const NodeGraphPalette& palette, Color color, bool tinted = false);
Color graph_text_color(const NodeGraphPalette& palette, Color color);
Color severity_color(const NodeGraphPalette& palette, GraphSeverity severity);
Color execution_color(const NodeGraphPalette& palette, NodeExecutionState state);

NodeGraphPalette make_node_graph_palette(const Workbench* workbench, bool light_hint);

} // namespace rmlui_visual
