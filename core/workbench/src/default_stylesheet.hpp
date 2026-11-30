#pragma once

namespace rmlui_visual {

// These sheets use only the custom properties from design_tokens.hpp. Write a
// new value there instead of adding a literal here, and let body.light switch
// colors instead of adding a .light override rule.
inline constexpr char icon_stylesheet[] = R"rcss(
/* Material Symbols icons from "$(name)" tokens. The line height equals the icon size. */
.icon { display: inline-block; vertical-align: middle; font-family: "Material Symbols"; font-size: var(--size-icon-s); line-height: var(--size-icon-s);
    width: var(--size-icon-s); height: var(--size-icon-s); text-align: center; font-weight: normal; }
/* A control whose glyph is one icon centers the icon box, so the result never depends on the text font's metrics. */
body button.has-icon { display: flex; align-items: center; justify-content: center; }
.activity .icon { font-size: var(--size-icon-l); line-height: var(--size-icon-l); width: var(--size-icon-l); height: var(--size-icon-l); }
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
    background-color: var(--color-surface); pointer-events: auto; }
.workbench-view-header .view-header-row { display: flex; flex-wrap: wrap; align-items: center; }
.workbench-view-header.compact .view-header-row { flex-wrap: nowrap; overflow: hidden; }
.workbench-view-header.compact .overflowed { display: none; }
.workbench-view-header.compact .view-menu { text-align: center; }
.workbench-view-header .view-header-spacer { display: none; }
.workbench-view-header.compact .view-header-spacer { display: block; flex: 1; min-width: 0; pointer-events: none; }
/* A tab is a control-height button whose indicator-width top border carries the selection. */
.workbench-view-header button { display: block; width: auto; height: var(--size-header); max-width: 100%;
    box-sizing: border-box; flex-shrink: 0; line-height: var(--line-tab); padding: 0 var(--space-3);
    font-size: var(--font-body); text-align: left; white-space: nowrap; overflow: hidden; text-overflow: ellipsis;
    border: var(--border-width) transparent; border-top-width: var(--border-indicator); border-radius: 0;
    cursor: pointer; pointer-events: auto; tab-index: auto; }
.workbench-view-header button:hover, .workbench-view-header button.view-tab.selected { background-color: var(--color-hover); }
.workbench-view-header button.view-tab.selected { border-top-color: var(--color-accent); }
.workbench-view-header button.editor-tab { color: var(--color-fg-muted); padding: 0 var(--space-2) 0 var(--space-tab); border-right: 0; }
.workbench-view-header button.editor-tab:hover { color: var(--color-fg); background-color: var(--color-hover); }
.workbench-view-header button.editor-tab.selected { color: var(--color-fg); background-color: var(--color-bg);
    border-top-color: var(--color-accent); }
.workbench-view-header button.view-command, .workbench-view-header button.view-menu,
.workbench-view-header button.view-order { height: var(--size-control);
    border-top-width: var(--border-width); line-height: var(--line-control); border-radius: var(--radius-l);
    background-color: transparent; }
.workbench-view-header button.stack-section { height: var(--size-row); line-height: var(--line-row);
    border-top-width: var(--border-width); }
.workbench-view-header button.view-command:hover { background-color: var(--color-hover); }
.workbench-view-header button.view-close { width: var(--size-tab-close); height: var(--size-header);
    line-height: var(--line-tab); margin: 0; font-size: var(--font-icon);
    padding: 0; border: var(--border-width) transparent;
    border-top-width: var(--border-indicator); border-right: var(--border-width) var(--color-border); border-radius: 0;
    color: transparent; text-align: center; background-color: transparent; }
.workbench-view-header button.view-close.active-tab { background-color: var(--color-bg); border-top-color: var(--color-accent);
    color: var(--color-fg); }
.workbench-view-header button.view-close:hover,
.workbench-view-header button.view-close.active-tab:hover { background-color: var(--color-hover); color: var(--color-fg); }
.workbench-view-header button.view-close.dirty { color: var(--color-accent); }
.workbench-view-header button:disabled { opacity: var(--opacity-disabled); cursor: unavailable; }
.workbench-view-header scrollbarvertical, .activity-views scrollbarvertical,
.workbench-collection scrollbarvertical { width: var(--size-scrollbar); pointer-events: auto; }
.activity-views scrollbarhorizontal { height: var(--size-scrollbar); pointer-events: auto; }
.workbench-view-header scrollbarvertical sliderbar, .activity-views scrollbarvertical sliderbar,
.workbench-collection scrollbarvertical sliderbar { width: var(--size-scrollbar); min-height: var(--space-5); }
.activity-views scrollbarhorizontal sliderbar { height: var(--size-scrollbar); min-width: var(--space-5); }
.workbench-view-header sliderbar, .activity-views sliderbar, .workbench-collection sliderbar {
    border-radius: var(--radius); background-color: var(--color-scrollbar); pointer-events: auto; }
.workbench-view-header sliderbar:hover, .workbench-view-header sliderbar:active,
.activity-views sliderbar:hover, .activity-views sliderbar:active,
.workbench-collection sliderbar:hover, .workbench-collection sliderbar:active {
    background-color: var(--color-scrollbar-active); }
#tooltip { z-index: 1; }
.keyboard-navigation .workbench-view-header button:focus { border-color: var(--color-accent); }
.workbench-view-header.command-center { overflow: hidden; padding: 0; background-color: transparent; border-width: 0; }
.workbench-view-header.command-center .view-header-row { flex-wrap: nowrap; }
.workbench-view-header.command-center button { height: var(--size-row); line-height: var(--line-row); margin: 0;
    font-size: var(--font-small); border: var(--border-width) var(--color-border-strong); border-radius: 0;
    text-align: center; background-color: var(--color-bg); color: var(--color-fg-muted); }
.workbench-view-header.command-center button:first-child { border-radius: var(--radius) 0 0 var(--radius); }
.workbench-view-header.command-center button:last-child { border-radius: 0 var(--radius) var(--radius) 0;
    margin-left: 0; border-left-width: 0; background-color: var(--color-surface); }
.workbench-view-header.command-center button:hover { background-color: var(--color-hover); color: var(--color-fg);
    border-color: var(--color-accent); }
.keyboard-navigation .workbench-view-header.command-center button:focus { border-color: var(--color-accent); }
.workbench-view-drop { position: absolute; box-sizing: border-box; pointer-events: none; z-index: 2;
    border: var(--border-indicator) var(--color-accent); background-color: var(--color-accent-wash); }
.workbench-view-sash, .workbench-sash { position: absolute; pointer-events: none; background-color: var(--color-border); }
.workbench-sash.hovered, .workbench-sash.active,
.workbench-view-sash.hovered, .workbench-view-sash.active { background-color: var(--color-accent); }
/* Compact buttons sit inside a row: one tight line plus their borders. */
.workbench-breadcrumbs { position: absolute; box-sizing: border-box; display: flex; align-items: center;
    height: var(--size-row); overflow: hidden; padding: 0 var(--space-2); background-color: var(--color-bg);
    border-bottom: var(--border-width) var(--color-border); pointer-events: auto; }
.workbench-breadcrumbs button { width: auto; height: auto; line-height: var(--line-tight); margin: 0; padding: 0 var(--space-2);
    font-size: var(--font-small); color: var(--color-fg-muted); border: var(--border-width) transparent;
    border-radius: var(--radius); cursor: pointer; pointer-events: auto; tab-index: auto; }
.workbench-breadcrumbs button:hover { color: var(--color-fg); background-color: var(--color-hover); }
.workbench-breadcrumbs .breadcrumb-sep { font-size: var(--font-small); color: var(--color-fg-muted); padding: 0 var(--space-1);
    pointer-events: none; }
.workbench-overlay { position: absolute; box-sizing: border-box; z-index: 3; padding: var(--space-3) var(--space-4);
    max-width: var(--size-popup-max); background-color: var(--color-surface); color: var(--color-fg);
    border: var(--border-width) var(--color-border-strong); border-left-width: var(--border-indicator);
    border-left-color: var(--color-accent); border-radius: var(--radius); pointer-events: auto; }
.workbench-overlay.warning { border-left-color: var(--color-warning); }
.workbench-overlay.error { border-left-color: var(--color-danger); }
.workbench-overlay .overlay-head { display: flex; align-items: center; margin-bottom: var(--space-2); }
.workbench-overlay .overlay-title { flex: 1; font-size: var(--font-body); font-weight: bold; }
.workbench-overlay .overlay-message { font-size: var(--font-small); line-height: var(--line-tight); margin-bottom: var(--space-3); }
.workbench-overlay .overlay-actions { display: flex; flex-wrap: wrap; }
.workbench-overlay button { width: auto; height: var(--size-row); line-height: var(--line-row); padding: 0 var(--space-3);
    margin-right: var(--space-2); font-size: var(--font-small); border: var(--border-width) var(--color-border);
    border-radius: var(--radius); background-color: var(--color-bg); color: var(--color-fg); cursor: pointer;
    pointer-events: auto; tab-index: auto; }
.workbench-overlay button:hover { background-color: var(--color-hover); border-color: var(--color-fg-muted); }
.workbench-overlay button.primary { background-color: var(--color-accent-fill); border-color: var(--color-accent-fill);
    color: var(--color-on-accent-fill); }
.workbench-overlay button.primary:hover { border-color: var(--color-accent); }
.workbench-overlay button.overlay-close { margin-right: 0; padding: 0 var(--space-2); border-color: transparent;
    background-color: transparent; }
.workbench-overlay button.overlay-close:hover { background-color: var(--color-hover); }
.workbench-action-bar { position: absolute; box-sizing: border-box; display: flex; align-items: center; pointer-events: auto; }
.workbench-action-bar button { width: auto; height: var(--size-row); line-height: var(--line-row); padding: 0 var(--space-2);
    margin: 0 var(--space-1) 0 0; font-size: var(--font-small); border: var(--border-width) transparent;
    border-radius: var(--radius); cursor: pointer; pointer-events: auto; tab-index: auto; }
)rcss";

inline constexpr char collection_stylesheet[] = R"rcss(
.workbench-collection { position: absolute; box-sizing: border-box; overflow-y: auto;
    border: var(--border-width) var(--color-border); border-radius: var(--radius-s); color: var(--color-fg);
    background-color: var(--color-bg); pointer-events: auto; }
.workbench-collection .collection-content { display: block; position: relative; pointer-events: none; }
/* A one-line row is exactly --size-row: one row line plus its borders. */
.workbench-collection .collection-row { position: absolute; left: 0; width: 100%; box-sizing: border-box; pointer-events: auto;
    margin: 0; padding: 0 var(--space-3); line-height: var(--line-row); font-size: var(--font-body); text-align: left;
    white-space: nowrap; overflow: hidden; border: var(--border-width) transparent; color: var(--color-fg); }
.workbench-collection .collection-row:hover, .workbench-collection .collection-row.selected { background-color: var(--color-hover); }
.workbench-collection .collection-row.selected { border-left-color: var(--color-accent); }
.keyboard-navigation .workbench-collection .collection-row:focus { border-color: var(--color-accent); }
.workbench-collection .collection-title, .workbench-collection .collection-detail { display: block;
    overflow: hidden; text-overflow: ellipsis; pointer-events: none; }
.workbench-collection .collection-detail { font-size: var(--font-small); line-height: var(--line-tight);
    padding-bottom: var(--space-1); opacity: var(--opacity-secondary); }
.workbench-collection .collection-progress { position: absolute; display: block; left: var(--space-3); right: var(--space-3);
    bottom: var(--space-1); height: var(--border-indicator); pointer-events: none; background-color: var(--color-border); }
.workbench-collection .collection-progress span { display: block; height: 100%; background-color: var(--color-accent); }
.workbench-collection .collection-progress .indeterminate { width: 24%; margin-left: 38%; }
.workbench-collection .collection-tree-line { display: flex; align-items: center; width: 100%; }
.workbench-collection .collection-line { display: flex; align-items: center; width: 100%; }
.workbench-collection .collection-line .collection-title { flex: 1; min-width: 0; }
.workbench-collection .collection-badge { display: block; flex-shrink: 0; margin-left: var(--space-3); padding: 0 var(--space-2);
    min-width: var(--size-badge); box-sizing: border-box; border-radius: var(--radius-badge); font-size: var(--font-caption);
    line-height: var(--line-badge); text-align: center; border: var(--border-width) var(--color-border-strong);
    background-color: var(--color-surface); color: var(--color-fg-muted); pointer-events: none; }
body.contrast .workbench-collection .collection-badge { border-color: var(--workbench-contrast-text);
    background-color: var(--workbench-contrast-window); color: var(--workbench-contrast-text); }
body.contrast .workbench-collection .collection-row.selected .collection-badge,
body.contrast .workbench-collection .collection-row:hover .collection-badge {
    border-color: var(--workbench-contrast-highlight-text); color: var(--workbench-contrast-highlight-text);
    background-color: var(--workbench-contrast-highlight); }
.workbench-collection .collection-disclosure { display: block; flex: 0 0 var(--size-icon-s); text-align: center;
    margin-right: var(--space-1); cursor: pointer; pointer-events: auto; }
.workbench-collection .collection-swatch { display: block; flex: 0 0 var(--size-swatch); height: var(--size-swatch);
    margin-right: var(--space-2); border-radius: var(--radius-s); }
.workbench-collection .collection-tree-line .collection-title { flex: 1; min-width: 0; }
.workbench-collection .collection-tree-line .collection-detail { flex: 0 0 28%; min-width: 0;
    margin-left: var(--space-3); padding-bottom: 0; text-align: right; }
.workbench-collection .collection-status { padding: var(--space-3); font-size: var(--font-body); line-height: var(--line-body);
    word-break: break-word; border: var(--border-width) transparent; tab-index: auto; }
.workbench-collection .collection-status.error { color: var(--color-danger); }
.keyboard-navigation .workbench-collection .collection-status:focus { border-color: var(--color-accent); }
.workbench-collection .collection-empty-action { width: auto; height: auto; max-width: 100%;
    padding: 0 var(--space-3); margin: 0 0 var(--space-3) var(--space-3); line-height: var(--line-row);
    word-break: break-word; color: var(--color-fg); background-color: var(--color-hover); }
.keyboard-navigation .workbench-collection .collection-empty-action:focus { border-color: var(--color-accent); }
body.contrast .workbench-collection .collection-progress { background-color: var(--workbench-contrast-window); }
body.contrast .workbench-collection .collection-progress span { background-color: var(--workbench-contrast-text); }
)rcss";

inline constexpr char default_stylesheet[] = R"rcss(
body { position: absolute; width: 100%; height: 100%; margin: 0; pointer-events: none; font-size: var(--font-body); }
.activity { position: absolute; display: flex; flex-direction: column; width: var(--size-rail);
    background-color: var(--color-surface-rail); }
.activity.top { flex-direction: row; width: 100%; height: var(--size-control); }
.activity.hidden { display: none; }
.activity-views { flex: 1; min-height: 0; overflow-y: auto; }
.activity.top .activity-views { display: flex; flex-direction: row; overflow-y: hidden; overflow-x: auto; }
.activity-utilities { flex-shrink: 0; }
.activity.top .activity-utilities { display: flex; flex-direction: row; }
.toolbar { position: absolute; display: flex; flex-wrap: wrap; padding: var(--space-2); box-sizing: border-box;
    background-color: var(--color-surface); }
.toolbar-group { display: flex; flex-wrap: wrap; align-items: center; max-width: 100%; padding: 0 var(--space-2); }
button { position: relative; display: block; box-sizing: border-box; width: var(--size-control); height: var(--size-control);
    line-height: var(--line-control); text-align: center; color: var(--color-fg); background-color: transparent;
    border: var(--border-width) transparent; border-radius: var(--radius-l); cursor: pointer; pointer-events: auto; tab-index: auto; }
.toolbar button { margin: 0 var(--space-1) 0 0; }
.toolbar-divider { display: block; flex-shrink: 0; align-self: center; width: var(--border-width);
    height: var(--size-toolbar-separator); margin: 0 var(--space-2); background-color: var(--color-border); }
button:hover, button.selected { background-color: var(--color-hover); }
.keyboard-navigation button:focus { border-color: var(--color-accent); }
button:disabled { opacity: var(--opacity-disabled); cursor: unavailable; }
/* Icons center on their button with auto margins, so a size change never needs new offsets. */
.control-icon { display: block; position: absolute; left: 0; right: 0; top: 0; bottom: 0; margin: auto;
    width: var(--size-icon-s); height: var(--size-icon-s); pointer-events: none; }
/* Activity destinations: muted at rest, full contrast when selected or hovered. */
.activity button { width: 100%; height: var(--size-rail); font-size: var(--font-glyph-l); line-height: var(--line-rail);
    border-radius: 0; color: var(--color-fg-muted); }
.activity button.selected { color: var(--color-fg); background-color: transparent; }
.activity button:hover { color: var(--color-fg); background-color: var(--color-hover); }
.activity .control-icon { width: var(--size-icon-l); height: var(--size-icon-l); }
.activity.top button { width: var(--size-control); height: 100%; font-size: var(--font-glyph-m); line-height: var(--line-control); }
.activity.top .control-icon { width: var(--size-icon-m); height: var(--size-icon-m); }
/* The marker sits outside the icon layout so selection never moves the glyph. It spans the icon. */
.activity .active-indicator { display: none; position: absolute; left: 0; top: 0; bottom: 0; margin: auto 0;
    width: var(--border-indicator); height: var(--size-icon-l); border-radius: var(--radius-indicator);
    background-color: var(--color-accent); pointer-events: none; }
.activity button.selected .active-indicator { display: block; }
.activity.right .active-indicator { left: auto; right: 0; }
.activity.top .active-indicator { left: 0; right: 0; top: auto; bottom: 0; margin: 0 auto;
    width: var(--size-icon-m); height: var(--border-indicator); }
.activity .activity-badge { position: absolute; right: var(--space-3); top: var(--space-6); bottom: auto; min-width: var(--size-badge);
    height: var(--size-badge); box-sizing: border-box; padding: 0 var(--space-1); border: var(--border-width) transparent;
    border-radius: var(--radius-badge); font-size: var(--font-micro); font-weight: bold; line-height: var(--line-badge); text-align: center;
    pointer-events: none; background-color: var(--color-accent); color: var(--color-on-badge); }
.activity .activity-badge.alert { background-color: var(--color-warning); }
.activity.top .activity-badge { right: var(--space-1); top: auto; bottom: var(--space-1); min-width: var(--size-badge-s);
    height: var(--size-badge-s); border-radius: var(--radius-badge-s); line-height: var(--line-badge-s); }
#tooltip { display: none; position: absolute; padding: var(--space-2) var(--space-3); max-width: var(--size-popup-max);
    font-size: var(--font-small); background-color: var(--color-surface); color: var(--color-fg);
    border: var(--border-width) var(--color-border); border-radius: var(--radius-hover); pointer-events: none; }
)rcss";

}
