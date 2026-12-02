/**
 * AppLayout - CSS Grid-based layout system for viser client.
 *
 * Architecture:
 * - Uses CSS Grid for predictable, robust panel layout
 * - No spacer + absolute hacks - panels are real grid children
 * - CSS custom properties for dynamic sizing with smooth transitions
 * - VS Code-inspired but with refined, professional aesthetics
 *
 * Grid Structure:
 * +------------------------------------------+
 * |               top-bar                    |
 * +------------------------------------------+
 * |            toolbar-panel                 |
 * +--------+--------------------+------------+
 * |  left  |      canvas        |   right    |
 * | panel  |                    |   panel    |
 * +--------+--------------------+------------+
 * |              status-bar                  |
 * +------------------------------------------+
 */

import { createVar, globalStyle, style } from "@vanilla-extract/css";

// ============================================================================
// CSS Custom Properties (reactive sizing)
// ============================================================================

export const leftPanelWidthVar = createVar();
export const rightPanelWidthVar = createVar();
export const topBarHeightVar = createVar();
export const toolbarPanelHeightVar = createVar();
export const statusBarHeightVar = createVar();

// ============================================================================
// App Shell - Root Grid Container
// ============================================================================

export const appShell = style({
  display: "grid",
  gridTemplateAreas: `
    "top-bar       top-bar   top-bar"
    "toolbar-panel toolbar-panel toolbar-panel"
    "left-panel    canvas    right-panel"
    "status-bar    status-bar status-bar"
  `,
  gridTemplateColumns: `${leftPanelWidthVar} 1fr ${rightPanelWidthVar}`,
  gridTemplateRows:
    `${topBarHeightVar} ${toolbarPanelHeightVar} 1fr ${statusBarHeightVar}`,
  width: "100%",
  height: "100%",
  overflow: "hidden",
  backgroundColor: "var(--vscode-editor-background)",
  color: "var(--vscode-editor-foreground)",
  // Grid transition is added dynamically after first layout to prevent
  // visible shrink on initial load (default width → server theme width).
});

// ============================================================================
// Grid Areas
// ============================================================================

export const topBarArea = style({
  gridArea: "top-bar",
  minHeight: 0,
  overflow: "hidden",
});

export const toolbarPanelArea = style({
  gridArea: "toolbar-panel",
  minHeight: 0,
  overflow: "hidden",
  // Same background as ToolbarContainer for uniform look
  backgroundColor: "var(--vscode-toolbar-hoverBackground)",
  color: "var(--vscode-titleBar-activeForeground)",
  borderBottom: "1px solid var(--vscode-editorWidget-border)",
});

export const leftPanelArea = style({
  gridArea: "left-panel",
  minWidth: 0,
  minHeight: 0,
  overflow: "hidden",
  // Background handled by child components to avoid gaps when collapsed
  color: "var(--vscode-sideBar-foreground)",
});

export const canvasArea = style({
  gridArea: "canvas",
  minWidth: 0,
  minHeight: 0,
  overflow: "hidden",
  position: "relative",
  // Canvas background handled by theme
});

export const rightPanelArea = style({
  gridArea: "right-panel",
  minWidth: 0,
  minHeight: 0,
  overflow: "hidden",
  backgroundColor: "var(--vscode-sideBar-background)",
  color: "var(--vscode-sideBar-foreground)",
  borderLeft: "1px solid var(--vscode-sideBar-border, transparent)",
});

export const statusBarArea = style({
  gridArea: "status-bar",
  minHeight: 0,
  overflow: "hidden",
});

// ============================================================================
// Panel Components
// ============================================================================

export const panel = style({
  display: "flex",
  flexDirection: "column",
  height: "100%",
  width: "100%",
  // Allow this panel to shrink below its intrinsic content width when it sits
  // as a flex item (e.g. the inner Panel next to the ActivityBar). Without
  // min-width: 0 the default `min-width: auto` is the content's min size,
  // which prevents shrinking and lets long-label inputs blow the panel wider
  // than its grid cell — leaking content past the visible panel edge.
  minWidth: 0,
  // overflow: "hidden" would clip the resize handle's -2px overhang.
  // The grid area wrappers (leftPanelArea / rightPanelArea) already clip the
  // cell boundary, so "visible" here is safe and lets the handle render fully.
  overflow: "visible",
  position: "relative",
});

export const panelHeader = style({
  display: "flex",
  alignItems: "center",
  justifyContent: "space-between",
  // Match total content indentation: panelContent (sm) + component padding (sm) = md
  // No left padding - collapse button sits flush to edge
  padding:
    "var(--viser-spacing-xs) var(--viser-spacing-md) var(--viser-spacing-xs) 0",
  height: "var(--viser-component-panelHeader-height)",
  minHeight: "var(--viser-component-panelHeader-height)",
  fontSize: "var(--viser-typography-fontSize-sm)",
  fontWeight: "var(--viser-typography-fontWeight-medium)",
  textTransform: "uppercase",
  letterSpacing: "var(--viser-component-typography-letterSpacingCompact)",
  color: "var(--vscode-sideBarSectionHeader-foreground)",
  whiteSpace: "nowrap",
  boxSizing: "border-box",
  flexShrink: 0,
  // position: relative keeps the header in normal document flow; no zIndex
  // needed here — the resize handle (z-index: 10) sits on the panel root,
  // not inside panelContent, so there is no stacking conflict.
  position: "relative",
  backgroundColor: "inherit",
});

export const panelHeaderCollapsed = style({
  justifyContent: "center",
  // Reduce padding when collapsed to maximize button space
  padding: "var(--viser-spacing-xs)",
});

export const panelDivider = style({
  borderTop: "1px solid var(--vscode-sideBarSectionHeader-border)",
  flexShrink: 0,
});

export const panelContent = style({
  flexGrow: 1,
  // minHeight: 0 is required so the flex child can actually shrink below its
  // intrinsic height and hand over scroll to overflow: auto.  Without this,
  // the content div expands the panel instead of scrolling.
  minHeight: 0,
  minWidth: 0,
  overflow: "auto",
  padding: "var(--viser-spacing-sm)",
});

export const panelTitle = style({
  flexGrow: 1,
  overflow: "hidden",
  textOverflow: "ellipsis",
  whiteSpace: "nowrap",
  paddingLeft: "var(--viser-spacing-sm)",
});

// ============================================================================
// Panel Toolbar
// ============================================================================

export const panelToolbar = style({
  display: "flex",
  flexDirection: "row",
  alignItems: "center",
  gap: "2px",
  marginLeft: "auto",
});

// ============================================================================
// Collapsed Panel State
// ============================================================================

export const collapsedTitle = style({
  flexGrow: 1,
  display: "flex",
  flexDirection: "column",
  alignItems: "center",
  paddingTop: "var(--viser-spacing-lg)",
  opacity: "var(--viser-opacity-dimmed)",
  // Clip long rotated titles at the panel boundary; without this the
  // whiteSpace: "nowrap" text overflows the narrow collapsed panel width.
  overflow: "hidden",
  // maxHeight ensures the title fills the column direction without spilling
  // below the panel bottom edge (flexGrow handles the available space).
  maxHeight: "100%",
});

export const collapsedTitleText = style({
  writingMode: "vertical-rl",
  transform: "rotate(180deg)",
  whiteSpace: "nowrap",
});

// ============================================================================
// Global Styles
// ============================================================================

// Ensure grid children respect min-width: 0 for proper sizing
globalStyle(`${appShell} > *`, {
  minWidth: 0,
  minHeight: 0,
});
