#pragma once

namespace rmlui_visual {

// These sheets read colors only from the theme sheet's --vscode-<id> variables, each part the ID VS Code uses for its
// counterpart, and sizes only from the metric tokens in design_tokens.cpp. Register a color ID or add a token instead
// of writing a literal, and scope high-contrast rules by hc-black, hc-light or contrast instead of .light rules.
inline constexpr char icon_stylesheet[] = R"rcss(
/* Material Symbols icons from "$(name)" tokens. The line height equals the icon size. */
.icon { display: inline-block; vertical-align: middle; font-family: "Material Symbols"; font-size: var(--size-icon-s); line-height: var(--size-icon-s);
    width: var(--size-icon-s); height: var(--size-icon-s); text-align: center; font-weight: normal; }
/* A control whose glyph is one icon centers the icon box, so the result never depends on the text font's metrics. */
body button.has-icon { display: flex; align-items: center; justify-content: center; }
.activity .icon { font-size: var(--size-icon-l); line-height: var(--size-icon-l); width: var(--size-icon-l); height: var(--size-icon-l); }
/* A property field's key button is the target of a click on its glyph. */
.property-key .icon { pointer-events: none; }
)rcss";

inline constexpr char view_header_stylesheet[] = R"rcss(
.toolbar.compact-toolbar { flex-wrap: nowrap; align-items: center; overflow: hidden; }
.toolbar.compact-toolbar .toolbar-group { flex-wrap: nowrap; flex-shrink: 0; padding: 0; min-width: 0; }
.toolbar.compact-toolbar .toolbar-divider, .toolbar.compact-toolbar .overflowed { display: none; }
.toolbar.compact-toolbar button { margin-bottom: 0; }
.toolbar.compact-toolbar .toolbar-title { display: block; box-sizing: border-box; flex-shrink: 0;
    white-space: nowrap; overflow: hidden; text-overflow: ellipsis; padding-right: var(--space-3); pointer-events: auto; }
.toolbar.compact-toolbar .toolbar-more { font-size: var(--font-icon); text-align: center; }
.workbench-view-header { position: absolute; box-sizing: border-box; padding: 0; overflow-y: auto; font-size: var(--font-body);
    background-color: var(--vscode-sideBar-background); pointer-events: auto; }
.workbench-view-header.editor-tabs { background-color: var(--vscode-editorGroupHeader-tabsBackground); }
.workbench-view-header .view-header-row { display: flex; flex-wrap: wrap; align-items: center; }
.workbench-view-header.compact .view-header-row { flex-wrap: nowrap; overflow: hidden; }
.workbench-view-header.compact .overflowed { display: none; }
.workbench-view-header.compact .view-menu { text-align: center; }
.workbench-view-header .view-header-spacer { display: none; }
.workbench-view-header.compact .view-header-spacer { display: block; flex: 1; min-width: 0; pointer-events: none; }
/* A header button is header-high. An editor tab's indicator-width top border carries its selection. */
.workbench-view-header button { display: block; width: auto; height: var(--size-header); max-width: 100%;
    box-sizing: border-box; flex-shrink: 0; line-height: var(--line-tab); padding: 0 var(--space-3);
    font-size: var(--font-body); text-align: left; white-space: nowrap; overflow: hidden; text-overflow: ellipsis;
    color: var(--vscode-sideBarTitle-foreground);
    border: var(--border-width) transparent; border-top-width: var(--border-indicator); border-radius: 0;
    cursor: pointer; pointer-events: auto; tab-index: auto; }
.workbench-view-header button:hover { background-color: var(--vscode-toolbar-hoverBackground); }
/* The bottom borders of the tabs and the strip's spacer draw editorGroupHeader.tabsBorder inside the strip. An editor
   tab's top border is one border wide, as VS Code's tab.activeBorderTop is. */
.workbench-view-header button.editor-tab { color: var(--vscode-tab-inactiveForeground);
    background-color: var(--vscode-tab-inactiveBackground); padding: 0 var(--space-2) 0 var(--space-tab);
    border-right: 0; border-top-width: var(--border-width); line-height: var(--line-editor-tab);
    border-bottom-color: var(--vscode-editorGroupHeader-tabsBorder); }
/* Hover changes only inactive tabs: the selected tab's rule comes after it, as VS Code never hovers that tab. */
.workbench-view-header button.editor-tab:hover { color: var(--vscode-tab-hoverForeground);
    background-color: var(--vscode-tab-hoverBackground); }
.workbench-view-header button.editor-tab.selected { color: var(--vscode-tab-activeForeground);
    background-color: var(--vscode-tab-activeBackground); border-top-color: var(--vscode-tab-activeBorderTop);
    border-bottom-color: var(--vscode-tab-activeBorder); }
/* The strip's line runs under the spacer and the More button too, so it spans the whole strip. */
.workbench-view-header.editor-tabs .view-header-spacer { align-self: stretch; box-sizing: border-box;
    border-bottom: var(--border-width) var(--vscode-editorGroupHeader-tabsBorder); }
.workbench-view-header.editor-tabs button.view-menu { align-self: stretch; height: auto; margin: 0;
    line-height: var(--line-tab);
    border-width: 0 0 var(--border-width) 0; border-bottom-color: var(--vscode-editorGroupHeader-tabsBorder);
    border-radius: 0; }
.workbench-view-header button.view-command, .workbench-view-header button.view-menu,
.workbench-view-header button.view-order { height: var(--size-control);
    border-top-width: var(--border-width); line-height: var(--line-control); border-radius: var(--radius-l);
    color: var(--vscode-icon-foreground); background-color: transparent; }
.workbench-view-header button.view-command.has-icon, .workbench-view-header button.view-menu.has-icon,
.workbench-view-header button.view-order.has-icon { width: var(--size-control); padding: 0; }
/* An editor strip's actions follow its More button, 22 px each, 4 px apart and 8 px from the strip's end, as VS Code's
   editor title actions are. Their box carries the strip's line under them. */
.workbench-view-header .editor-actions { display: flex; align-items: center; align-self: stretch; flex-shrink: 0;
    box-sizing: border-box; padding: 0 var(--space-3) 0 0;
    border-bottom: var(--border-width) var(--vscode-editorGroupHeader-tabsBorder); }
.workbench-view-header .editor-actions button.view-command { max-width: none; margin: 0 0 0 var(--space-2); }
/* A part's title row is one header-height line, as VS Code's part titles are: a title or tabs on the left, then its
   actions, 22 px each and 4 px apart. */
.workbench-view-header.part-title .view-header-row { flex-wrap: nowrap; overflow: hidden; height: var(--size-header);
    padding: 0 var(--space-3); box-sizing: border-box; }
.workbench-view-header.part-title .overflowed { display: none; }
.workbench-view-header.part-title .view-header-spacer { display: block; flex: 1; min-width: 0; pointer-events: none; }
.workbench-view-header.part-title button.view-command, .workbench-view-header.part-title button.view-menu {
    margin: 0 0 0 var(--space-2); }
.workbench-view-header.panel { background-color: var(--vscode-panel-background); }
.workbench-view-header .view-title { display: block; flex-shrink: 1; min-width: 0; box-sizing: border-box;
    height: var(--size-header); line-height: var(--size-header); padding-left: var(--space-title);
    font-size: var(--font-caption); font-weight: normal; text-transform: uppercase; white-space: nowrap;
    overflow: hidden; text-overflow: ellipsis; color: var(--vscode-sideBarTitle-foreground); focus: none;
    pointer-events: none; }
/* Panel-style tabs: 11 px uppercase text whose active tab carries a 1 px underline, inset like VS Code's. Neither panel
   nor side bar tabs draw a fill. Each tab reserves a transparent 1 px border, which high contrast colors on hover and
   selection without changing the tab's size; the insets below sit inside it. */
.workbench-view-header button.panel-tab, .workbench-view-header button.icon-tab { position: relative;
    height: var(--size-header); line-height: var(--line-header); border: var(--border-width) transparent;
    border-radius: 0; background-color: transparent; }
.workbench-view-header button.panel-tab { padding: 0 var(--space-tab-inset); font-size: var(--font-caption);
    text-transform: uppercase; color: var(--vscode-panelTitle-inactiveForeground); }
.workbench-view-header button.panel-tab:hover, .workbench-view-header button.panel-tab.selected {
    color: var(--vscode-panelTitle-activeForeground); background-color: transparent; }
.workbench-view-header button.icon-tab { padding: 0 var(--space-2);
    color: var(--vscode-activityBarTop-inactiveForeground); }
.workbench-view-header button.icon-tab:hover, .workbench-view-header button.icon-tab.selected {
    color: var(--vscode-activityBarTop-foreground); background-color: transparent; }
.workbench-view-header .tab-indicator { display: none; position: absolute; bottom: var(--border-width);
    height: var(--border-width); pointer-events: none; }
.workbench-view-header button.panel-tab .tab-indicator { left: var(--space-tab-inset); right: var(--space-tab-inset);
    background-color: var(--vscode-panelTitle-activeBorder); }
.workbench-view-header button.icon-tab .tab-indicator { left: var(--border-width); right: var(--border-width);
    background-color: var(--vscode-activityBarTop-activeBorder); }
.workbench-view-header button.selected .tab-indicator { display: block; }
)rcss" R"rcss(
/* A section header's band blends over the header's own sideBar.background, as VS Code's pane header does over the side
   bar. Its top line spans the whole header, order buttons included, except above the first section. */
.workbench-view-header.stack-header .view-header-row { box-sizing: border-box; height: var(--size-row);
    border-top: var(--border-width) var(--vscode-sideBarSectionHeader-border);
    background-color: var(--vscode-sideBarSectionHeader-background); }
.workbench-view-header.stack-header.first-section .view-header-row { border-top-width: 0; }
.workbench-view-header button.stack-section { display: flex; align-items: center; align-self: stretch; height: auto;
    line-height: var(--line-row); padding: 0; border-width: 0; font-size: var(--font-caption); font-weight: bold;
    text-transform: uppercase; color: var(--vscode-sideBarSectionHeader-foreground); }
.workbench-view-header button.stack-section .icon { margin: 0 var(--space-1); }
.workbench-view-header button.stack-section .section-title { white-space: nowrap; overflow: hidden;
    text-overflow: ellipsis; }
.workbench-view-header button.stack-section:hover { background-color: transparent; }
/* A section's order actions show while the pointer is over its header or one of its buttons has focus. */
.workbench-view-header.stack-header button.view-order { height: var(--line-row); margin: 0 var(--space-2) 0 0;
    opacity: 0; }
.workbench-view-header.stack-header:hover button.view-order, .workbench-view-header button.view-order:focus,
.workbench-view-header button.stack-section:focus ~ button.view-order { opacity: 1; }
.workbench-view-header button.view-command:hover, .workbench-view-header button.view-menu:hover,
.workbench-view-header button.view-order:hover { background-color: var(--vscode-toolbar-hoverBackground); }
.workbench-view-header button.view-close { width: var(--size-tab-close); height: var(--size-header);
    line-height: var(--line-editor-tab); margin: 0; font-size: var(--font-icon);
    padding: 0; border: var(--border-width) transparent; border-right: var(--border-width) var(--vscode-tab-border);
    border-bottom-color: var(--vscode-editorGroupHeader-tabsBorder); border-radius: 0;
    color: transparent; text-align: center; background-color: var(--vscode-tab-inactiveBackground); }
/* A dirty or pinned tab shows its close slot at rest. A pinned tab's slot shows the pin until the pointer is over it or
   it has keyboard focus, then the close icon, because the slot closes the tab. */
.workbench-view-header button.view-close.dirty, .workbench-view-header button.view-close.pinned {
    color: var(--vscode-tab-inactiveForeground); }
.workbench-view-header button.view-close .pin-slot, .workbench-view-header button.view-close.pinned .close-slot,
.workbench-view-header button.view-close.pinned:hover .pin-slot,
.keyboard-navigation .workbench-view-header button.view-close.pinned:focus .pin-slot { display: none; }
.workbench-view-header button.view-close.pinned .pin-slot,
.workbench-view-header button.view-close.pinned:hover .close-slot,
.keyboard-navigation .workbench-view-header button.view-close.pinned:focus .close-slot { display: block; }
.workbench-view-header button.view-close:hover { background-color: var(--vscode-tab-hoverBackground);
    color: var(--vscode-tab-hoverForeground); }
.workbench-view-header button.view-close.active-tab { background-color: var(--vscode-tab-activeBackground);
    border-top-color: var(--vscode-tab-activeBorderTop); border-bottom-color: var(--vscode-tab-activeBorder);
    color: var(--vscode-tab-activeForeground); }
.workbench-view-header button:disabled { opacity: var(--opacity-disabled); cursor: unavailable; }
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
#tooltip { z-index: 1; }
.keyboard-navigation .workbench-view-header button:focus { border-color: var(--vscode-focusBorder); }
.workbench-view-drop { position: absolute; box-sizing: border-box; pointer-events: none; z-index: 2;
    border: var(--border-indicator) var(--vscode-focusBorder);
    background-color: var(--vscode-list-activeSelectionBackground); }
.workbench-view-sash, .workbench-sash { position: absolute; pointer-events: none; }
/* A view sash is invisible at rest, as VS Code's are: the section headers carry the separator. */
.workbench-view-sash { background-color: transparent; }
.workbench-sash { background-color: var(--vscode-sideBar-border); }
.workbench-sash.hovered, .workbench-sash.active,
.workbench-view-sash.hovered, .workbench-view-sash.active { background-color: var(--vscode-sash-hoverBorder); }
/* Breadcrumbs are one row-high line, as VS Code's are: items shrink, their labels end in an ellipsis, and 16 px
   chevrons separate them. */
.workbench-breadcrumbs { position: absolute; box-sizing: border-box; display: flex; flex-wrap: nowrap;
    align-items: center; height: var(--size-row); overflow: hidden; padding: 0 var(--space-2);
    background-color: var(--vscode-breadcrumb-background);
    border-bottom: var(--border-width) var(--vscode-editorGroupHeader-tabsBorder); pointer-events: auto; }
.workbench-breadcrumbs button { display: block; flex: 0 1 auto; min-width: 0; width: auto; height: var(--line-row);
    line-height: var(--line-body); margin: 0; padding: 0 var(--space-1); font-size: var(--font-body);
    white-space: nowrap; overflow: hidden; text-overflow: ellipsis; text-align: left;
    color: var(--vscode-breadcrumb-foreground); border: var(--border-width) transparent;
    border-radius: var(--radius); cursor: pointer; pointer-events: auto; tab-index: auto; }
.workbench-breadcrumbs button:hover { color: var(--vscode-breadcrumb-focusForeground);
    background-color: var(--vscode-toolbar-hoverBackground); }
.workbench-breadcrumbs .breadcrumb-sep { display: block; flex: 0 0 var(--size-icon-s); height: var(--size-icon-s);
    color: var(--vscode-breadcrumb-foreground); pointer-events: none; }
.workbench-breadcrumbs .breadcrumb-sep .icon { display: block; }
.workbench-overlay { position: absolute; box-sizing: border-box; z-index: 3; padding: var(--space-3) var(--space-4);
    max-width: var(--size-popup-max); background-color: var(--vscode-notifications-background);
    color: var(--vscode-notifications-foreground); border: var(--border-width) var(--vscode-notificationToast-border);
    border-radius: var(--radius); pointer-events: auto; filter: var(--vscode-shadow-lg); }
.workbench-overlay .overlay-head { display: flex; align-items: center; margin-bottom: var(--space-2); }
/* The severity icon is a larger glyph in an icon-wide slot, as in VS Code's notifications. */
.workbench-overlay .overlay-head > .icon { flex: 0 0 var(--size-icon-s); width: var(--size-icon-s);
    height: var(--size-row); margin: 0 var(--space-2); font-size: var(--size-icon-toast); line-height: var(--size-row);
    color: var(--vscode-notificationsInfoIcon-foreground); }
.workbench-overlay.warning .overlay-head > .icon { color: var(--vscode-notificationsWarningIcon-foreground); }
.workbench-overlay.error .overlay-head > .icon { color: var(--vscode-notificationsErrorIcon-foreground); }
.workbench-overlay .overlay-title { flex: 1 1 auto; font-size: var(--font-body); font-weight: bold; }
.workbench-overlay .overlay-message { font-size: var(--font-small); line-height: var(--line-tight); margin-bottom: var(--space-3); }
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
.workbench-action-bar { position: absolute; box-sizing: border-box; display: flex; align-items: center; pointer-events: auto; }
.workbench-action-bar button { width: auto; height: var(--size-row); line-height: var(--line-row); padding: 0 var(--space-2);
    margin: 0 var(--space-1) 0 0; font-size: var(--font-small); color: var(--vscode-icon-foreground);
    border: var(--border-width) transparent; border-radius: var(--radius); cursor: pointer; pointer-events: auto;
    tab-index: auto; }
)rcss";

inline constexpr char collection_stylesheet[] = R"rcss(
/* A list has no border. It paints the background of the part it sits in, as VS Code's parts do beneath their lists:
   the side bar's, the panel's or the editor's. */
.workbench-collection { position: absolute; box-sizing: border-box; overflow-y: auto; color: var(--vscode-foreground);
    background-color: var(--vscode-sideBar-background); pointer-events: auto; }
.workbench-collection.panel { background-color: var(--vscode-panel-background); }
.workbench-collection.editor { background-color: var(--vscode-editor-background); }
.workbench-collection .collection-content { display: block; position: relative; pointer-events: none; }
/* A row is exactly --size-row: one row line plus its borders. */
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
.workbench-collection.focused .collection-row.selected {
    background-color: var(--vscode-list-activeSelectionBackground);
    border-color: var(--vscode-list-activeSelectionBackground); color: var(--vscode-list-activeSelectionForeground); }
.workbench-collection.focused .collection-row:focus { border-color: var(--vscode-list-focusOutline); }
.workbench-collection.focused .collection-row.selected:focus {
    border-color: var(--vscode-list-focusAndSelectionOutline); }
/* One line: a tree's indent and twisty, an icon slot, the label with its description, then a badge at the end. */
.workbench-collection .collection-line { display: flex; align-items: center; width: 100%; height: 100%; }
.workbench-collection .collection-indent { display: block; flex: 0 0 var(--space-indent); }
.workbench-collection .collection-disclosure { display: block; flex: 0 0 var(--size-icon-s); height: var(--size-icon-s);
    cursor: pointer; pointer-events: auto; }
.workbench-collection .collection-disclosure .icon { display: block; }
.workbench-collection .collection-icon { display: flex; align-items: center; justify-content: center;
    flex: 0 0 var(--size-icon-s); height: var(--size-icon-s); margin-right: var(--space-icon); }
.workbench-collection .collection-swatch { display: block; width: var(--size-swatch); height: var(--size-swatch);
    border-radius: var(--radius-s); }
.workbench-collection .collection-label { display: flex; align-items: center; flex: 1 1 auto; min-width: 0; }
.workbench-collection .collection-title, .workbench-collection .collection-detail { display: block; min-width: 0;
    white-space: nowrap; overflow: hidden; text-overflow: ellipsis; pointer-events: none; }
.workbench-collection .collection-title { flex: 0 1 auto; }
/* The description shrinks first, as VS Code's label description gives way to the name. */
.workbench-collection .collection-detail { flex: 0 1000 auto; margin-left: var(--space-description);
    font-size: var(--font-description); opacity: var(--opacity-description); }
/* A progress row draws only VS Code's progress bit along its bottom: VS Code's progress bar has no track. */
.workbench-collection .collection-progress { position: absolute; display: block; left: var(--space-3); right: var(--space-3);
    bottom: 0; height: var(--border-indicator); pointer-events: none; }
.workbench-collection .collection-progress span { display: block; height: 100%;
    background-color: var(--vscode-progressBar-background); }
.workbench-collection .collection-progress .indeterminate { width: 24%; margin-left: 38%; }
.workbench-collection .collection-badge { display: block; flex-shrink: 0; margin-left: var(--space-3); padding: 0 var(--space-2);
    min-width: var(--size-badge); box-sizing: border-box; border-radius: var(--radius-badge); font-size: var(--font-caption);
    line-height: var(--line-badge); text-align: center; border: var(--border-width) var(--vscode-contrastBorder);
    background-color: var(--vscode-badge-background); color: var(--vscode-badge-foreground); pointer-events: none; }
.workbench-collection .collection-status { padding: var(--space-3); font-size: var(--font-body); line-height: var(--line-body);
    word-break: break-word; border: var(--border-width) transparent; tab-index: auto; }
.workbench-collection .collection-status.error { color: var(--vscode-errorForeground); }
.keyboard-navigation .workbench-collection .collection-status:focus { border-color: var(--vscode-focusBorder); }
.workbench-collection .collection-empty-action { width: auto; height: auto; max-width: 100%;
    padding: 0 var(--space-3); margin: 0 0 var(--space-3) var(--space-3); line-height: var(--line-row);
    word-break: break-word; color: var(--vscode-button-foreground); background-color: var(--vscode-button-background);
    border-color: var(--vscode-button-border); }
.workbench-collection .collection-empty-action:hover { background-color: var(--vscode-button-hoverBackground); }
.keyboard-navigation .workbench-collection .collection-empty-action:focus { border-color: var(--vscode-focusBorder); }
)rcss";

inline constexpr char default_stylesheet[] = R"rcss(
body { position: absolute; width: 100%; height: 100%; margin: 0; pointer-events: none; font-size: var(--font-body);
    color: var(--vscode-foreground); }
/* The activity bar draws activityBar.border on its edge facing the side bar, inside its width. */
.activity { position: absolute; display: flex; flex-direction: column; width: var(--size-rail); box-sizing: border-box;
    background-color: var(--vscode-activityBar-background);
    border-right: var(--border-width) var(--vscode-activityBar-border); }
.activity.right { border-right-width: 0; border-left: var(--border-width) var(--vscode-activityBar-border); }
.activity.top { flex-direction: row; width: 100%; height: var(--size-control); border-right-width: 0; }
.activity.hidden { display: none; }
.activity-views { flex: 1; min-height: 0; overflow-y: auto; }
.activity.top .activity-views { display: flex; flex-direction: row; overflow-y: hidden; overflow-x: auto; }
.activity-utilities { flex-shrink: 0; }
.activity.top .activity-utilities { display: flex; flex-direction: row; }
.toolbar { position: absolute; display: flex; flex-wrap: wrap; padding: var(--space-2); box-sizing: border-box;
    background-color: var(--vscode-sideBar-background); }
.toolbar-group { display: flex; flex-wrap: wrap; align-items: center; max-width: 100%; padding: 0 var(--space-2); }
button { position: relative; display: block; box-sizing: border-box; width: var(--size-control); height: var(--size-control);
    line-height: var(--line-control); text-align: center; color: var(--vscode-foreground);
    background-color: transparent; border: var(--border-width) transparent; border-radius: var(--radius-l);
    cursor: pointer; pointer-events: auto; tab-index: auto; }
.toolbar button { margin: 0 var(--space-1) 0 0; color: var(--vscode-icon-foreground); }
.toolbar-divider { display: block; flex-shrink: 0; align-self: center; width: var(--border-width);
    height: var(--size-toolbar-separator); margin: 0 var(--space-2);
    background-color: var(--vscode-disabledForeground); }
button:hover { background-color: var(--vscode-toolbar-hoverBackground); }
button.selected { background-color: var(--vscode-toolbar-activeBackground); }
/* A toolbar or action bar fill covers the button's border, so the state is one shape that keyboard focus outlines. */
.toolbar button:hover, .workbench-action-bar button:hover { border-color: var(--vscode-toolbar-hoverBackground); }
.toolbar button.selected { border-color: var(--vscode-toolbar-activeBackground); }
.keyboard-navigation button:focus { border-color: var(--vscode-focusBorder); }
button:disabled { opacity: var(--opacity-disabled); cursor: unavailable; }
/* Icons center on their button with auto margins, so a size change never needs new offsets. */
.control-icon { display: block; position: absolute; left: 0; right: 0; top: 0; bottom: 0; margin: auto;
    width: var(--size-icon-s); height: var(--size-icon-s); pointer-events: none; }
/* Activity destinations: muted at rest, full contrast when selected, hovered or focused. Only the icon color changes,
   and the items have no border, so the indicator spans the item. High-contrast themes give them one for outlines. */
.activity button { width: 100%; height: var(--size-rail); font-size: var(--font-glyph-l); line-height: var(--size-rail);
    border-width: 0; border-radius: 0; color: var(--vscode-activityBar-inactiveForeground); }
.activity button.selected, .activity button:hover, .keyboard-navigation .activity button:focus {
    color: var(--vscode-activityBar-foreground); background-color: transparent; }
.activity .control-icon { width: var(--size-icon-l); height: var(--size-icon-l); }
.activity.top button { width: var(--size-control); height: 100%; font-size: var(--font-glyph-m);
    line-height: var(--size-control); }
.activity.top .control-icon { width: var(--size-icon-m); height: var(--size-icon-m); }
/* The indicator sits outside the icon layout so selection never moves the glyph. It spans the item along the window
   edge. Keyboard focus draws it in focusBorder, or in activityBar.activeFocusBorder on the selected item, as VS Code's
   does. */
.activity .active-indicator { display: none; position: absolute; left: 0; top: 0; bottom: 0;
    width: var(--border-indicator); background-color: var(--vscode-activityBar-activeBorder); pointer-events: none; }
.activity button.selected .active-indicator { display: block; }
.keyboard-navigation .activity button:focus .active-indicator { display: block;
    background-color: var(--vscode-focusBorder); }
.keyboard-navigation .activity button.selected:focus .active-indicator {
    background-color: var(--vscode-activityBar-activeFocusBorder); }
.activity.right .active-indicator { left: auto; right: 0; }
.activity.top .active-indicator { left: 0; right: 0; top: auto; bottom: 0; margin: 0 auto;
    width: var(--size-icon-m); height: var(--border-indicator); }
.activity .activity-badge { position: absolute; right: var(--space-3); top: var(--space-6); bottom: auto; min-width: var(--size-badge);
    height: var(--size-badge); box-sizing: border-box; padding: 0 var(--space-1); border: var(--border-width) transparent;
    border-radius: var(--radius-badge); font-size: var(--font-micro); font-weight: bold; line-height: var(--line-badge); text-align: center;
    pointer-events: none; background-color: var(--vscode-activityBarBadge-background);
    color: var(--vscode-activityBarBadge-foreground); }
.activity .activity-badge.alert { background-color: var(--vscode-activityWarningBadge-background);
    color: var(--vscode-activityWarningBadge-foreground); }
.activity.top .activity-badge { right: var(--space-1); top: auto; bottom: var(--space-1); min-width: var(--size-badge-s);
    height: var(--size-badge-s); border-radius: var(--radius-badge-s); line-height: var(--line-badge-s); }
#tooltip { display: none; position: absolute; padding: var(--space-2) var(--space-3); max-width: var(--size-popup-max);
    font-size: var(--font-small); background-color: var(--vscode-editorHoverWidget-background);
    color: var(--vscode-editorHoverWidget-foreground);
    border: var(--border-width) var(--vscode-editorHoverWidget-border); border-radius: var(--radius-hover);
    pointer-events: none; filter: var(--vscode-shadow-lg); }
)rcss";

}
