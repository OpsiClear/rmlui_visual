import type { ControlPanelChromeConfig } from "../apps/core/controlPanelModel.ts";
import {
  resolveResponsiveShellLayout,
  resolveThemePanelWidthPx,
  type ResponsiveShellLayoutResult,
  shouldStartRightPanelExpanded,
  toCssPixels,
} from "./responsiveLayout.ts";

export interface ViewportLayoutMetrics {
  width: number;
  rootFontSizePx: number;
}

export type RightPanelOpenPreference = "auto" | "open" | "closed";

export interface ShellLayoutStateInput {
  viewportMetrics: ViewportLayoutMetrics;
  messageSource: "websocket" | "file_playback";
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

function resolveRightPanelRequestedOpen(
  input: ShellLayoutStateInput,
  leftPanelBaseWidthPx: number,
  rightPanelBaseWidthPx: number,
): boolean {
  if (
    input.messageSource !== "websocket" ||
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
    leftPanelVisible: input.messageSource === "websocket" &&
      input.leftPanelVisibleFromTheme,
    leftPanelExpanded: input.leftPanelExpanded,
    leftPanelBaseWidthPx,
    hasActivityBar: input.hasActivityBar,
    rightPanelVisible: input.messageSource === "websocket" &&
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
    leftPanelVisible: input.messageSource === "websocket" &&
      input.leftPanelVisibleFromTheme,
    leftPanelExpanded: input.leftPanelExpanded,
    leftPanelBaseWidthPx,
    hasActivityBar: input.hasActivityBar,
    rightPanelVisible: input.messageSource === "websocket" &&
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
