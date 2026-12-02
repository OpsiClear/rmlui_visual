#include <rmlui_visual/design_tokens.hpp>

#include <RmlUi/Core/Element.h>

#include <charconv>
#include <cstddef>
#include <optional>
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
    // padding, the gap after an icon and a menu bar title's padding, 8dp less its border.
    {"--space-tab", "10dp"},
    {"--space-status", "5dp"},
    {"--space-status-margin", "3dp"},
    {"--space-chip-y", "3dp"},
    {"--space-chip-x", "5dp"},
    {"--space-icon", "6dp"},
    // A tree's indent per level, and the gap before a row's inline description, which is relative to its text.
    {"--space-indent", "8dp"},
    {"--space-description", "0.5em"},
    // A part title's label inset past the title row's own padding, and a part tab's inset inside its 1dp border,
    // which puts its text and underline 10dp from its edge.
    {"--space-title", "12dp"},
    {"--space-tab-inset", "9dp"},
    {"--space-menubar", "7dp"},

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
    {"--line-header", "33dp"},
    {"--size-input", "28dp"},
    {"--line-tab", "32dp"},
    {"--line-editor-tab", "33dp"},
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
    {"--size-menubar-more", "38dp"},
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
    // A list row's description, relative to the row's text.
    {"--font-description", "0.9em"},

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
    {"--opacity-description", "0.7"},
};

// VS Code's widget shadows, 0 0 12px at 14% black (lg: menus, hovers and notifications) and 0 0 20px at 15% black
// (xl: Quick Pick), as filter values. RmlUi masks a box-shadow's own box before blurring it, so a blurred shadow
// without spread draws nothing; drop-shadow blurs first, with a sigma of half the blur radius. RmlUi reads an rgba()
// alpha as 0 to 255, so the alphas are written in hex.
constexpr Token shadow_tokens[] = {
    {"--vscode-shadow-lg", "drop-shadow(#00000024 0dp 0dp 6dp)"},
    {"--vscode-shadow-xl", "drop-shadow(#00000026 0dp 0dp 10dp)"},
};

// Host stylesheets read these under every high-contrast theme. A system
// palette sets its own values on the body, which take precedence.
constexpr Token contrast_tokens[] = {
    {"--workbench-contrast-window", "editor.background"},
    {"--workbench-contrast-text", "foreground"},
    {"--workbench-contrast-highlight", "focusBorder"},
    {"--workbench-contrast-highlight-text", "editor.background"},
    {"--workbench-contrast-disabled", "disabledForeground"},
};

// The IDs an ID without a color shows instead, tried in order. A high-contrast type tries its own candidates first.
struct UnsetColor {
    const char* id;
    const char* shows[2];
    const char* high_contrast[2];
};

// VS Code defines no variable for an ID without a color, so a part's text inherits its container's color and a part
// without its own background or border shows what lies beneath it. Workbench parts float over the host's content, so
// these IDs name the color VS Code shows instead of taking #00000000.
constexpr UnsetColor unset_colors[] = {
    {"sideBar.foreground", {"foreground"}},
    {"sideBarTitle.foreground", {"sideBar.foreground"}},
    {"sideBarSectionHeader.foreground", {"sideBar.foreground"}},
    {"list.activeSelectionForeground", {"foreground"}},
    {"list.inactiveSelectionForeground", {"foreground"}},
    // A focused, selected row outlines in the list's selection outline (contrastActiveBorder), then its focus outline.
    {"list.focusAndSelectionOutline", {"contrastActiveBorder", "list.focusOutline"}},
    // A focused selected activity item falls back to the focus rule: focusBorder, or contrastActiveBorder under high
    // contrast.
    {"activityBar.activeFocusBorder", {"focusBorder"}, {"contrastActiveBorder"}},
    // Only menus read list.hoverForeground, which VS Code's menu items select with.
    {"list.hoverForeground", {"menu.foreground"}},
    {"quickInputList.focusForeground", {"quickInput.foreground"}},
    {"menu.border", {"editorWidget.border"}},
    // Without an outline the selected menu item shows its fill, which its border carries.
    {"menu.selectionBorder", {"list.hoverBackground"}},
    // VS Code draws a part border the theme leaves undefined in contrastBorder, in any theme type.
    {"activityBar.border", {"contrastBorder", "activityBar.background"}},
    {"sideBar.border", {"contrastBorder"}},
    {"statusBar.border", {"contrastBorder"}},
    {"activityWarningBadge.background", {"activityBarBadge.background"}},
    {"statusBar.background", {"editor.background"}},
    {"editorGroupHeader.tabsBackground", {"editor.background"}},
    // Under high contrast VS Code draws the line below the tabs in tab.border, or contrastBorder without it.
    {"editorGroupHeader.tabsBorder", {}, {"tab.border", "contrastBorder"}},
    {"tab.hoverBackground", {"tab.inactiveBackground"}},
    {"tab.hoverForeground", {"tab.inactiveForeground"}},
    // The line below the tabs runs under the active tab unless tab.activeBorder covers it.
    {"tab.activeBorder", {"editorGroupHeader.tabsBorder", "tab.activeBackground"}},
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

}

std::string design_tokens_stylesheet(const ResolvedColors& colors, ColorThemeType type, bool layers) {
    const bool high_contrast = type == ColorThemeType::HighContrastDark || type == ColorThemeType::HighContrastLight;
    std::string css = "\nbody {\n";
    append_tokens(css, metric_tokens);
    if (layers) append_tokens(css, shadow_tokens);
    else
        for (const auto& token : shadow_tokens) css += "    " + std::string(token.name) + ": none;\n";
    for (const auto& id : vscode_color_registry().ids()) {
        const auto found = colors.find(id);
        std::string value = "#00000000";
        if (found != colors.end()) value = css_color(found->second);
        else if (const char* shown = shown_color(id, colors, high_contrast))
            value = "var(" + color_variable(shown) + ")";
        css += "    " + color_variable(id) + ": " + value + ";\n";
    }
    if (high_contrast) append_color_references(css, contrast_tokens);
    // VS Code's window controls: a 10 % white hover fill, 10 % black in light themes, and a red close button.
    const bool light = type == ColorThemeType::Light || type == ColorThemeType::HighContrastLight;
    const double shade = light ? 0 : 255;
    css += "    --window-control-hover: " + css_color({shade, shade, shade, 0.1}) + ";\n";
    css += "    --window-close-hover: " + css_color({232, 17, 35, 0.9}) + ";\n";
    css += "}\n";
    return css;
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
