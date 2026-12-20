import { appearanceSettings } from "../../theme/generated/appearanceContract.ts";
import {
  editor_minimum,
  editor_strip,
  panel_bounds,
  sidebar_max_share,
  sidebar_min_share,
} from "../../theme/generated/designScale.ts";
import type {
  ActivityBarPosition,
  PanelAlignment,
  PanelPosition,
  PanelSize,
  SideBarPosition,
} from "../types.ts";

export type RightPanelLayout = "fixed" | "collapsible" | "floating";
import {
  resolveActivityBarWidthPx,
  resolveResponsiveShellLayout,
  resolveThemePanelWidthPx,
  type ResponsiveShellLayoutResult,
  type SideBarChoice,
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
  zoom?: number;
}

export const alignmentNames: Record<PanelAlignment, string> = {
  FullWidth: "Full Width",
  EditorWidth: "Editor Width",
  Left: "Left",
  Right: "Right",
};

export function isHorizontalPanel(position: PanelPosition) {
  return position === "Bottom" || position === "Top";
}

// The horizontal grid and its sash share one snapped edge. Side docks stay
// fractional until the renderer snaps the two sidebar dividers.
export function panelResizeBounds(
  available: number, zoom: number, horizontal: boolean,
  density: (typeof appearanceSettings.density.choices)[number] = appearanceSettings.density.default,
  textSize: number = appearanceSettings.textSize.default,
) {
  const bounds = panel_bounds(available, zoom, horizontal, editor_minimum, density === "compact", textSize);
  if (!horizontal) return bounds;
  return {
    minimum: Math.min(available, Math.round(bounds.minimum)),
    maximum: Math.min(available, Math.round(bounds.maximum)),
    maximized: Math.min(available, Math.round(bounds.maximized)),
  };
}

function panelRow(input: WorkspaceGridInput, horizontalBar: boolean) {
  const available = horizontalBar ? "max(0px, 100% - var(--size-rail-compact))" : "100%";
  if (input.panelMaximized) return `var(--workbench-panel-maximized, ${available})`;
  const requested = horizontalBar && input.panelSize.endsWith("%")
    ? `calc(${available} * ${Number.parseFloat(input.panelSize) / 100})`
    : input.panelSize;
  // WorkbenchPanelArea measures the workspace minus its actual activity strip.
  // The host's requested CSS length or percentage remains intact across reflows.
  return `clamp(var(--workbench-panel-min, 0px), round(nearest, ${requested}, 1px), var(--workbench-panel-max, ${available}))`;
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
  const horizontalPanel = hasPanel && isHorizontalPanel(input.panelPosition);
  const sidePanel = hasPanel && !horizontalPanel;
  const horizontalBar = input.activityBarPosition === "Top" ||
    input.activityBarPosition === "Bottom";
  const maximized = hasPanel && input.panelMaximized;
  const flexible = "minmax(0, 1fr)";
  const zoom = input.zoom ?? 1;
  const compactEditor = `min(${editor_strip * zoom}px, 50%)`;
  const columns = [
    leftWidth,
    maximized && sidePanel ? compactEditor : flexible,
    rightWidth,
  ];
  const rows = [flexible];
  const areas = [[left, "canvas", right]];

  if (horizontalPanel) {
    const index = input.panelPosition === "Top" ? 0 : 1;
    rows.splice(index, 0, panelRow(input, horizontalBar));
    areas.splice(index, 0, [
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
    const size = "min(var(--size-rail), 100%)";
    if (swapped) {
      columns.push(size);
      for (const row of areas) row.push("activity-bar");
    } else {
      columns.unshift(size);
      for (const row of areas) row.unshift("activity-bar");
    }
  } else if (horizontalBar) {
    const index = input.activityBarPosition === "Top" ? 0 : rows.length;
    rows.splice(index, 0, "min(var(--size-rail-compact), 100%)");
    areas.splice(index, 0, columns.map(() => "activity-bar"));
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
  zoom?: number;
  compactRail?: boolean;
  /** Width reserved outside each docked side bar, not inside its saved fraction. */
  sideBarSashPx?: number;
  messageSource: "websocket" | "standalone";
  leftPanelVisibleFromTheme: boolean;
  leftPanelExpanded: boolean;
  /** Theme size or a restored fraction of the work area, excluding the rail. */
  leftPanelWidth: string | number;
  /** True for the side rail only. Top and bottom strips take a row, not a column. */
  hasActivityBar: boolean;
  sideBarPosition?: SideBarPosition;
  rightPanelVisibleFromTheme: boolean;
  rightPanelLayout: RightPanelLayout;
  rightPanelWidth: string | number;
  rightPanelOpenPreference: RightPanelOpenPreference;
  preferredSideBar?: SideBarChoice;
  drawerRequested?: boolean;
  sidePanel?: PanelSize;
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
  workAreaWidthPx: number;
  railWidthPx: number;
  sidePanelWidthPx: number;
  leadingScale: number;
  trailingScale: number;
  minLeftWidthPx: number;
  minRightWidthPx: number;
  maxLeftWidthPx: number;
  maxRightWidthPx: number;
  showLeftPanel: boolean;
  showRightPanel: boolean;
  showRightPanelExpandButton: boolean;
}

export function resolveShellLayoutState(
  input: ShellLayoutStateInput,
): ShellLayoutState {
  const { width, rootFontSizePx } = input.viewportMetrics;
  const zoom = input.zoom ?? 1;
  const rail = input.hasActivityBar
    ? Math.min(width, resolveActivityBarWidthPx(rootFontSizePx, input.compactRail, zoom))
    : 0;
  const workAreaWidthPx = width - rail;
  const sidePanel = input.sidePanel;
  // As in WorkbenchLayout::compose, a side-positioned Panel takes its
  // share before either sidebar, and fractions are relative to the work area.
  let sidePanelWidthPx = 0;
  if (sidePanel) {
    const { minimum, maximum, maximized } = panelResizeBounds(workAreaWidthPx, zoom, false);
    sidePanelWidthPx = sidePanel.maximized ? maximized :
      Math.min(maximum, Math.max(minimum, workAreaWidthPx * sidePanel.fraction));
  }
  const leftPanelBaseWidthPx = typeof input.leftPanelWidth === "number"
    ? workAreaWidthPx * input.leftPanelWidth
    : resolveThemePanelWidthPx(input.leftPanelWidth, rootFontSizePx);
  const rightPanelBaseWidthPx = typeof input.rightPanelWidth === "number"
    ? workAreaWidthPx * input.rightPanelWidth
    : resolveThemePanelWidthPx(input.rightPanelWidth, rootFontSizePx);

  const sash = input.sideBarSashPx ?? 0;
  const presentation = resolveResponsiveShellLayout({
    viewportWidthPx: width,
    railWidthPx: rail,
    sideBarSashPx: sash,
    zoom,
    sideBarPosition: input.sideBarPosition,
    leftPanelVisible: input.leftPanelVisibleFromTheme,
    leftPanelExpanded: input.leftPanelExpanded,
    leftPanelBaseWidthPx,
    rightPanelVisible: input.rightPanelVisibleFromTheme,
    rightPanelExpanded: input.rightPanelOpenPreference !== "closed",
    rightPanelBaseWidthPx,
    rightPanelLayout: input.rightPanelLayout,
    preferredSideBar: input.preferredSideBar,
    drawerRequested: input.drawerRequested,
    sidePanelWidthPx,
  });
  const rightPanelRequestedOpen = input.rightPanelVisibleFromTheme &&
    (input.rightPanelOpenPreference === "open" ||
      presentation.rightPanelMode !== "hidden");
  const dockWidth = workAreaWidthPx - sidePanelWidthPx;
  const swapped = input.sideBarPosition === "Right";
  const first = swapped ? "rightPanelWidthPx" : "leftPanelWidthPx";
  const last = swapped ? "leftPanelWidthPx" : "rightPanelWidthPx";
  const leading = presentation[first], trailing = presentation[last];
  const leadingSash = leading && sash, trailingSash = trailing && sash;
  const remaining = dockWidth - presentation.minimumCanvasWidthPx - leadingSash - trailingSash;
  const trailingRoom = dockWidth - leading;

  // The native dock splits the left pane first. Each split removes its
  // separator before flooring the left child; the right child gets the rest.
  const leadingScale = leadingSash ? (dockWidth - leadingSash) / dockWidth : 1;
  const leadingPx = (width: number) => leadingSash ? Math.floor(width * leadingScale) : width;
  presentation[first] = leadingPx(leading);
  const trailingScale = trailingSash
    ? (dockWidth - presentation[first] - leadingSash - trailingSash) / trailingRoom
    : 1;
  const trailingPx = (width: number) => trailingSash ? Math.ceil(width * trailingScale) : width;
  presentation[last] = trailingPx(trailing);
  const minLeading = leadingPx(dockWidth * sidebar_min_share);
  const minTrailing = trailingPx(trailingRoom * sidebar_min_share);
  const maxLeading = leadingPx(Math.max(0, Math.min(dockWidth * sidebar_max_share, remaining - trailing)));
  const maxTrailing = trailingPx(Math.max(0, Math.min(trailingRoom * sidebar_max_share, remaining - leading)));

  return {
    viewportMetrics: input.viewportMetrics,
    workAreaWidthPx,
    railWidthPx: rail,
    sidePanelWidthPx,
    leadingScale,
    trailingScale,
    minLeftWidthPx: swapped ? minTrailing : minLeading,
    minRightWidthPx: swapped ? minLeading : minTrailing,
    maxLeftWidthPx: swapped ? maxTrailing : maxLeading,
    maxRightWidthPx: swapped ? maxLeading : maxTrailing,
    leftPanelBaseWidthPx,
    rightPanelBaseWidthPx,
    rightPanelRequestedOpen,
    presentation,
    leftPanelWidthCss: toCssPixels(presentation.leftPanelWidthPx + (swapped ? trailingSash : leadingSash)),
    rightPanelWidthCss: toCssPixels(presentation.rightPanelWidthPx + (swapped ? leadingSash : trailingSash)),
    rightPanelBaseWidthCss: toCssPixels(rightPanelBaseWidthPx),
    showLeftPanel: presentation.leftPanelMode !== "hidden",
    showRightPanel: presentation.rightPanelMode !== "hidden",
    showRightPanelExpandButton: presentation.showRightPanelExpandButton,
  };
}
