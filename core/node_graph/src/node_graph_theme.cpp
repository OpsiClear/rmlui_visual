#include "node_graph_theme.hpp"

#include <rmlui_visual/visual_layout.hpp>

#include <algorithm>
#include <array>
#include <cmath>

namespace rmlui_visual {
namespace {

std::uint8_t clamp_u8(double v) {
    return static_cast<std::uint8_t>(std::clamp(std::lround(v), 0L, 255L));
}

Color from_theme(const ThemeColor& tc) {
    return {
        clamp_u8(tc.r),
        clamp_u8(tc.g),
        clamp_u8(tc.b),
        255,
    };
}

Color read_token(const Workbench* workbench, std::string_view id, Color fallback) {
    if (!workbench) return fallback;
    if (const auto c = workbench->theme_color(id)) return from_theme(*c);
    return fallback;
}

double luminance(Color c) {
    return 0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2];
}

double linear_luminance(Color c) {
    // The graph shares an 8-bit palette. Decode each sRGB channel only once.
    static const auto linear = [] {
        std::array<double, 256> values{};
        for (std::size_t i = 0; i < values.size(); ++i) {
            const double v = static_cast<double>(i) / 255.0;
            values[i] = v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
        }
        return values;
    }();
    return 0.2126 * linear[c[0]] + 0.7152 * linear[c[1]] + 0.0722 * linear[c[2]];
}

double ink_limit(bool light, double paper, double ratio) {
    return (paper + 0.05) * (light ? 1.0 / ratio : ratio) - 0.05;
}

Color contrast_ink(bool light, Color color, Color target, double limit, int steps = 8) {
    // Keep the theme hue whenever possible. Alpha is not an emphasis control for essential ink.
    for (int step = 0; step <= steps; ++step) {
        const Color ink = step == 0 ? color : mix_color(color, target, static_cast<double>(step) / steps);
        const double value = linear_luminance(ink);
        if (light ? value <= limit : value >= limit) return alpha_color(ink, 255);
    }
    return light ? Color{0, 0, 0, 255} : Color{255, 255, 255, 255};
}

} // namespace

Color mix_color(Color a, Color b, double t) {
    const double s = std::clamp(t, 0.0, 1.0);
    const double u = 1.0 - s;
    return {
        clamp_u8(a[0] * u + b[0] * s),
        clamp_u8(a[1] * u + b[1] * s),
        clamp_u8(a[2] * u + b[2] * s),
        clamp_u8(a[3] * u + b[3] * s),
    };
}

Color alpha_color(Color c, std::uint8_t a) {
    c[3] = a;
    return c;
}

Color role_color(const NodeGraphPalette& palette, GraphColorRole role) {
    switch (role) {
    case GraphColorRole::Neutral: return palette.text_muted;
    case GraphColorRole::Accent: return palette.accent;
    case GraphColorRole::Blue: return palette.blue;
    case GraphColorRole::Indigo: return palette.indigo;
    case GraphColorRole::Cyan: return palette.cyan;
    case GraphColorRole::Teal: return palette.teal;
    case GraphColorRole::Green: return palette.green;
    case GraphColorRole::Amber: return palette.amber;
    case GraphColorRole::Orange: return palette.orange;
    case GraphColorRole::Red: return palette.red;
    case GraphColorRole::Purple: return palette.purple;
    case GraphColorRole::Pink: return palette.pink;
    }
    return palette.accent;
}

Color tint_surface_color(const NodeGraphPalette& palette, Color accent) {
    return alpha_color(mix_color(palette.card_bg, accent, palette.light ? 0.12 : 0.22), 255);
}

Color graph_ink_color(const NodeGraphPalette& palette, Color color, bool tinted) {
    return contrast_ink(palette.light, color, palette.text_primary,
                        tinted ? palette.tint_luminance_limit : palette.ink_luminance_limit);
}

Color graph_text_color(const NodeGraphPalette& palette, Color color) {
    return contrast_ink(palette.light, color, palette.text_primary, palette.text_luminance_limit);
}

Color severity_color(const NodeGraphPalette& palette, GraphSeverity severity) {
    switch (severity) {
    case GraphSeverity::Info: return palette.blue;
    case GraphSeverity::Warning: return palette.amber;
    case GraphSeverity::Error: return palette.red;
    case GraphSeverity::Gap: return palette.purple;
    }
    return palette.amber;
}

Color execution_color(const NodeGraphPalette& palette, NodeExecutionState state) {
    switch (state) {
    case NodeExecutionState::Idle: return palette.text_muted;
    case NodeExecutionState::Running: return palette.blue;
    case NodeExecutionState::Success: return palette.green;
    case NodeExecutionState::Warning: return palette.amber;
    case NodeExecutionState::Error: return palette.red;
    case NodeExecutionState::Skipped: return palette.edge_muted;
    }
    return palette.text_muted;
}

NodeGraphPalette make_node_graph_palette(const Workbench* workbench, bool light_hint) {
    NodeGraphPalette p;
    const Color fallback_bg = light_hint ? Color{245, 247, 250, 255} : Color{24, 24, 27, 255};
    const Color editor_bg = read_token(workbench, "editor.background", fallback_bg);
    p.light = workbench ? (luminance(editor_bg) > 128.0) : light_hint;

    const Color pure_black{0, 0, 0, 255};
    const Color pure_white{255, 255, 255, 255};

    // Crisp 3-tier surface elevation (canvas -> group frame -> elevated card + header).
    p.canvas_bg = p.light ? Color{241, 244, 248, 255}
                          : mix_color(editor_bg, pure_black, 0.36);

    p.text_primary = read_token(workbench, "editor.foreground",
        p.light ? Color{24, 29, 36, 255} : Color{234, 238, 244, 255});
    p.text_muted = read_token(workbench, "descriptionForeground",
        p.light ? Color{92, 104, 120, 255} : Color{144, 154, 170, 255});

    const Color widget_bg = read_token(workbench, "editorWidget.background", editor_bg);
    p.card_bg = p.light ? mix_color(widget_bg, pure_white, 0.98)
                        : Color{30, 34, 43, 255};
    p.card_alt_bg = read_token(workbench, "sideBar.background",
        p.light ? Color{246, 248, 251, 255} : Color{24, 28, 36, 255});
    const Color raw_border = read_token(workbench, "editorWidget.border",
        mix_color(p.card_bg, p.text_primary, p.light ? 0.18 : 0.16));
    p.card_rule = p.light ? mix_color(raw_border, Color{203, 213, 225, 255}, 0.50)
                          : Color{53, 60, 76, 255};

    p.blue = read_token(workbench, "charts.blue", p.light ? Color{26, 92, 255, 255} : Color{87, 163, 248, 255});
    p.green = read_token(workbench, "charts.green", p.light ? Color{40, 138, 60, 255} : Color{112, 204, 132, 255});
    p.orange = read_token(workbench, "charts.orange", p.light ? Color{209, 134, 22, 255} : Color{224, 148, 62, 255});
    p.purple = read_token(workbench, "charts.purple", p.light ? Color{114, 58, 170, 255} : Color{173, 128, 215, 255});
    p.red = read_token(workbench, "charts.red", p.light ? Color{192, 46, 46, 255} : Color{239, 135, 115, 255});
    p.amber = read_token(workbench, "charts.yellow", p.light ? Color{180, 122, 16, 255} : Color{224, 185, 127, 255});

    p.cyan = mix_color(p.blue, p.green, 0.42);
    p.teal = mix_color(p.green, p.cyan, 0.45);
    p.indigo = mix_color(p.blue, p.purple, 0.48);
    p.pink = mix_color(p.purple, p.red, 0.50);

    const Color focus = read_token(workbench, "focusBorder", p.blue);
    p.accent = read_token(workbench, "button.background", p.blue);
    p.card_selected_bg = mix_color(p.card_bg, p.accent, p.light ? 0.045 : 0.075);
    p.card_header_tint = p.light ? Color{244, 247, 251, 255} : Color{37, 42, 54, 255};

    p.shadow_near = p.light ? alpha_color(Color{15, 23, 42, 255}, 24) : alpha_color(pure_black, 72);
    p.shadow_far = p.light ? alpha_color(Color{15, 23, 42, 255}, 10) : alpha_color(pure_black, 34);

    p.group_bg = p.light ? alpha_color(Color{230, 236, 243, 255}, 178)
                         : alpha_color(Color{22, 26, 34, 255}, 190);
    p.group_header_bg = p.light ? alpha_color(Color{220, 228, 238, 255}, 242)
                                : alpha_color(Color{29, 34, 45, 255}, 242);
    p.group_tab_bg = alpha_color(mix_color(p.card_bg, p.card_alt_bg, 0.35), 245);
    p.group_border = p.light ? Color{184, 197, 214, 255} : Color{50, 56, 70, 255};
    p.alignment_guide = p.light ? alpha_color(Color{2, 132, 199, 255}, 215)
                                : alpha_color(Color{56, 189, 248, 255}, 215);
    p.guide_line = alpha_color(p.text_muted, p.light ? 110 : 96);

    // Bound every generated tint, but don't brighten ordinary outlines for a tint they never touch.
    const Color extreme = p.light ? pure_black : pure_white;
    const Color group = mix_color(p.group_bg, extreme, p.light ? 0.05 : 0.08);
    const auto surfaces = {linear_luminance(p.canvas_bg), linear_luminance(group), linear_luminance(p.group_header_bg),
                           linear_luminance(p.card_bg), linear_luminance(p.card_alt_bg),
                           linear_luminance(p.card_header_tint), linear_luminance(p.card_selected_bg)};
    const double paper = p.light ? std::min(surfaces) : std::max(surfaces);
    const double tint = linear_luminance(tint_surface_color(p, extreme));
    const double tinted = p.light ? std::min(paper, tint) : std::max(paper, tint);
    p.ink_luminance_limit = ink_limit(p.light, paper, 3.0);
    p.tint_luminance_limit = ink_limit(p.light, tinted, 3.0);
    p.text_luminance_limit = ink_limit(p.light, tinted, 4.5);
    const double plain_text = ink_limit(p.light, paper, 4.5);
    p.text_primary = contrast_ink(p.light, p.text_primary, extreme,
        p.light ? p.text_luminance_limit : std::max(0.7, p.text_luminance_limit));
    p.text_secondary = graph_text_color(p, mix_color(p.text_primary, p.text_muted, 0.34));
    p.text_link = graph_text_color(p, p.blue);
    p.text_quiet = contrast_ink(p.light, p.text_muted, p.text_primary, plain_text);
    // The faintest theme ink that reaches the ratio, so every theme shows the same pattern.
    const auto pattern = [&p, canvas = linear_luminance(p.canvas_bg)](double ratio) {
        return contrast_ink(p.light, p.canvas_bg, p.text_quiet, ink_limit(p.light, canvas, ratio), 64);
    };
    p.grid_dot = pattern(design::grid_dot_contrast);
    p.grid_major_dot = pattern(design::grid_major_dot_contrast);
    p.grid_line = pattern(design::grid_line_contrast);
    p.grid_major_line = pattern(design::grid_major_line_contrast);
    p.card_border = graph_ink_color(p, p.card_rule);
    p.card_hover_border = graph_ink_color(p, mix_color(p.card_border, p.text_primary, 0.35), true);
    p.card_selected_border = contrast_ink(p.light, focus, p.text_primary, plain_text);
    p.edge_default = graph_ink_color(p, p.light ? mix_color(p.text_muted, p.text_primary, 0.18)
                                               : mix_color(p.card_rule, p.text_muted, 0.78));
    p.edge_muted = graph_ink_color(p, mix_color(p.card_rule, p.text_muted, 0.40));
    p.edge_accent = p.accent;
    p.edge_casing = alpha_color(p.canvas_bg, 236);
    p.edge_badge_bg = alpha_color(p.card_bg, p.light ? 244 : 238);
    p.edge_badge_border = p.card_border;

    p.port_ring = alpha_color(p.canvas_bg, 255);
    p.marquee_fill = alpha_color(p.accent, p.light ? 32 : 42);
    p.marquee_border = p.card_selected_border;
    return p;
}

} // namespace rmlui_visual
