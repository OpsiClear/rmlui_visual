#pragma once

#include <rmlui_visual/color_theme.hpp>
#include <rmlui_visual/contrast.hpp>

namespace Rml { class ElementDocument; }

namespace rmlui_visual {

// The theme colors carry high contrast: a high-contrast theme, or a system palette mapped onto it, gives each part's
// color ID its high-contrast value, so these rules only add what VS Code's high-contrast themes draw beyond those IDs.
inline constexpr char contrast_stylesheet[] = R"rcss(
body.contrast { color: var(--vscode-foreground); }
/* The hovered, selected or checked item gets a contrastActiveBorder outline, drawn on the border it already has. */
body.contrast button:hover, body.contrast button.selected,
body.contrast .workbench-view-header button:hover, body.contrast .workbench-view-header button.selected,
body.contrast .workbench-collection .collection-row:hover, body.contrast .workbench-collection .collection-row.selected,
body.contrast #quick-pick .quick-pick-row.available:hover, body.contrast #quick-pick .quick-pick-row.selected {
    border-color: var(--vscode-contrastActiveBorder);
}
/* The active tab's close button closes the tab's outline. */
body.contrast .workbench-view-header button.view-close.active-tab {
    border-top-color: var(--vscode-contrastActiveBorder); border-right-color: var(--vscode-contrastActiveBorder);
    border-bottom-color: var(--vscode-contrastActiveBorder);
}
/* High contrast gives focus, hover, selection and checks one color, so keyboard focus draws at the indicator width. */
body.contrast.keyboard-navigation button:focus,
body.contrast.keyboard-navigation .workbench-collection .collection-status:focus {
    border-width: var(--border-indicator);
}
body.contrast button:disabled, body.contrast button:disabled:hover, body.contrast button:disabled:active {
    opacity: 1; color: var(--vscode-disabledForeground); background-color: transparent; border-color: transparent;
}
/* Activity items take a border for their outlines, and focus draws the indicator in contrastActiveBorder, or in
   activityBar.activeFocusBorder on the selected item. Light high contrast shows the selected item's indicator only
   while it has focus, as VS Code's hc-light does. */
body.contrast .activity button { border-width: var(--border-width); line-height: var(--line-rail); }
body.contrast .activity.top button { line-height: var(--line-control); }
body.contrast.keyboard-navigation .activity button:focus .active-indicator {
    background-color: var(--vscode-contrastActiveBorder);
}
body.contrast.keyboard-navigation .activity button.selected:focus .active-indicator {
    background-color: var(--vscode-activityBar-activeFocusBorder);
}
body.hc-light .activity button.selected .active-indicator { display: none; }
body.hc-light.keyboard-navigation .activity button:focus .active-indicator { display: block; }
body.contrast .activity .activity-badge { border-color: var(--vscode-contrastBorder); }
body.contrast .workbench-collection .collection-detail { opacity: 1; }
body.contrast #quick-pick .quick-pick-match { text-decoration: underline; }
body.contrast #quick-pick-search selection { color: var(--vscode-quickInput-background);
    background-color: var(--vscode-contrastActiveBorder); }
body.contrast .focus-ring, body.contrast.keyboard-navigation button:focus .focus-ring {
    border-color: var(--vscode-focusBorder);
}
body.contrast .workbench-view-drop { background-color: transparent; }
body.contrast .workbench-overlay, body.contrast #quick-pick, body.contrast #tooltip { box-shadow: none; filter: none; }
)rcss";

// The body classes follow the theme type as VS Code's do: vs, vs-dark, hc-black or hc-light. The light type also
// sets light, and both high-contrast types set contrast.
void apply_theme_type(Rml::ElementDocument& document, ColorThemeType type);
// Sets the --workbench-contrast-* colors from a system palette, or removes them.
void apply_contrast(Rml::ElementDocument& document, const std::optional<ContrastColors>& colors);

}
