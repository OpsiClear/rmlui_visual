#pragma once

#include <string>
#include <string_view>

namespace rmlui_visual {

// Append a text action to a host's RML, e.g. inside a .rv-view-actions row. Listen for clicks
// on data-<key> (data-action by default). The label is plain text, not icon or RML syntax.
void append_view_button(std::string& markup, std::string_view action, std::string_view label,
    bool primary = false, std::string_view key = "action", std::string_view extra_class = {});

inline constexpr char workbench_views_stylesheet[] = R"rcss(
.rv-table, .rv-jobs, .rv-agent, .rv-table-pane, .rv-dialog-overlay, .rv-context-overlay {
    font-size: var(--font-body);
    line-height: var(--line-body);
    pointer-events: auto;
}
.rv-table-filter, .rv-dialog-input, .rv-setting-field {
    display: block;
    box-sizing: border-box;
    height: var(--size-control);
    line-height: var(--line-control);
    padding: 0 var(--space-icon);
    border: var(--border-width) var(--workbench-contrast-input-border);
    border-radius: var(--radius);
    background-color: var(--vscode-input-background);
    color: var(--vscode-input-foreground);
    cursor: text;
    tab-index: auto;
}
.rv-table-filter:placeholder-shown, .rv-dialog-input:placeholder-shown {
    color: var(--workbench-contrast-placeholder);
}
.rv-table-filter:focus, .rv-dialog-input:focus, .rv-setting-field:focus { border-color: var(--vscode-focusBorder); }

.rv-pane-tools {
    display: none;
    box-sizing: border-box;
    flex-wrap: wrap;
    flex-shrink: 0;
    align-items: center;
    align-content: center;
    gap: var(--space-2);
    min-height: var(--size-header);
    padding: 0 var(--space-3);
}
.rv-pane-tools.visible { display: flex; }
.rv-pane-tools button {
    display: flex;
    align-items: center;
    justify-content: center;
    flex-shrink: 0;
    box-sizing: border-box;
    max-width: 100%;
    height: var(--size-control);
    padding: 0 var(--space-icon);
    position: relative;
    border-width: 0;
    border-radius: 0;
    background-color: transparent;
    color: var(--vscode-foreground);
    cursor: pointer;
    tab-index: auto;
}
.rv-pane-caption {
    display: block;
    min-width: 0;
    white-space: nowrap;
    overflow: hidden;
    text-overflow: ellipsis;
    pointer-events: none;
}
.rv-pane-tools button.source { color: var(--vscode-descriptionForeground); }
.rv-pane-tools button.selected { color: var(--vscode-foreground); }
.rv-pane-tools .active-indicator, .rv-pane-tools .focus-ring {
    display: none;
    position: absolute;
    left: 0;
    right: 0;
    bottom: 0;
    pointer-events: none;
}
.rv-pane-tools button.selected .active-indicator {
    display: block;
    height: var(--border-indicator);
    background-color: var(--vscode-panelTitle-activeBorder);
}
.keyboard-navigation .rv-pane-tools button:focus .focus-ring {
    display: block;
    top: 0;
    border: var(--border-width) var(--vscode-focusBorder);
}
.rv-pane-tools button.first-command { margin-left: auto; }
.rv-pane-tools button:hover { background-color: var(--vscode-toolbar-hoverBackground); }
.rv-pane-tools button:disabled {
    background-color: transparent;
    color: var(--workbench-contrast-muted);
    cursor: unavailable;
    tab-index: none;
    focus: none;
}
.rv-pane-summary {
    display: none;
    flex-shrink: 0;
    padding: 0 var(--space-3) var(--space-2);
    word-break: break-word;
}
.rv-pane-summary.visible { display: block; }

.rv-table, .rv-jobs, .rv-table-pane { font-weight: normal; color: var(--vscode-foreground); }
.rv-table-pane { display: flex; flex-direction: column; background-color: var(--vscode-panel-background); }
.rv-table-pane .rv-table { flex: 1 0 auto; height: auto; min-width: 0; overflow: hidden; }
)rcss"
                                                     R"rcss(
.rv-table { display: flex; flex-direction: column; height: 100%; min-height: 0; }
.rv-table-toolbar {
    display: flex;
    align-items: center;
    flex-shrink: 0;
    height: var(--size-header);
    padding: 0 var(--space-3);
}
.rv-table-toolbar.wrap {
    flex-wrap: wrap;
    box-sizing: border-box;
    height: auto;
    min-height: var(--size-header);
    padding: var(--space-2) var(--space-3);
}
.rv-table-search { display: block; position: relative; flex: 1; min-width: 60%; height: var(--size-control); }
.rv-table-toolbar.wrap .rv-table-search { min-width: var(--size-command-center-min); }
.rv-table-filter {
    min-width: 0;
    width: 100%;
    padding-right: var(--space-2);
    decorator: rv-rounded-box(var(--vscode-input-background) var(--workbench-contrast-input-border) surface) border-box;
}
.rv-table-filter:focus, body.contrast .rv-table-filter { decorator: none; }
.rv-table-icon {
    display: flex;
    align-items: center;
    position: absolute;
    top: 0;
    bottom: 0;
    left: var(--space-icon);
    color: var(--workbench-contrast-placeholder);
    pointer-events: none;
}
.rv-table-search.filtered .rv-table-filter { padding-right: var(--size-control); }
.rv-table-clear {
    display: none;
    position: absolute;
    top: 0;
    right: 0;
    box-sizing: border-box;
    width: var(--size-control);
    height: var(--size-control);
    padding: 0;
    align-items: center;
    justify-content: center;
    border: var(--border-width) transparent;
    border-radius: var(--radius-s);
    background-color: transparent;
    color: var(--vscode-input-foreground);
    cursor: pointer;
    tab-index: auto;
}
.rv-table-search.filtered .rv-table-clear { display: flex; }
.rv-table-clear:hover { background-color: var(--vscode-toolbar-hoverBackground); }
.rv-table-clear:focus { border-color: var(--vscode-focusBorder); }
.rv-table-pan, .rv-table-count {
    margin-left: var(--space-3);
    font-size: var(--font-small);
    color: var(--vscode-descriptionForeground);
}
.rv-table-count { flex: 0 1 auto; min-width: 0; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
.rv-table-toolbar.wrap .rv-table-count { white-space: normal; word-break: break-word; }
.rv-table-toolbar.wrap .rv-table-count.single-line { white-space: nowrap; }
.rv-table-pan { display: none; align-items: center; flex-shrink: 0; }
.rv-table-pan.visible { display: flex; }
.rv-table-pan.compact .rv-table-pan-label { display: none; }
.rv-table-pan button {
    display: flex;
    align-items: center;
    justify-content: center;
    box-sizing: border-box;
    width: var(--size-control);
    height: var(--size-control);
    padding: 0;
    border: var(--border-width) transparent;
    border-radius: var(--radius);
    background-color: transparent;
    color: var(--vscode-icon-foreground);
    cursor: pointer;
    tab-index: auto;
}
.rv-table-pan button:hover { background-color: var(--vscode-toolbar-hoverBackground); }
.rv-table-pan button:focus { border-color: var(--vscode-focusBorder); }
.rv-table-pan button:disabled { opacity: var(--opacity-disabled); cursor: arrow; tab-index: none; }
.rv-table-header {
    overflow: hidden;
    flex-shrink: 0;
    padding: 0 var(--border-width);
    background-color: var(--vscode-sideBar-background);
    border-bottom: var(--border-width) var(--vscode-panel-border);
}
.rv-table-body { display: block; position: relative; flex: 1; min-height: 0; }
.rv-table-empty, .rv-table-viewport { position: absolute; top: 0; right: 0; bottom: 0; left: 0; }
.rv-table-empty {
    display: none;
    overflow: hidden;
    pointer-events: none;
    padding: var(--space-3) var(--space-4);
    color: var(--vscode-descriptionForeground);
}
.rv-table-empty.visible { display: block; }
.rv-table-viewport {
    display: block;
    overflow: auto;
    border: var(--border-width) transparent;
    tab-index: auto;
}
.rv-table-viewport:focus { border-color: var(--vscode-focusBorder); }
.rv-table-viewport.has-cursor:focus { border-color: transparent; }
.rv-table-content { display: block; position: relative; min-width: 100%; }
.rv-table-line { display: flex; width: 100%; }
/* The virtual row pitch includes the outline. A focus change must not shift columns or scroll offsets. */
.rv-table-row {
    position: absolute;
    left: 0;
    box-sizing: border-box;
    border-top: var(--border-width) transparent;
    border-bottom: var(--border-width) transparent;
    cursor: pointer;
}
.rv-table-cell {
    display: block;
    flex-shrink: 0;
    box-sizing: border-box;
    line-height: var(--line-row);
    padding: 0 var(--space-icon);
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
    text-align: left;
}
button.rv-table-cell, .rv-table-cell.with-badge {
    display: flex;
    align-items: center;
    gap: var(--space-2);
}
.rv-table-text, .rv-table-badge {
    display: block;
    min-width: 0;
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
}
.rv-table-badge {
    flex-shrink: 0;
    min-width: var(--size-badge);
    box-sizing: border-box;
    padding: 0 var(--space-2);
    border: var(--border-width) var(--vscode-contrastBorder);
    border-radius: var(--radius-badge);
    background-color: var(--vscode-badge-background);
    color: var(--vscode-badge-foreground);
    font-size: var(--font-caption);
    line-height: var(--line-badge);
    text-align: center;
}
.rv-table-cell.numeric { text-align: right; justify-content: flex-end; }
/* A transparent border above or below the column line would cut its ends diagonally, and graphics drivers fill such a
   pixel differently. Only an outline has all four borders. */
button.rv-table-cell {
    height: var(--size-row);
    border: var(--border-width) transparent;
    border-right-color: var(--vscode-panel-border);
    border-top-width: 0;
    border-bottom-width: 0;
    border-radius: 0;
    background-color: transparent;
    color: var(--vscode-descriptionForeground);
    cursor: pointer;
    tab-index: auto;
}
button.rv-table-cell.sorted { color: var(--vscode-foreground); }
button.rv-table-cell .rv-table-text, .rv-table-sort-icon { pointer-events: none; }
.rv-table-sort-icon { display: block; flex-shrink: 0; }
.rv-table-sort-icon .icon {
    display: block;
    width: var(--size-icon-search);
    height: var(--size-icon-search);
    font-size: var(--size-icon-search);
    line-height: var(--size-icon-search);
}
.rv-table-row .rv-table-cell {
    border-left: var(--border-width) transparent;
    border-right: var(--border-width) transparent;
}
.rv-table-row:hover, button.rv-table-cell:hover {
    background-color: var(--vscode-list-hoverBackground);
    color: var(--vscode-list-hoverForeground);
    border-color: var(--vscode-contrastActiveBorder);
}
button.rv-table-cell:focus { border-color: var(--vscode-focusBorder); }
button.rv-table-cell:hover, button.rv-table-cell:focus { border-width: var(--border-width); }
.rv-table-viewport:focus .rv-table-row.cursor { background-color: var(--vscode-list-focusBackground); }
.rv-table-row.selected {
    background-color: var(--vscode-list-inactiveSelectionBackground);
    color: var(--vscode-list-inactiveSelectionForeground);
    border-color: var(--vscode-contrastActiveBorder);
}
.rv-table-viewport:focus .rv-table-row.selected {
    background-color: var(--vscode-list-activeSelectionBackground);
    color: var(--vscode-list-activeSelectionForeground);
}
.rv-table-outline {
    position: absolute;
    left: 0;
    right: 0;
    top: 0;
    bottom: 0;
    border-left: var(--border-width) transparent;
    border-right: var(--border-width) transparent;
    pointer-events: none;
}
.rv-table-viewport:focus .rv-table-row.cursor, .rv-table-viewport:focus .rv-table-outline {
    border-color: var(--vscode-list-focusOutline);
}
.rv-table-viewport:focus .rv-table-row.cursor.selected, .rv-table-viewport:focus .selected .rv-table-outline {
    border-color: var(--workbench-contrast-selection);
}

.rv-table-pane .rv-table-viewport { border-top-width: 0; border-bottom-width: 0; }
.rv-table-pane button.rv-table-cell .rv-table-text { flex: 1 1 auto; }
.rv-table-pane .rv-table-row.selected { background-color: var(--workbench-contrast-table-inactive-selection); }
.rv-table-pane .rv-table-viewport:focus .rv-table-row.selected {
    background-color: var(--workbench-contrast-table-selection);
}
.rv-table-pane button.rv-table-cell:focus {
    border-color: transparent;
    border-right-color: var(--vscode-panel-border);
    border-top-width: 0;
    border-bottom-width: 0;
}
.rv-table-pane .rv-table-clear:focus, .rv-table-pane .rv-table-pan button:focus,
.rv-table-pane .rv-table-viewport:focus { border-color: transparent; }
.keyboard-navigation .rv-table-pane button.rv-table-cell:focus,
.keyboard-navigation .rv-table-pane .rv-table-clear:focus,
.keyboard-navigation .rv-table-pane .rv-table-pan button:focus,
.keyboard-navigation .rv-table-pane .rv-table-viewport:focus { border-color: var(--vscode-focusBorder); }
.keyboard-navigation .rv-table-pane button.rv-table-cell:focus { border-width: var(--border-width); }
.keyboard-navigation .rv-table-pane .rv-table-viewport.has-cursor:focus { border-color: transparent; }

.rv-jobs { display: block; height: 100%; overflow: auto; }
.rv-table-pane scrollbarvertical, .rv-agent scrollbarvertical, .rv-table-viewport scrollbarvertical,
.rv-jobs scrollbarvertical, .rv-dialog scrollbarvertical, .rv-settings scrollbarvertical {
    width: var(--size-scrollbar);
    pointer-events: auto;
}
.rv-table-viewport scrollbarhorizontal { height: var(--size-scrollbar); pointer-events: auto; }
.rv-table-pane scrollbarvertical sliderbar, .rv-agent scrollbarvertical sliderbar, .rv-table-viewport scrollbarvertical sliderbar,
.rv-jobs scrollbarvertical sliderbar, .rv-dialog scrollbarvertical sliderbar, .rv-settings scrollbarvertical sliderbar {
    width: var(--size-scrollbar);
    min-height: var(--space-5);
}
.rv-table-viewport scrollbarhorizontal sliderbar { height: var(--size-scrollbar); min-width: var(--space-5); }
.rv-table-pane sliderbar, .rv-agent sliderbar, .rv-table-viewport sliderbar, .rv-jobs sliderbar, .rv-dialog sliderbar,
.rv-settings sliderbar {
    background-color: var(--vscode-scrollbarSlider-background);
    pointer-events: auto;
}
.rv-table-pane sliderbar:hover, .rv-agent sliderbar:hover, .rv-table-viewport sliderbar:hover,
.rv-jobs sliderbar:hover, .rv-dialog sliderbar:hover, .rv-settings sliderbar:hover {
    background-color: var(--vscode-scrollbarSlider-hoverBackground);
}
.rv-table-pane sliderbar:active, .rv-agent sliderbar:active, .rv-table-viewport sliderbar:active,
.rv-jobs sliderbar:active, .rv-dialog sliderbar:active, .rv-settings sliderbar:active {
    background-color: var(--vscode-scrollbarSlider-activeBackground);
}
.rv-jobs-empty { display: block; padding: var(--space-3) var(--space-4); color: var(--vscode-descriptionForeground); }
.rv-jobs-empty.loading {
    margin: var(--space-3) var(--space-4);
    padding: 0 0 0 var(--space-3);
    border-left: var(--border-indicator) var(--workbench-contrast-property-thumb);
}
.rv-job {
    display: block;
    margin: var(--space-3);
    padding: var(--space-3);
    border: var(--border-width) var(--vscode-panel-border);
    border-radius: var(--radius);
    decorator: rv-rounded-box(transparent var(--vscode-panel-border) surface) border-box;
    word-break: break-word;
}
.rv-job-heading, .rv-job-detail {
    display: flex;
    align-items: center;
    gap: var(--space-2);
}
.rv-job-heading { min-height: var(--size-row); flex-wrap: wrap; }
.rv-job-heading strong, .rv-job-phase {
    display: block;
    min-width: 0;
    overflow: hidden;
    text-overflow: ellipsis;
    white-space: nowrap;
}
)rcss"
                                                     R"rcss(
.rv-job-heading strong { flex: 1 1 var(--size-control); font-weight: normal; }
.rv-job-heading button {
    margin-left: auto;
    --job-action-fill: var(--vscode-button-secondaryBackground);
    decorator: rv-rounded-box(var(--job-action-fill) var(--workbench-contrast-button-border) surface) border-box;
}
.rv-job-heading button:hover { --job-action-fill: var(--vscode-button-secondaryHoverBackground); }
.rv-job-heading button:focus, .rv-job-heading button:active, body.contrast .rv-job-heading button { decorator: none; }
.rv-job-icon { display: none; flex-shrink: 0; }
.rv-job-icon .icon { display: block; }
.rv-job-icon.failed { display: block; color: var(--vscode-errorForeground); }
.rv-job-icon.cancelled { display: block; color: var(--vscode-descriptionForeground); }
.rv-job-icon.completed { display: block; color: var(--vscode-charts-green); }
.rv-job-detail { justify-content: space-between; }
.rv-job-detail, .rv-dialog-hint {
    margin-top: var(--space-2);
    font-size: var(--font-small);
    line-height: var(--line-tight);
    color: var(--vscode-descriptionForeground);
}
.rv-job-percent { flex-shrink: 0; }
.rv-job.queued .rv-job-progress, .rv-job.queued .rv-job-percent { display: none; }
.rv-job-progress {
    display: block;
    height: var(--space-2);
    margin-top: var(--space-2);
    border-radius: var(--radius-s);
    background-color: var(--vscode-input-background);
    decorator: rv-rounded-box(var(--vscode-input-background) transparent surface) border-box;
}
.rv-job-fill {
    display: block;
    height: 100%;
    border-radius: var(--radius-s);
    background-color: var(--vscode-progressBar-background);
    --job-track: var(--vscode-input-background);
    decorator: rv-rounded-box(var(--vscode-progressBar-background) transparent surface var(--job-track)) border-box;
}
.rv-job-fill.full { --job-track: transparent; }
body.contrast .rv-job, body.contrast .rv-job-progress, body.contrast .rv-job-fill { decorator: none; }
.rv-job-error { display: block; margin-top: var(--space-2); color: var(--vscode-errorForeground); white-space: pre-wrap; }
)rcss"
                                                     R"rcss(
.rv-agent {
    display: flex;
    flex-direction: column;
    gap: var(--space-icon);
    padding: var(--space-3);
    color: var(--vscode-sideBar-foreground);
    background-color: var(--vscode-sideBar-background);
    font-weight: normal;
}
.rv-agent-row {
    display: flex;
    align-items: center;
    flex-wrap: wrap;
    flex-shrink: 0;
    gap: var(--space-2);
}
.rv-agent-heading { flex-wrap: nowrap; }
.rv-agent-content {
    display: flex;
    flex: 1;
    flex-direction: column;
    gap: var(--space-icon);
    min-height: var(--size-control);
    min-width: 0;
    overflow: auto;
}
.rv-agent.configuring .rv-agent-content > .rv-agent-row, .rv-agent.configuring .rv-agent-body,
.rv-agent.configuring .rv-agent-feedback, .rv-agent.configuring .rv-agent-compose { display: none; }
.rv-agent-fields, .rv-agent-confirmation { display: block; }
.rv-agent-warning {
    display: block;
    flex: 1 1 var(--size-command-center-min);
    min-width: 0;
    border-left: var(--border-indicator) var(--vscode-notificationsWarningIcon-foreground);
    padding-left: var(--space-2);
    font-weight: bold;
    word-break: break-word;
}
.rv-agent-confirmation .rv-agent-warning, .rv-agent-confirmation .rv-agent-row { margin-top: var(--space-3); }
.rv-agent-settings { display: none; flex-shrink: 0; min-width: 0; word-break: break-word; }
.rv-agent.configuring .rv-agent-settings, .rv-agent-details { display: block; }
.rv-agent-title { display: block; flex: 1; min-width: 0; font-weight: bold; }
.rv-agent-label { display: block; margin: var(--space-3) 0 var(--space-1); }
.rv-agent-settings .rv-agent-muted, .rv-agent-effective { display: block; margin-top: var(--space-2); }
.rv-agent-effective { color: var(--vscode-foreground); font-weight: bold; }
.rv-agent-settings .rv-view-button { margin-top: var(--space-4); }
.rv-agent-settings .rv-agent-row .rv-view-button { margin-top: 0; }
.rv-agent-description {
    display: block;
    margin-top: var(--space-1);
    max-height: var(--size-rail);
    overflow: auto;
    white-space: pre-wrap;
    border: var(--border-width) transparent;
    tab-index: auto;
}
.rv-select {
    display: block;
    position: relative;
    flex: 1 1 var(--size-command-center-min);
    min-width: 0;
}
.rv-select select {
    display: block;
    width: 100%;
    box-sizing: border-box;
    height: var(--size-control);
    padding: 0 var(--space-icon);
    line-height: var(--line-control);
    border: var(--border-width) var(--workbench-contrast-input-border);
    border-radius: var(--radius);
    background-color: var(--vscode-dropdown-background);
    color: var(--vscode-dropdown-foreground);
    cursor: pointer;
    tab-index: auto;
}
.rv-agent-heading select {
    border-color: transparent;
    background-color: transparent;
    color: var(--vscode-sideBar-foreground);
}
.rv-agent-heading select:hover { background-color: var(--vscode-toolbar-hoverBackground); }
/* The select owns both pointer focus and subsequent keyboard navigation, not its internal display elements. */
.rv-select selectvalue, .rv-select selectarrow { pointer-events: none; }
/* The select widget formats its value against the full border box, then offsets it by the input inset. */
.rv-select selectvalue {
    display: block;
    height: var(--line-control);
    margin-right: var(--size-view-header);
    overflow: hidden;
    white-space: nowrap;
    text-overflow: ellipsis;
}
.rv-select-arrow {
    display: flex;
    align-items: center;
    position: absolute;
    top: 0; bottom: 0; right: var(--space-2);
    color: var(--vscode-dropdown-foreground);
    pointer-events: none;
}
.rv-select selectbox {
    display: block;
    box-sizing: border-box;
    max-height: var(--size-command-center-compact);
    margin: var(--space-1) 0;
    padding: var(--space-1) 0;
    border: var(--border-width) var(--workbench-contrast-input-border);
    border-radius: var(--radius);
    background-color: var(--vscode-dropdown-background);
    color: var(--vscode-dropdown-foreground);
}
.rv-select option {
    display: block;
    padding: var(--space-2) var(--space-icon);
    line-height: var(--line-tight);
    word-break: break-word;
}
.rv-select option:hover {
    background-color: var(--vscode-list-hoverBackground);
    color: var(--vscode-list-hoverForeground);
}
.rv-select option:checked {
    background-color: var(--vscode-list-activeSelectionBackground);
    color: var(--vscode-list-activeSelectionForeground);
    border-color: var(--vscode-contrastActiveBorder);
}
.rv-select option:disabled {
    background-color: transparent;
    color: var(--workbench-contrast-muted);
    cursor: unavailable;
}
.rv-agent-body {
    display: block;
    position: relative;
    flex: 1;
    min-height: var(--size-rail);
    border-top: var(--border-width) var(--vscode-panel-border);
}
.rv-agent-log, .rv-agent-preview {
    display: block;
    overflow: auto;
    word-break: break-word;
    border: var(--border-width) transparent;
    tab-index: auto;
}
.rv-agent-log { position: absolute; top: 0; right: 0; bottom: 0; left: 0; }
.rv-agent-empty {
    display: flex;
    position: absolute;
    top: 0; right: 0; bottom: 0; left: 0;
    align-items: center;
    padding: 0 var(--space-2);
    color: var(--workbench-contrast-property-label);
    pointer-events: none;
}
.rv-agent-invitation { display: block; flex: 1; min-width: 0; text-align: center; }
.rv-agent-message { display: block; padding: var(--space-3) var(--space-2); }
.rv-agent-author {
    display: block;
    margin-bottom: var(--space-1);
    font-size: var(--font-small);
    font-weight: bold;
    line-height: var(--line-tight);
}
.rv-agent-message .rv-agent-author { color: var(--workbench-contrast-property-label); }
.rv-agent-message.assistant .rv-agent-author { color: var(--vscode-textLink-foreground); }
.rv-agent-text { display: block; white-space: pre-wrap; }
.rv-agent-message.tool .rv-agent-text {
    padding-left: var(--space-3);
    border-left: var(--border-indicator) var(--vscode-panel-border);
    font-size: var(--font-small);
}
.rv-agent-muted, .rv-agent-status, .rv-agent-account {
    display: block;
    color: var(--workbench-contrast-property-label);
    font-size: var(--font-small);
    line-height: var(--line-tight);
    word-break: break-word;
}
.rv-agent-status, .rv-agent-account { flex: 1 1 var(--size-rail); min-width: 0; }
.rv-agent-status.error, .rv-agent-settings .rv-agent-muted.error { color: var(--vscode-errorForeground); }
.rv-agent-feedback, .rv-agent-compose { display: block; flex-shrink: 0; }
.rv-agent-feedback.reviewing, .rv-agent-compose {
    padding: var(--space-3);
    border: var(--border-width) var(--workbench-contrast-input-border);
    border-radius: var(--radius);
    word-break: break-word;
}
.rv-agent-approval { display: block; }
.rv-agent-operation { display: block; margin-top: var(--space-2); font-weight: bold; }
.rv-agent-arguments {
    display: block;
    margin: var(--space-3) 0;
    padding-left: var(--space-icon);
    border-left: var(--border-indicator) var(--vscode-focusBorder);
}
.rv-agent-preview {
    max-height: var(--size-menu-min);
    padding: var(--space-2) 0;
    white-space: pre-wrap;
    font-size: var(--font-small);
    line-height: var(--line-tight);
}
.rv-agent-decisions { justify-content: flex-end; gap: var(--space-3); margin-top: var(--space-2); }
.rv-agent-compose {
    padding: var(--space-icon);
    border-radius: var(--radius-l);
    background-color: var(--vscode-input-background);
    color: var(--vscode-input-foreground);
}
.rv-agent-composer {
    display: block;
    box-sizing: border-box;
    width: 100%;
    padding: var(--space-1);
    margin-bottom: var(--space-2);
    border: 0 transparent;
    background-color: transparent;
    color: var(--vscode-input-foreground);
    cursor: text;
    tab-index: auto;
}
.rv-agent-composer:placeholder-shown { color: var(--workbench-contrast-placeholder); }
.rv-agent button.flat {
    background-color: transparent;
    color: var(--vscode-sideBar-foreground);
    border-color: transparent;
    padding: 0 var(--space-icon);
}
.rv-agent button.flat:hover {
    background-color: var(--vscode-toolbar-hoverBackground);
    border-color: var(--vscode-contrastActiveBorder);
}
.rv-agent button.has-icon .icon { display: block; flex-shrink: 0; }
.rv-agent button.has-icon:not(.with-label) {
    width: var(--size-control);
    height: var(--size-control);
    padding: 0;
}
.rv-agent button.flat.has-icon { color: var(--vscode-icon-foreground); }
.rv-agent-compose button.flat { color: var(--vscode-input-foreground); }
.rv-agent button.flat.rv-agent-toggle { padding: 0 var(--space-1); font-size: var(--font-small); }
.rv-check {
    display: flex;
    align-items: center;
    justify-content: center;
    width: var(--size-check);
    height: var(--size-check);
    border: var(--border-width) var(--workbench-contrast-checkbox-border);
    border-radius: var(--radius-s);
    background-color: var(--vscode-checkbox-background);
    pointer-events: none;
}
.rv-check .icon {
    display: block;
    visibility: hidden;
    width: var(--size-check);
    height: var(--size-check);
    font-size: var(--size-check);
    line-height: var(--size-check);
    color: var(--vscode-input-foreground);
}
button.selected .rv-check { background-color: var(--vscode-button-background); }
button.selected .rv-check .icon { visibility: visible; color: var(--workbench-contrast-checkbox-mark); }
.rv-agent button.end { margin-left: auto; }
.rv-agent .agent-hidden { display: none; }
.rv-agent button:disabled, .rv-agent button.flat.has-icon:disabled, .rv-select select:disabled {
    color: var(--workbench-contrast-muted);
    cursor: unavailable;
    tab-index: none;
    focus: none;
}
.rv-agent button.primary:disabled {
    color: var(--workbench-contrast-property-disabled);
    border-color: var(--vscode-panel-border);
    background-color: transparent;
}
.rv-agent button:focus, .rv-select select:focus, .rv-agent-log:focus, .rv-agent-description:focus,
.rv-agent-preview:focus, .rv-agent-compose.focused { border-color: var(--vscode-focusBorder); }
)rcss"
                                                     R"rcss(
.rv-settings-layer {
    display: block;
    z-index: 100;
    pointer-events: auto;
    font-size: var(--font-body);
    font-weight: normal;
    line-height: var(--line-body);
}
.rv-settings-shade {
    position: absolute;
    top: 0; right: 0; bottom: 0; left: 0;
    background-color: var(--vscode-editor-background);
    opacity: 0.55;
}
/* The rows scroll. The whole panel does only in a window too short for a few of them. */
.rv-settings {
    /* The theme's colors, corrected where text or a focus ring is not legible on this surface. */
    --vscode-descriptionForeground: var(--workbench-contrast-dialog-label);
    --vscode-textLink-foreground: var(--workbench-contrast-dialog-link);
    --vscode-errorForeground: var(--workbench-contrast-dialog-error);
    --vscode-focusBorder: var(--workbench-contrast-dialog-focus);
    --vscode-input-foreground: var(--workbench-contrast-dialog-field);
    display: flex;
    flex-direction: column;
    position: absolute;
    box-sizing: border-box;
    overflow: auto;
    border: var(--border-width) var(--vscode-editorWidget-border);
    border-radius: var(--radius-l);
    background-color: var(--vscode-editorWidget-background);
    color: var(--vscode-editorWidget-foreground);
    word-break: break-word;
}
.rv-settings-header, .rv-settings-search {
    display: flex;
    align-items: center;
    flex-shrink: 0;
    gap: var(--space-3);
    padding: var(--space-3) var(--space-3) var(--space-3) var(--space-4);
}
.rv-settings-heading { display: block; flex: 1; min-width: 0; font-weight: bold; }
.rv-settings-search {
    flex-wrap: wrap;
    padding: 0 var(--space-4) var(--space-3);
    border-bottom: var(--border-width) var(--vscode-editorWidget-border);
}
.rv-settings-search .rv-table-search { flex: 1 1 var(--size-command-center-min); min-width: 0; }
.rv-settings .action-label { display: block; min-width: 0; pointer-events: none; }
.rv-settings-scope { display: flex; flex-shrink: 0; }
.rv-settings button.flat {
    display: flex;
    align-items: center;
    justify-content: center;
    flex-shrink: 0;
    box-sizing: border-box;
    min-width: var(--size-control);
    min-height: var(--size-control);
    padding: 0 var(--space-icon);
    border: var(--border-width) transparent;
    border-radius: var(--radius);
    background-color: transparent;
    color: var(--vscode-foreground);
    cursor: pointer;
    tab-index: auto;
}
.rv-settings button.flat:hover { background-color: var(--vscode-toolbar-hoverBackground); }
.rv-settings button.flat.square { padding: 0; color: var(--vscode-icon-foreground); }
.rv-settings-scope button.flat:hover { background-color: var(--vscode-list-hoverBackground); }
.rv-settings-scope button.flat.selected, .rv-settings button.flat.square.selected {
    border-color: var(--vscode-focusBorder);
    background-color: var(--vscode-button-secondaryBackground);
    color: var(--vscode-button-secondaryForeground);
}
.rv-settings-jump { display: none; flex-shrink: 0; padding: var(--space-3) var(--space-4) 0; }
.rv-settings-body {
    display: block;
    position: relative;
    flex: 1 0 var(--size-editor-tab);
    min-height: var(--size-editor-tab);
}
.rv-settings-sections, .rv-settings-results, .rv-settings-rows {
    display: block;
    position: absolute;
    top: 0;
    bottom: 0;
    box-sizing: border-box;
}
.rv-settings-sections {
    left: 0;
    width: var(--size-menu-min);
    padding: var(--space-3) 0;
    overflow-x: hidden;
    overflow-y: auto;
    border-right: var(--border-width) var(--vscode-editorWidget-border);
}
.rv-settings-entry {
    display: block;
    box-sizing: border-box;
    width: 100%;
    min-height: var(--size-control);
    padding: var(--space-1) var(--space-3);
    border: var(--border-width) transparent;
    /* RmlUi applies two shorthands with variables in no fixed order. */
    border-left-width: var(--border-indicator);
    background-color: transparent;
    color: var(--vscode-editorWidget-foreground);
    text-align: left;
    cursor: pointer;
    tab-index: auto;
}
.rv-settings-entry:hover { background-color: var(--vscode-list-hoverBackground); }
/* No fill, as in VS Code. The text and the focus ring would lose their contrast on it. */
.rv-settings-entry.selected { border-left-color: var(--vscode-focusBorder); font-weight: bold; }
.keyboard-navigation .rv-settings-entry:focus { background-color: transparent; }
.rv-settings-owner {
    display: block;
    padding: var(--space-4) var(--space-3) var(--space-1);
    color: var(--vscode-descriptionForeground);
    font-size: var(--font-small);
    line-height: var(--line-tight);
}
.rv-settings-results { display: flex; flex-direction: column; left: var(--size-menu-min); right: 0; }
.rv-settings-view { display: block; position: relative; flex: 1 1 0; min-height: 0; }
.rv-settings-rows {
    left: 0;
    right: 0;
    padding: 0 var(--space-4) var(--space-4);
    overflow-x: hidden;
    overflow-y: auto;
}
.rv-settings-sections .rv-settings-owner { border-left: var(--border-indicator) transparent; }
.rv-settings-rows .rv-settings-owner { padding: var(--space-5) 0 0; }
/* As tall as the link, so that the link does not move the rows. */
.rv-settings-found {
    display: flex;
    flex-wrap: wrap;
    align-items: center;
    flex-shrink: 0;
    column-gap: var(--space-3);
    min-height: var(--size-control);
    padding: 0 var(--space-4);
}
.rv-settings-found .rv-setting-hint { min-width: 0; }
.rv-settings-empty { display: flex; padding-top: var(--space-2); }
.rv-settings-section { display: block; padding-top: var(--space-3); }
.rv-settings-category {
    display: block;
    padding-bottom: var(--space-2);
    border-bottom: var(--border-width) var(--vscode-editorWidget-border);
    font-weight: bold;
}
.rv-setting {
    display: flex;
    flex-wrap: wrap;
    column-gap: var(--space-5);
    row-gap: var(--space-1);
    padding: var(--space-2) 0 var(--space-2) var(--space-3);
    border-left: var(--border-indicator) transparent;
}
.rv-setting.modified { border-left-color: var(--vscode-focusBorder); }
.rv-setting-info { display: block; flex: 3 1 0; min-width: 0; }
/* The title's line is as tall as a control, so the two line up and Reset does not move the rows below. */
.rv-setting-heading, .rv-setting-control {
    display: flex;
    align-items: center;
    box-sizing: border-box;
    min-height: var(--size-control);
}
.rv-setting-heading { flex-wrap: wrap; column-gap: var(--space-3); }
.rv-setting-title { display: block; min-width: 0; padding: var(--space-2) 0; font-weight: bold; }
.rv-setting-control { flex: 2 1 0; align-self: flex-start; min-width: 0; gap: var(--space-2); }
.rv-setting-control .rv-select, .rv-setting-field { flex: 1 1 0; min-width: 0; }
.rv-setting-unit { display: block; flex-shrink: 0; }
.rv-setting-hint, .rv-setting-problem, .rv-settings-status {
    display: block;
    font-size: var(--font-small);
    line-height: var(--line-tight);
    color: var(--vscode-descriptionForeground);
}
.rv-setting-note { white-space: pre-line; }
.rv-setting-problem { flex: 1 1 100%; color: var(--vscode-errorForeground); }
.rv-setting-field.invalid { border-color: var(--vscode-errorForeground); }
.rv-settings button.flat.rv-setting-reset { color: var(--vscode-textLink-foreground); }
.rv-settings button.flat.rv-setting-reset:hover { background-color: transparent; }
.rv-setting-reset:hover .action-label { text-decoration: underline; }
.rv-settings .rv-view-button:hover { color: var(--workbench-contrast-dialog-secondary-hover); }
.rv-settings button.flat.rv-setting-toggle { padding: 0; }
.rv-setting-toggle .rv-check { box-sizing: border-box; width: var(--line-body); height: var(--line-body); }
.rv-settings-status {
    flex-shrink: 0;
    padding: var(--space-2) var(--space-4);
    border-top: var(--border-width) var(--vscode-editorWidget-border);
    color: var(--vscode-errorForeground);
}
.narrow .rv-settings-sections { display: none; }
.narrow .rv-settings-jump { display: block; }
.narrow .rv-settings-results { left: 0; }
/* The menu of sections and the line above the rows take their room from the rows. */
.narrow .rv-settings-body { flex-basis: var(--size-menu-min); min-height: var(--size-menu-min); }
/* The filter stays beside the field, and the scope goes below both. */
.narrow .rv-settings-scope { flex: 1 1 100%; }
.narrow .rv-setting-control { flex: 1 1 100%; }
.narrow .toggle .rv-setting-control { flex: 0 0 auto; }
.keyboard-navigation .rv-settings button:focus { border-color: var(--vscode-focusBorder); }
/* Inside the field, whose text color is legible on it. The focus color need not be. */
.keyboard-navigation .rv-settings .rv-table-clear:focus { border-color: var(--vscode-input-foreground); }
/* These already have a border of that color. */
.keyboard-navigation .rv-settings-scope button.flat.selected:focus,
.keyboard-navigation .rv-settings button.flat.square.selected:focus { border-width: var(--border-indicator); }
.rv-settings .rv-hidden, .rv-settings button.flat.rv-hidden { display: none; }
.rv-pane-tooltip {
    display: none;
    position: absolute;
    z-index: 110;
    box-sizing: border-box;
    max-width: var(--size-popup-max);
    padding: var(--space-2) var(--space-3);
    border: var(--border-width) var(--vscode-editorHoverWidget-border);
    border-radius: var(--radius-hover);
    background-color: var(--vscode-editorHoverWidget-background);
    color: var(--vscode-editorHoverWidget-foreground);
    font-size: var(--font-small);
    line-height: var(--line-tight);
    white-space: pre-wrap;
    word-break: break-word;
    pointer-events: none;
}
)rcss"
                                                     R"rcss(

.rv-node-focus {
    position: absolute;
    box-sizing: border-box;
    border: var(--border-indicator) var(--vscode-focusBorder);
    border-radius: var(--radius);
    pointer-events: none;
    focus: none;
}
.rv-node-details {
    position: absolute;
    z-index: 999;
    display: block;
    box-sizing: border-box;
    overflow: auto;
    padding: var(--space-3) var(--space-4);
    border: var(--border-width) var(--vscode-editorHoverWidget-border);
    border-radius: var(--radius-hover);
    background-color: var(--vscode-editorHoverWidget-background);
    color: var(--vscode-editorHoverWidget-foreground);
    filter: var(--vscode-shadow-lg);
    font-size: var(--font-body);
    line-height: var(--line-body);
    white-space: pre-wrap;
    word-break: break-word;
    pointer-events: auto;
    drag: block;
}
.rv-node-details-title { display: block; font-weight: bold; }
.rv-node-details-body { display: block; margin-top: var(--space-2); }
.rv-node-details-hint {
    display: block;
    padding-top: var(--space-2);
    margin-top: var(--space-3);
    border-top: var(--border-width) var(--vscode-editorHoverWidget-border);
    font-size: var(--font-small);
}
.hc-black .rv-node-details, .hc-light .rv-node-details { filter: none; }

.rv-dialog-overlay, .rv-context-overlay {
    display: block;
    position: absolute;
    left: 0; top: 0; right: 0; bottom: 0;
    z-index: 1000;
}
.rv-dialog-overlay {
    display: flex;
    align-items: center;
    justify-content: center;
    z-index: 1001;
}
.rv-dialog, .rv-context-menu {
    display: block;
    box-sizing: border-box;
    overflow: auto;
    border-radius: var(--radius-xl);
}
.rv-dialog {
    width: 90%;
    max-width: var(--size-popup-max);
    max-height: 85%;
    border: var(--border-width) var(--vscode-editorWidget-border);
    background-color: var(--vscode-editorWidget-background);
    color: var(--vscode-editorWidget-foreground);
    filter: var(--vscode-shadow-xl);
    word-break: break-word;
}
.rv-dialog-title {
    display: block;
    box-sizing: border-box;
    height: var(--size-header);
    line-height: var(--line-header);
    padding: 0 var(--space-4);
    border-bottom: var(--border-width) var(--vscode-editorWidget-border);
    font-weight: bold;
    white-space: nowrap;
    overflow: hidden;
    text-overflow: ellipsis;
}
.rv-dialog-body { display: block; padding: var(--space-4); }
.rv-dialog-message { display: block; white-space: pre-wrap; }
.rv-dialog-input { width: 100%; margin-top: var(--space-3); }
.rv-dialog-hint { display: block; }
.rv-view-actions, .rv-dialog-actions {
    display: flex;
    flex-wrap: wrap;
    align-items: center;
    min-width: 0;
    gap: var(--space-2);
}
.rv-view-actions { font-size: var(--font-small); }
.rv-dialog-actions {
    justify-content: flex-end;
    gap: var(--space-3);
    padding: 0 var(--space-4) var(--space-4);
}
/* RmlUi already caps intrinsic flex widths to the available space. A percentage max-width here resolves against zero. */
.rv-view-button {
    display: flex;
    align-items: center;
    justify-content: center;
    gap: var(--space-2);
    flex-shrink: 0;
    box-sizing: border-box;
    width: auto;
    height: auto;
    min-width: var(--size-pointer-target);
    min-height: var(--size-control);
    line-height: var(--line-control);
    padding: 0 var(--space-3);
    border: var(--border-width) var(--workbench-contrast-button-border);
    border-radius: var(--radius);
    background-color: var(--vscode-button-secondaryBackground);
    color: var(--vscode-button-secondaryForeground);
    text-align: center;
    cursor: pointer;
    tab-index: auto;
}
.rv-view-button:hover { background-color: var(--vscode-button-secondaryHoverBackground); }
.rv-view-button.primary {
    background-color: var(--vscode-button-background);
    color: var(--vscode-button-foreground);
    border-color: var(--vscode-button-border);
}
.rv-view-button.primary:hover { background-color: var(--vscode-button-hoverBackground); }
.rv-view-button:active, .rv-view-button.primary:active {
    background-color: var(--vscode-foreground);
    color: var(--vscode-editor-background);
}
.rv-view-button.destructive { border-color: var(--vscode-errorForeground); }
.rv-view-button.destructive .icon {
    display: block;
    flex-shrink: 0;
    width: var(--size-icon-s);
    height: var(--size-icon-s);
    pointer-events: none;
}
/* RmlUi only lays out text in a flex item, not a bare text node directly under the button. */
.rv-view-button .action-label {
    display: block;
    min-width: 0;
    word-break: break-word;
    pointer-events: none;
}
.rv-view-button:focus { border-color: var(--vscode-focusBorder); }
.rv-dialog-actions .rv-view-button:disabled {
    color: var(--workbench-contrast-muted);
    background-color: transparent;
    border-color: var(--vscode-panel-border);
    cursor: default;
}

.rv-context-menu {
    position: absolute;
    padding: var(--space-2);
    background-color: var(--vscode-menu-background);
    color: var(--vscode-menu-foreground);
    border: var(--border-width) var(--vscode-menu-border);
    filter: var(--vscode-shadow-lg);
}
.rv-context-item {
    display: flex;
    align-items: center;
    justify-content: flex-start;
    gap: var(--space-2);
    box-sizing: border-box;
    width: auto;
    height: auto;
    min-height: var(--size-menu-item);
    line-height: var(--line-menu-item);
    padding: 0 var(--space-3);
    border: var(--border-width) transparent;
    border-radius: var(--radius-l);
    background-color: transparent;
    color: var(--vscode-menu-foreground);
    text-align: left;
    white-space: normal;
    word-break: break-word;
    cursor: pointer;
    tab-index: auto;
}
.rv-context-label, .rv-context-shortcut {
    display: block;
    min-width: 0;
    pointer-events: none;
}
.rv-context-label { flex: 1 1 auto; }
.rv-context-shortcut {
    text-align: right;
    font-size: var(--font-small);
    line-height: var(--line-tight);
    color: var(--vscode-descriptionForeground);
}
button.rv-context-item:focus .rv-context-shortcut { color: var(--vscode-menu-selectionForeground); }
button.rv-context-item:disabled .rv-context-shortcut { color: var(--workbench-contrast-menu-muted); }
/* Pointer movement and keyboard navigation move the same focus, so only one item is highlighted. */
button.rv-context-item:hover { background-color: transparent; }
button.rv-context-item:focus {
    background-color: var(--vscode-menu-selectionBackground);
    color: var(--vscode-menu-selectionForeground);
    border-color: var(--vscode-menu-selectionBorder);
}
button.rv-context-item:disabled {
    color: var(--workbench-contrast-menu-muted);
    background-color: transparent;
    border-color: transparent;
    opacity: 1;
    cursor: default;
    focus: none;
    tab-index: none;
}
.hc-black .rv-view-button:hover, .hc-light .rv-view-button:hover { border-color: var(--vscode-contrastActiveBorder); }
.hc-black .rv-dialog, .hc-light .rv-dialog, .hc-black .rv-context-menu, .hc-light .rv-context-menu { filter: none; }
)rcss";

}
