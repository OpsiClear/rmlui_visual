import {
  type Accessor,
  createMemo,
  createSignal,
  onCleanup,
  onMount,
} from "solid-js";

import type { WorkbenchStore } from "../workbenchStore.ts";
import {
  type SideBarChoice,
  toCssPixels,
} from "./responsiveLayout.ts";
import {
  isHorizontalPanel,
  resolveShellLayoutState,
  type ShellLayoutStateInput,
  type ViewportLayoutMetrics,
} from "./shellLayoutState.ts";
import { DESIGN_METRIC_TOKENS } from "../../theme/generated/designTokens.generated.ts";

const separatorWidth = Number.parseFloat(DESIGN_METRIC_TOKENS["--border-indicator"]);

type WorkspaceGeometry = Pick<
  ShellLayoutStateInput,
  "viewportMetrics" | "hasActivityBar" | "sidePanel" | "zoom" | "compactRail" | "sideBarSashPx"
>;

function getViewportLayoutMetrics(container?: HTMLElement): ViewportLayoutMetrics {
  const rootFontSizePx = globalThis.document?.documentElement
    ? Number.parseFloat(
      globalThis.getComputedStyle(globalThis.document.documentElement).fontSize,
    ) || 16
    : 16;

  // innerWidth can be 0 when the browser window is minimized or in a headless
  // environment.  Treat 0 as a very narrow viewport so the layout resolver still
  // returns valid (non-negative) widths rather than producing NaN or zero-width
  // panels that confuse downstream CSS grid columns.
  const width = container?.clientWidth || globalThis.innerWidth || 1;

  return {
    width,
    rootFontSizePx,
  };
}

export interface UseShellLayoutStateOptions {
  store: WorkbenchStore;
  /** An embedded shell can resize independently of its window. */
  container?: HTMLElement;
  messageSource: "websocket" | "standalone";
  hasSideRail: Accessor<boolean>;
  primaryAvailable: Accessor<boolean>;
  secondaryAvailable: Accessor<boolean>;
  hasFallbackControls: Accessor<boolean>;
  showPanel: Accessor<boolean>;
}

export function useShellLayoutState(options: UseShellLayoutStateOptions) {
  const { store } = options;
  const [viewportMetrics, setViewportMetrics] = createSignal(
    getViewportLayoutMetrics(options.container),
  );
  const hasSideRail = createMemo(options.hasSideRail);
  const compactRail = createMemo(() => hasSideRail() && store.preferences.values().compactRail);
  const zoom = createMemo(() => store.preferences.values().zoom);
  const sideBarSashPx = createMemo(() =>
    store.insetSidebars() ? Math.max(1, Math.floor(separatorWidth * zoom())) : 0
  );
  const panelPosition = createMemo(() =>
    options.showPanel() ? store.panelPosition() : undefined
  );
  const panelFraction = createMemo(() => store.panelExtent().fraction);
  const panelMaximized = createMemo(() => store.panelExtent().maximized);
  // Only geometry changes replace this object. A dock preference survives
  // resizing, but permission to cover the editor belongs to one geometry.
  const geometry = createMemo<WorkspaceGeometry>(() => {
    const position = panelPosition();
    return {
      viewportMetrics: viewportMetrics(),
      hasActivityBar: hasSideRail(),
      compactRail: compactRail(),
      zoom: zoom(),
      sideBarSashPx: sideBarSashPx(),
      sidePanel: position && !isHorizontalPanel(position)
        ? { fraction: panelFraction(), maximized: panelMaximized() }
        : undefined,
    };
  });
  const [sideBarRequest, setSideBarRequest] = createSignal<{
    area: SideBarChoice;
    geometry?: WorkspaceGeometry;
  }>();
  onCleanup(store.onActionInvoke((id) => {
    if (id === "workbench.action.resetLayout") setSideBarRequest(undefined);
  }));

  onMount(() => {
    const resize = () => {
      const next = getViewportLayoutMetrics(options.container);
      const current = viewportMetrics();
      if (next.width !== current.width || next.rootFontSizePx !== current.rootFontSizePx) {
        setViewportMetrics(next);
      }
    };
    if (options.container) {
      const observer = new ResizeObserver(resize);
      observer.observe(options.container);
      onCleanup(() => observer.disconnect());
    }
    globalThis.addEventListener("resize", resize);
    onCleanup(() => globalThis.removeEventListener("resize", resize));
  });

  const state = createMemo(() => {
    const primary = !!store.selectedContainer("PrimarySideBar");
    const secondary = !!store.selectedContainer("SecondarySideBar") ||
      (!store.secondarySideBarCollapsed() && options.hasFallbackControls());
    const request = sideBarRequest();
    const space = geometry();
    return resolveShellLayoutState({
      ...space,
      messageSource: options.messageSource,
      sideBarPosition: store.sideBarPosition(),
      leftPanelVisibleFromTheme: options.primaryAvailable(),
      leftPanelExpanded: primary,
      leftPanelWidth: store.primarySideBarWidthPx(1),
      rightPanelVisibleFromTheme: options.secondaryAvailable(),
      rightPanelLayout: "collapsible",
      rightPanelWidth: store.secondarySideBarWidthPx(1),
      rightPanelOpenPreference: secondary ? "open" : "closed",
      preferredSideBar: request?.area,
      drawerRequested: request?.geometry === space,
    });
  });
  const primaryVisible = createMemo(() => state().showLeftPanel);
  const secondaryVisible = createMemo(() => state().showRightPanel);
  const drawer = createMemo(() => {
    const { leftPanelMode, rightPanelMode } = state().presentation;
    if (leftPanelMode === "drawer") return "PrimarySideBar";
    if (rightPanelMode === "drawer") return "SecondarySideBar";
    return undefined;
  });

  // Release the overlay without collapsing the saved dock or stealing focus from the destination.
  function releaseDrawer() {
    const area = drawer();
    if (area) setSideBarRequest({ area });
  }
  onCleanup(store.onEditorFocus(releaseDrawer));

  store.setAreaControls({
    PrimarySideBar: {
      available: options.primaryAvailable,
      visible: primaryVisible,
      onToggle: (open) => setSideBarRequest({
        area: open ? "PrimarySideBar" : "none",
        geometry: geometry(),
      }),
    },
    SecondarySideBar: {
      available: options.secondaryAvailable,
      visible: secondaryVisible,
      onToggle: (open) => setSideBarRequest({
        area: open ? "SecondarySideBar" : "none",
        geometry: geometry(),
      }),
    },
    Panel: {
      available: () => store.containersInArea("Panel", true).length > 0,
      visible: options.showPanel,
      onToggle: (open) => { if (open) releaseDrawer(); },
    },
  });
  onCleanup(() => store.setAreaControls({}));

  function resizeSideBar(area: "PrimarySideBar" | "SecondarySideBar", width: number) {
    const { workAreaWidthPx, leadingScale, trailingScale } = state();
    const leading = (area === "PrimarySideBar") === (store.sideBarPosition() === "Left");
    const scale = leading ? leadingScale : trailingScale;
    // Save the center of the snapped pixel's interval so a one-pixel key
    // step survives conversion back to a portable fraction and restoration.
    const requested = scale === 1 ? width : (Math.round(width) + (leading ? 0.5 : -0.5)) / scale;
    store.resizeSideBar(area, requested, workAreaWidthPx);
  }

  return {
    state,
    sideBarSashPx,
    primaryVisible,
    secondaryVisible,
    drawer,
    closeDrawer: () => {
      const area = drawer();
      if (area) store.toggleArea(area);
    },
    leftPanelWidth: createMemo(() => state().leftPanelWidthCss),
    rightPanelWidth: createMemo(() => state().rightPanelWidthCss),
    panelSize: createMemo(() =>
      isHorizontalPanel(store.panelPosition())
        ? `${store.panelExtent().fraction * 100}%`
        : toCssPixels(state().sidePanelWidthPx)
    ),
    resizeLeftPanel: (width: number) => resizeSideBar("PrimarySideBar", width),
    resizeRightPanel: (width: number) => resizeSideBar("SecondarySideBar", width),
  };
}
