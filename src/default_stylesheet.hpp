#pragma once

namespace rmlui_visual {

inline constexpr char view_header_stylesheet[] = R"rcss(
.toolbar.compact-toolbar { flex-wrap: nowrap; align-items: center; overflow: hidden; }
.toolbar.compact-toolbar .toolbar-group { flex-wrap: nowrap; flex-shrink: 0; padding: 0; min-width: 0; }
.toolbar.compact-toolbar .toolbar-divider, .toolbar.compact-toolbar .overflowed { display: none; }
.toolbar.compact-toolbar button { margin-bottom: 0; }
.toolbar.compact-toolbar .toolbar-title { display: block; box-sizing: border-box; flex-shrink: 0;
    white-space: nowrap; overflow: hidden; text-overflow: ellipsis; padding-right: 6dp; pointer-events: auto; }
.toolbar.compact-toolbar .toolbar-more { font-size: 16dp; text-align: center; }
.workbench-view-header { position: absolute; box-sizing: border-box; padding: 0; overflow-y: auto; font-size: 13dp;
    background-color: #252526; border-bottom: 1dp #2b2d30; pointer-events: auto; }
.workbench-view-header .view-header-row { display: flex; flex-wrap: wrap; align-items: center; }
.workbench-view-header.compact .view-header-row { flex-wrap: nowrap; overflow: hidden; }
.workbench-view-header.compact .overflowed { display: none; }
.workbench-view-header.compact .view-menu { text-align: center; }
.workbench-view-header .view-header-spacer { display: none; }
.workbench-view-header.compact .view-header-spacer { display: block; flex: 1; min-width: 0; pointer-events: none; }
.workbench-view-header button { display: block; width: auto; height: 27dp; max-width: 100%;
    box-sizing: border-box; flex-shrink: 0; line-height: 24dp; padding: 0 8dp; font-size: 13dp;
    text-align: left; white-space: nowrap; overflow: hidden; text-overflow: ellipsis;
    border: 1dp transparent; border-top-width: 2dp; border-radius: 0; cursor: pointer; pointer-events: auto; tab-index: auto; }
.workbench-view-header button:hover, .workbench-view-header button.view-tab.selected { background-color: #2a2d2e; }
.workbench-view-header button.view-tab.selected { border-top-color: #72a4dc; }
.workbench-view-header button.editor-tab { color: #9da3ab; padding: 0 5dp 0 10dp; border-right: 0; }
.workbench-view-header button.editor-tab:hover { color: #e6e7e9; background-color: #2a2d2e; }
.workbench-view-header button.editor-tab.selected { color: #e6e7e9; background-color: #1f1f1f; border-top-color: #72a4dc; }
.workbench-view-header button.view-command { border-top-width: 1dp; border-radius: 3dp; background-color: transparent; }
.workbench-view-header button.view-command:hover { background-color: #2a2d2e; }
.workbench-view-header button.view-close { height: 27dp; line-height: 24dp; margin: 0; padding: 0 7dp 0 4dp;
    border: 1dp transparent; border-top-width: 2dp; border-right: 1dp #242629; border-radius: 0;
    color: transparent; text-align: center; background-color: transparent; }
.workbench-view-header button.view-close.active-tab { background-color: #1f1f1f; border-top-color: #72a4dc; color: #e6e7e9; }
.workbench-view-header button.view-close:hover,
.workbench-view-header button.view-close.active-tab:hover { background-color: #2a2d2e; color: #e6e7e9; }
.workbench-view-header button.view-close.dirty { color: #72a4dc; }
.workbench-view-header button:disabled { opacity: 0.45; cursor: unavailable; }
.workbench-view-header scrollbarvertical, .activity-views scrollbarvertical,
.workbench-collection scrollbarvertical { width: 7dp; pointer-events: auto; }
.activity-views scrollbarhorizontal { height: 7dp; pointer-events: auto; }
.workbench-view-header scrollbarvertical sliderbar, .activity-views scrollbarvertical sliderbar,
.workbench-collection scrollbarvertical sliderbar { width: 7dp; min-height: 16dp; }
.activity-views scrollbarhorizontal sliderbar { height: 7dp; min-width: 16dp; }
.workbench-view-header sliderbar, .activity-views sliderbar, .workbench-collection sliderbar {
    border-radius: 3dp; background-color: rgba(157,163,171,0.22); pointer-events: auto; }
.workbench-view-header sliderbar:hover, .workbench-view-header sliderbar:active,
.activity-views sliderbar:hover, .activity-views sliderbar:active,
.workbench-collection sliderbar:hover, .workbench-collection sliderbar:active {
    background-color: rgba(157,163,171,0.55); }
.light .workbench-view-header sliderbar, .light .activity-views sliderbar,
.light .workbench-collection sliderbar { background-color: rgba(89,96,105,0.22); }
.light .workbench-view-header sliderbar:hover, .light .workbench-view-header sliderbar:active,
.light .activity-views sliderbar:hover, .light .activity-views sliderbar:active,
.light .workbench-collection sliderbar:hover, .light .workbench-collection sliderbar:active {
    background-color: rgba(89,96,105,0.55); }
#tooltip { z-index: 1; }
.light .workbench-view-header { background-color: #f3f3f3; border-bottom-color: #e2e5e9; }
.light .workbench-view-header button:hover, .light .workbench-view-header button.view-tab.selected { background-color: #e8eaed; }
.light .workbench-view-header button.view-tab.selected { border-top-color: #005a9e; }
.light .workbench-view-header button.editor-tab { color: #596069; border-right: 0; }
.light .workbench-view-header button.editor-tab:hover { color: #1f2328; background-color: #e8eaed; }
.light .workbench-view-header button.editor-tab.selected { color: #1f2328; background-color: #ffffff; border-top-color: #005a9e; }
.light .workbench-view-header button.view-command:hover { background-color: #e8eaed; }
.light .workbench-view-header button.view-close { color: transparent; border-right-color: #ebedf0; }
.light .workbench-view-header button.view-close.active-tab { background-color: #ffffff; border-top-color: #005a9e; color: #1f2328; }
.light .workbench-view-header button.view-close:hover,
.light .workbench-view-header button.view-close.active-tab:hover { background-color: #e8eaed; color: #1f2328; }
.light .workbench-view-header button.view-close.dirty { color: #005a9e; }
.keyboard-navigation .workbench-view-header button:focus { border-color: #72a4dc; }
.light.keyboard-navigation .workbench-view-header button:focus { border-color: #005a9e; }
.workbench-view-header.command-center { overflow: hidden; padding: 0; background-color: transparent; border-width: 0; }
.workbench-view-header.command-center .view-header-row { flex-wrap: nowrap; }
.workbench-view-header.command-center button { height: 22dp; line-height: 20dp; margin: 0; font-size: 12dp;
    border: 1dp #3c3f44; border-radius: 0; text-align: center; background-color: #222325; color: #9da3ab; }
.workbench-view-header.command-center button:first-child { border-radius: 6dp 0 0 6dp; }
.workbench-view-header.command-center button:last-child { border-radius: 0 6dp 6dp 0; margin-left: 0; border-left-width: 0;
    background-color: #252526; }
.workbench-view-header.command-center button:hover { background-color: #2a2d2e; color: #e6e7e9; border-color: #72a4dc; }
.light .workbench-view-header.command-center { background-color: transparent; }
.light .workbench-view-header.command-center button { border-color: #c5cbd3; background-color: #ffffff; color: #596069; }
.light .workbench-view-header.command-center button:last-child { background-color: #f3f3f3; }
.light .workbench-view-header.command-center button:hover { background-color: #e8eaed; color: #1f2328; border-color: #005a9e; }
.keyboard-navigation .workbench-view-header.command-center button:focus { border-color: #72a4dc; }
.light.keyboard-navigation .workbench-view-header.command-center button:focus { border-color: #005a9e; }
.workbench-view-drop { position: absolute; box-sizing: border-box; pointer-events: none;
    z-index: 2; border: 2dp #58a6ff; background-color: rgba(88,166,255,0.17); }
.light .workbench-view-drop { border-color: #005a9e; background-color: rgba(0,90,158,0.17); }
.workbench-view-sash, .workbench-sash { position: absolute; pointer-events: none; background-color: #2b2d30; }
.workbench-sash.hovered, .workbench-sash.active,
.workbench-view-sash.hovered, .workbench-view-sash.active { background-color: #58a6ff; }
.light .workbench-sash, .light .workbench-view-sash { background-color: #e2e5e9; }
.light .workbench-sash.hovered, .light .workbench-sash.active,
.light .workbench-view-sash.hovered, .light .workbench-view-sash.active { background-color: #005a9e; }
.workbench-breadcrumbs { position: absolute; box-sizing: border-box; display: flex; align-items: center;
    height: 22dp; overflow: hidden; padding: 0 6dp; background-color: #1f1f1f;
    border-bottom: 1dp #2b2d30; pointer-events: auto; }
.workbench-breadcrumbs button { width: auto; height: 20dp; line-height: 18dp; margin: 0 1dp; padding: 0 5dp;
    font-size: 12dp; color: #9da3ab; border: 1dp transparent; border-radius: 3dp; cursor: pointer; pointer-events: auto; tab-index: auto; }
.workbench-breadcrumbs button:hover { color: #e6e7e9; background-color: #2a2d2e; }
.workbench-breadcrumbs .breadcrumb-sep { font-size: 12dp; color: #9da3ab; padding: 0 2dp; pointer-events: none; }
.light .workbench-breadcrumbs { background-color: #ffffff; border-bottom-color: #e2e5e9; }
.light .workbench-breadcrumbs button, .light .workbench-breadcrumbs .breadcrumb-sep { color: #596069; }
.light .workbench-breadcrumbs button:hover { color: #1f2328; background-color: #e8eaed; }
.workbench-overlay { position: absolute; box-sizing: border-box; z-index: 3; padding: 10dp 12dp; max-width: 340dp;
    background-color: #252526; color: #e6e7e9; border: 1dp #3c3f44; border-left-width: 3dp; border-left-color: #72a4dc;
    border-radius: 6dp; pointer-events: auto; }
.workbench-overlay.warning { border-left-color: #d29922; }
.workbench-overlay.error { border-left-color: #f47067; }
.workbench-overlay .overlay-head { display: flex; align-items: center; margin-bottom: 4dp; }
.workbench-overlay .overlay-title { flex: 1; font-size: 13dp; font-weight: bold; }
.workbench-overlay .overlay-message { font-size: 12dp; line-height: 16dp; margin-bottom: 6dp; }
.workbench-overlay .overlay-actions { display: flex; flex-wrap: wrap; }
.workbench-overlay button { width: auto; height: 22dp; line-height: 20dp; padding: 0 8dp; margin-right: 4dp;
    font-size: 12dp; border: 1dp #2b2d30; border-radius: 3dp; background-color: #1f1f1f; color: #e6e7e9; cursor: pointer; pointer-events: auto; tab-index: auto; }
.workbench-overlay button:hover { background-color: #2a2d2e; border-color: #9da3ab; }
.workbench-overlay button.primary { background-color: #005a9e; border-color: #005a9e; color: #ffffff; }
.workbench-overlay button.overlay-close { margin-right: 0; padding: 0 5dp; border-color: transparent; background-color: transparent; }
.light .workbench-overlay { background-color: #f3f3f3; color: #1f2328; border-color: #c5cbd3; border-left-color: #005a9e; }
.light .workbench-overlay.warning { border-left-color: #9a6700; }
.light .workbench-overlay.error { border-left-color: #cf222e; }
.light .workbench-overlay button { background-color: #ffffff; color: #1f2328; border-color: #e2e5e9; }
.light .workbench-overlay button:hover { background-color: #e8eaed; border-color: #596069; }
.light .workbench-overlay button.overlay-close { background-color: transparent; border-color: transparent; }
.light .workbench-overlay button.primary { background-color: #005a9e; color: #ffffff; }
.workbench-overlay button.primary:hover { border-color: #58a6ff; }
.workbench-overlay button.overlay-close:hover { background-color: #2a2d2e; }
.light .workbench-overlay button.overlay-close:hover { background-color: #e8eaed; }
.workbench-action-bar { position: absolute; box-sizing: border-box; display: flex; align-items: center; pointer-events: auto; }
.workbench-action-bar button { width: auto; height: 22dp; line-height: 20dp; padding: 0 6dp; margin: 0 1dp;
    font-size: 12dp; border: 1dp transparent; border-radius: 3dp; cursor: pointer; pointer-events: auto; tab-index: auto; }
)rcss";

inline constexpr char collection_stylesheet[] = R"rcss(
.workbench-collection { position: absolute; box-sizing: border-box; overflow-y: auto;
    border: 1dp #2b2d30; border-radius: 3dp; color: #e6e7e9;
    background-color: #1f1f1f; pointer-events: auto; }
.workbench-collection .collection-content { display: block; position: relative; pointer-events: none; }
.workbench-collection .collection-row { position: absolute; left: 0; width: 100%; box-sizing: border-box; pointer-events: auto;
    margin: 0; padding: 3dp 7dp; line-height: 18dp; font-size: 14dp; text-align: left;
    white-space: nowrap; overflow: hidden; border: 1dp transparent; color: #e6e7e9; }
.workbench-collection .collection-row:hover, .workbench-collection .collection-row.selected { background-color: #2a2d2e; }
.workbench-collection .collection-row.selected { border-left-color: #58a6ff; }
.keyboard-navigation .workbench-collection .collection-row:focus { border-color: #58a6ff; }
.workbench-collection .collection-title, .workbench-collection .collection-detail { display: block;
    overflow: hidden; text-overflow: ellipsis; pointer-events: none; }
.workbench-collection .collection-detail { font-size: 12dp; opacity: .82; }
.workbench-collection .collection-progress { position: absolute; display: block; left: 7dp; right: 7dp;
    bottom: 2dp; height: 3dp; pointer-events: none; background-color: #2b2d30; }
.workbench-collection .collection-progress span { display: block; height: 100%; background-color: #58a6ff; }
.workbench-collection .collection-progress .indeterminate { width: 24%; margin-left: 38%; }
.light .workbench-collection .collection-progress { background-color: #e2e5e9; }
.light .workbench-collection .collection-progress span { background-color: #005a9e; }
.workbench-collection .collection-tree-line { display: flex; align-items: center; width: 100%; }
.workbench-collection .collection-line { display: flex; align-items: center; width: 100%; }
.workbench-collection .collection-line .collection-title { flex: 1; min-width: 0; }
.workbench-collection .collection-badge { display: block; flex-shrink: 0; margin-left: 6dp; padding: 0 5dp;
    border-radius: 7dp; font-size: 11dp; line-height: 15dp; border: 1dp #3c3f44;
    background-color: #252526; color: #9da3ab; pointer-events: none; }
.light .workbench-collection .collection-badge { border-color: #c5cbd3; background-color: #f3f3f3; color: #596069; }
body.contrast .workbench-collection .collection-badge { border-color: var(--workbench-contrast-text);
    background-color: var(--workbench-contrast-window); color: var(--workbench-contrast-text); }
body.contrast .workbench-collection .collection-row.selected .collection-badge,
body.contrast .workbench-collection .collection-row:hover .collection-badge {
    border-color: var(--workbench-contrast-highlight-text); color: var(--workbench-contrast-highlight-text);
    background-color: var(--workbench-contrast-highlight); }
.workbench-collection .collection-disclosure { display: block; flex: 0 0 16dp; text-align: center;
    margin-right: 2dp; cursor: pointer; pointer-events: auto; }
.workbench-collection .collection-swatch { display: block; flex: 0 0 9dp; height: 9dp;
    margin-right: 6dp; }
.workbench-collection .collection-tree-line .collection-title { flex: 1; min-width: 0; }
.workbench-collection .collection-tree-line .collection-detail { flex: 0 0 28%; min-width: 0;
    margin-left: 6dp; text-align: right; }
.workbench-collection .collection-status { padding: 6dp 7dp; font-size: 14dp; line-height: 18dp;
    word-break: break-word; border: 1dp transparent; tab-index: auto; }
.workbench-collection .collection-status.error { color: #ffb0a8; }
.keyboard-navigation .workbench-collection .collection-status:focus { border-color: #58a6ff; }
.workbench-collection .collection-empty-action { width: auto; height: auto; max-width: 100%;
    padding: 3dp 7dp; margin: 0 0 5dp 7dp; line-height: 18dp; word-break: break-word;
    color: #e6e7e9; background-color: #2a2d2e; }
.keyboard-navigation .workbench-collection .collection-empty-action:focus { border-color: #58a6ff; }
.light .workbench-collection .collection-empty-action { color: #1f2328; background-color: #e8eaed; }
.light.keyboard-navigation .workbench-collection .collection-empty-action:focus { border-color: #005a9e; }
body.contrast .workbench-collection .collection-progress { background-color: var(--workbench-contrast-window); }
body.contrast .workbench-collection .collection-progress span { background-color: var(--workbench-contrast-text); }
.light .workbench-collection { color: #1f2328; background-color: #ffffff; border-color: #e2e5e9; }
.light .workbench-collection .collection-row { color: #1f2328; }
.light .workbench-collection .collection-row:hover, .light .workbench-collection .collection-row.selected { background-color: #e8eaed; }
.light .workbench-collection .collection-row.selected { border-left-color: #005a9e; }
.light.keyboard-navigation .workbench-collection .collection-row:focus,
.light.keyboard-navigation .workbench-collection .collection-status:focus { border-color: #005a9e; }
.light .workbench-collection .collection-status.error { color: #992a24; }
)rcss";

inline constexpr char default_stylesheet[] = R"rcss(
body { position: absolute; width: 100%; height: 100%; margin: 0; pointer-events: none; }
.activity { position: absolute; display: flex; flex-direction: column; width: 48dp; background-color: #181818; }
.activity.top { flex-direction: row; width: 100%; height: 28dp; }
.activity.hidden { display: none; }
.activity-views { flex: 1; min-height: 0; overflow-y: auto; }
.activity.top .activity-views { display: flex; flex-direction: row; overflow-y: hidden; overflow-x: auto; }
.activity-utilities { flex-shrink: 0; }
.activity.top .activity-utilities { display: flex; flex-direction: row; }
.activity.top button { width: 32dp; height: 100%; font-size: 20dp; line-height: 26dp; }
/* The marker sits outside the icon layout so selection never moves the glyph. */
.activity .active-indicator { display: none; position: absolute; left: 0; top: 12dp; width: 2dp; height: 24dp;
    border-radius: 1dp; background-color: #72a4dc; pointer-events: none; }
.activity button.selected .active-indicator { display: block; }
.activity.right .active-indicator { left: auto; right: 0; }
.activity.top .active-indicator { left: 6dp; top: auto; bottom: 0; width: 18dp; height: 2dp; }
.toolbar { position: absolute; display: flex; flex-wrap: wrap; padding: 4dp; box-sizing: border-box; background-color: #252526; }
.toolbar-group { display: flex; flex-wrap: wrap; align-items: center; max-width: 100%; padding: 0 4dp; }
button { position: relative; display: block; box-sizing: border-box; width: 36dp; height: 34dp;
    line-height: 32dp; text-align: center; color: #e6e7e9; background-color: transparent;
    border: 1dp transparent; border-radius: 3dp; cursor: pointer; pointer-events: auto; tab-index: auto; }
.activity button { width: 100%; height: 48dp; font-size: 28dp; line-height: 46dp; border-radius: 0; color: #a5abb2; }
.toolbar button { margin: 1dp; }
button:hover, button.selected { background-color: #2a2d2e; }
.activity button.selected { color: #e6e7e9; background-color: transparent; }
.activity button:hover { color: #e6e7e9; background-color: #2a2d2e; }
.keyboard-navigation button:focus { border-color: #58a6ff; }
button:disabled { opacity: 0.45; cursor: unavailable; }
.control-icon { display: block; position: absolute; left: 9dp; top: 8dp; width: 18dp; height: 18dp; pointer-events: none; }
.activity .control-icon { left: 11dp; top: 11dp; width: 24dp; height: 24dp; }
.activity.top .control-icon { left: 5dp; top: 3dp; width: 20dp; height: 20dp; }
.activity .activity-badge { position: absolute; right: 5dp; bottom: 5dp; min-width: 14dp; height: 14dp;
    box-sizing: border-box; padding: 0 4dp; border-radius: 7dp; font-size: 10dp; line-height: 14dp;
    text-align: center; pointer-events: none; background-color: #72a4dc; color: #111214; }
.activity .activity-badge.alert { background-color: #d29922; color: #111214; }
.light .activity .activity-badge { background-color: #005a9e; color: #ffffff; }
.light .activity .activity-badge.alert { background-color: #9a6700; color: #ffffff; }
.activity.top .activity-badge { right: 2dp; bottom: 2dp; min-width: 12dp; height: 12dp;
    padding: 0 3dp; border-radius: 6dp; font-size: 9dp; line-height: 12dp; }
#tooltip { display: none; position: absolute; padding: 4dp 8dp; max-width: 300dp; background-color: #252526;
    color: #e6e7e9; border: 1dp #2b2d30; border-radius: 3dp; pointer-events: none; }
.light .activity { background-color: #f8f8f8; }
.light .toolbar { background-color: #f3f3f3; }
.light button { color: #1f2328; }
.light button:hover, .light button.selected { background-color: #e8eaed; }
.light .activity button { color: #596069; }
.light .activity button.selected { color: #1f2328; background-color: transparent; }
.light .activity button:hover { color: #1f2328; background-color: #e8eaed; }
.light .activity .active-indicator { background-color: #005a9e; }
.light.keyboard-navigation button:focus { border-color: #005a9e; }
.light #tooltip { color: #1f2328; background-color: #f3f3f3; border-color: #e2e5e9; }
)rcss";

}
