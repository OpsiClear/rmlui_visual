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
    railWidthPx: resolveActivityBarWidthPx(rootFontSizePx),
    leftPanelVisible: true,
    leftPanelExpanded: true,
    leftPanelBaseWidthPx: resolveThemePanelWidthPx("medium", rootFontSizePx),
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

Deno.test("mobile: the right dock leaves the primary track empty beside the rail", () => {
  const result = resolveResponsiveShellLayout(
    createInput(600, mobileFontSizePx, true),
  );
  assertEquals(result.viewportMode, "mobile");
  assertEquals(result.leftPanelMode, "hidden");
  assertEquals(result.leftPanelWidthPx, 0);
  assertEquals(result.rightPanelMode, "docked");
  assertEquals(result.rightPanelWidthPx, 212.48);
});

Deno.test("activity bar uses a fixed rail width across root font sizes", () => {
  assertEquals(resolveActivityBarWidthPx(13.28), 48);
  assertEquals(resolveActivityBarWidthPx(20), 48);
  const result = resolveResponsiveShellLayout(createInput(500, 13.28, true));
  assertEquals(result.leftPanelWidthPx, 0);
  assertEquals(result.rightPanelMode, "hidden");
  assertEquals(result.rightPanelWidthPx, 0);
});

Deno.test("mobile: panels mutually exclusive — expanded left hides right", () => {
  const result = resolveResponsiveShellLayout({
    ...createInput(600, mobileFontSizePx, false),
    leftPanelExpanded: true,
  });
  assertEquals(result.viewportMode, "mobile");
  assertEquals(result.rightPanelMode, "hidden");
  assertEquals(result.leftPanelMode, "docked");
});

Deno.test("a phone without a rail can open either sidebar without shrinking the editor", () => {
  const input = { ...createInput(390, mobileFontSizePx, true), railWidthPx: 0 };
  const initial = resolveResponsiveShellLayout(input);
  assertEquals(initial.leftPanelMode, "hidden");
  assertEquals(initial.rightPanelMode, "hidden");
  for (const preferredSideBar of ["PrimarySideBar", "SecondarySideBar"] as const) {
    const layout = resolveResponsiveShellLayout({
      ...input,
      preferredSideBar,
      drawerRequested: true,
    });
    const primary = preferredSideBar === "PrimarySideBar";
    assertEquals(layout.leftPanelMode, primary ? "drawer" : "hidden");
    assertEquals(layout.rightPanelMode, primary ? "hidden" : "drawer");
    assertEquals(layout.leftPanelWidthPx + layout.rightPanelWidthPx, 0);
  }
});

Deno.test("compact desktops switch the single available dock without hiding the rail", () => {
  const input = createInput(768, desktopFontSizePx, true);
  const switched = resolveResponsiveShellLayout({
    ...input,
    preferredSideBar: "SecondarySideBar",
  });
  assertEquals(switched.leftPanelMode, "hidden");
  assertEquals(switched.rightPanelMode, "docked");
  const closed = resolveResponsiveShellLayout({ ...input, preferredSideBar: "none" });
  assertEquals(closed.leftPanelMode, "hidden");
  assertEquals(closed.rightPanelMode, "hidden");
});

Deno.test("fractional zoom keeps the last dock at the exact canvas and sash boundary", () => {
  const input = {
    ...createInput(924, desktopFontSizePx, true),
    zoom: 1.1, railWidthPx: 0, sideBarPosition: "Right" as const,
  };
  const both = resolveResponsiveShellLayout(input);
  assertEquals(both.leftPanelMode, "docked");
  assertEquals(both.rightPanelMode, "docked");
  assertEquals(both.leftPanelWidthPx + both.rightPanelWidthPx, 484);
  assertEquals(resolveResponsiveShellLayout({ ...input, viewportWidthPx: 923 }).rightPanelMode, "hidden");

  const single = { ...input, viewportWidthPx: 596, sideBarSashPx: 2, drawerRequested: true,
    preferredSideBar: "PrimarySideBar" as const };
  assertEquals(resolveResponsiveShellLayout(single).leftPanelMode, "docked");
  assertEquals(resolveResponsiveShellLayout({ ...single, viewportWidthPx: 595 }).leftPanelMode, "drawer");
});

Deno.test("a dock follows an available view when its previous area becomes empty", () => {
  const input = { ...createInput(768, desktopFontSizePx, true), leftPanelVisible: false };
  const moved = resolveResponsiveShellLayout({ ...input, preferredSideBar: "PrimarySideBar" });
  assertEquals(moved.rightPanelMode, "docked");
  assertEquals(moved.leftPanelWidthPx, 0);
  const narrow = resolveResponsiveShellLayout({
    ...input,
    viewportWidthPx: 360,
    drawerRequested: true,
    preferredSideBar: "PrimarySideBar",
  });
  assertEquals(narrow.rightPanelMode, "hidden");
});
