#include <rmlui_visual/design_tokens.hpp>

#include "workbench_runtime.hpp"

#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ScrollTypes.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <optional>
#include <set>
#include <stdexcept>

namespace rmlui_visual {
namespace {

struct Token {
    const char* name;
    const char* value;
};

// The IDs an ID without a color shows instead, tried in order. A high-contrast type tries its own candidates first.
struct UnsetColor {
    const char* id;
    const char* shows[2];
    const char* high_contrast[2];
};

#include "design_tokens_table.inc"

template <std::size_t N>
void append_tokens(std::string& css, const Token (&tokens)[N]) {
    for (const auto& token : tokens) {
        css += "    ";
        css += token.name;
        css += ": ";
        css += token.value;
        css += ";\n";
    }
}

// Row lines keep their border allowance. Text enlargement consumes space even in compact mode, while
// shrinking text alone leaves the hit targets intact.
float scaled_length(std::string_view name, float base, const WorkbenchAppearance& appearance) {
    const float extra = std::max(0.f, std::round(18 * (appearance.text_size - 1)));
    const bool compact = appearance.compact;
    if (name.substr(0, 7) == "--font-" || name == "--size-icon-s" || name == "--size-icon-search" ||
            name == "--size-icon-toast")
        return base * appearance.text_size;
    if (name == "--size-row" || name == "--line-row" || name == "--size-control" || name == "--line-control" ||
            name == "--size-menu-item" || name == "--line-menu-item" || name == "--line-detail" ||
            name == "--line-body")
        return base + extra - (compact ? 2 : 0);
    if (name == "--size-header" || name == "--line-header" || name == "--line-tab" ||
            name == "--line-editor-tab")
        return base + extra - (compact ? 5 : 0);
    if (name == "--size-view-header" || name == "--line-view-header" || name == "--size-input" ||
            name == "--size-quick-pick-separator" || name == "--line-quick-pick-separator")
        return base + extra - (compact ? 4 : 0);
    if (name == "--line-tight" || name == "--size-tab-close" || name == "--size-tab-min")
        return base + extra;
    if (name == "--size-editor-tab") return base * std::max(1.f, appearance.text_size) - (compact ? 12 : 0);
    if (name == "--size-badge" || name == "--line-badge" || name == "--size-badge-s" || name == "--line-badge-s")
        return base + std::round(extra * .6f);
    if (compact && name.substr(0, 8) == "--space-" && name != "--space-menu-separator")
        return std::round(base * .8f);
    return base;
}

void append_metrics(std::string& css, const WorkbenchAppearance& appearance) {
    if (!std::isfinite(appearance.text_size) || appearance.text_size <= 0)
        throw std::invalid_argument("Invalid workbench text size");
    if (!appearance.compact && appearance.text_size == 1) return append_tokens(css, metric_tokens);
    for (const auto& token : metric_tokens) {
        css += "    ";
        css += token.name;
        css += ": ";
        const std::string_view text(token.value);
        float base = 0;
        const auto end = text.data() + text.size();
        const auto result = std::from_chars(text.data(), end, base);
        if (result.ec == std::errc{} && std::string_view(result.ptr, end - result.ptr) == "dp") {
            const float value = scaled_length(token.name, base, appearance);
            char buffer[48];
            const auto number = std::to_chars(buffer, buffer + sizeof(buffer), value, std::chars_format::fixed, 1);
            if (number.ec != std::errc{} || !std::isfinite(value))
                throw std::invalid_argument("Invalid workbench text size");
            css.append(buffer, number.ptr);
            css += "dp";
        } else css += text;
        css += ";\n";
    }
}

std::string color_variable(std::string_view id) {
    std::string name = "--vscode-";
    for (const char c : id) name += c == '.' ? '-' : c;
    return name;
}

template <std::size_t N>
void append_color_references(std::string& css, const Token (&tokens)[N]) {
    for (const auto& token : tokens)
        css += "    " + std::string(token.name) + ": var(" + color_variable(token.value) + ");\n";
}

// The first candidate with a color, directly or through its own candidates, or null when VS Code shows nothing.
const char* shown_color(std::string_view id, const ResolvedColors& colors, bool high_contrast) {
    const UnsetColor* unset = nullptr;
    for (const auto& candidate : unset_colors)
        if (id == candidate.id) unset = &candidate;
    if (!unset) return nullptr;
    const auto first_shown = [&](const char* const (&candidates)[2]) -> const char* {
        for (const char* shown : candidates)
            if (shown && (colors.count(std::string_view(shown)) || shown_color(shown, colors, high_contrast)))
                return shown;
        return nullptr;
    };
    const char* shown = high_contrast ? first_shown(unset->high_contrast) : nullptr;
    return shown ? shown : first_shown(unset->shows);
}

// Keep the registered colors intact. Only the control that needs a readable edge or label falls back,
// after compositing the theme's translucent fills as in the web color resolver.
void append_view_colors(std::string& css, const ResolvedColors& colors, bool high_contrast) {
    const auto color = [&](std::string_view id) {
        auto it = colors.find(id);
        if (it == colors.end())
            if (const char* shown = shown_color(id, colors, high_contrast)) it = colors.find(shown);
        return it == colors.end() ? ThemeColor{0, 0, 0, 0} : it->second;
    };
    const auto over = [](ThemeColor ink, ThemeColor paper) {
        const auto channel = [&](double x, double y) { return std::trunc(y - ink.a * (y - x)); };
        return ThemeColor{channel(ink.r, paper.r), channel(ink.g, paper.g), channel(ink.b, paper.b), 1};
    };
    const auto luminance = [](ThemeColor value) {
        const auto rgb = (std::uint32_t(value.r) << 16) | (std::uint32_t(value.g) << 8) | std::uint32_t(value.b);
        return std::round(relative_luminance(rgb) * 10000) / 10000;
    };
    // The rail is visible through the button in every state. Round the two contributions
    // before painting the ring so RmlUi doesn't truncate the premultiplied border ink.
    const auto rail = color("activityBar.background");
    const auto focus = color("focusBorder");
    css += "    --workbench-activity-focus: ";
    if (rail.a == 1 && focus.a > 0 && focus.a < 1) {
        const double alpha = std::round(focus.a * 255) / 255;
        const auto channel = [alpha](double ink, double base) {
            return std::round(ink * alpha) + std::round(base * (1 - alpha));
        };
        css += css_color({channel(focus.r, rail.r), channel(focus.g, rail.g), channel(focus.b, rail.b), 1});
    } else css += "var(--vscode-focusBorder)";
    css += ";\n";
    const auto editor = color("editor.background");
    // Match the web resolver: tint a flat surface before rasterizing selection text and outlines.
    const auto selection_fill = [&](const char* name, const char* id, ThemeColor surface) {
        css += "    --workbench-contrast-" + std::string(name) + ": ";
        if (surface.a == 1) {
            const auto ink = color(id);
            const double alpha = std::round(ink.a * 255) / 255;
            const auto channel = [alpha](double base, double tint) { return base + alpha * (tint - base); };
            css += css_color({channel(surface.r, ink.r), channel(surface.g, ink.g), channel(surface.b, ink.b), 1});
        } else css += "var(" + color_variable(id) + ")";
        css += ";\n";
    };
    selection_fill("table-selection", "list.activeSelectionBackground", editor);
    selection_fill("table-inactive-selection", "list.inactiveSelectionBackground", color("panel.background"));
    const auto role = [&](const char* name, const char* id, const char* fill, double minimum,
            const char* fallback = nullptr, const char* surface = nullptr) {
        const auto paper = over(color(fill), surface ? over(color(surface), editor) : editor);
        const auto background = luminance(paper) + 0.05;
        const auto readable = [&](const char* candidate) {
            const auto ink = luminance(over(color(candidate), paper)) + 0.05;
            return std::max(ink, background) >= minimum * std::min(ink, background);
        };
        const auto selected = readable(id) ? id : !fallback ? nullptr : readable(fallback) ? fallback : "foreground";
        css += "    --workbench-contrast-" + std::string(name) + ": ";
        if (selected) css += "var(" + color_variable(selected) + ")";
        else css += background * background < 1.05 * 0.05 ? "#ffffffff" : "#000000ff";
        css += ";\n";
    };
    role("input-border", "input.border", "input.background", 3, "descriptionForeground");
    role("placeholder", "input.placeholderForeground", "input.background", 4.5, "descriptionForeground");
    role("property-label", "descriptionForeground", "sideBar.background", 4.5, "sideBar.foreground");
    role("property-secondary", "icon.foreground", "sideBar.background", 4.5, "sideBar.foreground");
    role("property-disabled", "disabledForeground", "input.background", 4.5, "descriptionForeground");
    role("property-border", "input.border", "input.background", 3, "icon.foreground");
    role("property-thumb", "progressBar.background", "sideBar.background", 3, "focusBorder");
    role("property-focus", "focusBorder", "input.background", 3, "input.foreground");
    // These legacy theme IDs are not part of the registered VS Code defaults.
    const bool checkbox_surface = colors.count("checkbox.background") != 0;
    css += "    --vscode-checkbox-background: " +
        (checkbox_surface ? css_color(color("checkbox.background")) : "var(--vscode-input-background)") + ";\n";
    if (colors.count("checkbox.border"))
        css += "    --vscode-checkbox-border: " + css_color(color("checkbox.border")) + ";\n";
    role("checkbox-border", "checkbox.border", checkbox_surface ? "checkbox.background" : "input.background", 3, "icon.foreground");
    role("checkbox-mark", "button.foreground", "button.background", 4.5);
    role("checkbox-hover-mark", "button.foreground", "button.hoverBackground", 4.5);
    role("button-border", "button.secondaryBorder", "button.secondaryBackground", 3, "descriptionForeground");
    role("panel-action-border", "panel.border", "panel.background", 3, "descriptionForeground");
    role("timeline-clip", "editor.foreground", "charts.blue", 4.5, nullptr, "panel.background");
    role("timeline-clip-muted", "editor.foreground", "disabledForeground", 4.5, nullptr, "panel.background");
    role("timeline-clip-selected", "editor.foreground", "list.activeSelectionBackground", 4.5, nullptr, "panel.background");
    role("muted", "disabledForeground", "sideBar.background", 4.5, "descriptionForeground");
    role("menu-muted", "disabledForeground", "menu.background", 4.5, "descriptionForeground");
    role("status-muted", "disabledForeground", "statusBar.background", 4.5, "statusBar.foreground");
    role("selection", "list.focusAndSelectionOutline", "list.activeSelectionBackground", 3, "menu.selectionBorder");
}

}

std::string design_tokens_stylesheet(const ResolvedColors& colors, ColorThemeType type, bool layers) {
    return design_tokens_stylesheet(colors, type, layers, {});
}

std::string design_tokens_stylesheet(const ResolvedColors& colors, ColorThemeType type, bool layers,
        const WorkbenchAppearance& appearance) {
    const bool high_contrast = type == ColorThemeType::HighContrastDark || type == ColorThemeType::HighContrastLight;
    std::string css = "\nbody {\n";
    append_metrics(css, appearance);
    if (layers) append_tokens(css, shadow_tokens);
    else
        for (const auto& token : shadow_tokens) css += "    " + std::string(token.name) + ": none;\n";
    const auto& registry_ids = vscode_color_registry().ids();
    std::set<std::string_view> emitted;
    for (const auto& id : registry_ids) {
        emitted.insert(id);
        const auto found = colors.find(id);
        std::string value = "#00000000";
        if (found != colors.end()) value = css_color(found->second);
        else if (const char* shown = shown_color(id, colors, high_contrast))
            value = "var(" + color_variable(shown) + ")";
        css += "    " + color_variable(id) + ": " + value + ";\n";
    }
    emitted.insert("checkbox.background");
    emitted.insert("checkbox.border");
    for (const auto& [id, value] : colors) {
        if (emitted.insert(id).second)
            css += "    " + color_variable(id) + ": " + css_color(value) + ";\n";
    }
    if (!emitted.count("inputValidation.errorBackground"))
        css += "    --vscode-inputValidation-errorBackground: var(--vscode-editorWidget-background);\n";
    if (!emitted.count("inputValidation.errorBorder"))
        css += "    --vscode-inputValidation-errorBorder: var(--vscode-errorForeground);\n";
    if (!emitted.count("textLink.foreground"))
        css += "    --vscode-textLink-foreground: var(--vscode-focusBorder);\n";
    append_view_colors(css, colors, high_contrast);
    if (high_contrast) append_color_references(css, contrast_tokens);
    // VS Code's window controls: a 10 % white hover fill, 10 % black in light themes, and a red close button.
    const bool light = type == ColorThemeType::Light || type == ColorThemeType::HighContrastLight;
    const double shade = light ? 0 : 255;
    css += "    --window-control-hover: " + css_color({shade, shade, shade, 0.1}) + ";\n";
    css += "    --window-close-hover: " + css_color({232, 17, 35, 0.9}) + ";\n";
    css += "}\n";
    if (appearance.reduced_motion) css += "body, body * { transition: none; animation: none; }\n";
    return css;
}

void set_reduced_motion(Rml::Context& context, bool reduced) {
    context.SetDefaultScrollBehavior(reduced ? Rml::ScrollBehavior::Instant : Rml::ScrollBehavior::Smooth, 1);
}

void refresh_design_metrics(Rml::Element& body) {
    for (const auto& token : metric_tokens) {
        const auto* property = body.GetLocalProperty(token.name);
        const auto original = property && !property->source ? std::optional<std::string>(property->ToString()) : std::nullopt;
        body.SetProperty(token.name, token.value);
        if (original) body.SetProperty(token.name, *original);
        else body.RemoveProperty(token.name);
    }
}

float design_metric(Rml::Element& element, std::string_view name) {
    const Token* token = nullptr;
    for (const auto& candidate : metric_tokens)
        if (name == candidate.name) token = &candidate;
    if (!token) throw std::invalid_argument("Unknown design token: " + std::string(name));
    const auto* property = element.GetProperty(std::string(name));
    const auto text = property ? property->ToString() : std::string(token->value);
    const auto* begin = text.data();
    const auto* end = begin + text.size();
    if (begin != end && *begin == '+') ++begin;
    float value = 0;
    const auto parsed = std::from_chars(begin, end, value);
    if (parsed.ec != std::errc{} || std::string_view(parsed.ptr, end - parsed.ptr) != "dp")
        throw std::invalid_argument("Design token is not a dp length: " + std::string(name));
    return value;
}

}
