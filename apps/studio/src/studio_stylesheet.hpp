#pragma once

namespace rmlui_visual {

// The content document's sheet, which follows Workbench::theme_stylesheet() and precedes the timeline's sheet. It reads
// only the metric tokens and the --vscode-* colors that sheet defines. Module panes are the direct children of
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
.properties-empty { display: block; padding: var(--space-3) var(--space-4); line-height: var(--line-body);
    color: var(--vscode-descriptionForeground); }
.property { display: block; padding: var(--space-2) var(--space-4); }
.property label { display: block; font-size: var(--font-small); line-height: var(--line-tight);
    color: var(--vscode-descriptionForeground); }
.property input { display: block; box-sizing: border-box; width: 100%; height: var(--size-row);
    padding: 0 var(--space-2); line-height: var(--line-row); border: var(--border-width) var(--vscode-input-border);
    border-radius: var(--radius-s); background-color: var(--vscode-input-background);
    color: var(--vscode-input-foreground); cursor: text; tab-index: auto; }
.property input:focus { border-color: var(--vscode-focusBorder); }
.property-controls { display: flex; flex-direction: row; align-items: center; }
.property-controls input { flex: 1; min-width: 0; }
.property-vector input + input, .property-vector .property-key + input { margin-left: var(--space-1); }
.property-key { flex: none; box-sizing: border-box; width: var(--size-row); height: var(--size-row);
    border: var(--border-width) transparent; border-radius: var(--radius-s); color: var(--vscode-icon-foreground);
    cursor: pointer; tab-index: auto; }
.property-key:hover { background-color: var(--vscode-toolbar-hoverBackground);
    border-color: var(--vscode-contrastActiveBorder); }
.property-key:focus-visible { border-color: var(--vscode-focusBorder); }
.property-key.property-animated { color: var(--vscode-charts-green); }
.property-key.property-keyed { color: var(--vscode-charts-yellow); }
.property-key:disabled { opacity: var(--opacity-disabled); cursor: unavailable; tab-index: none; }
.viewport-marquee { border: var(--border-width) var(--vscode-focusBorder);
    background-color: var(--vscode-editor-inactiveSelectionBackground); }
.property-swatch { display: block; flex: none; box-sizing: border-box; width: var(--size-icon-s);
    height: var(--size-icon-s); margin-right: var(--space-2); border: var(--border-width) var(--vscode-input-border);
    border-radius: var(--radius-s); }
)rcss";

}
