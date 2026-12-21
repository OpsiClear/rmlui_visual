import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import {
  panelResizeBounds,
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

Deno.test("mobile: a visible rail is not a visible primary sidebar", () => {
  const state = resolveShellLayoutState(createInput(600, 13.28, "open"));

  assertEquals(state.rightPanelRequestedOpen, true);
  assertEquals(state.showLeftPanel, false);
  assertEquals(state.leftPanelWidthCss, "0px");
  assertEquals(state.railWidthPx, 48);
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
    assertEquals(
      grid.areas,
      `"left-panel canvas right-panel" "${expected[panelAlignment]}"`,
    );
  }
});

Deno.test("top Panel aligns to physical edges above swapped docks and a bottom Activity Bar", () => {
  for (const [panelAlignment, expected] of [
    ["FullWidth", "panel panel panel"],
    ["EditorWidth", "right-panel panel left-panel"],
    ["Left", "panel panel left-panel"],
    ["Right", "right-panel panel panel"],
  ] as const) {
    const grid = resolveWorkspaceGrid({
      ...workspace,
      sideBarPosition: "Right",
      panelPosition: "Top",
      panelAlignment,
      panelSize: "25%",
      activityBarPosition: "Bottom",
    });
    assertEquals(grid.columns, "180px minmax(0, 1fr) 240px");
    assertEquals(
      grid.areas,
      `"${expected}" "right-panel canvas left-panel" "activity-bar activity-bar activity-bar"`,
    );
    assertEquals(grid.rows.endsWith(" minmax(0, 1fr) min(var(--size-rail-compact), 100%)"), true);
  }
});

Deno.test("moving a maximized Panel to the top leaves the editor below the Panel", () => {
  const result = resolveWorkspaceGrid({
    ...workspace,
    activityBarPosition: "Side",
    panelPosition: "Top",
    panelSize: "35%",
    panelMaximized: true,
    zoom: 1.5,
  });
  assertEquals(result.areas, '"activity-bar panel panel panel" "activity-bar left-panel canvas right-panel"');
});

Deno.test("horizontal sash leaves room to resize a zoomed panel above and below its opening height", () => {
  for (const available of [396, 466]) {
    const { minimum, maximum } = panelResizeBounds(available, 1.5, true);
    const opened = Math.round(available * 0.3);
    assertEquals(minimum < opened && opened < maximum, true);
    assertEquals(minimum >= (35 + 18 + 16 + 1) * 1.5, true, "Panel header and a padded row fit");
    assertEquals(available - maximum >= Math.min(180 * 1.5, available * 2 / 3), true);
  }
});

Deno.test("horizontal panel fits equivalent logical space and responds to the content's actual pitch", () => {
  const normal = panelResizeBounds(650, 1, true);
  const compact = panelResizeBounds(650, 1, true, "compact");
  const large = panelResizeBounds(650, 1, true, "default", 1.3);
  assertEquals(compact.minimum < normal.minimum && normal.minimum < large.minimum, true);
  assertEquals(large.maximum, normal.maximum);
  assertEquals(large.maximized, normal.maximized);
  assertEquals(panelResizeBounds(1300, 2, true).minimum, 2 * normal.minimum);
});

Deno.test("enlarged horizontal panel leaves the editor accessible and releases its floor in short windows", () => {
  for (const [available, zoom, minimum] of [[1022, 1.75, 415], [1008, 2, 454], [968, 2, 436], [608, 2, 150]]) {
    const bounds = panelResizeBounds(available, zoom, true);
    assertEquals(bounds.minimum, minimum);
    assertEquals(bounds.maximum, available - 180 * zoom);
  }
  assertEquals(panelResizeBounds(1008, 2, false).minimum, 328);
});

Deno.test("compact rail can release enough space for both sidebars at any zoom", () => {
  for (const zoom of [1, 1.5, 2]) {
    const input = {
      ...createInput(880 * zoom, 14 * zoom, "open"),
      leftPanelWidth: 0.3,
      rightPanelWidth: 0.3,
      zoom,
    };
    assertEquals(resolveShellLayoutState(input).showRightPanel, false);
    const compact = resolveShellLayoutState({ ...input, compactRail: true });
    assertEquals(compact.workAreaWidthPx, 844 * zoom);
    assertEquals(compact.presentation.leftPanelMode, "docked");
    assertEquals(compact.presentation.rightPanelMode, "docked");
    assertEquals(compact.presentation.minimumCanvasWidthPx, 400 * zoom);
    assertEquals(compact.presentation.leftPanelWidthPx, 222 * zoom);
    assertEquals(compact.presentation.rightPanelWidthPx, 222 * zoom);
  }
});

Deno.test("side labels reserve space before drawer and dock admission, except in compact mode", () => {
  for (const zoom of [1, 1.5, 2]) {
    const input = {
      ...createInput(600 * zoom, 14, "closed"),
      activityBarLabels: true,
      drawerRequested: true,
      preferredSideBar: "PrimarySideBar" as const,
      zoom,
    };
    const labeled = resolveShellLayoutState(input);
    assertEquals(labeled.railWidthPx, 80 * zoom);
    assertEquals(labeled.presentation.leftPanelMode, "drawer");
    const compact = resolveShellLayoutState({ ...input, compactRail: true });
    assertEquals(compact.railWidthPx, 36 * zoom);
    assertEquals(compact.presentation.leftPanelMode, "docked");
    const strip = resolveShellLayoutState({ ...input, hasActivityBar: false });
    assertEquals(strip.workAreaWidthPx, input.viewportMetrics.width);
    assertEquals(strip.presentation.leftPanelMode, "docked");
  }
});

Deno.test("zoomed downscaled viewport opens a drawer instead of squeezing editor or rail", () => {
  const layout = resolveShellLayoutState({
    ...createInput(920, 28, "open"),
    zoom: 2,
    compactRail: true,
    drawerRequested: true,
    preferredSideBar: "PrimarySideBar",
  });
  assertEquals(layout.presentation.viewportMode, "mobile");
  assertEquals(layout.presentation.leftPanelMode, "drawer");
  assertEquals(layout.railWidthPx, 72);
  assertEquals(layout.presentation.leftPanelWidthPx, 0);
  assertEquals(layout.presentation.rightPanelMode, "hidden");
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
    "180px minmax(0, 1fr) 240px min(25%, 100%) var(--side-rail-width)",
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
  assertEquals(left.rows, "min(var(--size-rail-compact), 100%) minmax(0, 1fr)");
  assertEquals(
    left.areas,
    '"activity-bar activity-bar activity-bar activity-bar" "panel right-panel canvas left-panel"',
  );
});

Deno.test("restored sidebar fractions share the budget and reserve the editor at 920px", () => {
  for (const hasActivityBar of [true, false]) {
    const { presentation, railWidthPx } = resolveShellLayoutState({
      ...createInput(920, 14.8, "open"),
      leftPanelWidth: 0.3,
      rightPanelWidth: 0.3,
      hasActivityBar,
    });
    assertEquals(presentation.leftPanelMode, "docked");
    assertEquals(presentation.rightPanelMode, "docked");
    assertEquals(railWidthPx + presentation.leftPanelWidthPx + presentation.rightPanelWidthPx, 520);
    assertEquals(presentation.leftPanelWidthPx, presentation.rightPanelWidthPx);
  }
});

Deno.test("saved fractions exclude only the vertical rail and honor the physical trailing dock cap", () => {
  for (const [hasActivityBar, compactRail, rail] of [
    [true, false, 48], [true, true, 36], [false, false, 0],
  ] as const) {
    const input = {
      ...createInput(1200 + rail, 14, "open"),
      hasActivityBar,
      compactRail,
      leftPanelWidth: 0.15,
      rightPanelWidth: 0.5,
    };
    const left = resolveShellLayoutState(input);
    assertEquals(left.leftPanelWidthCss, "180px");
    assertEquals(left.rightPanelWidthCss, "438.6px");
    assertEquals(left.maxRightWidthPx, left.presentation.rightPanelWidthPx);
    const swapped = resolveShellLayoutState({ ...input, sideBarPosition: "Right" });
    assertEquals(swapped.leftPanelWidthCss, "180px");
    assertEquals(swapped.rightPanelWidthCss, "516px");
    assertEquals(swapped.maxLeftWidthPx + swapped.presentation.rightPanelWidthPx, 800);
    const hidden = resolveShellLayoutState({ ...input, leftPanelExpanded: false });
    assertEquals(hidden.leftPanelWidthCss, "0px");
    assertEquals(hidden.showLeftPanel, false);
    assertEquals(hidden.rightPanelWidthCss, "516px");
  }
});

Deno.test("a sidebar drag preview stops at the other dock and minimum canvas", () => {
  const layout = resolveShellLayoutState({
    ...createInput(920, 14.8, "open"),
    leftPanelWidth: 0.3,
    rightPanelWidth: 0.3,
    hasActivityBar: false,
  });
  assertEquals(layout.maxLeftWidthPx + layout.presentation.rightPanelWidthPx, 520);
  assertEquals(layout.maxRightWidthPx + layout.presentation.leftPanelWidthPx, 520);
});

Deno.test("an inset sash is charged once at a fractional two-dock boundary", () => {
  for (const sideBarPosition of ["Left", "Right"] as const) {
    const input = {
      ...createInput(928, 14, "open"),
      hasActivityBar: false,
      zoom: 1.1,
      sideBarPosition,
      sideBarSashPx: 2,
      leftPanelWidth: 0.3,
      rightPanelWidth: 0.3,
    };
    const exact = resolveShellLayoutState(input);
    assertEquals(exact.leftPanelWidthCss, "244px");
    assertEquals(exact.rightPanelWidthCss, "244px");
    assertEquals(exact.maxLeftWidthPx, 242);
    assertEquals(exact.maxRightWidthPx, 242);
    const narrower = resolveShellLayoutState({
      ...input,
      viewportMetrics: { ...input.viewportMetrics, width: 927 },
      preferredSideBar: "SecondarySideBar",
    });
    assertEquals(narrower.showLeftPanel, false);
    assertEquals(narrower.rightPanelWidthCss, "280.1px");
  }
});

Deno.test("a side-positioned Panel consumes its width before restored sidebar sizes", () => {
  const input = {
    ...createInput(920, 14.8, "open"),
    leftPanelWidth: 0.8,
    rightPanelWidth: 0.8,
    hasActivityBar: false,
  };
  const layout = resolveShellLayoutState({
    ...input,
    sidePanel: { fraction: 0.3, maximized: false },
  });
  assertEquals(layout.sidePanelWidthPx, 276);
  assertEquals(layout.presentation.leftPanelMode, "docked");
  assertEquals(layout.presentation.rightPanelMode, "hidden");
  assertEquals(920 - layout.sidePanelWidthPx - layout.presentation.leftPanelWidthPx, 400);
  const maximized = resolveShellLayoutState({
    ...input,
    sidePanel: { fraction: 0.3, maximized: true },
  });
  assertEquals(maximized.sidePanelWidthPx, 868);
  assertEquals(maximized.presentation.leftPanelMode, "hidden");
  assertEquals(maximized.presentation.rightPanelMode, "hidden");
});

Deno.test("a remembered single dock never opens a drawer over a maximized Panel or phone", () => {
  for (const preferredSideBar of ["PrimarySideBar", "SecondarySideBar"] as const) {
    const input = {
      ...createInput(1365, 14.8, "open"),
      preferredSideBar,
      sidePanel: { fraction: 0.5, maximized: false },
    };
    const single = resolveShellLayoutState(input).presentation;
    const primary = preferredSideBar === "PrimarySideBar";
    assertEquals(single.leftPanelMode, primary ? "docked" : "hidden");
    assertEquals(single.rightPanelMode, primary ? "hidden" : "docked");

    const maximized = resolveShellLayoutState({
      ...input,
      sidePanel: { fraction: 0.5, maximized: true },
    });
    assertEquals(maximized.presentation.leftPanelMode, "hidden");
    assertEquals(maximized.presentation.rightPanelMode, "hidden");

    const phone = resolveShellLayoutState({
      ...createInput(390, 13.28, "open"),
      hasActivityBar: false,
      preferredSideBar,
    });
    assertEquals(phone.showLeftPanel, false);
    assertEquals(phone.showRightPanel, false);
  }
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

Deno.test("standalone shows both workbench sidebars", () => {
  const state = resolveShellLayoutState({
    ...createInput(1440, 14.8, "open"),
    messageSource: "standalone",
  });

  assertEquals(state.showLeftPanel, true);
  assertEquals(state.showRightPanel, true);
  assertEquals(state.showRightPanelExpandButton, false);
});
