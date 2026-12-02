import { type Component, createMemo, type JSX, onMount, Show } from "solid-js";
import { assignInlineVars } from "@vanilla-extract/dynamic";
import type {
  ActivityBarPosition,
  PanelAlignment,
  PanelPosition,
  SideBarPosition,
} from "../workbench/types.ts";
import {
  activityBarArea,
  appShell,
  canvasArea,
  leftPanelArea,
  rightPanelArea,
  statusBarArea,
  statusBarHeightVar,
  toolbarPanelArea,
  toolbarPanelHeightVar,
  topBarArea,
  topBarHeightVar,
  workbenchPanelArea,
  workspaceArea,
} from "./AppLayout.css.ts";
import { resolveWorkspaceGrid } from "./shellLayoutState.ts";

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
  activityBar?: JSX.Element;
  activityBarPosition?: ActivityBarPosition;
  sideBarPosition?: SideBarPosition;
  panel?: JSX.Element;
  panelPosition?: PanelPosition;
  panelAlignment?: PanelAlignment;
  /** CSS length or percentage for the panel's width or height. */
  panelSize?: string;
  panelMaximized?: boolean;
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
  let workspaceRef: HTMLDivElement | undefined;

  // Compute CSS custom properties for dynamic sizing
  const cssVars = createMemo(() =>
    assignInlineVars({
      [topBarHeightVar]: props.topBarHeight ?? "auto",
      [toolbarPanelHeightVar]: props.toolbarPanelHeight ?? "auto",
      [statusBarHeightVar]: props.statusBarHeight ?? "auto",
    })
  );
  // Slot ownership changes only when visibility or content changes. Resizing
  // or moving a region should keep its component instances mounted.
  const showActivityBar = createMemo(() =>
    props.activityBarPosition !== "Hidden"
  );
  const showPanel = createMemo(() =>
    !!props.panelSize && props.panelSize !== "0px"
  );
  const activityBar = createMemo(() =>
    showActivityBar() ? props.activityBar : undefined
  );
  const panelContent = createMemo(() => showPanel() ? props.panel : undefined);
  const workspaceGrid = createMemo(() =>
    resolveWorkspaceGrid({
      leftPanelWidth: props.leftPanelWidth,
      rightPanelWidth: props.rightPanelWidth,
      activityBarPosition: activityBar()
        ? props.activityBarPosition ?? "Side"
        : "Hidden",
      sideBarPosition: props.sideBarPosition ?? "Left",
      panelPosition: props.panelPosition ?? "Bottom",
      panelAlignment: props.panelAlignment ?? "FullWidth",
      panelSize: panelContent() ? props.panelSize ?? "0px" : "0px",
      panelMaximized: props.panelMaximized ?? false,
    })
  );

  // Enable grid transition AFTER the first layout settles, so the initial
  // server theme → panel width change doesn't cause a visible animated shrink.
  onMount(() => {
    requestAnimationFrame(() => {
      requestAnimationFrame(() => {
        if (workspaceRef) {
          workspaceRef.style.transition =
            "grid-template-columns 0.25s cubic-bezier(0.4, 0, 0.2, 1)";
        }
      });
    });
  });

  return (
    <div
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

      <div
        ref={workspaceRef}
        class={workspaceArea}
        style={{
          "grid-template-columns": workspaceGrid().columns,
          "grid-template-rows": workspaceGrid().rows,
          "grid-template-areas": workspaceGrid().areas,
        }}
      >
        <Show when={activityBar()}>
          <div class={activityBarArea}>{activityBar()}</div>
        </Show>
        <div class={leftPanelArea}>{props.leftPanel}</div>
        <div
          class={canvasArea}
          onContextMenu={props.onCanvasContextMenu}
          style={{ "background-color": props.canvasBackground }}
        >
          {props.canvas}
        </div>
        <div class={rightPanelArea}>{props.rightPanel}</div>
        <Show when={panelContent()}>
          <div class={workbenchPanelArea}>{panelContent()}</div>
        </Show>
      </div>

      {/* Status Bar */}
      <div class={statusBarArea}>
        {props.statusBar}
      </div>
    </div>
  );
};

export default AppShell;
