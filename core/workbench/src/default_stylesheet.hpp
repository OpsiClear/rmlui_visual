#pragma once

namespace rmlui_visual {

// These sheets read colors only from the theme sheet's --vscode-<id> variables,
// each part the ID VS Code uses for its counterpart, and sizes only from the
// metric tokens in design_tokens.cpp. Register a color ID or add a token
// instead of writing a literal, and scope high-contrast rules by hc-black,
// hc-light or contrast instead of .light rules.
inline constexpr char icon_stylesheet[] = R"rcss(
/* Material Symbols icons from "$(name)" tokens. The line height equals the icon size. */
.icon { display: inline-block; vertical-align: middle; font-family: "Material Symbols"; font-size: var(--size-icon-s); line-height: var(--size-icon-s);
    width: var(--size-icon-s); height: var(--size-icon-s); text-align: center; font-weight: normal; }
/* A control whose glyph is one icon centers the icon box, so the result never depends on the text font's metrics. */
body button.has-icon { display: flex; align-items: center; justify-content: center; }
.activity .icon { font-size: var(--size-icon-l); line-height: var(--size-icon-l); width: var(--size-icon-l); height: var(--size-icon-l); }
/* RmlUi focuses the hit element. The glyph is part of the button, not a separate focus target. */
button .icon { pointer-events: none; }
)rcss";

inline constexpr char view_header_stylesheet[] = R"rcss(
.toolbar.compact-toolbar { flex-wrap: nowrap; align-items: center; overflow: hidden; }
.toolbar.compact-toolbar .toolbar-group { flex-wrap: nowrap; flex-shrink: 0; padding: 0; min-width: 0; }
.toolbar.compact-toolbar .toolbar-divider, .toolbar.compact-toolbar .overflowed { display: none; }
.toolbar .toolbar-mode, .toolbar .toolbar-section-mark { display: none; pointer-events: none; }
.toolbar.compact-toolbar .toolbar-group.group-start { position: relative; padding-left: var(--space-3); }
.toolbar.compact-toolbar .group-start .toolbar-section-mark { display: block; position: absolute;
    top: 0; bottom: 0; left: var(--space-1); margin: auto 0; width: var(--border-indicator);
    height: var(--size-toolbar-separator); background-color: var(--vscode-commandCenter-border); }
.toolbar.compact-toolbar .toolbar-mode { box-sizing: border-box; min-width: 0; padding-left: var(--space-3);
    height: var(--size-input); line-height: var(--size-input); font-size: var(--font-body);
    color: var(--vscode-icon-foreground); overflow: hidden; white-space: nowrap; text-overflow: ellipsis; }
.toolbar.compact-toolbar button { margin-bottom: 0; }
.toolbar.compact-toolbar .toolbar-title { display: block; box-sizing: border-box; flex-shrink: 0;
    white-space: nowrap; overflow: hidden; text-overflow: ellipsis; padding-right: var(--space-3); pointer-events: auto; }
.toolbar.compact-toolbar .toolbar-more { font-size: var(--font-icon); text-align: center; }
.toolbar button { color: var(--vscode-icon-foreground); background-color: transparent; border-radius: var(--radius); }
.toolbar button .focus-ring { border-radius: var(--radius); }
.toolbar button.checked { color: var(--vscode-foreground); }
.toolbar button:hover { background-color: var(--vscode-toolbar-hoverBackground);
    border-color: var(--vscode-toolbar-hoverBackground); color: var(--vscode-foreground); }
/* Keep the shared selection mask behind the glyph and the keyboard focus ring. */
.toolbar button.selected { z-index: 0; background-color: transparent;
    border-color: transparent; color: var(--vscode-button-foreground); }
.toolbar .toolbar-selection { display: none; position: absolute; z-index: -1; left: 0; top: 0;
    width: 100%; height: 100%; color: var(--vscode-button-background); pointer-events: none; }
.toolbar button.selected .toolbar-selection { display: block; }
.toolbar button:active .toolbar-selection, .toolbar button:disabled .toolbar-selection,
body.contrast .toolbar .toolbar-selection { display: none; }
.toolbar button:active { background-color: var(--vscode-toolbar-activeBackground);
    border-color: var(--vscode-toolbar-activeBackground); color: var(--vscode-foreground); }
.toolbar button:disabled { opacity: var(--opacity-disabled); color: var(--vscode-icon-foreground);
    background-color: transparent; border-color: transparent; }
.keyboard-navigation .toolbar button:focus { border-color: var(--vscode-focusBorder); }
body.contrast .toolbar button { color: var(--workbench-contrast-text); }
body.contrast .toolbar button:hover, body.contrast .toolbar button.selected, body.contrast .toolbar button:active {
    background-color: var(--workbench-contrast-highlight); color: var(--workbench-contrast-highlight-text); }
body.contrast .toolbar button:disabled { background-color: transparent; color: var(--workbench-contrast-disabled); }
/* The widened focus edge must contrast with the fill under it, not just with the window. */
body.contrast.keyboard-navigation .toolbar button:focus { border-color: var(--workbench-contrast-text); }
body.contrast.keyboard-navigation .toolbar button.selected:focus,
body.contrast.keyboard-navigation .toolbar button:hover:focus,
body.contrast.keyboard-navigation .toolbar button:active:focus { border-color: var(--workbench-contrast-highlight-text); }
body.contrast.keyboard-navigation .toolbar button:focus .focus-ring { display: none; }
.toolbar .toolbar-unchecked-icon { display: flex; align-items: center; justify-content: center; position: absolute;
    left: 0; top: 0; right: 0; bottom: 0; pointer-events: none; }
.toolbar .toolbar-toggle-check { position: absolute; right: 0; bottom: 0; pointer-events: none; }
.toolbar button.toolbar-toggle .toolbar-toggle-check .icon { width: var(--size-check); height: var(--size-check);
    font-size: var(--size-check); line-height: var(--size-check); }
.toolbar button.toolbar-toggle .toolbar-checked-icon, .toolbar button.toolbar-toggle.checked .toolbar-unchecked-icon,
.toolbar button.toolbar-toggle .toolbar-toggle-check { display: none; }
.toolbar button.toolbar-toggle.checked .toolbar-checked-icon { display: inline-block; }
.toolbar button.toolbar-toggle.checked .toolbar-toggle-check { display: flex; }
.workbench-view-header { position: absolute; box-sizing: border-box; padding: 0; overflow-y: auto; font-size: var(--font-body);
    background-color: var(--vscode-sideBar-background); pointer-events: auto; }
.workbench-view-header.editor-tabs { background-color: var(--vscode-editorGroupHeader-tabsBackground); }
.workbench-editor-shade { position: absolute; background-color: var(--vscode-editor-background);
    opacity: var(--opacity-disabled); pointer-events: none; focus: none; }
.workbench-view-header.editor-tabs.dimmed button { opacity: var(--opacity-description); }
.workbench-view-header.editor-tabs.dimmed button:focus, .workbench-view-header.editor-tabs.dimmed button:hover,
body.contrast .workbench-view-header.editor-tabs.dimmed button { opacity: 1; }
.workbench-view-header .view-header-row { display: flex; flex-wrap: wrap; align-items: center; }
/* A narrow strip can show only its overflow control, which is shorter than a tab. */
.workbench-view-header.tab-strip .view-header-row { min-height: var(--size-view-header); }
.workbench-view-header.compact .view-header-row { flex-wrap: nowrap; overflow: hidden; }
.workbench-view-header.compact .overflowed { display: none; }
.workbench-view-header.compact .view-menu { text-align: center; }
.workbench-view-header .view-header-spacer { display: none; }
.workbench-view-header.compact .view-header-spacer { display: block; flex: 1; min-width: 0; pointer-events: none; }
.workbench-view-header button { display: block; width: auto; height: var(--size-view-header); max-width: 100%;
    box-sizing: border-box; flex-shrink: 0; line-height: var(--line-view-header); padding: 0 var(--space-3);
    font-size: var(--font-body); text-align: left; white-space: nowrap; overflow: hidden; text-overflow: ellipsis;
    color: var(--vscode-sideBarTitle-foreground); border: var(--border-width) transparent; border-radius: 0;
    cursor: pointer; pointer-events: auto; tab-index: auto; }
.workbench-view-header button:hover { background-color: var(--vscode-toolbar-hoverBackground); }
.workbench-view-header.editor-tabs button.view-menu { align-self: stretch; height: auto; margin: 0;
    line-height: var(--line-view-header); border-radius: 0; }
.workbench-view-header button.view-command, .workbench-view-header button.view-menu,
.workbench-view-header button.view-order { height: var(--size-control);
    line-height: var(--line-control); border-radius: var(--radius);
    color: var(--vscode-icon-foreground); background-color: transparent; }
.workbench-view-header button.view-command.has-icon, .workbench-view-header button.view-menu.has-icon,
.workbench-view-header button.view-order.has-icon { width: var(--size-control); padding: 0; }
.workbench-view-header .editor-actions { display: flex; align-items: center; align-self: stretch; flex-shrink: 0;
    box-sizing: border-box; padding: 0 var(--space-3) 0 0; }
.workbench-view-header .editor-actions button.view-command { max-width: none; margin: 0 0 0 var(--space-2); }
/* Titles and tabs share one line with the part's actions. A title is mounted in upper case, because RmlUi's
   text-transform maps ASCII letters only. */
.workbench-view-header.part-title .view-header-row { flex-wrap: nowrap; overflow: hidden; height: var(--size-view-header);
    padding: 0 var(--space-3); box-sizing: border-box; }
.workbench-view-header.part-title .overflowed { display: none; }
.workbench-view-header.part-title .view-header-spacer { display: block; flex: 1; min-width: 0; pointer-events: none; }
.workbench-view-header.part-title button.view-command, .workbench-view-header.part-title button.view-menu {
    margin: 0 0 0 var(--space-2); }
.workbench-view-header.panel { background-color: var(--vscode-panel-background); }
.workbench-view-header .view-title { display: block; flex-shrink: 1; min-width: 0; box-sizing: border-box;
    height: var(--size-view-header); line-height: var(--size-view-header); padding-left: var(--space-2);
    font-size: var(--font-caption); font-weight: normal; white-space: nowrap;
    overflow: hidden; text-overflow: ellipsis; color: var(--vscode-sideBarTitle-foreground); focus: none;
    pointer-events: none; }
/* A pane or editor selects only its label. The adjacent close action has its own hover and keyboard focus. */
.workbench-view-header button.view-tab, .workbench-view-header button.view-close {
    display: flex; align-items: center; position: relative; }
.workbench-view-header .view-header-row button.view-tab, .workbench-view-header .view-header-row button.view-close {
    height: var(--size-view-header); margin: 0; padding: 0 var(--space-3); line-height: var(--line-view-header);
    font-size: var(--font-body); font-weight: normal; text-transform: none;
    border: var(--border-width) transparent; border-radius: 0; background-color: transparent;
    color: var(--vscode-descriptionForeground); }
.workbench-view-header .view-header-row button.view-close {
    width: var(--size-tab-close); padding: 0; justify-content: center; }
.workbench-view-header button.view-tab.selected { color: var(--vscode-foreground); background-color: transparent; }
.workbench-view-header:not(.panel) button.view-tab.container-hint { color: var(--vscode-descriptionForeground); }
.workbench-view-header button.view-tab:not(.selected):hover, .workbench-view-header button.view-close:hover {
    color: var(--vscode-foreground); background-color: var(--vscode-toolbar-hoverBackground); }
.workbench-view-header button.view-tab.container-hint:hover,
.keyboard-navigation .workbench-view-header button.view-tab:focus,
.keyboard-navigation .workbench-view-header button.view-close:focus { color: var(--vscode-foreground); }
.workbench-view-header .tab-indicator { display: none; position: absolute; bottom: 0;
    left: var(--space-tab-inset); right: var(--space-tab-inset); height: var(--border-indicator);
    background-color: var(--vscode-panelTitle-activeBorder); pointer-events: none; }
.workbench-view-header button.view-tab.selected .tab-indicator { display: block; }
.workbench-view-header button.view-tab.selected.container-hint .tab-indicator { display: none; }
.workbench-view-header .tab-title { display: block; flex: 0 1 auto; min-width: 0; white-space: nowrap;
    overflow: hidden; text-overflow: ellipsis; pointer-events: none; }
.workbench-view-header .tab-pin, .workbench-view-header .tab-modified {
    display: none; flex-shrink: 0; pointer-events: none; }
.workbench-view-header button.editor-tab.pinned { padding: 0 var(--space-2); }
.workbench-view-header button.editor-tab.pinned.has-icon { padding: 0; }
.workbench-view-header button.pinned .tab-pin { display: flex; margin-right: var(--space-2); }
.workbench-view-header button.editor-tab.preview .tab-title { font-style: italic; }
.workbench-view-header button.editor-tab.marked {
    background-color: var(--vscode-list-inactiveSelectionBackground); color: var(--vscode-list-inactiveSelectionForeground);
    border-bottom-color: var(--vscode-contrastActiveBorder); }
.workbench-view-header button.dirty .tab-modified { display: block; margin-left: var(--space-1); }
.workbench-view-header button.view-tab .icon, .workbench-view-header button.view-close .icon {
    flex-shrink: 0; pointer-events: none; }
)rcss"
                                                 R"rcss(
.workbench-view-header .tab-group-anchor { display: none; position: relative; flex: 0 0 0; width: 0;
    height: var(--size-toolbar-separator); pointer-events: none; focus: none; }
.workbench-view-header.panel .mixed-tabs .tab-group-anchor { display: block; }
/* RmlUi snaps border widths to device pixels, independently of the tab's fractional offset. */
.workbench-view-header .tab-group-divider { display: block; position: absolute; left: 0; top: 0;
    width: 0; height: 100%; border-left: var(--border-width) var(--vscode-tab-border);
    pointer-events: none; focus: none; }
/* A section header's band blends over the header's own sideBar.background, as VS Code's pane header does over the side
   bar. Its top line spans the whole header, order buttons included, except above the first section. */
.workbench-view-header.stack-header .view-header-row { box-sizing: border-box; height: var(--size-divided-row);
    border-top: var(--border-width) var(--vscode-sideBarSectionHeader-border);
    background-color: var(--vscode-sideBarSectionHeader-background); }
.workbench-view-header.stack-header.first-section .view-header-row { border-top-width: 0; }
.workbench-view-header button.stack-section { display: flex; align-items: center; align-self: stretch; height: auto;
    line-height: var(--line-row); padding: 0; border-width: 0; font-size: var(--font-caption); font-weight: bold;
    color: var(--vscode-sideBarSectionHeader-foreground); }
.workbench-view-header button.stack-section .icon { margin: 0 var(--space-1); }
.workbench-view-header button.stack-section .section-title { white-space: nowrap; overflow: hidden;
    text-overflow: ellipsis; pointer-events: none; }
.workbench-view-header button.stack-section:hover { background-color: transparent; }
/* A section's order actions show while the pointer is over its header or one of its buttons has focus. */
.workbench-view-header.stack-header button.view-order { align-self: stretch; height: auto; margin: 0 var(--space-2) 0 0;
    opacity: 0; }
.workbench-view-header.stack-header:hover button.view-order, .workbench-view-header button.view-order:focus,
.workbench-view-header button.stack-section:focus ~ button.view-order { opacity: 1; }
.workbench-view-header button.view-command:hover, .workbench-view-header button.view-menu:hover,
.workbench-view-header button.view-order:hover, .workbench-view-header button.view-toggle.checked {
    background-color: var(--vscode-toolbar-hoverBackground); }
.workbench-view-header button.view-toggle.checked:hover, .workbench-view-header button.view-toggle:active {
    background-color: var(--vscode-toolbar-activeBackground); }
.workbench-view-header button.view-toggle .icon { opacity: var(--opacity-secondary); }
.workbench-view-header button.view-toggle.checked .icon, .workbench-view-header button.view-toggle:hover .icon,
.workbench-view-header button.view-toggle:focus .icon, .workbench-view-header button.view-toggle:disabled .icon,
body.contrast .workbench-view-header button.view-toggle .icon { opacity: 1; }
.workbench-view-header button:disabled { opacity: var(--opacity-disabled); cursor: unavailable; }
.workbench-view-header .view-header-row button.view-tab:disabled {
    opacity: 1; color: var(--workbench-contrast-muted); background-color: transparent; }
.workbench-view-header scrollbarvertical, .activity-views scrollbarvertical,
.workbench-collection scrollbarvertical { width: var(--size-scrollbar); pointer-events: auto; }
.activity-views scrollbarhorizontal { height: var(--size-scrollbar); pointer-events: auto; }
.workbench-view-header scrollbarvertical sliderbar, .activity-views scrollbarvertical sliderbar,
.workbench-collection scrollbarvertical sliderbar { width: var(--size-scrollbar); min-height: var(--space-5); }
.activity-views scrollbarhorizontal sliderbar { height: var(--size-scrollbar); min-width: var(--space-5); }
.workbench-view-header sliderbar, .activity-views sliderbar, .workbench-collection sliderbar {
    background-color: var(--vscode-scrollbarSlider-background); pointer-events: auto; }
.workbench-view-header sliderbar:hover, .activity-views sliderbar:hover, .workbench-collection sliderbar:hover {
    background-color: var(--vscode-scrollbarSlider-hoverBackground); }
.workbench-view-header sliderbar:active, .activity-views sliderbar:active, .workbench-collection sliderbar:active {
    background-color: var(--vscode-scrollbarSlider-activeBackground); }
#tooltip { z-index: 10; }
.keyboard-navigation .workbench-view-header .view-header-row button:focus { border-color: var(--vscode-focusBorder); }
.keyboard-navigation .workbench-view-header button.stack-section:focus { border-width: var(--border-width);
    border-color: var(--vscode-focusBorder); }
.workbench-view-drop { position: absolute; box-sizing: border-box; pointer-events: none; z-index: 2;
    border: var(--border-indicator) var(--vscode-focusBorder);
    background-color: var(--vscode-list-activeSelectionBackground); }
.workbench-view-sash, .workbench-sash { position: absolute; pointer-events: none; z-index: 3; }
/* A view sash is invisible at rest, as VS Code's are: the section headers carry the separator. */
.workbench-view-sash { background-color: transparent; }
.workbench-sash { background-color: var(--vscode-sideBar-border); }
.workbench-sash.hovered, .workbench-sash.active,
.workbench-view-sash.hovered, .workbench-view-sash.active { background-color: var(--vscode-sash-hoverBorder); }
/* Breadcrumbs are one row-high line, as VS Code's are: items shrink, their labels end in an ellipsis, and 16 px
   chevrons separate them. */
.workbench-breadcrumbs { position: absolute; box-sizing: border-box; display: flex; flex-wrap: nowrap;
    align-items: center; height: var(--size-divided-row); overflow: hidden; clip: always; padding: 0 var(--space-2);
    background-color: var(--vscode-breadcrumb-background);
    border-bottom: var(--border-width) var(--vscode-editorGroupHeader-tabsBorder); pointer-events: auto; }
.workbench-breadcrumbs button { display: block; flex: 0 1 auto; min-width: var(--size-pointer-target); width: auto;
    height: 100%; line-height: var(--line-menu-item); margin: 0; padding: 0 var(--space-1); font-size: var(--font-body);
    white-space: nowrap; overflow: hidden; text-overflow: ellipsis; text-align: left;
    color: var(--vscode-breadcrumb-foreground); border: var(--border-width) transparent;
    border-radius: var(--radius); cursor: pointer; pointer-events: auto; tab-index: auto; }
.workbench-breadcrumbs button:hover { color: var(--vscode-breadcrumb-focusForeground);
    background-color: var(--vscode-toolbar-hoverBackground); }
.workbench-breadcrumbs .breadcrumb-sep { display: block; flex: 0 0 var(--size-icon-s); height: var(--size-icon-s);
    color: var(--vscode-breadcrumb-foreground); pointer-events: none; }
.workbench-breadcrumbs .breadcrumb-sep .icon { display: block; }
.workbench-overlay { position: absolute; box-sizing: border-box; z-index: 4; padding: var(--space-3) var(--space-4);
    max-width: var(--size-popup-max); overflow-y: auto; background-color: var(--vscode-notifications-background);
    color: var(--vscode-notifications-foreground); border: var(--border-width) var(--vscode-notificationToast-border);
    border-radius: var(--radius); pointer-events: auto; filter: var(--vscode-shadow-lg); }
.workbench-overlay .overlay-head { display: flex; align-items: center; margin-bottom: var(--space-2); }
/* The severity icon is a larger glyph in an icon-wide slot, as in VS Code's notifications. */
.workbench-overlay .overlay-head > .icon { flex: 0 0 var(--size-icon-s); width: var(--size-icon-s);
    height: var(--size-row); margin: 0 var(--space-2); font-size: var(--size-icon-toast); line-height: var(--size-row);
    color: var(--vscode-notificationsInfoIcon-foreground); }
.workbench-overlay.warning .overlay-head > .icon { color: var(--vscode-notificationsWarningIcon-foreground); }
.workbench-overlay.error .overlay-head > .icon { color: var(--vscode-notificationsErrorIcon-foreground); }
.workbench-overlay .overlay-title { flex: 1 1 auto; min-width: 0; word-break: break-word; font-size: var(--font-body); font-weight: bold; }
.workbench-overlay .overlay-message { font-size: var(--font-small); line-height: var(--line-tight); margin-bottom: var(--space-3); word-break: break-word; }
.workbench-overlay .overlay-actions { display: flex; flex-wrap: wrap; }
.workbench-overlay button { width: auto; height: var(--size-row); line-height: var(--line-row); padding: 0 var(--space-3);
    margin-right: var(--space-2); font-size: var(--font-small);
    border: var(--border-width) var(--vscode-button-secondaryBorder);
    border-radius: var(--radius); background-color: var(--vscode-button-secondaryBackground);
    color: var(--vscode-button-secondaryForeground); cursor: pointer; pointer-events: auto; tab-index: auto; }
.workbench-overlay button:hover { background-color: var(--vscode-button-secondaryHoverBackground); }
.workbench-overlay button.primary { background-color: var(--vscode-button-background);
    border-color: var(--vscode-button-border); color: var(--vscode-button-foreground); }
.workbench-overlay button.primary:hover { background-color: var(--vscode-button-hoverBackground); }
.workbench-overlay button.overlay-close { width: var(--size-row); margin-right: 0; padding: 0;
    border-color: transparent; background-color: transparent; color: var(--vscode-icon-foreground); }
.workbench-overlay button.overlay-close:hover { background-color: var(--vscode-toolbar-hoverBackground); }
.workbench-action-bar { position: absolute; box-sizing: border-box; display: flex; flex-wrap: nowrap;
    align-items: center; overflow: hidden; clip: always; pointer-events: auto; }
.workbench-action-bar.floating { z-index: 3; width: auto; height: auto; padding: var(--space-1) var(--space-2);
    background-color: var(--vscode-editorWidget-background);
    border: var(--border-width) var(--vscode-editorWidget-border);
    border-radius: var(--radius-xl); filter: var(--vscode-shadow-lg); }
.workbench-action-bar button { width: auto; min-width: var(--size-pointer-target); height: var(--size-row); flex-shrink: 0;
    line-height: var(--line-row); padding: 0 var(--space-2);
    margin: 0 var(--space-1) 0 0; font-size: var(--font-body); color: var(--vscode-icon-foreground);
    border: var(--border-width) transparent; border-radius: var(--radius); cursor: pointer; pointer-events: auto;
    tab-index: auto; }
.workbench-breadcrumbs.editor-header, .workbench-action-bar.editor-header {
    padding: 0; border-bottom-width: 0; background-color: var(--vscode-breadcrumb-background); }
.workbench-breadcrumbs.editor-header button, .workbench-action-bar.editor-header button {
    min-height: var(--size-pointer-target); height: var(--size-row); max-height: 100%; line-height: var(--size-row); }
.workbench-action-bar.align-end { justify-content: flex-end; }
.workbench-action-bar.floating button:last-child, .workbench-action-bar.editor-header button:last-child { margin-right: 0; }
.workbench-action-bar button.has-icon-label { display: flex; align-items: center; padding: 0 var(--space-2); }
.workbench-action-bar button.has-icon-label .action-label { margin-left: var(--space-1); white-space: nowrap; pointer-events: none; }
.workbench-action-bar button.overflowed, .workbench-action-bar button.has-icon-label.overflowed { display: none; }
.workbench-action-bar button:hover { background-color: var(--vscode-toolbar-hoverBackground);
    color: var(--vscode-foreground); }
.workbench-action-bar button.selected, .workbench-action-bar button.checked { background-color: var(--vscode-actionBar-toggledBackground);
    border-color: var(--vscode-contrastActiveBorder); color: var(--vscode-foreground);
    border-bottom-color: var(--vscode-foreground); }
body.contrast .workbench-action-bar button.selected, body.contrast .workbench-action-bar button.checked {
    border-bottom-color: var(--vscode-contrastActiveBorder); }
.workbench-action-bar button:disabled { opacity: var(--opacity-disabled); background-color: transparent;
    color: var(--vscode-icon-foreground); cursor: unavailable; }
.keyboard-navigation .workbench-action-bar button:focus { border-color: var(--vscode-focusBorder); }
)rcss";

inline constexpr char collection_stylesheet[] = R"rcss(
/* A list has no border. It paints the background of the part it sits in, as VS Code's parts do beneath their lists:
   the side bar's, the panel's or the editor's. */
.workbench-collection { position: absolute; box-sizing: border-box; overflow-x: hidden; overflow-y: auto; clip: always;
    color: var(--vscode-foreground);
    --collection-background: var(--vscode-sideBar-background);
    background-color: var(--collection-background); pointer-events: auto; }
.workbench-collection.panel { --collection-background: var(--vscode-panel-background); background-color: var(--collection-background); }
.workbench-collection.editor { --collection-background: var(--vscode-editor-background); background-color: var(--collection-background); }
.workbench-collection .collection-content { display: block; position: relative; pointer-events: none; }
/* The default row is exactly --size-row: one row line plus its borders. */
.workbench-collection .collection-row { position: absolute; left: 0; width: 100%; box-sizing: border-box; pointer-events: auto;
    margin: 0; padding: 0 var(--space-3); line-height: var(--line-row); font-size: var(--font-body); text-align: left;
    white-space: nowrap; overflow: hidden; border: var(--border-width) transparent; color: var(--vscode-foreground); }
/* A state fills the whole row: its border takes the fill's color. A list selects with the active colors only while it
   has focus. Its focused row fills with list.focusBackground over any hover unless it is selected, and outlines in
   list.focusOutline, or list.focusAndSelectionOutline when selected, as VS Code's lists do. */
.workbench-collection .collection-row:hover { background-color: var(--vscode-list-hoverBackground);
    border-color: var(--vscode-list-hoverBackground); }
.workbench-collection.focused .collection-row:focus { background-color: var(--vscode-list-focusBackground); }
.workbench-collection .collection-row.selected { background-color: var(--vscode-list-inactiveSelectionBackground);
    border-color: var(--vscode-list-inactiveSelectionBackground); color: var(--vscode-list-inactiveSelectionForeground); }
body:not(.contrast) .workbench-collection.tree:not(.focused) .collection-row.selected {
    decorator: rv-rounded-box(var(--vscode-list-inactiveSelectionBackground) transparent surface) border-box; }
.workbench-collection.focused .collection-row.selected {
    background-color: var(--vscode-list-activeSelectionBackground);
    border-color: var(--vscode-list-activeSelectionBackground); color: var(--vscode-list-activeSelectionForeground); }
.workbench-collection.focused .collection-row:focus { border-color: var(--vscode-list-focusOutline); }
.workbench-collection.focused .collection-row.selected:focus {
    border-color: var(--vscode-list-focusAndSelectionOutline); }
/* A tree's indent and twisty, an icon slot, the label with its description, then a badge at the end. */
.workbench-collection .collection-line { display: flex; align-items: center; width: 100%; height: 100%; pointer-events: none; }
.workbench-collection .collection-indent { display: block; flex: 0 1 var(--space-indent); }
/* Borrow the leading inset for the disclosure. Let it cover the row's own focus border, not the next row. */
.workbench-collection.tree .collection-row { padding-left: 0; overflow: visible; }
.workbench-collection .collection-disclosure { display: flex; align-items: center; justify-content: center;
    flex: 0 0 var(--size-pointer-target); height: var(--size-pointer-target); cursor: pointer; pointer-events: auto; }
.workbench-collection .collection-disclosure .icon, .workbench-collection .collection-icon .icon { display: block; }
.workbench-collection .collection-icon { display: flex; align-items: center; justify-content: center;
    flex: 0 0 var(--size-icon-s); height: var(--size-icon-s); margin-right: var(--space-icon); }
.workbench-collection .collection-swatch { display: block; width: var(--size-swatch); height: var(--size-swatch);
    border-radius: var(--radius-s); }
/* The label takes only the width the badge leaves, so a long name cannot squeeze a short count. */
.workbench-collection .collection-label { display: flex; align-items: center; flex: 1 1 0; min-width: var(--size-icon-s); }
.workbench-collection .collection-title, .workbench-collection .collection-detail { display: block; min-width: 0;
    white-space: nowrap; overflow: hidden; text-overflow: ellipsis; pointer-events: none; }
/* RmlUi measures a percentage max-width as zero here, so let the title shrink instead. */
.workbench-collection .collection-title { flex: 0 1 auto; padding-right: 0.05em; margin-right: -0.05em; }
.workbench-collection.tree .collection-row.selected .collection-title { font-weight: bold; }
/* The description shrinks first, as VS Code's label description gives way to the name. */
.workbench-collection .collection-detail { flex: 0 1000 auto; margin-left: var(--space-description);
    font-size: var(--font-description); opacity: var(--opacity-description); }
/* Flex layout can leave a box a fraction narrower than its text, and RmlUi then drops whole letters for an ellipsis.
   Let the text run slightly into padding that a negative margin takes back, so the row keeps its spacing. The title's
   smaller slack covers its share of a shrinking description. */
.workbench-collection .collection-detail, .workbench-collection .collection-badge span {
    padding-right: 0.2em; margin-right: -0.2em; }
.workbench-collection .collection-detail.detail-hidden { display: none; }
/* A block label gives each line the full width remaining after the fixed slots, even for unbroken text. */
.workbench-collection .collection-row.multiline { line-height: var(--line-body); }
.workbench-collection .multiline .collection-label { display: block; }
.workbench-collection .multiline .collection-title, .workbench-collection .multiline .collection-detail {
    margin: 0; padding: 0; }
.workbench-collection .collection-row.wrapped { height: auto; min-height: var(--size-row);
    padding-top: var(--space-1); padding-bottom: var(--space-1); }
.workbench-collection .wrapped .collection-line { height: auto; }
/* Text that wraps grows downward. The disclosure and the icon stay beside its first line. The disclosure's glyph is as
   large as its target elsewhere, so that it takes the pointer beyond a short line. */
.workbench-collection .wrapped .collection-disclosure, .workbench-collection .wrapped .collection-icon {
    align-self: flex-start; height: var(--line-body); }
.workbench-collection .wrapped .collection-disclosure .icon { width: var(--size-pointer-target);
    height: var(--size-pointer-target); line-height: var(--size-pointer-target); pointer-events: auto; }
.workbench-collection .wrapped .collection-title, .workbench-collection .wrapped .collection-detail {
    white-space: normal; word-break: break-word; overflow: visible; text-overflow: clip; }
/* A row that starts a new part of the list has a line above it, in the middle of the space that its metrics leave. */
.workbench-collection .separated { overflow: visible; }
.workbench-collection .collection-separator { position: absolute; display: block; left: 0; right: 0; bottom: 100%;
    height: 0; margin-bottom: var(--border-width); padding-bottom: var(--space-2);
    border-top: var(--border-width) var(--vscode-panel-border); pointer-events: none; }
/* A progress row draws only VS Code's progress bit along its bottom: VS Code's progress bar has no track. */
.workbench-collection .collection-progress { position: absolute; display: block; left: var(--space-3); right: var(--space-3);
    bottom: 0; height: var(--border-indicator); pointer-events: none; }
.workbench-collection .collection-progress span { display: block; height: 100%;
    background-color: var(--vscode-progressBar-background); }
.workbench-collection .collection-progress .indeterminate { width: 24%; margin-left: 38%; }
/* A flex badge measures its text before the cap. Let long counts yield to the label and disclosure. */
.workbench-collection .collection-badge { display: flex; justify-content: center; max-width: 40%;
    margin-left: var(--space-3); padding: 0 var(--space-2);
    min-width: var(--size-badge); box-sizing: border-box; border-radius: var(--radius-badge); font-size: var(--font-caption);
    line-height: var(--line-badge); text-align: center; border: var(--border-width) var(--vscode-contrastBorder);
    background-color: var(--vscode-badge-background); color: var(--vscode-badge-foreground); pointer-events: none; }
.workbench-collection .collection-badge span { display: block; min-width: 0; overflow: hidden; text-overflow: ellipsis; }
.workbench-collection .collection-status { padding: var(--space-3); font-size: var(--font-body); line-height: var(--line-body);
    word-break: break-word; border-width: var(--border-width); border-color: transparent; tab-index: auto; }
.workbench-collection .collection-status:not(:only-child) { display: block; box-sizing: border-box;
    color: var(--vscode-foreground); }
/* RmlUi expands variable-bearing border shorthands in unordered batches. Keep the marker overrides longhand. */
.workbench-collection .collection-status.loading, .workbench-collection .collection-status.error {
    border-left-width: var(--border-indicator); }
.workbench-collection .collection-status.loading { border-left-color: var(--workbench-contrast-property-thumb); }
.workbench-collection .collection-status.error { color: var(--vscode-errorForeground);
    border-left-color: var(--vscode-errorForeground); }
.keyboard-navigation .workbench-collection .collection-status:focus { border-color: var(--vscode-focusBorder); }
/* RmlUi caps inline blocks to the available width. A percentage max-width resolves against zero during intrinsic sizing. */
.workbench-collection .collection-empty-action { display: inline-block; vertical-align: top; box-sizing: border-box;
    width: auto; height: auto; min-height: var(--size-control);
    padding: 0 var(--space-3); margin: 0 var(--space-3) var(--space-3); font-size: var(--font-body);
    line-height: var(--line-control); text-align: center; white-space: nowrap;
    color: var(--vscode-button-foreground); background-color: transparent;
    border: var(--border-width) transparent; border-radius: var(--radius);
    --action-fill: var(--vscode-button-background); --action-edge: var(--vscode-button-border);
    decorator: rv-rounded-box(var(--action-fill) var(--action-edge) var(--collection-background)) border-box; }
.workbench-collection .collection-empty-action.constrained { white-space: normal; word-break: break-word; }
/* An empty panel offers an optional next step, not the workspace's primary command. */
.workbench-collection.panel .collection-empty-action {
    color: var(--vscode-foreground); --action-fill: var(--vscode-panel-background);
    --action-edge: var(--workbench-contrast-panel-action-border); }
.workbench-collection .collection-empty-action:hover { --action-fill: var(--vscode-button-hoverBackground);
    --action-edge: var(--vscode-contrastActiveBorder); border-color: transparent; }
.workbench-collection.panel .collection-empty-action:hover {
    --action-fill: var(--vscode-toolbar-hoverBackground); --action-edge: var(--workbench-contrast-panel-action-border); }
.keyboard-navigation .workbench-collection .collection-empty-action:focus,
.keyboard-navigation .workbench-collection.panel .collection-empty-action:focus {
    --action-edge: var(--vscode-focusBorder); border-color: transparent; }
body.contrast .workbench-collection button.collection-empty-action:disabled,
body .workbench-collection button.collection-empty-action:disabled {
    opacity: 1; color: var(--workbench-contrast-muted); background-color: transparent;
    border-color: var(--vscode-panel-border); decorator: none; cursor: unavailable; }
)rcss";

// The built-in rail and host documents share navigation cues and badges,
// independent of their layout.
inline constexpr char activity_stylesheet[] = R"rcss(
.activity button { position: relative; border-width: 0; border-radius: 0; background-color: transparent;
    color: var(--vscode-activityBar-inactiveForeground); }
.activity-views button.selected, .activity button.checked {
    color: var(--vscode-activityBar-foreground); background-color: transparent; }
.activity button:hover { color: var(--vscode-activityBar-foreground); background-color: transparent; }
.activity button:active { color: var(--vscode-activityBar-foreground); background-color: transparent; }
/* The top margin and border box each occupy half the gap, outside both buttons' hit areas. */
.activity .activity-separator { display: block; flex-shrink: 0; box-sizing: border-box;
    margin: var(--space-2) var(--space-3) 0; height: var(--space-2);
    border-top: var(--border-width) var(--workbench-contrast-activity-separator); pointer-events: none; focus: none; }
.activity.horizontal .activity-separator { display: none; }
.activity .active-indicator { display: none; position: absolute; left: 0; top: 0; bottom: 0;
    width: var(--border-indicator); background-color: var(--vscode-activityBar-activeBorder); pointer-events: none; }
.activity button.selected .active-indicator { display: block; }
.activity.right .active-indicator { left: auto; right: 0; }
.activity.horizontal .active-indicator { left: 0; right: 0; top: auto; bottom: 0; margin: 0 auto;
    width: var(--size-icon-m); height: var(--border-indicator); }
.activity.bottom .active-indicator { top: 0; bottom: auto; }
/* A checked utility has a short toggle mark, not a second selected destination. */
.activity button.checked .active-indicator { display: block; left: 0; right: 0; top: auto; bottom: 0; margin: 0 auto;
    width: var(--size-swatch); height: var(--border-indicator); background-color: var(--vscode-activityBar-foreground); }
/* Leave one border width between the selection edge and the focus ring, even on a compact strip. */
.activity .focus-ring { display: none; position: absolute; pointer-events: none; border-radius: 0;
    top: var(--border-indicator); bottom: var(--border-indicator); left: var(--border-indicator); right: var(--border-indicator);
    margin: var(--border-width); border: var(--border-width) var(--workbench-activity-focus); }
body.keyboard-navigation .activity button:focus .focus-ring { display: block; border-color: var(--workbench-activity-focus); }
.activity .activity-badge { position: absolute; right: var(--space-3); top: var(--space-6); bottom: auto; min-width: var(--size-badge);
    height: var(--size-badge); box-sizing: border-box; padding: 0 var(--space-1); border: var(--border-width) transparent;
    border-radius: var(--radius-badge); font-size: var(--font-micro); font-weight: normal; line-height: var(--line-badge); text-align: center;
    pointer-events: none; color: var(--vscode-activityBarBadge-foreground);
    --activity-badge-fill: var(--vscode-activityBarBadge-background);
    decorator: rv-rounded-box(var(--activity-badge-fill) transparent var(--vscode-activityBar-background)) padding-box; }
.activity .activity-badge.alert { --activity-badge-fill: var(--vscode-activityWarningBadge-background);
    color: var(--vscode-activityWarningBadge-foreground); }
body.contrast .activity .activity-badge { decorator: none; background-color: var(--activity-badge-fill); }
.activity.horizontal .activity-badge, .activity.compact .activity-badge {
    right: var(--space-1); top: auto; bottom: var(--space-1); min-width: var(--size-badge-s);
    height: var(--size-badge-s); border-radius: var(--radius-badge-s); line-height: var(--line-badge-s); }
.activity .activity-label { display: none; }
.activity.labeled { width: var(--size-rail-labeled); }
.activity.labeled .activity-views button { height: var(--size-rail-labeled-item); padding-top: var(--space-3);
    align-items: flex-start; font-size: var(--size-icon-l); line-height: var(--size-icon-l); white-space: nowrap; }
.activity.labeled .activity-views .control-icon { top: var(--space-3); bottom: auto; margin: 0 auto; }
.activity.labeled .activity-badge { top: var(--space-3); right: var(--space-icon); max-width: 25%;
    overflow: hidden; white-space: nowrap; text-overflow: ellipsis; }
.activity.labeled .activity-label { display: block; position: absolute; bottom: var(--space-3);
    left: var(--space-icon); right: var(--space-icon); height: var(--line-tight); line-height: var(--line-tight);
    font-size: var(--font-small); font-weight: normal; text-align: center; white-space: nowrap;
    overflow: hidden; text-overflow: ellipsis; pointer-events: none; focus: none; }
.activity button:not(.selected):not(:hover):not(:disabled) .activity-label {
    color: var(--workbench-contrast-activity-label); }
#tooltip.activity-tooltip { padding: var(--space-2) var(--space-3); max-width: var(--size-popup-max);
    box-sizing: border-box; word-break: break-word;
    font-size: var(--font-small); line-height: var(--line-body); color: var(--vscode-editorHoverWidget-foreground);
    background-color: var(--vscode-editorHoverWidget-background);
    border: var(--border-width) var(--vscode-editorHoverWidget-border); border-radius: 0; filter: none; }
)rcss";

inline constexpr char default_stylesheet[] = R"rcss(
body { position: absolute; width: 100%; height: 100%; margin: 0; pointer-events: none; font-size: var(--font-body);
    color: var(--vscode-foreground); }
/* The activity bar draws activityBar.border on its edge facing the side bar, inside its width. */
.activity { position: absolute; display: flex; flex-direction: column; width: var(--size-rail); box-sizing: border-box;
    background-color: var(--vscode-activityBar-background);
    border-right: var(--border-width) var(--vscode-activityBar-border); }
.activity.right { border-right-width: 0; border-left: var(--border-width) var(--vscode-activityBar-border); }
.activity.compact { width: var(--size-rail-compact); }
.activity.horizontal { flex-direction: row; width: 100%; height: var(--size-rail-compact); border-right-width: 0; }
.activity.hidden { display: none; }
.activity-views { flex: 1; min-height: 0; overflow-y: auto; }
.activity.horizontal .activity-views { display: flex; flex-direction: row; min-width: 0; overflow-y: hidden; overflow-x: auto; }
.activity-utilities { flex-shrink: 0; }
.activity.horizontal .activity-utilities { display: flex; flex-direction: row; }
.toolbar { position: absolute; display: flex; flex-wrap: wrap; padding: var(--space-2); box-sizing: border-box;
    background-color: var(--vscode-sideBar-background); }
.toolbar-group { display: flex; flex-wrap: wrap; align-items: center; max-width: 100%; padding: 0 var(--space-2); }
button { position: relative; display: block; box-sizing: border-box; width: var(--size-control); height: var(--size-control);
    line-height: var(--line-control); text-align: center; color: var(--vscode-foreground);
    background-color: transparent; border: var(--border-width) transparent; border-radius: var(--radius-l);
    cursor: pointer; pointer-events: auto; tab-index: auto; }
.toolbar button { margin: 0 var(--space-1) 0 0; }
.toolbar-divider { display: block; flex-shrink: 0; align-self: center; width: var(--border-width);
    height: var(--size-toolbar-separator); margin: 0 var(--space-2);
    background-color: var(--vscode-disabledForeground); }
button:hover { background-color: var(--vscode-toolbar-hoverBackground); }
button.selected { background-color: var(--vscode-toolbar-activeBackground); }
.workbench-action-bar button:hover { border-color: var(--vscode-toolbar-hoverBackground); }
.keyboard-navigation button:focus { border-color: var(--vscode-focusBorder); }
button:disabled { opacity: var(--opacity-disabled); cursor: unavailable; }
/* Icons center on their button with auto margins, so a size change never needs new offsets. */
.control-icon { display: block; position: absolute; left: 0; right: 0; top: 0; bottom: 0; margin: auto;
    width: var(--size-icon-s); height: var(--size-icon-s); pointer-events: none; }
.activity button { width: 100%; height: var(--size-rail); font-size: var(--font-glyph-l); line-height: var(--size-rail); }
.activity .control-icon { width: var(--size-icon-l); height: var(--size-icon-l); }
.activity.horizontal button, .activity.compact button { font-size: var(--font-glyph-m); line-height: var(--size-rail-compact); }
.activity.horizontal button { width: var(--size-rail-compact); height: 100%; flex-shrink: 0; }
.activity.compact button { height: var(--size-rail-compact); }
.activity.horizontal .icon, .activity.compact .icon, .activity.horizontal .control-icon, .activity.compact .control-icon {
    width: var(--size-icon-m); height: var(--size-icon-m); font-size: var(--size-icon-m); line-height: var(--size-icon-m); }
#tooltip { display: none; position: absolute; box-sizing: border-box; padding: var(--space-2) var(--space-3);
    max-width: var(--size-popup-max); line-height: var(--line-tight); word-break: break-word; white-space: pre-wrap;
    font-size: var(--font-small); background-color: var(--vscode-editorHoverWidget-background);
    color: var(--vscode-editorHoverWidget-foreground);
    border: var(--border-width) var(--vscode-editorHoverWidget-border); border-radius: var(--radius-hover);
    pointer-events: none; filter: var(--vscode-shadow-lg); }
)rcss";

} // namespace rmlui_visual
