import { type Component, createMemo, type JSX, onMount, Show } from "solid-js";
import type {
  ActivityBarPosition,
  PanelAlignment,
  PanelPosition,
  SideBarPosition,
} from "../workbench/types.ts";
import "./AppLayout.css";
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
      class={`app-shell${props.class ? ` ${props.class}` : ""}`}
      style={{
        "grid-template-rows": `${props.topBarHeight ?? "auto"} ${
          props.toolbarPanelHeight ?? "auto"
        } minmax(0, 1fr) ${props.statusBarHeight ?? "auto"}`,
      }}
    >
      {/* Top Bar */}
      <div class="app-top-bar-area">
        {props.topBar}
      </div>

      {/* Toolbar Panel (full-width, below top bar) */}
      <div class="app-toolbar-panel-area">
        {props.toolbarPanel}
      </div>

      <div
        ref={workspaceRef}
        class="app-workspace-area"
        style={{
          "grid-template-columns": workspaceGrid().columns,
          "grid-template-rows": workspaceGrid().rows,
          "grid-template-areas": workspaceGrid().areas,
        }}
      >
        <Show when={activityBar()}>
          <div class="app-activity-bar-area">{activityBar()}</div>
        </Show>
        <div class="app-left-panel-area">{props.leftPanel}</div>
        <div
          class="app-canvas-area"
          onContextMenu={props.onCanvasContextMenu}
          style={{ "background-color": props.canvasBackground }}
        >
          {props.canvas}
        </div>
        <div class="app-right-panel-area">{props.rightPanel}</div>
        <Show when={panelContent()}>
          <div class="app-workbench-panel-area">{panelContent()}</div>
        </Show>
      </div>

      {/* Status Bar */}
      <div class="app-status-bar-area">
        {props.statusBar}
      </div>
    </div>
  );
};

export default AppShell;
