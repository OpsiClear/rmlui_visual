#pragma once

namespace rmlui_visual {

inline constexpr char workbench_views_stylesheet[] = R"rcss(
.rv-table { display: flex; flex-direction: column; height: 100%; }
.rv-table-filter, .rv-dialog-input {
    background-color: var(--vscode-input-background);
    color: var(--vscode-input-foreground);
    border: var(--border-width) var(--vscode-input-border);
    padding: var(--space-1) var(--space-2);
    margin: var(--space-2);
}
.rv-table-header {
    overflow: hidden;
    flex-shrink: 0;
    background-color: var(--vscode-sideBar-background);
    border-bottom: var(--border-width) var(--vscode-panel-border);
}
.rv-table-viewport { flex: 1; min-height: 0; overflow: auto; tab-index: auto; }
.rv-table-content { display: block; position: relative; min-width: 100%; }
.rv-table-line { display: flex; width: 100%; }
.rv-table-row { position: absolute; left: 0; }
.rv-table-cell {
    flex-shrink: 0;
    box-sizing: border-box;
    line-height: var(--line-row);
    padding: 0 var(--space-2);
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
    color: var(--vscode-foreground);
    text-align: left;
}
.rv-table-cell.numeric { text-align: right; }
.rv-table-row:hover, button.rv-table-cell:hover, .rv-context-item:hover, .rv-context-item:focus {
    background-color: var(--vscode-list-hoverBackground);
}
.rv-table-row.selected { background-color: var(--vscode-list-activeSelectionBackground); }
.rv-table-row.selected .rv-table-cell { color: var(--vscode-list-activeSelectionForeground); }
.rv-table-filter:focus, .rv-dialog-input:focus { border-color: var(--vscode-focusBorder); }
.rv-jobs { display: block; height: 100%; overflow: auto; }
.rv-job {
    display: block;
    margin: var(--space-2);
    padding: var(--space-2);
    border: var(--border-width) var(--vscode-panel-border);
}
.rv-job-heading, .rv-dialog-actions { display: flex; align-items: center; justify-content: space-between; }
.rv-job-progress {
    display: block;
    height: var(--space-1);
    margin: var(--space-1) 0;
    background-color: var(--vscode-input-background);
}
.rv-job-fill { display: block; height: 100%; background-color: var(--vscode-progressBar-background); }
.rv-job-error { display: block; color: var(--vscode-errorForeground); }
.rv-dialog-overlay, .rv-context-overlay {
    position: absolute;
    left: 0; top: 0; right: 0; bottom: 0;
    z-index: 1000;
}
.rv-dialog-overlay {
    display: flex;
    align-items: center;
    justify-content: center;
    background-color: var(--vscode-widget-shadow);
    z-index: 1001;
}
.rv-dialog, .rv-context-menu {
    background-color: var(--vscode-editorWidget-background);
    color: var(--vscode-editorWidget-foreground);
    border: var(--border-width) var(--vscode-widget-border);
    padding: var(--space-3);
    overflow: auto;
}
.rv-dialog { width: 70%; max-height: 85%; }
.rv-dialog-title { display: block; font-weight: bold; }
.rv-dialog-message { display: block; margin: var(--space-2) 0; white-space: pre-wrap; }
.rv-dialog-input { width: 90%; }
.rv-dialog-actions { justify-content: flex-end; }
.rv-view-button {
    background-color: var(--vscode-button-secondaryBackground);
    color: var(--vscode-button-secondaryForeground);
    padding: var(--space-1) var(--space-3);
    margin-left: var(--space-2);
}
.rv-view-button.primary { background-color: var(--vscode-button-background); color: var(--vscode-button-foreground); }
.rv-view-button.destructive { border: var(--border-width) var(--vscode-errorForeground); }
.rv-context-menu { display: block; position: absolute; padding: var(--space-1); }
.rv-context-item {
    display: block;
    width: 100%;
    min-height: var(--size-row);
    padding: var(--space-1) var(--space-2);
    text-align: left;
    color: var(--vscode-menu-foreground);
}
.rv-context-item:disabled { opacity: var(--opacity-disabled); }
)rcss";

}
