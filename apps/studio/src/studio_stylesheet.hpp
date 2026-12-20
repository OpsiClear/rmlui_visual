#pragma once

namespace rmlui_visual {

// The content document's sheet, which follows Workbench::theme_stylesheet() and precedes the timeline's sheet. It reads
// only the metric and theme tokens that sheet defines. Module panes are the direct children of
// #studio-panes. Each viewport pane fills its editor group below the tab strip, the timeline's pane is the panel and
// paints the panel's colors, and the Properties pane, in a side bar, holds the workbench's property_panel_markup(),
// whose color swatch and key buttons take their sizes from here. A key button is a row-high square and a Tab stop whose
// glyph takes the color of its key state; the theme sheet's icon rule draws and centers the glyph, and the library's
// button.has-icon rule sets its display. A hovered button takes the toolbar's hover fill and, in high contrast, the
// contrastActiveBorder outline, which has no color outside high contrast. The viewport's box selection marquee has the
// focus border's outline over the translucent selection fill.
inline constexpr char studio_stylesheet[] = R"rcss(
body { position: absolute; left: 0; top: 0; width: 100%; height: 100%; margin: 0; font-size: var(--font-body);
    color: var(--vscode-foreground); background-color: var(--vscode-editor-background); }
#studio-panes { position: absolute; left: 0; top: 0; width: 100%; height: 100%; }
#studio-panes > div { background-color: var(--vscode-sideBar-background); color: var(--vscode-sideBar-foreground); }
#studio-panes > .timeline { background-color: var(--vscode-panel-background); color: var(--vscode-foreground); }
.properties-pane scrollbarvertical { width: var(--size-scrollbar); pointer-events: auto; }
.properties-pane scrollbarvertical sliderbar { width: var(--size-scrollbar); min-height: var(--space-5);
    background-color: var(--vscode-scrollbarSlider-background); }
.properties-empty { display: block; padding: var(--space-3) var(--space-4); line-height: var(--line-body);
    word-break: break-word; color: var(--vscode-descriptionForeground); }
.properties-pane .property { display: block; padding: var(--property-inset) var(--property-gutter);
    font-size: var(--font-body); }
.properties-pane label { display: block; font-size: var(--font-small); line-height: var(--property-label-height);
    word-break: break-word; color: var(--workbench-contrast-property-label); }
.properties-pane input { display: block; box-sizing: border-box; width: 100%; height: var(--property-row);
    padding: 0 var(--property-inset); line-height: var(--property-line);
    border: var(--border-width) var(--workbench-contrast-property-border); border-radius: var(--radius-s);
    decorator: rv-rounded-box(var(--vscode-input-background) var(--workbench-contrast-property-border) surface) border-box;
    background-color: var(--vscode-input-background); color: var(--vscode-input-foreground); cursor: text; tab-index: auto; }
.properties-pane input:placeholder-shown { color: var(--workbench-contrast-placeholder); }
.properties-pane input:disabled { decorator: none; color: var(--workbench-contrast-property-disabled);
    cursor: unavailable; tab-index: none; }
.properties-pane input:focus { decorator: none; border: var(--border-indicator) var(--workbench-contrast-property-focus);
    padding: 0 var(--property-focus-inset); line-height: var(--property-focus-line); }
.property-controls, .property-component { display: flex; flex-direction: row; align-items: center; }
.property-controls input, .property-component { flex: 1 1 0; min-width: 0; }
.properties-pane .property-vector .property-controls { gap: var(--property-gap); }
.properties-pane .property-axis { flex: none; min-width: var(--property-axis-width); max-width: 30%;
    margin-right: var(--property-gap); font-size: var(--font-caption); line-height: var(--property-row); }
.properties-pane .property-vector .property-controls.axes-stacked { flex-direction: column; align-items: stretch;
    gap: var(--property-inset); }
.property-controls.axes-stacked .property-component { flex: none; }
.properties-pane .property-key .icon { width: var(--property-icon); height: var(--property-icon); }
.properties-pane .property-key { flex: none; box-sizing: border-box; width: var(--property-row); height: var(--property-row);
    border: var(--border-width) transparent; border-radius: var(--radius-s); color: var(--vscode-icon-foreground);
    cursor: pointer; tab-index: auto; }
.property-key.property-animated { color: var(--vscode-charts-green); }
.property-key.property-keyed { color: var(--vscode-charts-yellow); border-color: var(--vscode-contrastBorder); }
.property-key:hover { background-color: var(--vscode-toolbar-hoverBackground);
    border-color: var(--vscode-contrastActiveBorder); }
.property-key:focus-visible { border-color: var(--vscode-focusBorder); }
.property-key:disabled { opacity: var(--opacity-disabled); cursor: unavailable; tab-index: none; }
.viewport-marquee { border: var(--border-width) var(--vscode-focusBorder);
    background-color: var(--vscode-editor-inactiveSelectionBackground); }
.viewport-focus-ring { display: none; }
viewport-view:focus-visible > .viewport-focus-ring {
    display: block; top: 0; right: 0; bottom: 0; left: 0; border: var(--border-indicator) transparent;
    decorator: rv-rounded-box(transparent var(--vscode-focusBorder) transparent) border-box; }
.properties-pane .property-swatch { display: block; flex: none; box-sizing: border-box; width: var(--property-icon);
    height: var(--property-icon); margin-right: var(--property-inset); border: var(--border-width) var(--vscode-input-border);
    border-radius: var(--radius-s); decorator: rv-rounded-box(background var(--vscode-input-border) surface) border-box; }
body.hc-black .properties-pane input, body.hc-light .properties-pane input, body.contrast .properties-pane input,
body.hc-black .property-swatch, body.hc-light .property-swatch, body.contrast .property-swatch {
    decorator: none; border-color: var(--vscode-contrastBorder); }
body.hc-black .properties-pane input:focus, body.hc-light .properties-pane input:focus,
body.contrast .properties-pane input:focus, body.hc-black .property-key:focus-visible,
body.hc-light .property-key:focus-visible, body.contrast .property-key:focus-visible {
    border: var(--border-indicator) var(--vscode-contrastActiveBorder); }
body.hc-black .property-key:disabled, body.hc-light .property-key:disabled, body.contrast .property-key:disabled {
    opacity: 1; color: var(--vscode-disabledForeground); }
)rcss";

}
