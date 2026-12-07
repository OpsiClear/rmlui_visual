import type { ControlPanelChromeConfig } from "../apps/core/controlPanelModel.ts";
import type {
  ActivityBarPosition,
  PanelAlignment,
  PanelPosition,
  SideBarPosition,
} from "../workbench/types.ts";
import {
  resolveResponsiveShellLayout,
  resolveThemePanelWidthPx,
  type ResponsiveShellLayoutResult,
  shouldStartRightPanelExpanded,
  toCssPixels,
} from "./responsiveLayout.ts";

export interface WorkspaceGridInput {
  leftPanelWidth: string;
  rightPanelWidth: string;
  activityBarPosition: ActivityBarPosition;
  sideBarPosition: SideBarPosition;
  panelPosition: PanelPosition;
  panelAlignment: PanelAlignment;
  panelSize: string;
  panelMaximized: boolean;
}

/** Compose the workspace tracks around the primary and secondary sidebar slots. */
export function resolveWorkspaceGrid(input: WorkspaceGridInput) {
  const swapped = input.sideBarPosition === "Right";
  const [left, right] = swapped
    ? ["right-panel", "left-panel"]
    : ["left-panel", "right-panel"];
  const [leftWidth, rightWidth] = swapped
    ? [input.rightPanelWidth, input.leftPanelWidth]
    : [input.leftPanelWidth, input.rightPanelWidth];
  const hasPanel = input.panelSize !== "0px";
  const bottomPanel = hasPanel && input.panelPosition === "Bottom";
  const sidePanel = hasPanel && !bottomPanel;
  const maximized = hasPanel && input.panelMaximized;
  const flexible = "minmax(0, 1fr)";
  const compactEditor = "min(52px, 50%)";
  const columns = [
    leftWidth,
    maximized && sidePanel ? compactEditor : flexible,
    rightWidth,
  ];
  const rows = [maximized && bottomPanel ? compactEditor : flexible];
  const areas = [[left, "canvas", right]];

  if (bottomPanel) {
    rows.push(maximized ? flexible : `min(${input.panelSize}, 100%)`);
    areas.push([
      input.panelAlignment === "FullWidth" || input.panelAlignment === "Left"
        ? "panel"
        : left,
      "panel",
      input.panelAlignment === "FullWidth" || input.panelAlignment === "Right"
        ? "panel"
        : right,
    ]);
  } else if (sidePanel) {
    const size = maximized ? flexible : `min(${input.panelSize}, 100%)`;
    if (input.panelPosition === "Left") {
      columns.unshift(size);
      areas[0].unshift("panel");
    } else {
      columns.push(size);
      areas[0].push("panel");
    }
  }

  if (input.activityBarPosition === "Side") {
    const size = "var(--size-rail, 48px)";
    if (swapped) {
      columns.push(size);
      for (const row of areas) row.push("activity-bar");
    } else {
      columns.unshift(size);
      for (const row of areas) row.unshift("activity-bar");
    }
  } else if (input.activityBarPosition === "Top") {
    rows.unshift("auto");
    areas.unshift(columns.map(() => "activity-bar"));
  }

  return {
    columns: columns.join(" "),
    rows: rows.join(" "),
    areas: areas.map((row) => `"${row.join(" ")}"`).join(" "),
  };
}

export interface ViewportLayoutMetrics {
  width: number;
  rootFontSizePx: number;
}

export type RightPanelOpenPreference = "auto" | "open" | "closed";

export interface ShellLayoutStateInput {
  viewportMetrics: ViewportLayoutMetrics;
  messageSource: "websocket" | "file_playback" | "standalone";
  leftPanelVisibleFromTheme: boolean;
  leftPanelExpanded: boolean;
  leftPanelWidth: string;
  hasActivityBar: boolean;
  rightPanelVisibleFromTheme: boolean;
  rightPanelLayout: ControlPanelChromeConfig["rightPanelLayout"];
  rightPanelWidth: string;
  rightPanelOpenPreference: RightPanelOpenPreference;
}

export interface ShellLayoutState {
  viewportMetrics: ViewportLayoutMetrics;
  leftPanelBaseWidthPx: number;
  rightPanelBaseWidthPx: number;
  rightPanelRequestedOpen: boolean;
  presentation: ResponsiveShellLayoutResult;
  leftPanelWidthCss: string;
  rightPanelWidthCss: string;
  rightPanelBaseWidthCss: string;
  showLeftPanel: boolean;
  showRightPanel: boolean;
  showRightPanelExpandButton: boolean;
}

const hasWorkbenchChrome = (source: ShellLayoutStateInput["messageSource"]) =>
  source === "websocket" || source === "standalone";

function resolveRightPanelRequestedOpen(
  input: ShellLayoutStateInput,
  leftPanelBaseWidthPx: number,
  rightPanelBaseWidthPx: number,
): boolean {
  if (
    !hasWorkbenchChrome(input.messageSource) ||
    !input.rightPanelVisibleFromTheme
  ) {
    return false;
  }

  if (input.rightPanelOpenPreference === "open") {
    return true;
  }

  if (input.rightPanelOpenPreference === "closed") {
    return false;
  }

  return shouldStartRightPanelExpanded({
    viewportWidthPx: input.viewportMetrics.width,
    rootFontSizePx: input.viewportMetrics.rootFontSizePx,
    leftPanelVisible: hasWorkbenchChrome(input.messageSource) &&
      input.leftPanelVisibleFromTheme,
    leftPanelExpanded: input.leftPanelExpanded,
    leftPanelBaseWidthPx,
    hasActivityBar: input.hasActivityBar,
    rightPanelVisible: hasWorkbenchChrome(input.messageSource) &&
      input.rightPanelVisibleFromTheme,
    rightPanelBaseWidthPx,
    rightPanelLayout: input.rightPanelLayout,
  });
}

export function resolveShellLayoutState(
  input: ShellLayoutStateInput,
): ShellLayoutState {
  const leftPanelBaseWidthPx = resolveThemePanelWidthPx(
    input.leftPanelWidth,
    input.viewportMetrics.rootFontSizePx,
  );
  const rightPanelBaseWidthPx = resolveThemePanelWidthPx(
    input.rightPanelWidth,
    input.viewportMetrics.rootFontSizePx,
  );

  const rightPanelRequestedOpen = resolveRightPanelRequestedOpen(
    input,
    leftPanelBaseWidthPx,
    rightPanelBaseWidthPx,
  );

  const presentation = resolveResponsiveShellLayout({
    viewportWidthPx: input.viewportMetrics.width,
    rootFontSizePx: input.viewportMetrics.rootFontSizePx,
    leftPanelVisible: hasWorkbenchChrome(input.messageSource) &&
      input.leftPanelVisibleFromTheme,
    leftPanelExpanded: input.leftPanelExpanded,
    leftPanelBaseWidthPx,
    hasActivityBar: input.hasActivityBar,
    rightPanelVisible: hasWorkbenchChrome(input.messageSource) &&
      input.rightPanelVisibleFromTheme,
    rightPanelExpanded: rightPanelRequestedOpen,
    rightPanelBaseWidthPx,
    rightPanelLayout: input.rightPanelLayout,
  });

  return {
    viewportMetrics: input.viewportMetrics,
    leftPanelBaseWidthPx,
    rightPanelBaseWidthPx,
    rightPanelRequestedOpen,
    presentation,
    leftPanelWidthCss: toCssPixels(presentation.leftPanelWidthPx),
    rightPanelWidthCss: toCssPixels(presentation.rightPanelWidthPx),
    rightPanelBaseWidthCss: toCssPixels(rightPanelBaseWidthPx),
    showLeftPanel: presentation.leftPanelMode !== "hidden",
    showRightPanel: presentation.rightPanelMode !== "hidden",
    showRightPanelExpandButton: presentation.showRightPanelExpandButton,
  };
}
