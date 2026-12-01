#pragma once

namespace rmlui_visual {

// The content document's sheet, which follows design_tokens_stylesheet(). It reads only the custom properties from
// rmlui_visual/design_tokens.hpp. Module panes are the direct children of #studio-panes, and the Properties pane
// holds the workbench's property_panel_markup().
inline constexpr char studio_stylesheet[] = R"rcss(
body { position: absolute; left: 0; top: 0; width: 100%; height: 100%; margin: 0; font-size: var(--font-body);
    color: var(--color-fg); background-color: var(--color-surface-rail); }
#studio-panes { position: absolute; left: 0; top: 0; width: 100%; height: 100%; }
#studio-panes > div { background-color: var(--color-bg); }
.properties-empty { display: block; padding: var(--space-3) var(--space-4); line-height: var(--line-body);
    color: var(--color-fg-muted); }
.property { display: block; padding: var(--space-2) var(--space-4); }
.property label { display: block; font-size: var(--font-small); line-height: var(--line-tight);
    color: var(--color-fg-muted); }
.property input { display: block; box-sizing: border-box; width: 100%; height: var(--size-row);
    padding: 0 var(--space-2); line-height: var(--line-row); border: var(--border-width) var(--color-border);
    border-radius: var(--radius-s); background-color: var(--color-surface); color: var(--color-fg); cursor: text;
    tab-index: auto; }
.property input:focus { border-color: var(--color-accent); }
)rcss";

}
