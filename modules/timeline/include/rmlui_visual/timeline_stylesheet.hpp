#pragma once

namespace rmlui_visual {

// The timeline pane's sheet, which a host appends to its content document's sheet after
// Workbench::theme_stylesheet(), whose metric tokens, --vscode-* colors and icon rule it reads, and replaces with it
// when the theme changes. The pane positions the header column, the ruler and the rows in C++, so the sheet sets
// only their fixed edges. A host's content document carries none of the workbench's theme or keyboard classes, so the
// high-contrast outlines read contrastActiveBorder, which only a high-contrast theme gives a color, and keyboard focus
// is RmlUi's :focus-visible, which focus moved by the keyboard sets. The pane's own sizes are variables on the pane,
// defined from the workbench's metric tokens.
inline constexpr char timeline_stylesheet[] = R"rcss(
.timeline { display: flex; flex-direction: column; box-sizing: border-box; font-size: var(--font-body);
    color: var(--vscode-foreground); background-color: var(--vscode-panel-background);
    --timeline-frame-width: var(--size-tab-min); --timeline-sequence-width: var(--size-menu-min); }
.timeline > scrollbarvertical { width: var(--size-scrollbar); pointer-events: auto; }
.timeline > scrollbarvertical sliderbar { width: var(--size-scrollbar); min-height: var(--space-5);
    background-color: var(--vscode-scrollbarSlider-background); }
.timeline > scrollbarvertical sliderbar:hover { background-color: var(--vscode-scrollbarSlider-hoverBackground); }
.timeline > scrollbarvertical sliderbar:active { background-color: var(--vscode-scrollbarSlider-activeBackground); }
.timeline button { box-sizing: border-box; border: var(--border-width) transparent; tab-index: auto;
    cursor: pointer; }
.timeline-toolbar { display: flex; flex-direction: row; align-items: center; flex: 0 0 auto; box-sizing: border-box;
    height: var(--size-header); padding: 0 var(--space-3); overflow-x: auto;
    border-bottom: var(--border-width) var(--vscode-panel-border); }
.timeline button.has-icon .icon { display: block; flex: none; }
.timeline-button { flex: 0 0 auto; width: var(--size-control); height: var(--size-control);
    line-height: var(--line-control); text-align: center; border-radius: var(--radius-hover);
    color: var(--vscode-icon-foreground); }
.timeline-button:hover { background-color: var(--vscode-toolbar-hoverBackground); }
.timeline-button.checked { background-color: var(--vscode-toolbar-activeBackground);
    decorator: rv-rounded-box(background var(--vscode-contrastActiveBorder) surface) border-box; }
.timeline button:disabled { opacity: var(--opacity-disabled); cursor: unavailable; tab-index: none; }
.timeline-frame { display: block; flex: 0 0 auto; min-width: var(--timeline-frame-width); margin: 0 var(--space-4);
    line-height: var(--line-control); color: var(--vscode-foreground); }
.timeline-sequence { display: block; flex: 0 1 var(--timeline-sequence-width); min-width: var(--size-command-center-min);
    box-sizing: border-box; width: var(--timeline-sequence-width);
    height: var(--size-control); line-height: var(--line-control); padding: 0 var(--space-2);
    border: var(--border-width) transparent; border-radius: var(--radius-s); tab-index: auto;
    background-color: var(--vscode-dropdown-background); color: var(--vscode-dropdown-foreground); }
.timeline-sequence selectvalue { display: block; height: var(--line-control); overflow: hidden; }
.timeline-sequence selectbox { display: block; box-sizing: border-box; margin-top: var(--space-1);
    padding: var(--space-1) 0; border-radius: var(--radius-s); background-color: var(--vscode-dropdown-background);
    color: var(--vscode-dropdown-foreground); border: var(--border-width) var(--vscode-panel-border); }
.timeline-sequence selectbox option { display: block; padding: 0 var(--space-2); line-height: var(--line-row); }
.timeline-sequence selectbox option:hover { background-color: var(--vscode-list-hoverBackground); }
.timeline-text-button { display: block; flex: 0 0 auto; height: var(--size-control); line-height: var(--line-control);
    margin-left: var(--space-3); padding: 0 var(--space-3); border-radius: var(--radius-s);
    background-color: var(--vscode-button-background); color: var(--vscode-button-foreground); }
.timeline-text-button:hover { background-color: var(--vscode-button-hoverBackground); }
.timeline-toolbar .timeline-text-button { background-color: var(--vscode-button-secondaryBackground);
    color: var(--vscode-button-secondaryForeground); border-radius: var(--radius);
    decorator: rv-rounded-box(background transparent surface) border-box; }
.timeline-toolbar .timeline-text-button:hover { background-color: var(--vscode-button-secondaryHoverBackground);
    decorator: rv-rounded-box(background var(--vscode-contrastActiveBorder) surface) border-box; }
.timeline-empty { display: flex; flex-direction: row; align-items: center; padding: var(--space-3) var(--space-4);
    color: var(--vscode-descriptionForeground); }
.timeline-empty-text { display: block; line-height: var(--line-control); }
.timeline-body { display: block; position: relative; flex: 1 1 auto; overflow: hidden; }
.timeline-corner { display: block; position: absolute; left: 0; top: 0; box-sizing: border-box;
    border-right: var(--border-width) var(--vscode-panel-border);
    border-bottom: var(--border-width) var(--vscode-panel-border); }
/* Absolute rows don't enlarge their positioning wrapper, so overflow alone doesn't trigger a scissor. */
.timeline-headers { display: block; position: absolute; left: 0; bottom: 0; box-sizing: border-box; overflow: hidden;
    clip: always; border-right: var(--border-width) var(--vscode-panel-border); }
.timeline-header-rows { display: block; position: absolute; left: 0; right: 0; }
.timeline-row { display: flex; flex-direction: row; align-items: center; position: absolute; left: 0; right: 0;
    box-sizing: border-box; padding: 0 var(--space-2); overflow: hidden; white-space: nowrap;
    border-bottom: var(--border-width) var(--vscode-panel-border); }
.timeline-row:hover { background-color: var(--vscode-list-hoverBackground); }
.timeline-row-object { padding-left: var(--space-5); }
.timeline-row-property { padding-left: var(--space-6); color: var(--vscode-descriptionForeground); }
.timeline-disclosure, .timeline-mute { display: block; flex: 0 0 auto; width: var(--size-icon-s);
    height: var(--size-icon-s); line-height: var(--size-icon-s); text-align: center;
    color: var(--vscode-icon-foreground); }
.timeline-mute.checked { color: var(--vscode-disabledForeground); }
.timeline-row-label { display: block; flex: 1 1 auto; overflow: hidden; margin-left: var(--space-1);
    line-height: var(--line-row); text-align: left; white-space: nowrap; }
.timeline-ruler { display: block; position: absolute; top: 0; right: 0; box-sizing: border-box;
    border-bottom: var(--border-width) var(--vscode-panel-border); }
/* The rows canvas uses these three foreground IDs only for its clip labels. */
.timeline-rows { display: block; position: absolute; right: 0; bottom: 0;
    --vscode-charts-foreground: var(--workbench-contrast-timeline-clip);
    --vscode-descriptionForeground: var(--workbench-contrast-timeline-clip-muted);
    --vscode-list-activeSelectionForeground: var(--workbench-contrast-timeline-clip-selected); }
/* TimelineView measures these flex lines before the rows canvas is laid out. */
.timeline-strip { display: flex; flex-direction: row; align-items: center; flex: 0 0 auto; box-sizing: border-box;
    height: var(--size-header); padding: 0 var(--space-3); overflow: hidden;
    border-top: var(--border-width) var(--vscode-panel-border); }
.timeline-strip-caption { display: block; flex: 0 0 auto; max-width: 100%; margin: 0 var(--space-4) 0 0;
    white-space: nowrap; overflow: hidden; text-overflow: ellipsis;
    line-height: var(--line-control); color: var(--vscode-foreground); }
.timeline-strip-fields, .timeline-strip-handles { display: flex; flex-direction: row; align-items: center;
    flex: 1 1 auto; min-width: 0; }
.timeline-strip.editing, .timeline-strip.editing .timeline-strip-fields, .timeline-strip-handles {
    flex-wrap: wrap; align-content: center; gap: var(--space-2) var(--space-3); }
.timeline-strip.editing .timeline-strip-caption { flex-shrink: 1; min-width: 0;
    margin: 0; line-height: var(--size-control); overflow: hidden; text-overflow: ellipsis; }
.timeline-strip-handles { flex-grow: 4; }
.timeline-strip .property { display: flex; flex-direction: row; align-items: center; flex: 1 1 var(--size-editor-tab);
    min-width: 0; margin: 0; padding: 0; }
.timeline-strip .property label { display: block; flex: 0 1 auto; min-width: 0; margin: 0 var(--space-2) 0 0;
    font-size: var(--font-body); line-height: var(--line-control); white-space: nowrap; overflow: hidden;
    text-overflow: ellipsis; color: var(--vscode-descriptionForeground); }
.timeline-strip .property input, .timeline-strip .property select { display: block; flex: 1 0 var(--size-rail);
    width: auto; box-sizing: border-box; height: var(--size-control); padding: 0 var(--space-2);
    line-height: var(--line-control); border-radius: var(--radius-s); tab-index: auto; }
.timeline-strip .property input { border: var(--border-width) var(--vscode-input-border); cursor: text;
    decorator: rv-rounded-box(background var(--vscode-input-border) surface) border-box;
    background-color: var(--vscode-input-background); color: var(--vscode-input-foreground); }
.timeline-strip .property select { border: var(--border-width) var(--vscode-dropdown-border); cursor: pointer;
    decorator: rv-rounded-box(background var(--vscode-dropdown-border) surface) border-box;
    background-color: var(--vscode-dropdown-background); color: var(--vscode-dropdown-foreground); }
.timeline-strip .property select:hover { decorator: none; }
.timeline-strip select selectvalue { display: block; height: var(--line-control); overflow: hidden; }
.timeline-strip select selectbox { display: block; box-sizing: border-box; margin-top: var(--space-1);
    padding: var(--space-1) 0; border-radius: var(--radius-s); background-color: var(--vscode-dropdown-background);
    color: var(--vscode-dropdown-foreground); border: var(--border-width) var(--vscode-panel-border); }
.timeline-strip select selectbox option { display: block; padding: 0 var(--space-2); line-height: var(--line-row); }
.timeline-strip select selectbox option:hover { background-color: var(--vscode-list-hoverBackground); }
.timeline-strip .property input:disabled, .timeline-strip .property select:disabled {
    opacity: var(--opacity-disabled); cursor: unavailable; tab-index: none; }
/* High contrast outlines the hovered or checked control, which its hover and check fills leave unseen. Outside high
   contrast, contrastActiveBorder has no color and the border stays clear. Keyboard focus, below, outlines over it,
   checked or not: its selectors weigh as much as the checked ones and come after them. */
.timeline button:hover, .timeline .timeline-button.checked, .timeline .timeline-mute.checked,
.timeline .timeline-sequence:hover, .timeline-strip .property select:hover {
    border-color: var(--vscode-contrastActiveBorder); }
.timeline button:focus-visible, .timeline .timeline-button:focus-visible, .timeline .timeline-mute:focus-visible,
.timeline .timeline-disclosure:focus-visible, .timeline .timeline-text-button:focus-visible,
.timeline .timeline-sequence:focus-visible, .timeline-strip .property input:focus-visible,
.timeline-strip .property select:focus-visible { border-color: var(--vscode-focusBorder); decorator: none; }
/* A strip field shows focusBorder whenever it has focus, from a click too, as Properties' fields and VS Code's do. */
.timeline-strip .property input:focus, .timeline-strip .property select:focus {
    border-color: var(--vscode-focusBorder); decorator: none; }
/* A header row's label is its Tab stop. Its focus ring weighs more than the row's hover and high-contrast rules. */
.timeline .timeline-header-rows .timeline-row-label:focus-visible { border-color: var(--vscode-focusBorder); }
)rcss";

}
