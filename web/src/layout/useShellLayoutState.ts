import {
  type Accessor,
  createMemo,
  createSignal,
  onCleanup,
  onMount,
} from "solid-js";

import type { ControlPanelChromeConfig } from "../apps/core/controlPanelModel.ts";
import {
  resolveShellLayoutState,
  type RightPanelOpenPreference,
  type ViewportLayoutMetrics,
} from "./shellLayoutState.ts";

function getViewportLayoutMetrics(): ViewportLayoutMetrics {
  const rootFontSizePx = globalThis.document?.documentElement
    ? Number.parseFloat(
      globalThis.getComputedStyle(globalThis.document.documentElement).fontSize,
    ) || 16
    : 16;

  // innerWidth can be 0 when the browser window is minimized or in a headless
  // environment.  Treat 0 as a very narrow viewport so the layout resolver still
  // returns valid (non-negative) widths rather than producing NaN or zero-width
  // panels that confuse downstream CSS grid columns.
  const width = globalThis.innerWidth || 1;

  return {
    width,
    rootFontSizePx,
  };
}

export interface UseShellLayoutStateOptions {
  messageSource: Accessor<"websocket" | "file_playback" | "standalone">;
  leftPanelVisibleFromTheme: Accessor<boolean>;
  leftPanelExpanded: Accessor<boolean>;
  setLeftPanelExpanded: (value: boolean) => void;
  leftPanelWidth: Accessor<string>;
  hasActivityBar: Accessor<boolean>;
  rightPanelVisibleFromTheme: Accessor<boolean>;
  rightPanelLayout: Accessor<ControlPanelChromeConfig["rightPanelLayout"]>;
  rightPanelWidth: Accessor<string>;
}

export function useShellLayoutState(options: UseShellLayoutStateOptions) {
  const [viewportMetrics, setViewportMetrics] = createSignal(
    getViewportLayoutMetrics(),
  );
  const [rightPanelOpenPreference, setRightPanelOpenPreference] = createSignal<
    RightPanelOpenPreference
  >("auto");

  onMount(() => {
    const updateViewportMetrics = () => {
      setViewportMetrics(getViewportLayoutMetrics());
    };

    globalThis.addEventListener("resize", updateViewportMetrics);
    updateViewportMetrics();

    onCleanup(() => {
      globalThis.removeEventListener("resize", updateViewportMetrics);
    });
  });

  const state = createMemo(() =>
    resolveShellLayoutState({
      viewportMetrics: viewportMetrics(),
      messageSource: options.messageSource(),
      leftPanelVisibleFromTheme: options.leftPanelVisibleFromTheme(),
      leftPanelExpanded: options.leftPanelExpanded(),
      leftPanelWidth: options.leftPanelWidth(),
      hasActivityBar: options.hasActivityBar(),
      rightPanelVisibleFromTheme: options.rightPanelVisibleFromTheme(),
      rightPanelLayout: options.rightPanelLayout(),
      rightPanelWidth: options.rightPanelWidth(),
      rightPanelOpenPreference: rightPanelOpenPreference(),
    })
  );

  const isMobile = () => state().presentation.viewportMode === "mobile";

  const openRightPanel = () => {
    // On mobile, collapse left panel when opening right
    if (isMobile()) options.setLeftPanelExpanded(false);
    setRightPanelOpenPreference("open");
  };
  const closeRightPanel = () => setRightPanelOpenPreference("closed");
  const toggleRightPanel = () => {
    if (state().rightPanelRequestedOpen) {
      setRightPanelOpenPreference("closed");
    } else {
      openRightPanel();
    }
  };

  const toggleLeftPanel = () => {
    const expanding = !options.leftPanelExpanded();
    // On mobile, close right panel when expanding left
    if (isMobile() && expanding) {
      setRightPanelOpenPreference("closed");
    }
    options.setLeftPanelExpanded(expanding);
  };

  // Drag-resize overrides: when set, bypass the layout resolver's width.
  // Overrides are cleared when the layout resolver transitions the panel out of
  // "docked" mode (e.g. viewport shrink collapses or hides the panel), so the
  // resolver's responsive narrowing logic is not permanently bypassed.
  const [leftWidthOverride, setLeftWidthOverride] = createSignal<
    string | null
  >(null);
  const [rightWidthOverride, setRightWidthOverride] = createSignal<
    string | null
  >(null);

  // Clear stale drag overrides whenever the resolver changes panel modes away
  // from "docked".  This prevents a drag-expanded panel from keeping its
  // override after a viewport resize that should have collapsed or hidden it.
  createMemo(() => {
    if (state().presentation.leftPanelMode !== "docked") {
      setLeftWidthOverride(null);
    }
  });
  createMemo(() => {
    if (state().presentation.rightPanelMode !== "docked") {
      setRightWidthOverride(null);
    }
  });

  const resizeLeftPanel = (widthPx: number) =>
    setLeftWidthOverride(`${widthPx}px`);
  const resizeRightPanel = (widthPx: number) =>
    setRightWidthOverride(`${widthPx}px`);

  return {
    state,
    viewportMetrics,
    leftPanelWidth: createMemo(
      () => leftWidthOverride() ?? state().leftPanelWidthCss,
    ),
    rightPanelWidth: createMemo(
      () => rightWidthOverride() ?? state().rightPanelWidthCss,
    ),
    rightPanelBaseWidth: createMemo(() => state().rightPanelBaseWidthCss),
    showLeftPanel: createMemo(() => state().showLeftPanel),
    leftPanelDocked: createMemo(
      () => state().presentation.leftPanelMode === "docked",
    ),
    showRightPanel: createMemo(() => state().showRightPanel),
    showRightPanelExpandButton: createMemo(
      () => state().showRightPanelExpandButton,
    ),
    toggleLeftPanel,
    openRightPanel,
    closeRightPanel,
    toggleRightPanel,
    resizeLeftPanel,
    resizeRightPanel,
    resetRightPanelPreference: () => setRightPanelOpenPreference("auto"),
  };
}
