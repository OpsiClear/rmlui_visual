import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import { resolveShellLayoutState } from "./shellLayoutState.ts";

function createInput(
  viewportWidth: number,
  rootFontSizePx: number,
  rightPanelOpenPreference: "auto" | "open" | "closed",
) {
  return {
    viewportMetrics: {
      width: viewportWidth,
      rootFontSizePx,
    },
    messageSource: "websocket" as const,
    leftPanelVisibleFromTheme: true,
    leftPanelExpanded: true,
    leftPanelWidth: "medium",
    hasActivityBar: true,
    rightPanelVisibleFromTheme: true,
    rightPanelLayout: "collapsible" as const,
    rightPanelWidth: "small",
    rightPanelOpenPreference,
  };
}

Deno.test("right panel auto-opened on compact desktop when it fits", () => {
  // At 1024px with medium left (296px) + small right (236.8px) canvas = 491.2px >= 400px minimum
  const state = resolveShellLayoutState(createInput(1024, 14.8, "auto"));

  assertEquals(state.rightPanelRequestedOpen, true);
  assertEquals(state.showRightPanel, true);
  assertEquals(state.showRightPanelExpandButton, false);
});

Deno.test("right panel docked when explicitly opened and fits", () => {
  const state = resolveShellLayoutState(createInput(1024, 14.8, "open"));

  assertEquals(state.rightPanelRequestedOpen, true);
  assertEquals(state.showRightPanel, true);
});

Deno.test("mobile: left panel stays as activity bar when right is open", () => {
  const state = resolveShellLayoutState(createInput(600, 13.28, "open"));

  assertEquals(state.rightPanelRequestedOpen, true);
  // Left panel should be visible (activity bar)
  assertEquals(state.showLeftPanel, true);
});

Deno.test("wide desktop: both panels docked", () => {
  const state = resolveShellLayoutState(createInput(1440, 14.8, "open"));

  assertEquals(state.showLeftPanel, true);
  assertEquals(state.showRightPanel, true);
  assertEquals(state.showRightPanelExpandButton, false);
});

Deno.test("right panel hidden when closed", () => {
  const state = resolveShellLayoutState(createInput(1440, 14.8, "closed"));

  assertEquals(state.rightPanelRequestedOpen, false);
  assertEquals(state.showRightPanel, false);
  assertEquals(state.showRightPanelExpandButton, true);
});

Deno.test("panels hidden outside websocket mode", () => {
  const state = resolveShellLayoutState({
    ...createInput(1440, 14.8, "open"),
    messageSource: "file_playback",
  });

  assertEquals(state.showLeftPanel, false);
  assertEquals(state.showRightPanel, false);
  assertEquals(state.showRightPanelExpandButton, false);
});
