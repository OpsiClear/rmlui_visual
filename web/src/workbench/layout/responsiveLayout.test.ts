import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import {
  resolveActivityBarWidthPx,
  resolveResponsiveShellLayout,
  resolveThemePanelWidthPx,
  shouldStartRightPanelExpanded,
} from "./responsiveLayout.ts";

const desktopFontSizePx = 14.8;
const mobileFontSizePx = 13.28;

function createInput(
  viewportWidthPx: number,
  rootFontSizePx: number,
  rightPanelExpanded: boolean,
) {
  return {
    viewportWidthPx,
    rootFontSizePx,
    leftPanelVisible: true,
    leftPanelExpanded: true,
    leftPanelBaseWidthPx: resolveThemePanelWidthPx("medium", rootFontSizePx),
    hasActivityBar: true,
    rightPanelVisible: true,
    rightPanelExpanded,
    rightPanelBaseWidthPx: resolveThemePanelWidthPx("small", rootFontSizePx),
    rightPanelLayout: "collapsible" as const,
  };
}

Deno.test("shouldStartRightPanelExpanded: docked when canvas fits", () => {
  assertEquals(
    shouldStartRightPanelExpanded({
      ...createInput(1440, desktopFontSizePx, false),
    }),
    true,
  );
});

Deno.test("shouldStartRightPanelExpanded: open when canvas fits at 1024", () => {
  assertEquals(
    shouldStartRightPanelExpanded({
      ...createInput(1024, desktopFontSizePx, false),
    }),
    true,
  );
});

Deno.test("desktop: right panel hidden when collapsed", () => {
  assertEquals(
    resolveResponsiveShellLayout(createInput(1024, desktopFontSizePx, false)),
    {
      viewportMode: "desktop",
      minimumCanvasWidthPx: 400,
      leftPanelMode: "docked",
      leftPanelWidthPx: 296,
      rightPanelMode: "hidden",
      rightPanelWidthPx: 0,
      showRightPanelExpandButton: true,
    },
  );
});

Deno.test("desktop: right panel docked when expanded and fits", () => {
  assertEquals(
    resolveResponsiveShellLayout(createInput(1024, desktopFontSizePx, true)),
    {
      viewportMode: "desktop",
      minimumCanvasWidthPx: 400,
      leftPanelMode: "docked",
      leftPanelWidthPx: 296,
      rightPanelMode: "docked",
      rightPanelWidthPx: 236.8,
      showRightPanelExpandButton: false,
    },
  );
});

Deno.test("desktop narrow: left stays docked when canvas still meets minimum", () => {
  assertEquals(
    resolveResponsiveShellLayout(createInput(768, desktopFontSizePx, false)),
    {
      viewportMode: "desktop",
      minimumCanvasWidthPx: 400,
      leftPanelMode: "docked",
      leftPanelWidthPx: 296,
      rightPanelMode: "hidden",
      rightPanelWidthPx: 0,
      showRightPanelExpandButton: true,
    },
  );
});

Deno.test("mobile: right panel docked, left collapses to activity bar", () => {
  const result = resolveResponsiveShellLayout(
    createInput(600, mobileFontSizePx, true),
  );
  assertEquals(result.viewportMode, "mobile");
  assertEquals(result.leftPanelMode, "activity-bar");
  assertEquals(result.leftPanelWidthPx, 48);
  assertEquals(result.rightPanelMode, "docked");
  assertEquals(result.rightPanelWidthPx, 212.48);
});

Deno.test("activity bar uses a fixed rail width across root font sizes", () => {
  assertEquals(resolveActivityBarWidthPx(13.28), 48);
  assertEquals(resolveActivityBarWidthPx(20), 48);
  const result = resolveResponsiveShellLayout(createInput(500, 13.28, true));
  assertEquals(result.leftPanelWidthPx, 48);
  assertEquals(result.rightPanelWidthPx, 132);
});

Deno.test("mobile: panels mutually exclusive — expanded left hides right", () => {
  const result = resolveResponsiveShellLayout({
    ...createInput(600, mobileFontSizePx, false),
    leftPanelExpanded: true,
  });
  assertEquals(result.viewportMode, "mobile");
  assertEquals(result.rightPanelMode, "hidden");
  // Left panel tries to dock but may fall back to activity bar if too narrow
  assertEquals(
    result.leftPanelMode === "docked" ||
      result.leftPanelMode === "activity-bar",
    true,
  );
});
