#pragma once

#include <rmlui_visual/color_theme.hpp>
#include <rmlui_visual/contrast.hpp>

namespace Rml { class ElementDocument; }

namespace rmlui_visual {

inline constexpr char contrast_stylesheet[] = R"rcss(
body.contrast { --color-bg: var(--workbench-contrast-window); --color-surface: var(--workbench-contrast-window);
    --color-surface-rail: var(--workbench-contrast-window); --color-hover: var(--workbench-contrast-highlight);
    --color-border: var(--workbench-contrast-text); --color-border-strong: var(--workbench-contrast-text);
    --color-fg: var(--workbench-contrast-text); --color-fg-muted: var(--workbench-contrast-text);
    --color-accent: var(--workbench-contrast-highlight); }
body.contrast { color: var(--workbench-contrast-text); }
body.contrast .activity, body.contrast .toolbar,
body.contrast .workbench-view-header, body.contrast .workbench-collection,
body.contrast #tooltip, body.contrast #quick-pick, body.contrast #quick-pick-search {
    color: var(--workbench-contrast-text);
    background-color: var(--workbench-contrast-window);
    border-color: var(--workbench-contrast-text);
}
body.contrast .toolbar-divider, body.contrast scrollbarvertical sliderbar,
body.contrast scrollbarhorizontal sliderbar,
body.contrast .active-indicator, body.contrast .workbench-view-sash { background-color: var(--workbench-contrast-text); }
body.contrast #quick-pick-results scrollbarvertical sliderbar { background-color: var(--workbench-contrast-text); }
body.contrast .workbench-view-header.command-center button { border-color: var(--workbench-contrast-text);
    background-color: var(--workbench-contrast-window); }
body.contrast .workbench-view-header.command-center button:hover { background-color: var(--workbench-contrast-highlight); }
body.contrast button, body.contrast .activity button:focus,
body.contrast .workbench-collection .collection-row, body.contrast .workbench-collection .collection-status.error,
body.contrast #quick-pick .quick-pick-empty, body.contrast #quick-pick .quick-pick-reason {
    color: var(--workbench-contrast-text);
}
body.contrast button:hover, body.contrast button:active, body.contrast .activity button:hover,
body.contrast .workbench-collection .collection-row:hover,
body.contrast #quick-pick .quick-pick-row.available:hover {
    color: var(--workbench-contrast-highlight-text);
    background-color: var(--workbench-contrast-highlight);
}
body.contrast button.selected, body.contrast .activity button.selected,
body.contrast .workbench-collection .collection-row.selected,
body.contrast #quick-pick .quick-pick-row.selected, body.contrast #quick-pick-search selection {
    color: var(--workbench-contrast-highlight-text);
    background-color: var(--workbench-contrast-highlight);
    border-color: var(--workbench-contrast-highlight-text);
}
body.contrast .activity button.selected .active-indicator { background-color: var(--workbench-contrast-highlight-text); }
body.contrast button:disabled, body.contrast button:disabled:hover, body.contrast button:disabled:active,
body.contrast .activity button:disabled:hover, body.contrast .activity button:disabled:focus {
    opacity: 1; color: var(--workbench-contrast-disabled); background-color: transparent;
}
body.contrast .workbench-collection .collection-detail { opacity: 1; }
body.contrast #quick-pick-search:placeholder-shown,
body.contrast #quick-pick .quick-pick-row.unavailable { color: var(--workbench-contrast-disabled); }
body.contrast #quick-pick-search { caret-color: var(--workbench-contrast-text); }
body.contrast #quick-pick-search:focus { border-color: var(--workbench-contrast-text); }
body.contrast #quick-pick .quick-pick-category, body.contrast #quick-pick .available .quick-pick-match,
body.contrast #quick-pick .quick-pick-shortcut { color: var(--workbench-contrast-text); }
body.contrast #quick-pick .quick-pick-match { text-decoration: underline; }
body.contrast #quick-pick .quick-pick-shortcut {
    background-color: transparent; border-color: var(--workbench-contrast-text);
}
body.contrast #quick-pick .quick-pick-row.selected .quick-pick-shortcut,
body.contrast #quick-pick .quick-pick-row.available:hover .quick-pick-shortcut {
    border-color: var(--workbench-contrast-highlight-text);
}
body.contrast #quick-pick .quick-pick-row.selected span,
body.contrast #quick-pick .quick-pick-row.available:hover span,
body.contrast #quick-pick .quick-pick-row.selected .quick-pick-reason,
body.contrast #quick-pick .quick-pick-row.available:hover .quick-pick-reason {
    color: var(--workbench-contrast-highlight-text);
}
body.contrast #quick-pick .quick-pick-row.unavailable .quick-pick-category,
body.contrast #quick-pick .quick-pick-row.unavailable .quick-pick-shortcut,
body.contrast #quick-pick .quick-pick-row.unavailable .quick-pick-reason { color: var(--workbench-contrast-disabled); }
body.contrast #quick-pick .quick-pick-row.unavailable .quick-pick-shortcut { border-color: var(--workbench-contrast-disabled); }
body.contrast.keyboard-navigation button:focus, body.contrast .focus-ring,
body.contrast.keyboard-navigation button:focus .focus-ring,
body.contrast.keyboard-navigation .workbench-view-header button:focus,
body.contrast.keyboard-navigation .workbench-collection .collection-row:focus,
body.contrast.keyboard-navigation .workbench-collection .collection-status:focus {
    border-color: var(--workbench-contrast-text);
}
body.contrast.keyboard-navigation button.selected:focus .focus-ring,
body.contrast.keyboard-navigation button:hover:focus .focus-ring,
body.contrast.keyboard-navigation .workbench-view-header button.selected:focus,
body.contrast.keyboard-navigation .workbench-view-header button:hover:focus,
body.contrast.keyboard-navigation .workbench-collection .collection-row.selected:focus,
body.contrast.keyboard-navigation .workbench-collection .collection-row:hover:focus,
body.contrast .toolbar button.selected .focus-ring { border-color: var(--workbench-contrast-highlight-text); }
body.contrast .workbench-view-drop { background-color: transparent; border-color: var(--workbench-contrast-highlight); }
body.contrast .workbench-sash { background-color: transparent; }
body.contrast .workbench-sash.hovered, body.contrast .workbench-sash.active,
body.contrast .workbench-view-sash.hovered, body.contrast .workbench-view-sash.active {
    background-color: var(--workbench-contrast-highlight);
}
body.contrast .workbench-breadcrumbs, body.contrast .workbench-overlay,
body.contrast .workbench-action-bar {
    color: var(--workbench-contrast-text);
    background-color: var(--workbench-contrast-window);
    border-color: var(--workbench-contrast-text);
}
body.contrast .workbench-breadcrumbs button, body.contrast .workbench-breadcrumbs .breadcrumb-sep,
body.contrast .workbench-overlay button, body.contrast .workbench-action-bar button {
    color: var(--workbench-contrast-text);
}
body.contrast .workbench-overlay button { background-color: var(--workbench-contrast-window); border-color: var(--workbench-contrast-text); }
body.contrast .workbench-breadcrumbs button:hover, body.contrast .workbench-overlay button:hover,
body.contrast .workbench-overlay button.primary:hover, body.contrast .workbench-overlay button.overlay-close:hover {
    color: var(--workbench-contrast-highlight-text);
    background-color: var(--workbench-contrast-highlight);
    border-color: var(--workbench-contrast-highlight-text);
}
body.contrast .workbench-overlay, body.contrast #quick-pick { box-shadow: none; }
body.contrast .workbench-overlay button.primary,
body.contrast .workbench-action-bar button.selected {
    color: var(--workbench-contrast-highlight-text);
    background-color: var(--workbench-contrast-highlight);
    border-color: var(--workbench-contrast-highlight-text);
}
body.contrast .activity .activity-badge {
    border: var(--border-width) var(--workbench-contrast-text);
    background-color: var(--workbench-contrast-highlight);
    color: var(--workbench-contrast-highlight-text);
}
body.contrast .activity button.selected .activity-badge,
body.contrast .activity button:hover .activity-badge {
    border-color: var(--workbench-contrast-highlight-text);
}
body.contrast .workbench-view-header button.editor-tab { color: var(--workbench-contrast-text); border-right: 0; }
body.contrast .workbench-view-header button.view-close { color: var(--workbench-contrast-text); border-right-color: var(--workbench-contrast-text); }
body.contrast .workbench-view-header button.view-close.active-tab {
    color: var(--workbench-contrast-highlight-text);
    background-color: var(--workbench-contrast-highlight);
    border-top-color: var(--workbench-contrast-highlight-text);
}
body.contrast .workbench-view-header button.view-close.dirty { color: var(--workbench-contrast-highlight); }
body.contrast .workbench-view-header button.view-close.active-tab.dirty { color: var(--workbench-contrast-highlight-text); }
body.contrast .workbench-view-header button.view-close:hover {
    color: var(--workbench-contrast-highlight-text);
    background-color: var(--workbench-contrast-highlight);
}
body.contrast #quick-pick .quick-pick-row.category-start { border-top: var(--border-width) var(--workbench-contrast-text); }
)rcss";

// The body classes follow the theme type as VS Code's do: vs, vs-dark, hc-black or hc-light. The light type also
// sets light, and both high-contrast types set contrast.
void apply_theme_type(Rml::ElementDocument& document, ColorThemeType type);
// Sets the --workbench-contrast-* colors from a system palette, or removes them.
void apply_contrast(Rml::ElementDocument& document, const std::optional<ContrastColors>& colors);

}
