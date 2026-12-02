export const MOBILE_LAYOUT_BREAKPOINT_PX = 768;
export const MIN_CANVAS_WIDTH_PX = 400;
export const MIN_CANVAS_WIDTH_MOBILE_PX = 320;

export const COLLAPSED_PANEL_WIDTH_EM = 3.5;
export const ACTIVITY_BAR_WIDTH_EM = 2.25;

export type ViewportMode = "desktop" | "mobile";
export type ResponsiveLeftPanelMode =
  | "hidden"
  | "collapsed"
  | "activity-bar"
  | "docked";
export type ResponsiveRightPanelMode =
  | "hidden"
  | "docked";

export interface ResponsiveShellLayoutInput {
  viewportWidthPx: number;
  rootFontSizePx: number;
  leftPanelVisible: boolean;
  leftPanelExpanded: boolean;
  leftPanelBaseWidthPx: number;
  hasActivityBar: boolean;
  rightPanelVisible: boolean;
  rightPanelExpanded: boolean;
  rightPanelBaseWidthPx: number;
  rightPanelLayout: "fixed" | "collapsible" | "floating";
}

export interface ResponsiveShellLayoutResult {
  viewportMode: ViewportMode;
  minimumCanvasWidthPx: number;
  leftPanelMode: ResponsiveLeftPanelMode;
  leftPanelWidthPx: number;
  rightPanelMode: ResponsiveRightPanelMode;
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

export function resolveCollapsedPanelWidthPx(rootFontSizePx: number): number {
  return roundPixels(COLLAPSED_PANEL_WIDTH_EM * rootFontSizePx);
}

export function resolveActivityBarWidthPx(rootFontSizePx: number): number {
  return roundPixels(ACTIVITY_BAR_WIDTH_EM * rootFontSizePx);
}

export function toCssPixels(widthPx: number): string {
  return `${Math.max(0, widthPx)}px`;
}

function getLeftCollapsedMode(
  hasActivityBar: boolean,
): ResponsiveLeftPanelMode {
  return hasActivityBar ? "activity-bar" : "collapsed";
}

export function resolveResponsiveShellLayout(
  input: ResponsiveShellLayoutInput,
): ResponsiveShellLayoutResult {
  const viewportMode: ViewportMode = input.viewportWidthPx <
      MOBILE_LAYOUT_BREAKPOINT_PX
    ? "mobile"
    : "desktop";
  const minimumCanvasWidthPx = viewportMode === "mobile"
    ? MIN_CANVAS_WIDTH_MOBILE_PX
    : MIN_CANVAS_WIDTH_PX;

  const leftCollapsedWidthPx = input.hasActivityBar
    ? resolveActivityBarWidthPx(input.rootFontSizePx)
    : resolveCollapsedPanelWidthPx(input.rootFontSizePx);

  let leftPanelMode: ResponsiveLeftPanelMode = "hidden";
  let leftPanelWidthPx = 0;
  if (input.leftPanelVisible) {
    leftPanelMode = input.leftPanelExpanded
      ? "docked"
      : getLeftCollapsedMode(input.hasActivityBar);
    leftPanelWidthPx = input.leftPanelExpanded
      ? input.leftPanelBaseWidthPx
      : leftCollapsedWidthPx;
  }

  let rightPanelMode: ResponsiveRightPanelMode = "hidden";
  let rightPanelWidthPx = 0;

  if (input.rightPanelVisible && input.rightPanelExpanded) {
    rightPanelMode = "docked";
    rightPanelWidthPx = input.rightPanelBaseWidthPx;
  }

  if (viewportMode === "mobile") {
    // On mobile, panels are mutually exclusive and always docked (no
    // floating overlays).  The left activity bar stays visible so
    // users can always switch panels.
    const rightPanelOpen = rightPanelMode === "docked";

    if (input.leftPanelVisible) {
      if (input.leftPanelExpanded && !rightPanelOpen) {
        // Left panel expanded — give it full docked width, hide right
        leftPanelMode = "docked";
        leftPanelWidthPx = input.leftPanelBaseWidthPx;
        rightPanelMode = "hidden";
        rightPanelWidthPx = 0;

        // If expanded panel doesn't fit, fall back to activity bar
        if (
          input.viewportWidthPx - leftPanelWidthPx <
            minimumCanvasWidthPx
        ) {
          leftPanelMode = getLeftCollapsedMode(input.hasActivityBar);
          leftPanelWidthPx = leftCollapsedWidthPx;
        }
      } else {
        // Default: show activity bar / collapsed
        leftPanelMode = getLeftCollapsedMode(input.hasActivityBar);
        leftPanelWidthPx = leftCollapsedWidthPx;
      }
    }

    // If right panel is open on mobile, ensure it fits
    if (rightPanelOpen) {
      if (
        input.viewportWidthPx - leftPanelWidthPx - rightPanelWidthPx <
          minimumCanvasWidthPx
      ) {
        // Right panel takes remaining space after activity bar
        rightPanelWidthPx = Math.max(
          0,
          input.viewportWidthPx - leftPanelWidthPx - minimumCanvasWidthPx,
        );
        if (rightPanelWidthPx < 100) {
          // Too narrow to be useful — hide it
          rightPanelMode = "hidden";
          rightPanelWidthPx = 0;
        }
      }
    }

    return {
      viewportMode,
      minimumCanvasWidthPx,
      leftPanelMode,
      leftPanelWidthPx,
      rightPanelMode,
      rightPanelWidthPx,
      showRightPanelExpandButton: input.rightPanelVisible &&
        rightPanelMode === "hidden",
    };
  }

  // Desktop narrowing: if both panels don't fit, progressively collapse
  // 1. Hide right panel
  if (
    input.viewportWidthPx - leftPanelWidthPx - rightPanelWidthPx <
      minimumCanvasWidthPx
  ) {
    rightPanelMode = "hidden";
    rightPanelWidthPx = 0;
  }

  // 2. Collapse left panel
  if (
    input.viewportWidthPx - leftPanelWidthPx - rightPanelWidthPx <
      minimumCanvasWidthPx &&
    input.leftPanelVisible
  ) {
    leftPanelMode = getLeftCollapsedMode(input.hasActivityBar);
    leftPanelWidthPx = leftCollapsedWidthPx;
  }

  // 3. Hide left panel as last resort
  if (
    input.viewportWidthPx - leftPanelWidthPx - rightPanelWidthPx <
      minimumCanvasWidthPx &&
    input.leftPanelVisible
  ) {
    leftPanelMode = "hidden";
    leftPanelWidthPx = 0;
  }

  return {
    viewportMode,
    minimumCanvasWidthPx,
    leftPanelMode,
    leftPanelWidthPx,
    rightPanelMode,
    rightPanelWidthPx,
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
