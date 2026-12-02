#pragma once

namespace rmlui_visual {

// The timeline pane's sheet, which a host appends to its content document's sheet after
// Workbench::theme_stylesheet(), whose metric tokens, --vscode-* colors and icon rule it reads, and replaces with it
// when the theme changes. The pane positions the header column, the ruler and the rows in C++, so the sheet sets
// only their fixed edges.
inline constexpr char timeline_stylesheet[] = R"rcss(
.timeline { display: flex; flex-direction: column; box-sizing: border-box; font-size: var(--font-body);
    color: var(--vscode-foreground); background-color: var(--vscode-panel-background); }
.timeline button { tab-index: auto; cursor: pointer; }
.timeline-toolbar { display: flex; flex-direction: row; align-items: center; flex: 0 0 auto; box-sizing: border-box;
    height: var(--size-header); padding: 0 var(--space-3);
    border-bottom: var(--border-width) var(--vscode-panel-border); }
.timeline-button { display: block; flex: 0 0 auto; width: var(--size-control); height: var(--size-control);
    line-height: var(--line-control); text-align: center; border-radius: var(--radius-hover);
    color: var(--vscode-icon-foreground); }
.timeline-button:hover { background-color: var(--vscode-toolbar-hoverBackground); }
.timeline-button.checked { background-color: var(--vscode-toolbar-activeBackground); }
.timeline-frame { display: block; flex: 0 0 auto; min-width: var(--size-tab-min); margin: 0 var(--space-4);
    line-height: var(--line-control); color: var(--vscode-foreground); }
.timeline-sequence { display: block; flex: 0 0 auto; box-sizing: border-box; width: var(--size-menu-min);
    height: var(--size-control); line-height: var(--line-control); padding: 0 var(--space-2);
    border-radius: var(--radius-s); background-color: var(--vscode-dropdown-background);
    color: var(--vscode-dropdown-foreground); }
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
.timeline-empty { display: flex; flex-direction: row; align-items: center; padding: var(--space-3) var(--space-4);
    color: var(--vscode-descriptionForeground); }
.timeline-empty-text { display: block; line-height: var(--line-control); }
.timeline-body { display: block; position: relative; flex: 1 1 auto; overflow: hidden; }
.timeline-corner { display: block; position: absolute; left: 0; top: 0; box-sizing: border-box;
    border-right: var(--border-width) var(--vscode-panel-border);
    border-bottom: var(--border-width) var(--vscode-panel-border); }
.timeline-headers { display: block; position: absolute; left: 0; bottom: 0; box-sizing: border-box; overflow: hidden;
    border-right: var(--border-width) var(--vscode-panel-border); }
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
    line-height: var(--line-row); }
.timeline-ruler { display: block; position: absolute; top: 0; right: 0; box-sizing: border-box;
    border-bottom: var(--border-width) var(--vscode-panel-border); }
.timeline-rows { display: block; position: absolute; right: 0; bottom: 0; }
)rcss";

}
