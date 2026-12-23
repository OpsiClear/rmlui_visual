import {
  assert,
  assertEquals,
  assertFalse,
  assertThrows,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
import { VIEW_AREAS, ViewLayout } from "./viewLayout.ts";
import type { ContainerContribution, ViewContribution } from "./types.ts";

const views: ViewContribution[] = [
  { id: "scene", title: "Scene", defaultArea: "PrimarySideBar" },
  { id: "details", defaultArea: "SecondarySideBar", openByDefault: false },
  { id: "layers", defaultArea: "Panel" },
  { id: "console", defaultArea: "Panel" },
];
const groups: ContainerContribution[] = [
  {
    id: "tools",
    defaultArea: "PrimarySideBar",
    views: ["layers", "details"],
    title: "Tools",
  },
  { id: "output", defaultArea: "Panel", views: ["console"] },
];
const regionDefaults = Array.from({ length: 5 }, () => "0 0.300000012 0 -")
  .join(" ");

Deno.test("ViewLayout assigns loose and contributed views, keeping native area and view order", () => {
  const layout = new ViewLayout(views, groups);
  assertEquals(VIEW_AREAS, [
    "PrimarySideBar",
    "SecondarySideBar",
    "Panel",
    "Editor",
    "Floating",
  ]);
  assertEquals(layout.containers("PrimarySideBar"), ["tools", "scene"]);
  assertEquals(layout.views("tools"), ["layers", "details"]);
  assertEquals(layout.availableViews(), [
    "scene",
    "details",
    "layers",
    "console",
  ]);
  assertEquals(layout.area("layers"), "PrimarySideBar");
  assertEquals(layout.container("scene"), "scene");
  assertEquals(layout.containerTitle("scene"), "Scene");
  assertEquals(layout.containerTitle("tools"), "Tools");
  assertEquals(layout.viewTitle("details"), "details");
  assertThrows(() =>
    new ViewLayout(views, [...groups, {
      id: "x",
      defaultArea: "Floating",
      views: ["layers"],
    }])
  );
});

Deno.test("ViewLayout reveals and closes views while preserving preference through region collapse", () => {
  const layout = new ViewLayout(views, groups);
  assertFalse(layout.open("details"));
  layout.setCollapsed("PrimarySideBar", true);
  assertEquals(layout.selected("PrimarySideBar"), "");
  assertEquals(layout.preferred("PrimarySideBar"), "layers");
  layout.setViewCollapsed("details", true);
  layout.reveal("details");
  assertFalse(layout.viewCollapsed("details"));
  assertEquals(layout.selected("PrimarySideBar"), "details");
  assert(layout.visible("details"));
  layout.close("details");
  assertEquals(layout.selected("PrimarySideBar"), "layers");
  layout.close("layers");
  assertEquals(layout.selectedContainer("PrimarySideBar"), "scene");
  assertFalse(layout.selectContainer("PrimarySideBar", "tools"));
  assertEquals(layout.viewToReveal("tools"), "details");
  assertFalse(layout.open("details"));
  assertEquals(layout.revealContainer("tools"), "details");
  assertEquals(layout.selectedContainer("PrimarySideBar"), "tools");
  layout.setCollapsed("Editor", true);
  assertFalse(layout.collapsed("Editor"));
});

Deno.test("ViewLayout moves views and containers and restores their declared locations", () => {
  const layout = new ViewLayout(views, groups);
  assert(layout.moveView("layers", "output", 0));
  assertEquals(layout.views("output"), ["layers", "console"]);
  assert(layout.moveView("details", "output", 0));
  layout.resetViewLocation("details");
  layout.resetViewLocation("layers");
  assertEquals(layout.views("tools"), ["layers", "details"]);
  layout.place("scene", "Floating");
  layout.resetViewLocation("scene");
  assertEquals(layout.containers("PrimarySideBar"), ["tools", "scene"]);
  layout.addContainer("private", "Editor", "", {
    fixedArea: true,
    privateViews: true,
  });
  layout.addContainer({
    id: "explicit",
    defaultArea: "Panel",
    views: [],
    policy: { explicitMembers: true },
  });
  layout.addView({
    id: "declared",
    defaultArea: "Editor",
    moveTargets: ["explicit"],
  }, "private");
  assertFalse(layout.moveContainer("private", "Panel"));
  assertFalse(layout.moveView("layers", "private"));
  assertFalse(layout.moveView("layers", "explicit"));
  assert(layout.moveView("declared", "explicit"));
  layout.setContainerAvailable("private", false);
  assertFalse(layout.viewAvailable("declared"));
  assertEquals(layout.views("explicit"), []);
  layout.setContainerAvailable("private", true);
  assertEquals(layout.views("explicit"), ["declared"]);
});

Deno.test("stack defaults include closed panes and an invalid later stack leaves all weights intact", () => {
  const layout = new ViewLayout(views, [
    { id: "tools", defaultArea: "PrimarySideBar", stacked: true, views: ["scene", "details"] },
    { id: "output", defaultArea: "Panel", stacked: true, views: ["layers", "console"] },
  ]);
  layout.setStackFractions({ details: 0.75, layers: 0.25, console: 0.25 });
  assertFalse(layout.open("details"));
  assertEquals(layout.stackWeight("details"), 1.5);
  assertEquals(layout.stackWeight("scene"), 0.5);
  assertEquals(layout.stackWeight("layers"), 1);
  for (const layers of [0, 1, 1.25, NaN]) {
    assertThrows(() => layout.setStackFractions({ scene: 0.75, layers }), RangeError);
    assertEquals(layout.stackWeight("scene"), 0.5);
    assertEquals(layout.stackWeight("layers"), 1);
  }
});

Deno.test("ViewLayout resizes only neighboring visible stack members", () => {
  const layout = new ViewLayout(views, groups);
  layout.addView({ id: "extra", defaultArea: "PrimarySideBar" }, "tools");
  assertFalse(layout.resizeStackPair("layers", "extra", 0.25));
  assert(layout.setStacked("tools", true));
  layout.reveal("details");
  assertFalse(layout.resizeStackPair("layers", "extra", 0.25));
  layout.setViewCollapsed("details", true);
  assert(layout.resizeStackPair("layers", "extra", 0.25));
  assertEquals(layout.stackWeight("layers"), 0.5);
  assertEquals(layout.stackWeight("extra"), 1.5);
  layout.setCollapsed("PrimarySideBar", true);
  assertFalse(layout.resizeStackPair("layers", "extra", 0.75));
  layout.reset();
  assertFalse(layout.stacked("tools"));
  assertEquals(layout.stackWeight("extra"), 1);
});

Deno.test("ViewLayout preserves missing views, containers, selection, ordering and stack weights", () => {
  const original = new ViewLayout(views, groups);
  original.moveContainer("tools", "Panel", 0);
  original.moveView("console", "tools", 0);
  original.setStacked("tools", true);
  original.resizeStackPair("console", "layers", 0.75);
  original.reveal("layers");
  original.setViewCollapsed("layers", true);

  const partial = new ViewLayout(
    views.filter(({ id }) => id === "scene" || id === "console"),
    [groups[1]],
  );
  assert(partial.restore(original.serialize()));
  assertFalse(partial.hasView("layers"));
  const withoutTools = original.clone();
  assert(withoutTools.removeContainer("tools"));
  assertFalse(withoutTools.hasView("layers"));
  assertEquals(withoutTools.container("console"), "output");

  for (const reduced of [partial, withoutTools]) {
    const restored = new ViewLayout(views, groups);
    assert(restored.restore(reduced.serialize()));
    assertEquals(restored.containers("Panel"), ["tools", "output"]);
    assertEquals(restored.selectedContainer("Panel"), "tools");
    assertEquals(restored.views("tools"), ["console", "layers", "details"]);
    assertEquals(restored.stackWeight("layers"), 0.5);
    assert(restored.viewCollapsed("layers"));
  }

  assert(partial.moveView("console", "output"));
  const relocated = new ViewLayout(views, groups);
  assert(relocated.restore(partial.serialize()));
  assertEquals(relocated.views("output"), ["console"]);

  const withoutMember = new ViewLayout(
    views.filter(({ id }) => id !== "layers"),
    [
      { ...groups[0], views: ["details"] },
      groups[1],
    ],
  );
  assert(withoutMember.restore(original.serialize()));
  const restored = new ViewLayout(views, groups);
  assert(restored.restore(withoutMember.serialize()));
  assertEquals(restored.views("tools"), ["console", "layers", "details"]);
  assertEquals(restored.selected("Panel"), "layers");
});

Deno.test("ViewLayout restores canonical v1, v2, v3 and v4 snapshots with UTF-8 IDs", () => {
  const definition = { id: "é", defaultArea: "Panel" as const };
  for (
    const [header, group, flags, alignment, position] of [
      ["1", "2 c3a9 - 1 c3a9", "c3a9 1 0", "FullWidth", "Bottom"],
      ["2 editor", "2 c3a9 - 1 c3a9", "c3a9 1 0", "EditorWidth", "Bottom"],
      ["3 full", "2 c3a9 - 1 1 c3a9", "c3a9 1 1 0.5", "FullWidth", "Bottom"],
      [
        "4 right left top right",
        "2 c3a9 - 0 1 c3a9",
        "c3a9 1 0 1",
        "Left",
        "Right",
      ],
    ]
  ) {
    const snapshot =
      `rmlui-visual-layout/${header} ${regionDefaults} 1 ${group} 1 ${flags}`;
    const layout = new ViewLayout([definition]);
    assert(layout.restore(snapshot));
    assertEquals(layout.serialize(), snapshot);
    assertEquals(layout.panelAlignment(), alignment);
    assertEquals(layout.panelPosition(), position);
    assertEquals(
      layout.activityBarPosition(),
      position === "Right" ? "Top" : "Side",
    );
    assertEquals(
      layout.sideBarPosition(),
      position === "Right" ? "Right" : "Left",
    );
    assertEquals(layout.views("é"), ["é"]);
  }
});

Deno.test("ViewLayout keeps the tabs of a layout saved before its container was stacked", () => {
  const view = (id: string) => ({ id, defaultArea: "Panel" as const });
  for (const [alignment, version] of [["FullWidth", 1], ["EditorWidth", 2]] as const) {
    const before = new ViewLayout([view("log")], [{ id: "output", defaultArea: "Panel", views: ["log"] }]);
    before.setPanelAlignment(alignment);
    const saved = before.serialize();
    assert(saved.startsWith(`rmlui-visual-layout/${version} `));
    const layout = new ViewLayout([view("log"), view("plot")], [
      { id: "output", defaultArea: "Panel", stacked: true, views: ["log"] },
      { id: "plots", defaultArea: "Panel", stacked: true, views: ["plot"] },
    ]);
    assert(layout.restore(saved));
    assertFalse(layout.stacked("output"));
    assert(layout.stacked("plots"));
  }
});

Deno.test("ViewLayout rolls back on truncation, invalid tokens, duplicates and trailing data", () => {
  const layout = new ViewLayout(views, groups);
  layout.reveal("details");
  layout.setPanelPosition("Left");
  layout.setExtent("Panel", { fraction: 0.625, maximized: true });
  const snapshot = layout.serialize();
  const truncated = snapshot.split(" ");
  for (let tokens = 0; tokens < truncated.length; tokens++) {
    assertFalse(layout.restore(truncated.slice(0, tokens).join(" ")));
    assertEquals(layout.serialize(), snapshot);
  }
  for (
    const invalid of [
      snapshot.replace("/4 left", "/4 invalid"),
      snapshot.replace("0.625", "1.5"),
      snapshot.replace("64657461696c73", "xyz"),
      snapshot.replace("6c6179657273", "64657461696c73"),
      snapshot + " extra",
    ]
  ) {
    assertFalse(layout.restore(invalid));
    assertEquals(layout.serialize(), snapshot);
  }
  const clone = layout.clone();
  clone.close("details");
  assert(layout.open("details"));
});
