import {
  children,
  type Component,
  createComputed,
  createEffect,
  createMemo,
  type JSX,
  on,
  onCleanup,
  onMount,
  Show,
} from "solid-js";
import type {
  ActivityBarPosition,
  PanelAlignment,
  PanelPosition,
  SideBarPosition,
} from "../types.ts";
import {
  hasOpenKeyboardDialog,
  isPlainKeyboardShortcut,
} from "../../utils/keyboardEventUtils.ts";
import "./AppLayout.css";
import "./layoutControls.css";
import { resolveWorkspaceGrid } from "./shellLayoutState.ts";
import { t } from "../locale.ts";
import { dismissHover } from "../ui/HoverTooltip.tsx";

// ============================================================================
// Types
// ============================================================================

export interface AppShellProps {
  /** Primary sidebar track, excluding the activity rail. */
  leftPanelWidth: string;
  /** Secondary sidebar track. Sidebar names stay logical when swapped. */
  rightPanelWidth: string;
  /** Portion of each sidebar track reserved for an external resize handle. */
  sideBarSashPx?: number;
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
  showActivityBar?: boolean;
  activityBarPosition?: ActivityBarPosition;
  sideBarPosition?: SideBarPosition;
  drawer?: "PrimarySideBar" | "SecondarySideBar";
  onCloseDrawer?: () => void;
  panel?: JSX.Element;
  panelPosition?: PanelPosition;
  panelAlignment?: PanelAlignment;
  /** CSS length or percentage for the panel's width or height. */
  panelSize?: string;
  panelMaximized?: boolean;
  zoom?: number;
  centeredLayout?: boolean;
  zenMode?: boolean;
  /** Workspace-only Zen retains application commands and the status line. */
  zenScope?: "window" | "workspace";
  onExitZen?: () => void;
  /** Moves the focus to the content of the active editor. Without it the editor's frame gets the focus. */
  onFocusEditor?: () => void;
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

// WorkbenchRegion order is logical, even when the side bars are swapped.
const toolbarRegion = ".workbench-titlebar-left .workbench-titlebar-slot, .app-toolbar-panel-area, .workbench-editor-command-bar";
const regions = [
  ".app-activity-bar-area",
  ".app-left-panel-area",
  toolbarRegion,
  ".app-canvas-area",
  ".app-right-panel-area",
  ".app-workbench-panel-area",
  ".app-status-bar-area",
  ".app-top-bar-area",
];
const regionSelector = regions.join(", ");
const focusScope = `.workbench-editor-group, ${regionSelector}`;
const controls = "button, input, select, textarea, a[href], summary, [tabindex]";
const unavailable =
  '[hidden], [inert], [aria-hidden="true"], [aria-disabled="true"], :disabled';

function overlayOwnsKeys() {
  return hasOpenKeyboardDialog() ||
    document.querySelector('.workbench-menu, [role="menu"]:not([hidden])');
}

const AppShell: Component<AppShellProps> = (props) => {
  let shell!: HTMLDivElement;
  let workspace!: HTMLDivElement;
  const lastFocus = new WeakMap<HTMLElement, HTMLElement>();
  let beforeZen: HTMLElement | undefined;

  function rememberFocus(event: FocusEvent) {
    const target = event.target;
    if (!(target instanceof HTMLElement) || !shell.contains(target)) return;
    if (target.tabIndex < 0 || target.matches('[role="separator"]')) return;
    const scope = target.closest<HTMLElement>(focusScope);
    if (scope) lastFocus.set(scope, target);
  }

  function focusRegion(region: HTMLElement) {
    if (!region.offsetWidth || !region.offsetHeight || region.closest(unavailable)) return false;
    const scope = region.querySelector<HTMLElement>(".workbench-editor-group.active") ?? region;
    function focus(target: HTMLElement | null | undefined) {
      if (
        !target || target.tabIndex < 0 || !scope.contains(target) ||
        target.closest(regionSelector) !== region || target.matches('[role="separator"]') ||
        target.closest(unavailable) || !target.offsetWidth || !target.offsetHeight
      ) return false;
      target.focus();
      return document.activeElement === target;
    }

    if (focus(lastFocus.get(scope))) return true;
    if (focus(scope.querySelector<HTMLElement>(
      '.workbench-activity-item.active, .workbench-panel-tab[aria-selected="true"], .workbench-command-center, ' +
        '.workbench-section-header, .workbench-editor-body [tabindex="0"]',
    ))) return true;
    for (const control of scope.querySelectorAll<HTMLElement>(controls)) {
      if (focus(control)) return true;
    }
    return false;
  }

  function focusLost() {
    const active = document.activeElement;
    return !active || active === document.body || !!active.closest("[hidden]");
  }

  /** Go back to where the user was in the active editor, or else to its content. */
  function focusEditor() {
    const panel = !props.zenMode && props.panelMaximized &&
      workspace.querySelector<HTMLElement>(".app-workbench-panel-area");
    // A maximized panel covers the editors.
    if (panel && focusRegion(panel)) return;
    const group = workspace.querySelector<HTMLElement>(".workbench-editor-group.active");
    const body = group?.querySelector<HTMLElement>(".workbench-editor-body");
    const last = group && lastFocus.get(group);
    if (last && body?.contains(last) && !last.closest(unavailable)) last.focus({ preventScroll: true });
    if (focusLost()) props.onFocusEditor?.();
    if (focusLost()) body?.focus({ preventScroll: true });
  }

  function handleLayoutKeys(event: KeyboardEvent) {
    if (
      (event.key === "Escape" || event.key === "Tab") && drawer() &&
      isPlainKeyboardShortcut(event, true) && !overlayOwnsKeys()
    ) {
      if (event.key === "Escape" && !event.defaultPrevented && !event.repeat) {
        event.preventDefault();
        props.onCloseDrawer?.();
        return;
      }
      const panel = event.key === "Tab" && document.activeElement?.closest(".app-side-drawer");
      if (panel && workspace.contains(panel)) {
        let first: HTMLElement | undefined;
        let last: HTMLElement | undefined;
        for (const control of panel.querySelectorAll<HTMLElement>(controls)) {
          if (control.tabIndex < 0 || control.closest(unavailable) ||
            !control.offsetWidth || !control.offsetHeight) continue;
          first ??= control;
          last = control;
        }
        if (document.activeElement === (event.shiftKey ? first : last) ||
          document.activeElement === panel.querySelector("aside")) {
          event.preventDefault();
          (event.shiftKey ? last : first)?.focus();
        }
        return;
      }
    }
    if (
      props.zenMode && props.onExitZen && event.key === "Escape" && !event.defaultPrevented &&
      isPlainKeyboardShortcut(event) && !event.repeat && !overlayOwnsKeys()
    ) {
      event.preventDefault();
      props.onExitZen();
      return;
    }
    if (event.key !== "F6" || !isPlainKeyboardShortcut(event, true)) return;
    if (overlayOwnsKeys()) {
      event.preventDefault();
      return;
    }
    const active = document.activeElement;
    if (active !== document.body && !shell.contains(active)) return;
    if (event.repeat) {
      event.preventDefault();
      return;
    }
    const step = event.shiftKey ? -1 : 1;
    let index = regions.findIndex((selector) => active?.closest(selector));
    if (index === -1 && event.shiftKey) index = 0;
    for (let i = 0; i < regions.length; i++) {
      index = (index + step + regions.length) % regions.length;
      for (const region of shell.querySelectorAll<HTMLElement>(regions[index])) {
        if (focusRegion(region)) {
          event.preventDefault();
          return;
        }
      }
    }
  }

  onMount(() => {
    document.addEventListener("keydown", handleLayoutKeys);
    onCleanup(() => document.removeEventListener("keydown", handleLayoutKeys));
  });

  // Slot ownership changes only when visibility or content changes. Resizing
  // or moving a region should keep its component instances mounted.
  const windowZen = createMemo(() => props.zenMode && props.zenScope !== "workspace");
  const showActivityBar = createMemo(() =>
    props.showActivityBar !== false && props.activityBarPosition !== "Hidden"
  );
  const activityBar = children(() => showActivityBar() ? props.activityBar : undefined);
  const activityPosition = createMemo(() =>
    activityBar() ? props.activityBarPosition ?? "Side" : "Hidden"
  );
  const primary = children(() => props.leftPanel);
  const secondary = children(() => props.rightPanel);
  const drawer = createMemo(() => {
    const area = props.drawer;
    if (props.zenMode || !area) return;
    return (area === "PrimarySideBar" ? primary() : secondary()) ? area : undefined;
  });
  const showPanel = createMemo(() =>
    !!props.panelSize && props.panelSize !== "0px"
  );
  const panelContent = children(() => showPanel() ? props.panel : undefined);

  // As in VS Code, the active editor takes over the focus of a part that closes. The part still has it here, before
  // the DOM changes, and has lost it in the microtask, unless a closing drawer or the caller gave it to something else.
  createComputed(on([() => props.zenMode, primary, secondary, panelContent], () => {
    const control = document.activeElement as HTMLElement | null;
    if (!control || !shell.contains(control)) return;
    queueMicrotask(() => {
      if (!focusLost()) return;
      // Zen only hides the part, and gives the focus back when it ends.
      if (props.zenMode) beforeZen = control;
      focusEditor();
    });
  }, { defer: true }));
  createEffect(on(() => props.zenMode, (zen) => {
    if (zen) return;
    const previous = beforeZen;
    beforeZen = undefined;
    if (previous?.isConnected && !previous.closest(unavailable)) previous.focus({ preventScroll: true });
  }));
  const workspaceGrid = createMemo(() =>
    props.zenMode
      ? { columns: "minmax(0, 1fr)", rows: "minmax(0, 1fr)", areas: '"canvas"' }
      : resolveWorkspaceGrid({
        leftPanelWidth: primary() && drawer() !== "PrimarySideBar" ? "var(--primary-track, var(--primary-width))" : "0px",
        rightPanelWidth: secondary() && drawer() !== "SecondarySideBar" ? "var(--secondary-track, var(--secondary-width))" : "0px",
        activityBarPosition: activityPosition(),
        sideBarPosition: props.sideBarPosition ?? "Left",
        panelPosition: props.panelPosition ?? "Bottom",
        panelAlignment: props.panelAlignment ?? "FullWidth",
        panelSize: panelContent() ? props.panelSize ?? "0px" : "0px",
        panelMaximized: props.panelMaximized ?? false,
        zoom: props.zoom,
      })
  );

  // Synchronous focus handlers read and update the rail's reactive state.
  // Run this transfer once per drawer transition, never on a focus change.
  createEffect(on(drawer, (area) => {
    if (!area || hasOpenKeyboardDialog()) return;
    const previous = document.activeElement;
    const slot = workspace.querySelector<HTMLElement>(
      area === "PrimarySideBar" ? ".app-left-panel-area" : ".app-right-panel-area",
    )!;
    const panel = slot.querySelector<HTMLElement>("aside") ?? slot;
    panel.focus({ preventScroll: true });
    onCleanup(() => {
      if (
        previous instanceof HTMLElement && previous.isConnected &&
        !hasOpenKeyboardDialog() &&
        (panel.contains(document.activeElement) || document.activeElement === document.body)
      ) {
        previous.focus({ preventScroll: true });
        // Restoring focus after a drawer transition is not a fresh request for help.
        dismissHover(previous);
      }
    });
  }));

  return (
    <div
      ref={shell}
      onFocusIn={rememberFocus}
      class={`app-shell${props.class ? ` ${props.class}` : ""}`}
      style={{
        "grid-template-rows": windowZen()
          ? "0px 0px minmax(0, 1fr) 0px"
          : `${props.topBarHeight ?? "auto"} ${
            props.toolbarPanelHeight ?? "auto"
          } minmax(0, 1fr) ${props.statusBarHeight ?? "auto"}`,
      }}
    >
      {/* Top Bar */}
      <div class="app-top-bar-area" hidden={windowZen()} inert={!!drawer()}>
        {props.topBar}
      </div>

      {/* Toolbar Panel (full-width, below top bar) */}
      <div class="app-toolbar-panel-area" hidden={windowZen() || props.toolbarPanelHeight === "0px"} inert={!!drawer()}>
        {props.toolbarPanel}
      </div>

      <div
        ref={workspace}
        class="app-workspace-area"
        classList={{
          "app-workspace-area--swapped": props.sideBarPosition === "Right",
          "app-workspace-area--inset-sidebars": !!props.sideBarSashPx,
          "app-workspace-area--rail": activityPosition() === "Side",
          "app-workspace-area--top": activityPosition() === "Top",
          "app-workspace-area--bottom": activityPosition() === "Bottom",
        }}
        style={{
          "--sidebar-sash": props.sideBarSashPx ? `${props.sideBarSashPx}px` : undefined,
          "--primary-width": props.leftPanelWidth,
          "--secondary-width": props.rightPanelWidth,
          "grid-template-columns": workspaceGrid().columns,
          "grid-template-rows": workspaceGrid().rows,
          "grid-template-areas": workspaceGrid().areas,
        }}
      >
        <Show when={activityBar()}>
          <div class="app-activity-bar-area" hidden={props.zenMode}>
            {activityBar()}
          </div>
        </Show>
        <Show when={drawer()}>
          <div class="app-drawer-backdrop" onClick={props.onCloseDrawer} />
        </Show>
        <div
          class="app-left-panel-area"
          tabIndex={-1}
          hidden={props.zenMode || !primary()}
          inert={drawer() === "SecondarySideBar"}
          classList={{ "app-side-drawer": drawer() === "PrimarySideBar" }}
        >
          {primary()}
        </div>
        <div
          class="app-canvas-area"
          classList={{ "app-canvas-area--centered": props.centeredLayout }}
          inert={!!drawer()}
          onContextMenu={props.onCanvasContextMenu}
          style={{ "background-color": props.canvasBackground }}
        >
          {props.canvas}
        </div>
        <div
          class="app-right-panel-area"
          tabIndex={-1}
          hidden={props.zenMode || !secondary()}
          inert={drawer() === "PrimarySideBar"}
          classList={{ "app-side-drawer": drawer() === "SecondarySideBar" }}
        >
          {secondary()}
        </div>
        <Show when={panelContent()}>
          <div class="app-workbench-panel-area" hidden={props.zenMode} inert={!!drawer()}>
            {panelContent()}
          </div>
        </Show>
      </div>

      {/* Status Bar */}
      <div class="app-status-bar-area" hidden={windowZen() || props.statusBarHeight === "0px"} inert={!!drawer()}>
        {props.statusBar}
      </div>

      <Show when={props.zenMode}>
        <div class="app-zen-exit-pill" role="status" aria-live="polite">
          <span>{t("Zen Mode")} · Esc / Ctrl+Alt+Z</span>
          <Show when={props.onExitZen}>
            {(exit) => (
              <button type="button" class="workbench-view-action workbench-view-action--secondary" onClick={() => exit()()}>
                {t("Close")}
              </button>
            )}
          </Show>
        </div>
      </Show>
    </div>
  );
};

export default AppShell;
