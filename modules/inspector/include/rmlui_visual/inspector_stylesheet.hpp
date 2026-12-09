#pragma once

namespace rmlui_visual {

// Stylesheet for the Inspector's native Controls pane (inspector.controls), appended to the host's content document
// after Workbench::theme_stylesheet() and studio_stylesheet. Uses only design metric tokens and --vscode-* color
// variables so theme changes and CheckDesignTokens remain satisfied.
inline constexpr char inspector_stylesheet[] = R"rcss(
.controls-pane { display: block; box-sizing: border-box; overflow-y: auto; padding: var(--space-2) 0;
    font-size: var(--font-body); color: var(--vscode-sideBar-foreground);
    background-color: var(--vscode-sideBar-background); }
.controls-empty { display: block; padding: var(--space-3) var(--space-4); line-height: var(--line-body);
    color: var(--vscode-descriptionForeground); }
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
.gui-folder-body.collapsed { display: none; }
.gui-row { display: block; padding: var(--space-2) var(--space-4); }
.gui-label { display: block; margin-bottom: var(--space-1); font-size: var(--font-small); line-height: var(--line-tight);
    color: var(--vscode-descriptionForeground); }
.gui-hint { display: block; margin-top: var(--space-1); font-size: var(--font-caption); line-height: var(--line-tight);
    color: var(--vscode-descriptionForeground); opacity: var(--opacity-description); }
.gui-button { display: block; box-sizing: border-box; width: 100%; height: var(--size-control);
    line-height: var(--line-control); padding: 0 var(--space-3); border: var(--border-width) var(--vscode-button-border);
    border-radius: var(--radius-s); background-color: var(--vscode-button-background);
    color: var(--vscode-button-foreground); text-align: center; cursor: pointer; tab-index: auto; }
.gui-button:hover { background-color: var(--vscode-button-hoverBackground);
    border-color: var(--vscode-contrastActiveBorder); }
.gui-button:focus-visible { border-color: var(--vscode-focusBorder); }
.gui-button:disabled { opacity: var(--opacity-disabled); cursor: unavailable; tab-index: none; }
.gui-checkbox-row { display: flex; flex-direction: row; align-items: center; }
.gui-checkbox-row .gui-label { flex: 1 1 auto; margin-bottom: 0; margin-left: var(--space-2); }
.gui-checkbox { display: inline-block; flex: none; box-sizing: border-box; width: var(--size-check);
    height: var(--size-check); border: var(--border-width) var(--vscode-input-border);
    border-radius: var(--radius-s); background-color: var(--vscode-input-background);
    cursor: pointer; tab-index: auto; }
.gui-checkbox:checked { background-color: var(--vscode-button-background);
    border-color: var(--vscode-button-foreground); }
.gui-checkbox:focus { border-color: var(--vscode-focusBorder); }
.gui-checkbox:disabled { opacity: var(--opacity-disabled); cursor: unavailable; tab-index: none; }
.gui-text, .gui-number { display: block; box-sizing: border-box; width: 100%; height: var(--size-row);
    padding: 0 var(--space-2); line-height: var(--line-row); border: var(--border-width) var(--vscode-input-border);
    border-radius: var(--radius-s); background-color: var(--vscode-input-background);
    color: var(--vscode-input-foreground); cursor: text; tab-index: auto; }
.gui-text:focus, .gui-number:focus { border-color: var(--vscode-focusBorder); }
.gui-text:disabled, .gui-number:disabled { opacity: var(--opacity-disabled); cursor: unavailable; tab-index: none; }
.gui-slider-row { display: flex; flex-direction: row; align-items: center; }
.gui-slider { display: block; flex: 1 1 auto; min-width: 0; height: var(--size-row); tab-index: auto; cursor: pointer; }
.gui-slider slidertrack { display: block; height: var(--space-2); margin: var(--space-2) 0;
    border-radius: var(--radius-s); background-color: var(--vscode-input-background);
    border: var(--border-width) var(--vscode-input-border); }
.gui-slider sliderbar { display: block; width: var(--size-check); height: var(--size-check);
    border-radius: var(--radius); background-color: var(--vscode-scrollbarSlider-background); }
.gui-slider sliderbar:hover, .gui-slider sliderbar:active {
    background-color: var(--vscode-scrollbarSlider-activeBackground); }
.gui-slider sliderarrowdec, .gui-slider sliderarrowinc { display: none; }
.gui-slider:focus sliderbar { background-color: var(--vscode-focusBorder); }
.gui-slider:disabled { opacity: var(--opacity-disabled); cursor: unavailable; tab-index: none; }
.gui-slider-value { display: block; flex: 0 0 auto; min-width: var(--size-tab-min); margin-left: var(--space-2);
    font-size: var(--font-small); line-height: var(--line-row); text-align: right;
    color: var(--vscode-foreground); }
.gui-vec3 { display: flex; flex-direction: row; align-items: center; }
.gui-vec3 input { flex: 1 1 0; min-width: 0; }
.gui-vec3 input + input { margin-left: var(--space-1); }
.gui-dropdown { display: block; box-sizing: border-box; width: 100%; height: var(--size-row);
    line-height: var(--line-row); padding: 0 var(--space-2); border: var(--border-width) var(--vscode-dropdown-border);
    border-radius: var(--radius-s); background-color: var(--vscode-dropdown-background);
    color: var(--vscode-dropdown-foreground); cursor: pointer; tab-index: auto; }
.gui-dropdown selectvalue { display: block; height: var(--line-row); overflow: hidden; }
.gui-dropdown selectbox { display: block; box-sizing: border-box; margin-top: var(--space-1);
    padding: var(--space-1) 0; border-radius: var(--radius-s); background-color: var(--vscode-dropdown-background);
    color: var(--vscode-dropdown-foreground); border: var(--border-width) var(--vscode-panel-border); }
.gui-dropdown selectbox option { display: block; padding: 0 var(--space-2); line-height: var(--line-row); }
.gui-dropdown selectbox option:hover { background-color: var(--vscode-list-hoverBackground); }
.gui-dropdown:focus { border-color: var(--vscode-focusBorder); }
.gui-dropdown:disabled { opacity: var(--opacity-disabled); cursor: unavailable; tab-index: none; }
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
.gui-data-field, .gui-file-row { display: flex; align-items: center; margin-top: var(--space-1); }
.gui-data-field > span { flex: 0 0 34%; }
.gui-data-field input, .gui-file-row input { min-width: 0; flex: 1 1 auto; }
.gui-file-row button { flex: 0 0 auto; width: auto; margin-left: var(--space-2); }
.gui-channel { margin-top: var(--space-2); }
.gui-channel .gui-color-swatch { margin-left: var(--space-2); margin-right: 0; }
.gui-channel-fields { display: flex; }
.gui-channel-fields > div { flex: 1 1 0; min-width: 0; }
.gui-channel-fields > div + div { margin-left: var(--space-1); }
.gui-channel-fields span { color: var(--vscode-descriptionForeground); font-size: var(--font-caption); }
.controls-pane scrollbarvertical { width: var(--size-scrollbar); pointer-events: auto; }
.controls-pane scrollbarvertical sliderbar { width: var(--size-scrollbar); min-height: var(--space-5);
    background-color: var(--vscode-scrollbarSlider-background); }
)rcss";

} // namespace rmlui_visual
