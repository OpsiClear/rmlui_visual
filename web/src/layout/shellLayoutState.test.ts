import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import {
  resolveShellLayoutState,
  resolveWorkspaceGrid,
  type WorkspaceGridInput,
} from "./shellLayoutState.ts";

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
  assertEquals(state.leftPanelWidthCss, "48px");
});

const workspace: WorkspaceGridInput = {
  leftPanelWidth: "240px",
  rightPanelWidth: "180px",
  activityBarPosition: "Hidden",
  sideBarPosition: "Left",
  panelPosition: "Bottom",
  panelAlignment: "FullWidth",
  panelSize: "0px",
  panelMaximized: false,
};

Deno.test("workspace preserves the legacy tracks with no slots and no maximized zero-size panel", () => {
  assertEquals(resolveWorkspaceGrid({ ...workspace, panelMaximized: true }), {
    columns: "240px minmax(0, 1fr) 180px",
    rows: "minmax(0, 1fr)",
    areas: '"left-panel canvas right-panel"',
  });
});

Deno.test("bottom panel spans the editor and aligned physical sidebars", () => {
  const expected = {
    FullWidth: "panel panel panel",
    EditorWidth: "left-panel panel right-panel",
    Left: "panel panel right-panel",
    Right: "left-panel panel panel",
  };
  for (
    const panelAlignment of [
      "FullWidth",
      "EditorWidth",
      "Left",
      "Right",
    ] as const
  ) {
    const grid = resolveWorkspaceGrid({
      ...workspace,
      panelSize: "30%",
      panelAlignment,
    });
    assertEquals(grid.rows, "minmax(0, 1fr) min(30%, 100%)");
    assertEquals(
      grid.areas,
      `"left-panel canvas right-panel" "${expected[panelAlignment]}"`,
    );
  }
});

Deno.test("workspace swaps primary and secondary sidebars and keeps the rail beside the primary", () => {
  const input = {
    ...workspace,
    sideBarPosition: "Right",
    activityBarPosition: "Side",
    panelPosition: "Right",
    panelSize: "25%",
  } as const;
  const right = resolveWorkspaceGrid(input);
  assertEquals(
    right.columns,
    "180px minmax(0, 1fr) 240px min(25%, 100%) var(--size-rail, 48px)",
  );
  assertEquals(
    right.areas,
    '"right-panel canvas left-panel panel activity-bar"',
  );
  const left = resolveWorkspaceGrid({
    ...input,
    panelPosition: "Left",
    panelMaximized: true,
    activityBarPosition: "Top",
  });
  assertEquals(left.columns, "minmax(0, 1fr) 180px min(52px, 50%) 240px");
  assertEquals(left.rows, "auto minmax(0, 1fr)");
  assertEquals(
    left.areas,
    '"activity-bar activity-bar activity-bar activity-bar" "panel right-panel canvas left-panel"',
  );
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

Deno.test("standalone shows both workbench sidebars", () => {
  const state = resolveShellLayoutState({
    ...createInput(1440, 14.8, "open"),
    messageSource: "standalone",
  });

  assertEquals(state.showLeftPanel, true);
  assertEquals(state.showRightPanel, true);
  assertEquals(state.showRightPanelExpandButton, false);
});
