#include "design_tokens.hpp"

#include <RmlUi/Core/Element.h>

#include <cstddef>
#include <cstdlib>
#include <stdexcept>

namespace rmlui_visual {
namespace {

struct Token {
    const char* name;
    const char* value;
};

constexpr Token metric_tokens[] = {
    // Spacing: a 4dp grid with a 2dp half step for tight insets.
    {"--space-1", "2dp"},
    {"--space-2", "4dp"},
    {"--space-3", "8dp"},
    {"--space-4", "12dp"},
    {"--space-5", "16dp"},
    {"--space-6", "24dp"},

    // Insets the grid cannot express: editor tab padding, status item padding and margin, keybinding chip
    // padding and the gap after an icon.
    {"--space-tab", "10dp"},
    {"--space-status", "5dp"},
    {"--space-status-margin", "3dp"},
    {"--space-chip-y", "3dp"},
    {"--space-chip-x", "5dp"},
    {"--space-icon", "6dp"},

    // Control heights. A row holds one line of list or status content, a
    // control is a toolbar or action button, a header is a title bar, side bar
    // title, tab strip or panel title, an input is a text field, and the rail
    // is the activity bar. Each line token is its control minus the borders it
    // carries, so text centers without calc().
    {"--size-row", "22dp"},
    {"--line-row", "20dp"},
    {"--size-control", "22dp"},
    {"--line-control", "20dp"},
    {"--size-header", "35dp"},
    {"--size-input", "28dp"},
    {"--line-tab", "32dp"},
    {"--size-rail", "48dp"},
    {"--line-rail", "46dp"},

    // Icons step by 4dp: inline and toolbar, top rail, side rail.
    {"--size-icon-s", "16dp"},
    {"--size-icon-m", "20dp"},
    {"--size-icon-l", "24dp"},
    {"--size-badge", "16dp"},
    {"--size-badge-s", "12dp"},
    {"--line-badge", "14dp"},
    {"--line-badge-s", "10dp"},
    {"--size-check", "12dp"},
    {"--size-swatch", "8dp"},
    {"--size-scrollbar", "10dp"},
    {"--size-popup-max", "450dp"},
    {"--size-tab-min", "36dp"},
    {"--size-editor-tab", "120dp"},
    {"--size-tab-close", "28dp"},
    {"--size-menu-min", "160dp"},
    {"--size-menu-item", "24dp"},
    {"--line-menu-item", "22dp"},
    {"--size-menu-separator", "11dp"},
    {"--space-menu-separator", "5dp"},
    {"--line-quick-pick-separator", "29dp"},
    {"--line-detail", "22dp"},
    {"--size-quick-pick", "600dp"},
    {"--size-quick-pick-separator", "30dp"},
    {"--size-window-control", "46dp"},
    {"--size-icon-search", "14dp"},
    {"--size-icon-toast", "18dp"},
    {"--size-toolbar-separator", "16dp"},

    // Type: body is the default UI size. Glyph sizes apply to single-letter
    // fallbacks drawn in place of an icon.
    {"--font-micro", "9dp"},
    {"--font-caption", "11dp"},
    {"--font-small", "12dp"},
    {"--font-body", "13dp"},
    {"--font-icon", "16dp"},
    {"--font-glyph-m", "20dp"},
    {"--font-glyph-l", "28dp"},
    {"--line-tight", "16dp"},
    {"--line-body", "18dp"},

    // Shape and state.
    {"--border-width", "1dp"},
    {"--border-indicator", "2dp"},
    {"--radius-indicator", "1dp"},
    {"--radius-s", "2dp"},
    {"--radius", "4dp"},
    {"--radius-l", "6dp"},
    {"--radius-xl", "8dp"},
    {"--radius-xxl", "12dp"},
    {"--radius-row", "3dp"},
    {"--radius-hover", "5dp"},
    {"--radius-badge", "8dp"},
    {"--radius-badge-s", "6dp"},
    {"--opacity-disabled", "0.45"},
    {"--opacity-secondary", "0.82"},
};

// Color roles. Surfaces step from the content background to raised chrome;
// one accent marks selection, focus and progress.
constexpr Token dark_tokens[] = {
    {"--color-bg", "#1f1f1f"},
    {"--color-surface", "#252526"},
    {"--color-surface-rail", "#181818"},
    {"--color-hover", "#2a2d2e"},
    {"--color-border", "#2b2d30"},
    {"--color-border-strong", "#3c3f44"},
    {"--color-fg", "#e6e7e9"},
    {"--color-fg-muted", "#9da3ab"},
    {"--color-accent", "#72a4dc"},
    {"--color-accent-wash", "rgba(114,164,220,0.17)"},
    {"--color-accent-fill", "#005a9e"},
    {"--color-on-accent-fill", "#ffffff"},
    {"--color-on-badge", "#111214"},
    {"--color-warning", "#d29922"},
    {"--color-danger", "#f47067"},
    {"--color-scrollbar", "rgba(157,163,171,0.22)"},
    {"--color-scrollbar-active", "rgba(157,163,171,0.55)"},
};

constexpr Token light_tokens[] = {
    {"--color-bg", "#ffffff"},
    {"--color-surface", "#f3f3f3"},
    {"--color-surface-rail", "#f8f8f8"},
    {"--color-hover", "#e8eaed"},
    {"--color-border", "#e2e5e9"},
    {"--color-border-strong", "#c5cbd3"},
    {"--color-fg", "#1f2328"},
    {"--color-fg-muted", "#596069"},
    {"--color-accent", "#005a9e"},
    {"--color-accent-wash", "rgba(0,90,158,0.17)"},
    {"--color-on-badge", "#ffffff"},
    {"--color-warning", "#9a6700"},
    {"--color-danger", "#cf222e"},
    {"--color-scrollbar", "rgba(89,96,105,0.22)"},
    {"--color-scrollbar-active", "rgba(89,96,105,0.55)"},
};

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

}

const std::string& design_tokens_stylesheet() {
    static const std::string css = [] {
        std::string result = "\nbody {\n";
        append_tokens(result, metric_tokens);
        append_tokens(result, dark_tokens);
        result += "}\nbody.light {\n";
        append_tokens(result, light_tokens);
        result += "}\n";
        return result;
    }();
    return css;
}

void refresh_design_metrics(Rml::Element& body) {
    for (const auto& token : metric_tokens) {
        body.SetProperty(token.name, token.value);
        body.RemoveProperty(token.name);
    }
}

float design_metric(Rml::Element& element, std::string_view name) {
    const Token* token = nullptr;
    for (const auto& candidate : metric_tokens)
        if (name == candidate.name) token = &candidate;
    if (!token) throw std::invalid_argument("Unknown design token: " + std::string(name));
    const auto* property = element.GetProperty(std::string(name));
    if (!property) return std::strtof(token->value, nullptr);
    const auto text = property->ToString();
    char* end = nullptr;
    const float value = std::strtof(text.c_str(), &end);
    if (end == text.c_str() || std::string_view(end) != "dp")
        throw std::invalid_argument("Design token is not a dp length: " + std::string(name));
    return value;
}

}
