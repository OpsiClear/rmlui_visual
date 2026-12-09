import {
  assertEquals,
  assertStrictEquals,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
import {
  activateEditorTab,
  closeEditorTab,
  countEditorGroups,
  createInitialEditorGroups,
  listEditorGroups,
  openEditorTab,
  resizeEditorSplit,
  setActiveEditorGroup,
  setGroupBreadcrumbs,
  setPrimaryViewportEnabled,
  shouldShowEditorTabBar,
  splitEditorGroup,
} from "./editorGroups.ts";
import type { EditorTabItem } from "./types.ts";

const tab: EditorTabItem = { id: "log", title: "Log", kind: "log" };
const other: EditorTabItem = { id: "custom", title: "Custom", kind: "custom" };

Deno.test("2D-only editor configurations can remove the primary 3D tab and restore it for a mixed layout", () => {
  const map: EditorTabItem = { id: "map", title: "Map", kind: "viewport2d" };
  const initial = openEditorTab(createInitialEditorGroups(), map);
  const onlyMap = setPrimaryViewportEnabled(initial, false);
  assertEquals(listEditorGroups(onlyMap)[0].tabs, [map]);
  assertEquals(listEditorGroups(onlyMap)[0].activeTabId, map.id);
  const mixed = setPrimaryViewportEnabled(onlyMap, true);
  assertEquals(listEditorGroups(mixed)[0].tabs.map(({ id }) => id), [
    "viewer3d",
    map.id,
  ]);
  assertEquals(listEditorGroups(mixed)[0].activeTabId, map.id);
});

Deno.test("editor groups start with only a protected viewport and expose tabs when needed", () => {
  const initial = createInitialEditorGroups();
  const [viewport] = listEditorGroups(initial);
  assertEquals(initial.activeGroupId, "group-0");
  assertEquals(viewport.activeTabId, "viewer3d");
  assertEquals(viewport.breadcrumbs, []);
  assertEquals(shouldShowEditorTabBar(viewport), false);
  assertStrictEquals(closeEditorTab(initial, "group-0", "viewer3d"), initial);

  const opened = openEditorTab(openEditorTab(initial, tab), other);
  const active = activateEditorTab(opened, "group-0", "log");
  assertEquals(shouldShowEditorTabBar(listEditorGroups(active)[0]), true);
  assertEquals(listEditorGroups(active)[0].activeTabId, "log");
  const closed = closeEditorTab(active, "group-0", "log");
  assertEquals(listEditorGroups(closed)[0].activeTabId, "custom");
  assertEquals(viewport.tabs.map(({ id }) => id), ["viewer3d"]);
});

Deno.test("editor groups split recursively, keep unique tabs, and collapse empty branches", () => {
  const initial = createInitialEditorGroups();
  const split = splitEditorGroup(
    openEditorTab(initial, tab),
    "group-0",
    "horizontal",
    "log",
  );
  assertEquals(countEditorGroups(split), 2);
  assertEquals(split.activeGroupId, "group-1");
  assertEquals(
    listEditorGroups(split).map(({ tabs }) => tabs.map(({ id }) => id)),
    [["viewer3d"], ["log"]],
  );

  const nested = splitEditorGroup(split, "group-1", "vertical");
  assertEquals(countEditorGroups(nested), 3);
  assertEquals(openEditorTab(nested, tab).activeGroupId, "group-1");
  const withOther = openEditorTab(nested, other);
  const closed = closeEditorTab(withOther, "group-1", "log");
  assertEquals(listEditorGroups(closed).map(({ id }) => id), [
    "group-0",
    "group-2",
  ]);
  const newSplit = splitEditorGroup(closed, "group-2", "horizontal");
  if (newSplit.root.kind !== "split" || newSplit.root.second.kind !== "split") {
    throw new Error("Expected a nested split");
  }
  assertEquals(newSplit.root.id === newSplit.root.second.id, false);
  assertEquals(closeEditorTab(closed, "group-2", "custom"), initial);
  assertEquals(closeEditorTab(split, "group-1", "log"), initial);
});

Deno.test("editor group resize and breadcrumbs update only their targets", () => {
  const tree = splitEditorGroup(
    createInitialEditorGroups(),
    "group-0",
    "vertical",
  );
  assertEquals(tree.root.kind, "split");
  const resized = resizeEditorSplit(tree, tree.root.id, 10);
  if (resized.root.kind !== "split") throw new Error("Expected split");
  assertEquals(resized.root.ratio, 0.85);
  const shrunk = resizeEditorSplit(resized, tree.root.id, 0);
  if (shrunk.root.kind !== "split") throw new Error("Expected split");
  assertEquals(shrunk.root.ratio, 0.15);
  assertStrictEquals(resizeEditorSplit(shrunk, tree.root.id, NaN), shrunk);
  assertStrictEquals(setActiveEditorGroup(tree, "missing"), tree);
  const breadcrumbs = [{ id: "scene", label: "Scene" }];
  const updated = setGroupBreadcrumbs(
    setActiveEditorGroup(tree, "group-0"),
    "group-0",
    breadcrumbs,
  );
  assertEquals(updated.activeGroupId, "group-0");
  assertEquals(listEditorGroups(updated)[0].breadcrumbs, breadcrumbs);
  assertStrictEquals(listEditorGroups(updated)[1], listEditorGroups(tree)[1]);
});
