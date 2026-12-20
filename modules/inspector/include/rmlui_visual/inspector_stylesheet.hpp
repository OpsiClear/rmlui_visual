#pragma once

namespace rmlui_visual {

// Stylesheet for the Inspector's native Controls pane (inspector.controls), appended to the host's content document
// after Workbench::theme_stylesheet() and studio_stylesheet. Uses only design metric tokens and --vscode-* color
// variables so theme changes and CheckDesignTokens remain satisfied.
inline constexpr char inspector_stylesheet[] = R"rcss(
.controls-pane { display: block; box-sizing: border-box; overflow-y: auto;
    font-size: var(--font-body); color: var(--vscode-sideBar-foreground);
    background-color: var(--vscode-sideBar-background); }
.controls-pane.has-controls { padding: var(--space-2) 0; }
.controls-empty { display: block; padding: var(--space-3) var(--space-4); line-height: var(--line-body);
    word-break: break-word; color: var(--vscode-descriptionForeground); }
.gui-folder { display: block; margin-bottom: var(--space-1); }
.gui-folder-header { display: flex; flex-direction: row; align-items: center; box-sizing: border-box; width: 100%;
    height: var(--size-row); padding: 0 var(--space-3); border-top: var(--border-width) var(--vscode-sideBarSectionHeader-border);
    border-bottom: var(--border-width) var(--vscode-sideBarSectionHeader-border);
    border-left: var(--border-width) transparent; border-right: var(--border-width) transparent;
    background-color: var(--vscode-sideBarSectionHeader-background);
    color: var(--vscode-sideBarSectionHeader-foreground); font-size: var(--font-caption); font-weight: bold;
    text-align: left; cursor: pointer; tab-index: auto; }
.gui-folder-header:hover { background-color: var(--vscode-list-hoverBackground);
    border-color: var(--vscode-contrastActiveBorder); }
.gui-folder-header:focus-visible { border-color: var(--vscode-focusBorder); }
.gui-folder-arrow { display: inline-block; width: var(--size-icon-s); margin-right: var(--space-1);
    color: var(--vscode-icon-foreground); text-align: center; }
.gui-folder-body { display: block; padding: var(--space-1) 0 var(--space-1) var(--space-3); }
.gui-folder-body .gui-folder-body .gui-folder-body { padding-left: 0; }
.gui-folder-body.collapsed { display: none; }
.gui-row { display: block; padding: var(--space-2) var(--space-4); }
.gui-label { display: block; margin-bottom: var(--space-1); font-size: var(--font-small); line-height: var(--line-tight);
    word-break: break-word; color: var(--workbench-contrast-property-label); }
.gui-hint { display: block; margin-top: var(--space-1); font-size: var(--font-caption); line-height: var(--line-tight);
    word-break: break-word; color: var(--workbench-contrast-property-label); }
.gui-button { display: block; box-sizing: border-box; width: 100%; height: var(--size-control);
    line-height: var(--line-control); padding: 0 var(--space-3); border: var(--border-width) var(--vscode-button-border);
    border-radius: var(--radius-s); background-color: var(--vscode-button-background);
    color: var(--vscode-button-foreground); text-align: center; cursor: pointer; tab-index: auto; }
.gui-button:hover { background-color: var(--vscode-button-hoverBackground);
    border-color: var(--vscode-contrastActiveBorder); }
.gui-button:focus-visible { border-color: var(--vscode-focusBorder); }
.gui-button:disabled { opacity: var(--opacity-disabled); cursor: unavailable; tab-index: none; }
.gui-checkbox-row { display: flex; flex-direction: row; align-items: center; min-height: var(--size-pointer-target); cursor: pointer; }
.gui-checkbox-row .gui-label { flex: 1 1 auto; min-width: 0; margin-bottom: 0; }
.gui-checkbox { display: inline-block; flex: none; position: relative; box-sizing: border-box; width: var(--line-body);
    height: var(--line-body); margin-right: var(--space-3); border: var(--border-width) var(--workbench-contrast-checkbox-border);
    border-radius: var(--radius-s); background-color: var(--vscode-checkbox-background); cursor: pointer; tab-index: auto; }
.gui-checkmark { display: none; width: 100%; height: 100%; pointer-events: none; }
.gui-checkbox:hover { border-color: var(--workbench-contrast-property-focus); }
.gui-checkbox:checked { background-color: var(--vscode-button-background);
    border-color: var(--vscode-button-background); color: var(--workbench-contrast-checkbox-mark); }
.gui-checkbox:checked .gui-checkmark { display: block; }
.gui-checkbox:checked:hover { background-color: var(--vscode-button-hoverBackground);
    border-color: var(--vscode-button-hoverBackground); color: var(--workbench-contrast-checkbox-hover-mark); }
body.contrast .gui-checkbox { border-color: var(--vscode-contrastBorder); }
body.contrast .gui-checkbox:checked { background-color: var(--workbench-contrast-highlight);
    color: var(--workbench-contrast-highlight-text); }
body.contrast .gui-checkbox:hover { border-color: var(--vscode-contrastActiveBorder); }
.gui-check-focus { display: none; position: absolute; box-sizing: border-box; top: 50%; left: 50%;
    transform: translate(-50%, -50%); width: var(--size-input); height: var(--size-input); pointer-events: none;
    border: var(--border-indicator) var(--workbench-contrast-property-focus); border-radius: var(--radius); }
.gui-checkbox:focus-visible .gui-check-focus { display: block; }
body.contrast .gui-check-focus { border-color: var(--vscode-contrastActiveBorder); }
.gui-checkbox-row .gui-checkbox:disabled { border-color: var(--workbench-contrast-property-disabled);
    cursor: unavailable; tab-index: none; }
.gui-checkbox-row .gui-checkbox:disabled:checked { background-color: var(--workbench-contrast-property-disabled);
    color: var(--vscode-input-background); }
.gui-checkbox-row .gui-checkbox:disabled ~ .gui-label { cursor: unavailable; color: var(--workbench-contrast-muted); }
.gui-text, .gui-number { display: block; box-sizing: border-box; width: 100%; height: var(--size-row);
    padding: 0 var(--space-2); line-height: var(--line-row);
    border: var(--border-width) var(--workbench-contrast-property-border);
    border-radius: var(--radius-s); background-color: var(--vscode-input-background);
    color: var(--vscode-input-foreground); cursor: text; tab-index: auto; }
.gui-text:focus, .gui-number:focus, .gui-slider:focus, .gui-dropdown:focus, .gui-scatter:focus {
    border-color: var(--workbench-contrast-property-focus); }
.gui-text:disabled, .gui-number:disabled, .gui-dropdown:disabled { color: var(--workbench-contrast-property-disabled);
    border-color: transparent; cursor: unavailable; tab-index: none; }
.gui-slider-row { display: flex; flex-wrap: wrap; align-items: center; gap: var(--space-3); }
.gui-slider { display: block; flex: 1 1 var(--size-rail); min-width: 0; box-sizing: border-box;
    height: var(--size-input); border: var(--border-indicator) transparent; tab-index: auto; cursor: pointer; }
/* RmlUi handles clicks on the track itself. Keep the full row hittable around the painted rail. */
.gui-slider slidertrack { display: block; height: var(--space-2); margin-left: var(--border-indicator);
    border-top: var(--space-3) transparent; border-bottom: var(--space-3) transparent;
    background-color: var(--workbench-contrast-property-secondary); }
.gui-slider sliderbar { display: block; width: var(--size-check); height: var(--line-body);
    margin-top: 0; background-color: var(--workbench-contrast-property-thumb); }
.gui-slider sliderbar:hover, .gui-slider sliderbar:active { background-color: var(--workbench-contrast-property-focus); }
.gui-slider sliderarrowdec, .gui-slider sliderarrowinc { display: none; }
.gui-slider:disabled { cursor: unavailable; tab-index: none; }
.gui-slider:disabled sliderbar { background-color: var(--workbench-contrast-property-disabled); }
.gui-slider-row .gui-number { flex: 0 1 var(--size-rail); min-width: 0; height: var(--size-input); text-align: center; }
.gui-slider-row .gui-number:focus { border-width: var(--border-indicator); }
.gui-vec3 { display: flex; flex-direction: row; align-items: center; gap: var(--property-gap); }
.gui-vec3 input { flex: 1 1 0; min-width: 0; height: var(--property-row);
    padding: 0 var(--property-inset); line-height: var(--property-line); }
.gui-vec3.axes-stacked { flex-direction: column; align-items: stretch; }
.gui-vec3.axes-stacked input { flex: none; }
.gui-dropdown { display: block; box-sizing: border-box; width: 100%; height: var(--size-row);
    line-height: var(--line-row); padding: 0 var(--space-2);
    border: var(--border-width) var(--workbench-contrast-property-border);
    border-radius: var(--radius-s); background-color: var(--vscode-dropdown-background);
    color: var(--vscode-dropdown-foreground); cursor: pointer; tab-index: auto; }
.gui-dropdown selectvalue { display: block; height: var(--line-row); overflow: hidden; }
.gui-dropdown selectbox { display: block; box-sizing: border-box; margin-top: var(--space-1);
    padding: var(--space-1) 0; border-radius: var(--radius-s); background-color: var(--vscode-dropdown-background);
    color: var(--vscode-dropdown-foreground); border: var(--border-width) var(--vscode-panel-border); }
.gui-dropdown selectbox option { display: block; padding: 0 var(--space-2); line-height: var(--line-row); }
.gui-dropdown selectbox option:hover { background-color: var(--vscode-list-hoverBackground); }
.gui-color-row { display: flex; flex-direction: row; align-items: center; }
.gui-color-row input { flex: 1 1 auto; min-width: 0; }
.gui-color-swatch { display: block; flex: none; box-sizing: border-box; width: var(--size-icon-s);
    height: var(--size-icon-s); margin-right: var(--space-2); border: var(--border-width) var(--vscode-input-border);
    border-radius: var(--radius-s); }
.gui-markdown { display: block; line-height: var(--line-body); color: var(--vscode-sideBar-foreground); }
.gui-md-h12 { display: block; font-size: var(--font-body); font-weight: bold; margin: var(--space-1) 0;
    color: var(--vscode-foreground); }
.gui-md-h3 { display: block; font-size: var(--font-small); font-weight: bold; margin: var(--space-1) 0;
    color: var(--vscode-foreground); }
.gui-md-bullet { display: block; padding-left: var(--space-3); }
.gui-md-p { display: block; }
.gui-md-blank { display: block; height: var(--space-2); }
.gui-plot-wrap, .gui-image-wrap { display: block; }
.gui-plot-canvas { display: block; width: 100%; box-sizing: border-box;
    border: var(--border-width) var(--vscode-panel-border); border-radius: var(--radius-s);
    background-color: var(--vscode-editor-background); }
.gui-plot-legend { display: block; margin-top: var(--space-1); font-size: var(--font-caption);
    line-height: var(--line-tight); color: var(--vscode-descriptionForeground); }
.gui-image-canvas { display: block; width: 100%; box-sizing: border-box;
    border: var(--border-width) var(--vscode-panel-border); border-radius: var(--radius-s);
    background-color: var(--vscode-editor-background); }
.gui-image-caption { display: block; margin-top: var(--space-1); font-size: var(--font-caption);
    line-height: var(--line-tight); color: var(--vscode-descriptionForeground); }
.gui-histogram, .gui-scatter { display: block; width: 100%; box-sizing: border-box;
    border: var(--border-width) var(--vscode-panel-border); border-radius: var(--radius-s);
    background-color: var(--vscode-editor-background); }
.gui-histogram { height: var(--size-control); }
.gui-scatter { drag: drag; cursor: crosshair; }
.gui-data-field, .gui-file-row { display: flex; align-items: center; gap: var(--space-2); margin-top: var(--space-1); }
.gui-data-field > .gui-data-label { flex: 0 0 34%; }
.gui-data-field > .gui-hint { flex: 0 0 auto; margin-top: 0; text-align: right; white-space: nowrap; }
.gui-data-field input, .gui-file-row input { min-width: 0; flex: 1 1 auto; }
.gui-file-row button { flex: 0 0 auto; width: auto; margin-left: 0; }
.gui-channel { margin-top: var(--space-2); }
.gui-channel .gui-color-swatch { margin-left: 0; margin-right: var(--space-2); }
.gui-channel-fields { display: flex; flex-wrap: wrap; gap: var(--space-1); }
.gui-channel-fields > div { flex: 1 1 var(--size-rail); min-width: 0; }
.gui-channel-fields span { color: var(--workbench-contrast-property-label); font-size: var(--font-caption); }
.controls-pane scrollbarvertical { width: var(--size-scrollbar); pointer-events: auto; }
.controls-pane scrollbarvertical sliderbar { width: var(--size-scrollbar); min-height: var(--space-5);
    background-color: var(--vscode-scrollbarSlider-background); }
)rcss";

} // namespace rmlui_visual
