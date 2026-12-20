import { logical_lengths, sidebar_max_share, sidebar_min_share } from "../../theme/generated/designScale.ts";
import type { SideBarPosition } from "../types.ts";

export const MOBILE_LAYOUT_BREAKPOINT_PX = 768;
export const MIN_CANVAS_WIDTH_PX = 400;
export const MIN_CANVAS_WIDTH_MOBILE_PX = 320;
export const MIN_SIDEBAR_WIDTH_PX = 220;

export type SideBarChoice = "PrimarySideBar" | "SecondarySideBar" | "none";

export const ACTIVITY_BAR_WIDTH_PX = logical_lengths["--size-rail"];
export const COMPACT_ACTIVITY_BAR_WIDTH_PX = logical_lengths["--size-rail-compact"];

export type ViewportMode = "desktop" | "mobile";
export type ResponsiveSideBarMode = "hidden" | "drawer" | "docked";

export interface ResponsiveShellLayoutInput {
  viewportWidthPx: number;
  /** A vertical rail is a separate grid track, never part of either sidebar. */
  railWidthPx: number;
  zoom?: number;
  sideBarSashPx?: number;
  sideBarPosition?: SideBarPosition;
  leftPanelVisible: boolean;
  leftPanelExpanded: boolean;
  leftPanelBaseWidthPx: number;
  rightPanelVisible: boolean;
  rightPanelExpanded: boolean;
  rightPanelBaseWidthPx: number;
  rightPanelLayout: "fixed" | "collapsible" | "floating";
  /** The user's choice when only one sidebar can be presented. */
  preferredSideBar?: SideBarChoice;
  /** Explicit reveal in the current workspace geometry, not a dock preference. */
  drawerRequested?: boolean;
  sidePanelWidthPx?: number;
}

export interface ResponsiveShellLayoutResult {
  viewportMode: ViewportMode;
  minimumCanvasWidthPx: number;
  leftPanelMode: ResponsiveSideBarMode;
  /** Docked primary content only; hidden panels and overlay drawers occupy no track. */
  leftPanelWidthPx: number;
  rightPanelMode: ResponsiveSideBarMode;
  rightPanelWidthPx: number;
  showRightPanelExpandButton: boolean;
}

function roundPixels(value: number): number {
  return Math.round(value * 1000) / 1000;
}

export function resolveThemePanelWidthPx(
  width: string,
  rootFontSizePx: number,
): number {
  const widthEm = width === "small"
    ? 16
    : width === "medium"
    ? 20
    : width === "large"
    ? 24
    : 20;
  return roundPixels(widthEm * rootFontSizePx);
}

export function resolveActivityBarWidthPx(
  _rootFontSizePx: number,
  compact = false,
  zoom = 1,
): number {
  return (compact ? COMPACT_ACTIVITY_BAR_WIDTH_PX : ACTIVITY_BAR_WIDTH_PX) * zoom;
}

export function toCssPixels(widthPx: number): string {
  return `${Math.max(0, widthPx)}px`;
}

export function sideBarsFit(
  dockWidth: number, minimumCanvasWidth: number, zoom: number, sash: number, count = 1,
) {
  const minimumSidebar = MIN_SIDEBAR_WIDTH_PX * zoom + sash;
  return roundPixels(dockWidth) >= roundPixels(minimumCanvasWidth + count * minimumSidebar);
}

export function resolveResponsiveShellLayout(
  input: ResponsiveShellLayoutInput,
): ResponsiveShellLayoutResult {
  const zoom = input.zoom ?? 1;
  const viewportMode: ViewportMode = roundPixels(input.viewportWidthPx) <
      roundPixels(MOBILE_LAYOUT_BREAKPOINT_PX * zoom)
    ? "mobile"
    : "desktop";
  const minimumCanvasWidthPx = (viewportMode === "mobile"
    ? MIN_CANVAS_WIDTH_MOBILE_PX
    : MIN_CANVAS_WIDTH_PX) * zoom;
  const sash = input.sideBarSashPx ?? 0;
  const dockWidth = Math.max(
    0,
    input.viewportWidthPx - input.railWidthPx - (input.sidePanelWidthPx ?? 0),
  );
  const available = dockWidth - minimumCanvasWidthPx;
  const primary = input.leftPanelVisible && input.leftPanelExpanded;
  const secondary = input.rightPanelVisible && input.rightPanelExpanded;
  // Compare in the same CSS pixel precision as the tracks. Subtracting the
  // canvas first can otherwise hide a dock that fits exactly at fractional zoom.
  const bothFit = viewportMode === "desktop" && sideBarsFit(dockWidth, minimumCanvasWidthPx, zoom, sash, 2);
  const canDock = sideBarsFit(dockWidth, minimumCanvasWidthPx, zoom, sash);
  // Never auto-cover the editor. Below one usable sidebar, only an explicit
  // reveal gets a drawer; the stored layout remains intact for a wider window.
  let preferred = input.preferredSideBar;
  if (!canDock) {
    if (!input.drawerRequested) preferred = "none";
  } else if (
    !preferred || (preferred === "PrimarySideBar" && !primary) ||
    (preferred === "SecondarySideBar" && !secondary)
  ) {
    preferred = secondary && (!primary || viewportMode === "mobile")
      ? "SecondarySideBar"
      : "PrimarySideBar";
  }
  const mode = canDock ? "docked" : "drawer";
  const leftPanelMode = primary && (bothFit || preferred === "PrimarySideBar") ? mode : "hidden";
  const rightPanelMode = secondary && (bothFit || preferred === "SecondarySideBar") ? mode : "hidden";

  // WorkbenchLayout restores the physical left first, then clamps the right
  // to what remains. The responsive threshold decides *whether* to dock, not
  // how wide an explicitly resized dock must be.
  const swapped = input.sideBarPosition === "Right";
  const primaryWidth = leftPanelMode === "docked" ? input.leftPanelBaseWidthPx : undefined;
  const secondaryWidth = rightPanelMode === "docked" ? input.rightPanelBaseWidthPx : undefined;
  const leftRequest = swapped ? secondaryWidth : primaryWidth;
  const rightRequest = swapped ? primaryWidth : secondaryWidth;
  const budget = available - (leftRequest === undefined ? 0 : sash) - (rightRequest === undefined ? 0 : sash);
  let left = leftRequest === undefined ? 0
    : Math.min(budget, dockWidth * sidebar_max_share, Math.max(dockWidth * sidebar_min_share, leftRequest));
  const remaining = dockWidth - left;
  let right = rightRequest === undefined ? 0
    : Math.min(budget, remaining * sidebar_max_share, Math.max(remaining * sidebar_min_share, rightRequest));
  if (bothFit && left + right > budget) {
    left = Math.min(left, Math.max(budget / 2, budget - right));
    right = budget - left;
  }

  return {
    viewportMode,
    minimumCanvasWidthPx,
    leftPanelMode,
    leftPanelWidthPx: roundPixels(swapped ? right : left),
    rightPanelMode,
    rightPanelWidthPx: roundPixels(swapped ? left : right),
    showRightPanelExpandButton: input.rightPanelVisible &&
      rightPanelMode === "hidden",
  };
}

export function shouldStartRightPanelExpanded(
  input: Omit<ResponsiveShellLayoutInput, "rightPanelExpanded">,
): boolean {
  if (!input.rightPanelVisible) {
    return false;
  }

  // On desktop with enough space, start expanded
  const layout = resolveResponsiveShellLayout({
    ...input,
    rightPanelExpanded: true,
  });

  return layout.rightPanelMode === "docked";
}
