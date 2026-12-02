/**
 * AppShell - CSS Grid-based layout container for viser client.
 *
 * Provides a robust three-column layout with:
 * - Top bar (optional)
 * - Left panel (collapsible)
 * - Central canvas area
 * - Right panel (collapsible)
 * - Status bar (optional)
 *
 * Uses CSS Grid for predictable layout - no spacer + absolute hacks.
 */

import { type Component, createMemo, type JSX, onMount } from "solid-js";
import { assignInlineVars } from "@vanilla-extract/dynamic";
import {
  appShell,
  canvasArea,
  leftPanelArea,
  leftPanelWidthVar,
  rightPanelArea,
  rightPanelWidthVar,
  statusBarArea,
  statusBarHeightVar,
  toolbarPanelArea,
  toolbarPanelHeightVar,
  topBarArea,
  topBarHeightVar,
} from "./AppLayout.css.ts";

// ============================================================================
// Types
// ============================================================================

export interface AppShellProps {
  /** Left panel width (e.g., "20em", "0px" when hidden) */
  leftPanelWidth: string;
  /** Right panel width (e.g., "20em", "0px" when hidden) */
  rightPanelWidth: string;
  /** Top bar height (e.g., "auto", "0px" when hidden) */
  topBarHeight?: string;
  /** Toolbar panel height (e.g., "auto", "0px" when hidden) */
  toolbarPanelHeight?: string;
  /** Status bar height (e.g., "auto", "0px" when hidden) */
  statusBarHeight?: string;
  /** Top bar content */
  topBar?: JSX.Element;
  /** Toolbar panel content (full-width, below top bar) */
  toolbarPanel?: JSX.Element;
  /** Left panel content */
  leftPanel?: JSX.Element;
  /** Central canvas content */
  canvas: JSX.Element;
  /** Right panel content */
  rightPanel?: JSX.Element;
  /** Status bar content */
  statusBar?: JSX.Element;
  /** Additional class name */
  class?: string;
  /** Canvas context menu handler */
  onCanvasContextMenu?: (e: MouseEvent) => void;
  /** Canvas background color */
  canvasBackground?: string;
}

// ============================================================================
// Component
// ============================================================================

const AppShell: Component<AppShellProps> = (props) => {
  let shellRef: HTMLDivElement | undefined;

  // Compute CSS custom properties for dynamic sizing
  const cssVars = createMemo(() =>
    assignInlineVars({
      [leftPanelWidthVar]: props.leftPanelWidth,
      [rightPanelWidthVar]: props.rightPanelWidth,
      [topBarHeightVar]: props.topBarHeight ?? "auto",
      [toolbarPanelHeightVar]: props.toolbarPanelHeight ?? "auto",
      [statusBarHeightVar]: props.statusBarHeight ?? "auto",
    })
  );

  // Enable grid transition AFTER the first layout settles, so the initial
  // server theme → panel width change doesn't cause a visible animated shrink.
  onMount(() => {
    requestAnimationFrame(() => {
      requestAnimationFrame(() => {
        if (shellRef) {
          shellRef.style.transition =
            "grid-template-columns 0.25s cubic-bezier(0.4, 0, 0.2, 1)";
        }
      });
    });
  });

  return (
    <div
      ref={shellRef}
      class={`${appShell}${props.class ? ` ${props.class}` : ""}`}
      style={cssVars()}
    >
      {/* Top Bar */}
      <div class={topBarArea}>
        {props.topBar}
      </div>

      {/* Toolbar Panel (full-width, below top bar) */}
      <div class={toolbarPanelArea}>
        {props.toolbarPanel}
      </div>

      {/* Left Panel */}
      <div class={leftPanelArea}>
        {props.leftPanel}
      </div>

      {/* Central Canvas */}
      <div
        class={canvasArea}
        onContextMenu={props.onCanvasContextMenu}
        style={{
          "background-color": props.canvasBackground,
        }}
      >
        {props.canvas}
      </div>

      {/* Right Panel */}
      <div class={rightPanelArea}>
        {props.rightPanel}
      </div>

      {/* Status Bar */}
      <div class={statusBarArea}>
        {props.statusBar}
      </div>
    </div>
  );
};

export default AppShell;
