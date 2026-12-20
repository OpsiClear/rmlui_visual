import {
  assertEquals,
  assertStrictEquals,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
import {
  activateEditorTab,
  closeEditorGroup,
  closeEditorTab,
  countEditorGroups,
  createInitialEditorGroups,
  listEditorGroups,
  moveEditorTab,
  openEditorTab,
  pinEditorTabs,
  resetEditorGroups,
  resizeEditorSplit,
  setActiveEditorGroup,
  setGroupBreadcrumbs,
  setPrimaryViewportEnabled,
  shouldShowEditorTabBar,
  splitEditorGroup,
  updateEditorTab,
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

  // closeEditorGroup removes empty split group, refuses root leaf or non-closable viewer3d.
  assertStrictEquals(
    closeEditorGroup(createInitialEditorGroups(), "group-0").root.kind,
    "leaf",
  );
  assertStrictEquals(closeEditorGroup(tree, "group-0"), tree);
  const closedGroup = closeEditorGroup(tree, "group-1");
  assertEquals(countEditorGroups(closedGroup), 1);
  assertEquals(closedGroup.activeGroupId, "group-0");
});

Deno.test("a preview replaces only its group's reusable slot; joins retain all documents", () => {
  const empty = setPrimaryViewportEnabled(createInitialEditorGroups(), false);
  const preview = (id: string): EditorTabItem => ({ ...other, id, preview: true });
  let state = openEditorTab(openEditorTab(empty, preview("first")), tab);
  const left = state.activeGroupId;
  state = splitEditorGroup(state, left, "horizontal");
  const right = state.activeGroupId;
  state = openEditorTab(state, preview("right"));
  state = openEditorTab(state, preview("second"), left);
  assertEquals(listEditorGroups(state).map((group) => group.tabs.map((item) => item.id)), [
    ["second", tab.id], ["right"],
  ]);
  const merged = resetEditorGroups(state);
  const [joined] = listEditorGroups(openEditorTab(merged, preview("third")));
  assertEquals(joined.tabs.map((item) => item.id), ["third", tab.id, "right"]);
  assertEquals(joined.tabs.filter((item) => item.preview).map((item) => item.id), ["third"]);
  assertEquals(listEditorGroups(state)[1].tabs[0].preview, true);
  const moved = moveEditorTab(state, right, "right", { groupId: left });
  const [destination] = listEditorGroups(openEditorTab(moved, preview("new")));
  assertEquals(destination.tabs.map((item) => item.id), ["new", tab.id, "right"]);
});

Deno.test("dirty, pinned, fixed and split documents cannot be demoted by stale preview metadata", () => {
  const empty = setPrimaryViewportEnabled(createInitialEditorGroups(), false);
  const groupId = empty.activeGroupId;
  const preview = { ...other, preview: true };
  const replacement = { ...tab, preview: true };
  for (const status of [
    { dirty: true }, { pinned: true }, { closable: false }, { split: "horizontal" as const },
  ]) {
    const guarded = openEditorTab(empty, { ...preview, ...status });
    const [group] = listEditorGroups(openEditorTab(guarded, replacement));
    assertEquals(group.tabs.map((item) => item.id), [other.id, tab.id]);
    assertEquals(group.tabs[0].preview, false);
  }
  let state = openEditorTab(empty, preview);
  state = updateEditorTab(state, groupId, { ...preview, dirty: true });
  state = updateEditorTab(state, groupId, { ...preview, dirty: false });
  state = openEditorTab(state, replacement);
  assertEquals(listEditorGroups(state)[0].tabs.map((item) => item.id), [other.id, tab.id]);
  state = pinEditorTabs(state, groupId, tab.id, true);
  state = pinEditorTabs(state, groupId, tab.id, false);
  state = openEditorTab(state, { ...preview, id: "last" });
  assertEquals(listEditorGroups(state)[0].tabs.map((item) => item.id), [tab.id, other.id, "last"]);
});

Deno.test("range selection shrinks around its anchor and repairs itself when a selected editor disappears", () => {
  const initial = createInitialEditorGroups();
  const id = initial.activeGroupId;
  let state = openEditorTab(openEditorTab(initial, tab), other);
  state = activateEditorTab(state, id, "viewer3d", "range");
  assertEquals(listEditorGroups(state)[0].selectedTabIds, ["viewer3d", tab.id, other.id]);
  state = activateEditorTab(state, id, tab.id, "range");
  assertEquals(listEditorGroups(state)[0].selectedTabIds, [tab.id, other.id]);
  state = activateEditorTab(state, id, "viewer3d", "toggle");
  state = setPrimaryViewportEnabled(state, false);
  const [group] = listEditorGroups(state);
  assertEquals(group.selectedTabIds, [tab.id, other.id]);
  assertEquals(group.activeTabId, tab.id);
  assertEquals(group.selectionAnchorId, tab.id);
  state = closeEditorTab(state, id, tab.id, "unregister");
  const [remaining] = listEditorGroups(state);
  assertEquals(remaining.activeTabId, other.id);
  assertEquals(remaining.selectedTabIds, undefined);
  assertEquals(remaining.selectionAnchorId, undefined);
});
