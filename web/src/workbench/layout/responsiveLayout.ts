import { logical_lengths } from "../../theme/generated/designScale.ts";
import { dock_layout, dock_pixels } from "../../theme/generated/workbenchPolicy.ts";
import type { SideBarPosition } from "../types.ts";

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
  return dock_pixels(widthEm * rootFontSizePx);
}

export function resolveActivityBarWidthPx(
  _rootFontSizePx: number,
  compact = false,
  zoom = 1,
  labeled = false,
): number {
  const width = compact ? COMPACT_ACTIVITY_BAR_WIDTH_PX
    : labeled ? logical_lengths["--size-rail-labeled"] : ACTIVITY_BAR_WIDTH_PX;
  return width * zoom;
}

export function toCssPixels(widthPx: number): string {
  return `${Math.max(0, widthPx)}px`;
}

export function resolveDockLayout(input: ResponsiveShellLayoutInput) {
  const preferred = input.preferredSideBar;
  return dock_layout(
    input.viewportWidthPx,
    Math.max(0, input.viewportWidthPx - input.railWidthPx - (input.sidePanelWidthPx ?? 0)),
    input.zoom ?? 1,
    input.sideBarSashPx ?? 0,
    input.leftPanelVisible && input.leftPanelExpanded,
    input.rightPanelVisible && input.rightPanelExpanded,
    input.leftPanelBaseWidthPx,
    input.rightPanelBaseWidthPx,
    input.sideBarPosition === "Right",
    preferred === "PrimarySideBar" ? 1 : preferred === "SecondarySideBar" ? 2 : preferred === "none" ? 0 : -1,
  );
}

export function resolveResponsiveShellLayout(
  input: ResponsiveShellLayoutInput,
  dock = resolveDockLayout(input),
): ResponsiveShellLayoutResult {
  // Only an explicit reveal in the current geometry may cover the editor.
  const drawer = !dock.can_dock && input.drawerRequested ? input.preferredSideBar : undefined;
  const leftPanelMode = dock.primary_width > 0 ? "docked"
    : drawer === "PrimarySideBar" && input.leftPanelVisible && input.leftPanelExpanded ? "drawer" : "hidden";
  const rightPanelMode = dock.secondary_width > 0 ? "docked"
    : drawer === "SecondarySideBar" && input.rightPanelVisible && input.rightPanelExpanded ? "drawer" : "hidden";
  return {
    viewportMode: dock.mobile ? "mobile" : "desktop",
    minimumCanvasWidthPx: dock.minimum_canvas,
    leftPanelMode,
    leftPanelWidthPx: dock.primary_width,
    rightPanelMode,
    rightPanelWidthPx: dock.secondary_width,
    showRightPanelExpandButton: input.rightPanelVisible && rightPanelMode === "hidden",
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
