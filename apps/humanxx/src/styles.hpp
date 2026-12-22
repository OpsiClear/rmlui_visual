#pragma once

namespace hx {

// Follows Workbench::theme_stylesheet(), whose tokens give every color and length here, and
// workbench_views_stylesheet, which draws the rv- controls. The shell bounds the panes, so nothing here asks for the
// window's size: a pane's contents wrap, shrink and scroll in whatever it gets. The body's classes name the current
// situation: orbit, fixed-scale, fixed-site, readout, inspect, offline, busy, empty or asking. Rules that depend on
// one of them live here, so the view only toggles classes.
//
// RmlUi expands shorthands that hold variables in no set order. Set border-width and border-color, never border, on
// an element whose border color changes.
inline constexpr char stylesheet[] = R"rcss(
body { position: absolute; left: 0; top: 0; width: 100%; height: 100%; margin: 0; font-size: var(--font-body);
    line-height: var(--line-body); color: var(--vscode-foreground); background-color: var(--vscode-editor-background); }
div { display: block; }
.pane { color: var(--vscode-editor-foreground); background-color: var(--vscode-editor-background); }
.pane.side { color: var(--vscode-sideBar-foreground); background-color: var(--vscode-sideBar-background); }
.ring { display: none; position: absolute; left: 0; top: 0; right: 0; bottom: 0; pointer-events: none;
    border-width: var(--border-width); border-color: var(--vscode-focusBorder); }
.pane:focus-visible > .ring { display: block; }
.scroll { box-sizing: border-box; padding: var(--space-3) var(--space-4); overflow: hidden auto; }

.heading { margin-bottom: var(--space-2); font-size: var(--font-caption); font-weight: bold;
    line-height: var(--line-tight); color: var(--vscode-sideBarSectionHeader-foreground); }
.title { font-weight: bold; word-break: break-word; }
.quiet { margin-top: var(--space-1); font-size: var(--font-small); line-height: var(--line-tight);
    word-break: break-word; color: var(--vscode-descriptionForeground); }
.actions { margin-top: var(--space-3); }

/* A press on a child would otherwise focus the child, which Enter and Space cannot activate. */
button > * { pointer-events: none; }
.choices { display: flex; flex-wrap: wrap; gap: var(--space-2); }
.choices button { display: block; box-sizing: border-box; flex: 1 1 40%; min-width: var(--size-rail-labeled);
    height: var(--size-control); padding: 0 var(--space-1); line-height: var(--line-control); text-align: center;
    white-space: nowrap; overflow: hidden; text-overflow: ellipsis; border-width: var(--border-width);
    border-color: var(--vscode-input-border); border-radius: var(--radius); cursor: pointer; tab-index: auto; }
.choices.three button { flex-basis: 30%; min-width: var(--size-touch-target); }
.choices button:hover { background-color: var(--vscode-toolbar-hoverBackground); }
.choices button.selected { color: var(--vscode-list-inactiveSelectionForeground);
    border-color: var(--vscode-focusBorder); background-color: var(--vscode-list-inactiveSelectionBackground); }
/* The selected choice has the same border color, so focus draws at twice the width. The shorter line keeps the text
   in place. */
.choices button:focus-visible { border-width: var(--border-indicator); border-color: var(--vscode-focusBorder);
    line-height: var(--line-detail); }

.nudge, .toggle { box-sizing: border-box; border-width: var(--border-width); border-color: transparent;
    border-radius: var(--radius); cursor: pointer; tab-index: auto; }
.nudge { flex: 0 0 var(--size-control); height: var(--size-control); color: var(--vscode-icon-foreground); }
.toggle { display: flex; align-items: center; gap: var(--space-3); width: 100%; min-height: var(--size-control);
    margin-top: var(--space-3); text-align: left; }
.toggle .rv-check { box-sizing: border-box; flex: 0 0 auto; width: var(--line-body); height: var(--line-body); }
.toggle-name { display: block; flex: 1 1 0; min-width: 0; word-break: break-word; }
.nudge:hover, .toggle:hover { background-color: var(--vscode-toolbar-hoverBackground); }
.nudge:focus-visible, .toggle:focus-visible { border-color: var(--vscode-focusBorder); }

.setting { margin-top: var(--space-3); }
.setting .choices { margin-top: var(--space-2); }
.setting-head { display: flex; flex-wrap: wrap; gap: 0 var(--space-3); font-size: var(--font-small);
    line-height: var(--line-tight); }
.setting-name { flex: 1 1 auto; color: var(--workbench-contrast-property-label); }
.setting-value { flex: 0 0 auto; white-space: nowrap; }
.track { display: flex; flex: 1 1 0; align-items: center; gap: var(--space-1); min-width: 0; }
/* The Inspector's slider. Transparent borders keep the full height of the row clickable around the painted rail. */
input.range { display: block; box-sizing: border-box; flex: 1 1 0; min-width: 0; height: var(--size-input);
    border-width: var(--border-indicator); border-color: transparent; border-radius: var(--radius); cursor: pointer;
    tab-index: auto; }
input.range slidertrack { display: block; height: var(--space-2); margin-left: var(--border-indicator);
    border-top: var(--space-3) transparent; border-bottom: var(--space-3) transparent;
    background-color: var(--workbench-contrast-property-secondary); }
input.range sliderbar { display: block; width: var(--size-check); height: var(--line-body); margin-top: 0;
    background-color: var(--workbench-contrast-property-thumb); }
input.range sliderbar:hover, input.range sliderbar:active { background-color: var(--workbench-contrast-property-focus); }
input.range sliderarrowdec, input.range sliderarrowinc { display: none; }
input.range:focus-visible { border-color: var(--workbench-contrast-property-focus); }

.chooser { height: 100%; }
.regions { margin-top: var(--space-2); }
.regions button:first-child { flex-basis: 100%; }
.section { margin-top: var(--space-5); }
.group { margin: var(--space-3) 0 var(--space-1); font-size: var(--font-small); line-height: var(--line-tight);
    color: var(--vscode-descriptionForeground); }
.prompt { position: absolute; left: 0; top: 0; right: 0; bottom: 0; border-top-width: var(--border-indicator);
    border-top-color: var(--vscode-notificationsWarningIcon-foreground);
    background-color: var(--vscode-sideBar-background); }
.question { margin-top: var(--space-2); word-break: break-word; }

/* A pane too short for the controls and a readable image scrolls. */
.well { display: flex; flex-direction: column; box-sizing: border-box; height: 100%;
    padding: var(--space-3) var(--space-4); overflow: hidden auto; }
.caption { display: flex; flex-wrap: wrap; gap: 0 var(--space-3); }
.place { color: var(--vscode-descriptionForeground); }
.picture { flex: 1 0 var(--size-menu-min); box-sizing: border-box; position: relative; overflow: hidden;
    margin: var(--space-2) 0; border-width: var(--border-width); border-color: var(--vscode-editorWidget-border); }
/* The crosshair takes this color. */
.image { position: absolute; left: 0; top: 0; right: 0; bottom: 0; color: var(--vscode-charts-blue); }
.mark { display: flex; align-items: center; justify-content: center; position: absolute; pointer-events: none;
    font-size: var(--font-small); font-weight: bold; }
.mark.top { left: 0; right: 0; top: var(--space-2); }
.mark.bottom { left: 0; right: 0; bottom: var(--space-2); }
.mark.left { top: 0; bottom: 0; left: var(--space-2); }
.mark.right { top: 0; bottom: 0; right: var(--space-2); }
.mark span, .updating { display: block; padding: 0 var(--space-2); border-radius: var(--radius-s);
    color: var(--vscode-editorWidget-foreground); background-color: var(--vscode-editorWidget-background); }
.updating { position: absolute; top: var(--space-2); right: var(--space-2); pointer-events: none;
    font-size: var(--font-small); }
.blank { display: flex; flex-direction: column; justify-content: center; gap: var(--space-3); box-sizing: border-box;
    position: absolute; left: 0; top: 0; right: 0; bottom: 0; padding: var(--space-5) 15%; overflow: hidden auto;
    text-align: center; }
.blank button { align-self: center; }
.foot { display: flex; flex-wrap: wrap; align-items: flex-start; gap: var(--space-1) var(--space-3);
    font-size: var(--font-small); line-height: var(--line-tight); color: var(--vscode-descriptionForeground); }
.facts { flex: 1 1 var(--size-menu-min); min-width: 0; word-break: break-word; }
.simulated { flex: 0 0 auto; padding: 0 var(--space-2); white-space: nowrap; border-width: var(--border-width);
    border-color: var(--vscode-editorWidget-border); border-radius: var(--radius-s); }

.navigator { display: flex; flex-wrap: wrap; align-items: center; gap: var(--space-2) var(--space-4);
    margin-top: var(--space-3); }
/* Sized to its text. At a fractional scale that can round to a hair too narrow, so it neither wraps nor clips. */
.planes { flex-wrap: nowrap; }
.planes button { flex: 0 1 auto; min-width: 0; padding: 0 var(--space-3); overflow: visible; }
.zoom { display: flex; flex: 0 0 auto; align-items: center; gap: var(--space-1); }
.zoom-value { flex: 0 0 var(--size-rail); text-align: center; white-space: nowrap; }
/* On one line where that leaves a usable track, which otherwise gets a line of its own. */
.slice { display: flex; flex: 1 1 var(--size-card-max-width); flex-wrap: wrap; align-items: center;
    gap: 0 var(--space-3); min-width: 0; }
.slice .setting-name { flex: 0 0 auto; }
/* Wide enough for "1722 mm" and "119.9 mm", so the track keeps its length while the slice moves. */
.slice .setting-value { flex: 0 0 var(--size-rail-labeled); }
.extent { display: flex; flex: 1 1 var(--size-menu-min); align-items: center; gap: var(--space-1); min-width: 0; }
.end { flex: 0 0 var(--size-check); text-align: center; color: var(--vscode-descriptionForeground); }
.mismatch { display: flex; align-items: center; gap: var(--space-2); }
.caution { color: var(--vscode-editorWarning-foreground); }

.details { display: flex; flex-direction: column; height: 100%; }
.protocol { flex: 1 1 0; min-height: 0; }
/* The reading keeps its place under the protocol, so a click on the image never moves a control. */
.reading { flex: 0 0 auto; max-height: 60%; border-top-width: var(--border-width);
    border-top-color: var(--vscode-sideBarSectionHeader-border); }
/* Docked along the bottom, the pane is too short for one above the other. */
.wide .details { flex-direction: row; }
.wide .reading { flex: 1 1 0; max-height: none; border-top-width: 0; }
body.readout .protocol { display: none; }
body.readout .reading { flex: 1 1 0; min-height: 0; max-height: none; border-top-width: 0; }
.rows { margin-top: var(--space-3); }
.row { display: flex; flex-wrap: wrap; gap: 0 var(--space-3); padding: var(--space-1) 0; font-size: var(--font-small);
    line-height: var(--line-tight); }
.row-label { flex: 1 1 auto; color: var(--workbench-contrast-property-label); }
.row-value { flex: 0 1 auto; margin-left: auto; text-align: right; word-break: break-word; }

scrollbarvertical { width: var(--size-scrollbar); }
scrollbarvertical sliderbar { width: var(--size-scrollbar); min-height: var(--space-5);
    background-color: var(--vscode-scrollbarSlider-background); }
scrollbarvertical sliderbar:hover { background-color: var(--vscode-scrollbarSlider-hoverBackground); }
scrollbarvertical sliderbar:active { background-color: var(--vscode-scrollbarSlider-activeBackground); }

/* Without a connection these controls cannot act. */
body.offline .chooser, body.offline .navigator, body.offline .comparison, body.offline .details {
    opacity: var(--opacity-disabled); pointer-events: none; focus: none; }
body.orbit .slice-only, body:not(.orbit) .orbit-only { display: none; }
body.fixed-scale .scaling, body.fixed-site .moving { display: none; }
body:not(.inspect) .inspect-only { display: none; }
body:not(.asking) .prompt { display: none; }
body:not(.empty) #blank { display: none; }
body:not(.busy) .updating, body.empty .updating, body.busy #reconnect { display: none; }
.hidden { display: none; }
)rcss";

}
