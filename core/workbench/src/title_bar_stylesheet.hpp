#pragma once

namespace rmlui_visual {

// The title bar, its menu bar and the command center pill, which every workbench document takes, a host's own
// document included. Colors come from the title bar, menu bar and command center IDs, and the window controls' hover
// fills from --window-control-hover and --window-close-hover, which the theme sheet writes for the theme type.
inline constexpr char title_bar_stylesheet[] = R"rcss(
.workbench-title-bar { position: absolute; left: 0; top: 0; box-sizing: border-box; display: flex;
    align-items: center; height: var(--size-header); overflow: hidden; font-size: var(--font-small);
    color: var(--vscode-titleBar-activeForeground); background-color: var(--vscode-titleBar-activeBackground);
    border-bottom: var(--border-width) var(--vscode-titleBar-border); pointer-events: auto; }
.workbench-title-bar .title-bar-app-icon { display: flex; align-items: center; justify-content: center; flex-shrink: 0;
    width: var(--size-header); height: 100%; }
.workbench-title-bar .title-bar-spacer { display: block; flex: 1; min-width: 0; height: 100%; }
.workbench-title-bar .title-bar-layout, .workbench-title-bar .title-bar-window { display: flex; align-items: center;
    flex-shrink: 0; height: 100%; }
.workbench-title-bar .title-bar-window.hidden { display: none; }
.workbench-title-bar button.title-bar-button { position: relative; display: flex; align-items: center;
    justify-content: center; box-sizing: border-box; margin: 0; padding: 0;
    color: var(--vscode-titleBar-activeForeground); background-color: transparent;
    border: var(--border-width) transparent; border-radius: 0;
    cursor: pointer; pointer-events: auto; tab-index: none; }
.workbench-title-bar button.title-bar-layout-control { width: var(--size-control); height: var(--size-control);
    border-radius: var(--radius-l); }
.workbench-title-bar button.title-bar-layout-control:hover {
    background-color: var(--vscode-toolbar-hoverBackground); }
.workbench-title-bar button.title-bar-toggle .icon { font-size: var(--size-icon-m);
    line-height: var(--size-icon-m); width: var(--size-icon-m); height: var(--size-icon-m);
    opacity: var(--opacity-secondary); }
.workbench-title-bar button.title-bar-toggle.checked .icon, .workbench-title-bar button.title-bar-toggle:hover .icon,
.workbench-title-bar button.title-bar-toggle:focus .icon, .workbench-title-bar button.title-bar-toggle:disabled .icon,
body.contrast .workbench-title-bar button.title-bar-toggle .icon { opacity: 1; }
.workbench-view-header .title-bar-indicator,
.workbench-title-bar .title-bar-indicator { display: none; position: absolute; left: 0; right: 0; bottom: 0;
    margin: 0 auto; width: var(--size-swatch); height: var(--border-indicator);
    background-color: var(--vscode-titleBar-activeForeground); pointer-events: none; }
.workbench-title-bar button.checked .title-bar-indicator { display: block; }
.workbench-title-bar button.window-control { width: var(--size-window-control); height: 100%; border-width: 0; }
.workbench-title-bar button.window-control:hover, .workbench-title-bar button.window-control.hover {
    background-color: var(--window-control-hover); }
.workbench-title-bar button.window-close:hover { background-color: var(--window-close-hover); }
.keyboard-navigation .workbench-title-bar button.title-bar-button:focus { border-color: var(--vscode-focusBorder); }
.keyboard-navigation .workbench-title-bar button.window-control:focus { border-width: var(--border-width); }
.workbench-title-bar button.title-bar-button:disabled { opacity: var(--opacity-disabled); cursor: unavailable; }
/* Menu bar titles: 13 px text in a 22 px button with 8 px sides. Hover, focus and an open menu fill it with the menubar
   selection colors, and only menubar.selectionBorder outlines it, which is empty outside high contrast. */
.workbench-title-bar .title-bar-menubar { display: flex; align-items: center; flex-shrink: 0; height: 100%; }
.workbench-title-bar button.menubar-title { display: block; flex-shrink: 0; width: auto; height: var(--size-control);
    padding: 0 var(--space-menubar); font-size: var(--font-body); line-height: var(--line-control); white-space: nowrap;
    text-align: center; border-radius: var(--radius-hover); }
.workbench-title-bar button.menubar-more { display: flex; width: var(--size-menubar-more); padding: 0; }
.workbench-title-bar button.menubar-title:hover, .workbench-title-bar button.menubar-title:focus,
.workbench-title-bar button.menubar-title.open { color: var(--vscode-menubar-selectionForeground);
    background-color: var(--vscode-menubar-selectionBackground); border-color: var(--vscode-menubar-selectionBorder); }
.keyboard-navigation .workbench-title-bar button.title-bar-button.menubar-title:focus {
    border-color: var(--vscode-menubar-selectionBorder); }
/* The command center is one pill: a search label and a palette button inside one commandCenter.border. */
.workbench-view-header.command-center { box-sizing: border-box; height: var(--size-control); padding: 0;
    overflow: hidden; font-size: var(--font-small); color: var(--vscode-commandCenter-foreground);
    background-color: transparent; border: var(--border-width) transparent; border-radius: var(--radius-l);
    --command-fill: var(--vscode-commandCenter-background); --command-edge: var(--vscode-commandCenter-border);
    decorator: rv-rounded-box(var(--command-fill) var(--command-edge) var(--vscode-titleBar-activeBackground)) border-box; }
.workbench-view-header.command-center:hover { color: var(--vscode-commandCenter-activeForeground);
    --command-fill: var(--vscode-commandCenter-activeBackground);
    --command-edge: var(--vscode-commandCenter-activeBorder); }
.workbench-view-header.command-center:hover button.view-command { color: var(--vscode-commandCenter-activeForeground); }
.workbench-view-header.command-center .view-header-row { flex-wrap: nowrap; height: 100%; }
.workbench-view-header.command-center button.view-command { height: 100%; margin: 0; padding: 0 var(--space-3);
    line-height: var(--line-body); font-size: var(--font-small); text-align: center;
    color: var(--vscode-commandCenter-foreground);
    background-color: transparent; border: var(--border-width) transparent; border-radius: var(--radius-l); }
.workbench-view-header.command-center button.view-command.has-icon { padding: 0; }
.workbench-view-header.command-center button.view-command:hover { background-color: transparent; }
.workbench-view-header.command-center button.view-command.has-icon:hover {
    background-color: var(--vscode-commandCenter-activeBackground); }
.workbench-view-header.command-center button.command-center-search .icon { font-size: var(--size-icon-search);
    line-height: var(--size-icon-search); width: var(--size-icon-search); height: var(--size-icon-search);
    margin-right: var(--space-2); }
.keyboard-navigation .workbench-view-header.command-center button.view-command:focus {
    border-color: var(--vscode-focusBorder); }
)rcss";

}
