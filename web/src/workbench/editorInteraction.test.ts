import {
  assert,
  assertEquals,
  assertFalse,
  assertStrictEquals,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
import {
  activateEditorTab,
  createInitialEditorGroups,
  listEditorGroups,
  moveEditorTab,
  openEditorTab,
  setPrimaryViewportEnabled,
  updateEditorTab,
} from "./editorGroups.ts";
import type { EditorTabItem } from "./types.ts";
import { createWorkbenchStore } from "./workbenchStore.ts";

const a: EditorTabItem = { id: "a", title: "Alpha", kind: "custom" };
const b: EditorTabItem = { id: "b", title: "Beta", kind: "custom", dirty: true };
const c: EditorTabItem = { id: "c", title: "Gamma", kind: "custom" };
const d: EditorTabItem = { id: "d", title: "Delta", kind: "custom" };

Deno.test("tab drops reorder, split before the target and collapse a vacated source without losing state", () => {
  const initial = setPrimaryViewportEnabled(createInitialEditorGroups(), false);
  const opened = [a, b, c, d].reduce((state, tab) => openEditorTab(state, tab), initial);
  const groupId = opened.activeGroupId;
  const moved = moveEditorTab(opened, groupId, d.id, { groupId, anchorId: b.id });
  assertEquals(listEditorGroups(moved)[0].tabs, [a, d, b, c]);
  const later = moveEditorTab(moved, groupId, d.id, { groupId, anchorId: c.id, after: true });
  assertEquals(listEditorGroups(later)[0].tabs, [a, b, c, d]);
  assertStrictEquals(moveEditorTab(later, groupId, d.id, { groupId, anchorId: c.id, after: true }), later);
  const split = moveEditorTab(moved, groupId, d.id, { groupId, edge: "up" });
  assert(split.root.kind === "split");
  assertEquals(split.root.orientation, "vertical");
  const [top, bottom] = listEditorGroups(split);
  assertEquals([top.activeTabId, bottom.activeTabId], [d.id, b.id]);
  assertStrictEquals(moveEditorTab(split, top.id, d.id, { groupId: top.id, edge: "right" }), split);
  const nested = moveEditorTab(split, bottom.id, b.id, { groupId: top.id, edge: "left" });
  const [left, right] = listEditorGroups(nested);
  assertEquals(nested.activeGroupId, left.id);
  assertStrictEquals(left.tabs[0], b);
  const joined = moveEditorTab(nested, left.id, b.id, { groupId: right.id, anchorId: d.id, after: true });
  assertEquals(listEditorGroups(joined).map((group) => group.tabs), [[d, b], [a, c]]);
  assertEquals(joined.activeGroupId, right.id);
  assertStrictEquals(moveEditorTab(joined, right.id, b.id, { groupId: "missing" }), joined);
  assertEquals(listEditorGroups(opened)[0].tabs, [a, b, c, d]);
});

Deno.test("pinning preserves selection and the pin boundary for reorders, opens and group joins", () => {
  const initial = createInitialEditorGroups();
  const id = initial.activeGroupId;
  const opened = openEditorTab(openEditorTab(initial, a), b);
  const pinned = updateEditorTab(opened, id, { ...a, pinned: true });
  const fixed = listEditorGroups(pinned)[0];
  assertEquals(fixed.tabs.map((tab) => tab.id), [a.id, "viewer3d", b.id]);
  assertEquals(fixed.activeTabId, b.id);
  assertStrictEquals(moveEditorTab(pinned, id, b.id, { groupId: id, anchorId: a.id }), pinned);
  const more = openEditorTab(pinned, { ...c, pinned: true });
  const split = moveEditorTab(more, id, a.id, { groupId: id, edge: "right" });
  const restored = moveEditorTab(split, split.activeGroupId, a.id, { groupId: id });
  assertEquals(listEditorGroups(restored)[0].tabs.map((tab) => tab.id), [c.id, a.id, "viewer3d", b.id]);
  const unpinned = updateEditorTab(activateEditorTab(restored, id, b.id), id, { ...c, pinned: false });
  assertEquals(listEditorGroups(unpinned)[0].tabs.map((tab) => tab.id), [a.id, c.id, "viewer3d", b.id]);
  assertEquals(listEditorGroups(unpinned)[0].activeTabId, b.id);
});

Deno.test("group locks redirect implicit opens, explicit opens work, and maximize leaves ratios intact", () => {
  const store = createWorkbenchStore();
  const left = store.activeEditorGroupId();
  assert(store.invokeAction("local.editor.toggleLock"));
  store.openEditorTab(a);
  const right = store.activeEditorGroupId();
  assert(right !== left);
  store.openEditorTab(b, left);
  assertEquals(store.activeEditorGroupId(), left);
  assertEquals(store.activeEditorGroup().activeTabId, b.id);
  store.openEditorTab(c);
  assertEquals(store.activeEditorGroupId(), right);
  const id = store.editorGroups().id;
  store.resizeEditorSplit(id, 0.31);
  const split = store.editorGroups();
  assert(split.kind === "split");
  assert(store.invokeAction("local.editor.toggleMaximized"));
  assertEquals(store.maximizedEditorGroupId(), right);
  store.resizeEditorSplit(id, 0.8);
  assert(store.invokeAction("local.editor.toggleMaximized"));
  assertStrictEquals(store.editorGroups(), split);
  assertEquals(split.ratio, 0.31);
  assert(store.invokeAction("local.editor.toggleMaximized"));
  assert(store.invokeAction("local.editor.focusGroup1"));
  assertEquals(store.maximizedEditorGroupId(), undefined);
  assertEquals(store.activeEditorGroup().locked, true);
  store.openEditorTab(d);
  assertEquals(store.activeEditorGroupId(), right);
  assert(store.invokeAction("workbench.action.resetLayout"));
  assertFalse(!!store.activeEditorGroup().locked);
  assertEquals(store.activeEditorGroup().tabs.map((tab) => tab.id), ["viewer3d", b.id, a.id, c.id, d.id]);
});

Deno.test("directional group focus follows adjacent splits and recent visits follow tabs across groups", () => {
  const store = createWorkbenchStore();
  store.openEditorTab(a);
  store.splitEditorGroup("horizontal");
  store.openEditorTab(b);
  store.splitEditorGroup("vertical");
  store.openEditorTab(c);
  assert(store.invokeAction("local.editor.focusUp"));
  assertEquals(store.activeEditorGroup().activeTabId, b.id);
  assert(store.invokeAction("local.editor.focusLeft"));
  assertEquals(store.activeEditorGroup().activeTabId, a.id);
  assertFalse(store.invokeAction("local.editor.focusDown"));
  assert(store.invokeAction("local.editor.focusRight"));
  assertEquals(store.activeEditorGroup().activeTabId, b.id);
  assert(store.invokeAction("local.editor.focusDown"));
  assertEquals(store.activeEditorGroup().activeTabId, c.id);
  assert(store.invokeAction("local.editor.switchRecent"));
  assertEquals(store.activeEditorGroup().activeTabId, b.id);
  assert(store.invokeAction("local.editor.moveNextGroup"));
  assertEquals(store.activeEditorGroup().tabs, [c, b]);
  assert(store.invokeAction("local.editor.switchRecent"));
  assertEquals(store.activeEditorGroup().activeTabId, c.id);
  assert(store.invokeAction("local.editor.back"));
  assertEquals(store.activeEditorGroup().activeTabId, b.id);
});

Deno.test("Back and Forward skip closed IDs, keep unrelated selections and discard a branched future", () => {
  const store = createWorkbenchStore();
  store.setPrimaryViewportEnabled(false);
  const left = store.activeEditorGroupId();
  store.openEditorTab(a);
  store.openEditorTab(b);
  store.splitEditorGroup("horizontal");
  const right = store.activeEditorGroupId();
  store.openEditorTab(c);
  store.openEditorTab(d);
  store.closeEditorTab(left, b.id);
  assert(store.invokeAction("local.editor.back"));
  assertEquals(store.activeEditorGroup().activeTabId, c.id);
  assert(store.invokeAction("local.editor.back"));
  assertEquals(store.activeEditorGroupId(), left);
  assertEquals(store.activeEditorGroup().activeTabId, a.id);
  assertEquals(store.editorLeaves()[1].activeTabId, c.id);
  assertFalse(store.invokeAction("local.editor.back"));
  store.closeEditorTab(right, c.id);
  assertEquals(store.activeEditorGroup().activeTabId, a.id);
  assert(store.invokeAction("local.editor.forward"));
  assertEquals(store.activeEditorGroup().activeTabId, d.id);
  assert(store.invokeAction("local.editor.back"));
  store.openEditorTab(b);
  assertFalse(store.invokeAction("local.editor.forward"));
  assert(store.invokeAction("local.editor.back"));
  assertEquals(store.activeEditorGroup().activeTabId, a.id);
  assertFalse(store.invokeAction("local.editor.back"));
});

Deno.test("editor presentation commands change effective workspace overrides without touching selection", () => {
  const store = createWorkbenchStore();
  store.openEditorTab(a);
  store.invokeAction("local.editor.pin");
  const tab = store.activeEditorGroup();
  const prefs = store.preferences;
  prefs.set("pinnedRow", false, "workspace");
  prefs.set("pinnedSizing", "shrink", "workspace");
  prefs.set("dimInactive", false, "workspace");
  assert(store.invokeAction("local.editor.togglePinnedRow"));
  assert(store.invokeAction("local.editor.toggleDimInactive"));
  assert(store.invokeAction("local.editor.pinnedSizing"));
  const compact = store.quickPick()!.results.find((entry) => entry.item.id === "compact")!;
  assert(store.acceptQuickPick(compact.index));
  assertEquals(prefs.scoped("workspace"), { pinnedSizing: "compact", pinnedRow: true, dimInactive: true });
  assertEquals(prefs.scoped("user"), {});
  assertStrictEquals(store.activeEditorGroup(), tab);
});

Deno.test("Quick Open visits editors, never commands, and an outdated picker cannot revive a closed tab", () => {
  const store = createWorkbenchStore();
  const id = "workbench.action.togglePanel";
  store.openEditorTab({ ...a, id });
  const left = store.activeEditorGroupId();
  store.splitEditorGroup("horizontal");
  store.openEditorTab(b);
  const right = store.activeEditorGroupId();
  store.quickOpen(right);
  assertEquals(store.quickPick()?.prompt.items.map((item) => item.id), [b.id]);
  store.dismissQuickPick();
  assert(store.invokeAction("local.quickOpen"));
  store.setQuickPickQuery("Alpha");
  assert(store.acceptQuickPick());
  assertEquals(store.activeEditorGroupId(), left);
  assertEquals(store.activeEditorGroup().activeTabId, id);
  assertFalse(store.panelCollapsed());
  store.quickOpen();
  store.setQuickPickQuery("Beta");
  store.closeEditorTab(right, b.id);
  assert(store.acceptQuickPick());
  assertEquals(store.activeEditorGroup().activeTabId, id);
  assertEquals(store.editorLeaves().length, 1);
  assert(store.invokeAction("workbench.action.showCommands"));
  store.setQuickPickQuery("Toggle Panel");
  assert(store.acceptQuickPick());
  assert(store.panelCollapsed());
});

Deno.test("preview replacement prunes stale history and explicit opens, edits and preferences keep documents", () => {
  const store = createWorkbenchStore();
  store.setPrimaryViewportEnabled(false);
  const group = store.activeEditorGroupId();
  const ids = () => store.activeEditorGroup().tabs.map((tab) => tab.id);
  store.openEditorTab(a);
  store.openEditorTab({ ...c, preview: true });
  store.openEditorTab({ ...d, preview: true });
  assertEquals(ids(), [a.id, d.id]);
  assert(store.invokeAction("local.editor.back"));
  assertEquals(store.activeEditorGroup().activeTabId, a.id);
  assertFalse(store.invokeAction("local.editor.back"));
  store.openEditorTab({ ...c, preview: true });
  assertFalse(store.invokeAction("local.editor.forward"));
  store.openEditorTab(c);
  store.openEditorTab({ ...c, preview: true });
  store.openEditorTab({ ...d, preview: true });
  assertEquals(ids(), [a.id, c.id, d.id]);
  store.activateEditorTab(group, a.id);
  store.keepEditorTab(group, d.id);
  assertEquals(store.activeEditorGroup().activeTabId, a.id);
  store.preferences.set("enablePreview", false, "workspace");
  store.openEditorTab({ ...a, id: "disabled", preview: true });
  store.preferences.set("enablePreview", true, "workspace");
  store.openEditorTab({ ...a, id: "enabled", preview: true });
  assertEquals(ids(), [a.id, c.id, d.id, "disabled", "enabled"]);
  assertEquals(store.activeEditorGroup().tabs.filter((tab) => tab.preview).map((tab) => tab.id), ["enabled"]);
});

Deno.test("batch close respects modified, pinned and fixed tabs, including invokers outside the selection", () => {
  const store = createWorkbenchStore();
  const group = store.activeEditorGroupId();
  for (const tab of [{ ...a, pinned: true }, b, c, d]) store.openEditorTab(tab);
  const ids = () => store.activeEditorGroup().tabs.map((tab) => tab.id);
  store.activateEditorTab(group, b.id, "toggle");
  const context = { scope: "local.editor", view: group, item: c.id };
  assert(store.invokeAction("local.editor.close", context));
  assertEquals(ids(), [a.id, "viewer3d", b.id, d.id]);
  assertEquals(store.activeEditorGroup().selectedTabIds, [b.id, d.id]);
  store.openEditorTab(c);
  store.activateEditorTab(group, b.id, "range");
  assertFalse(store.invokeAction("local.editor.closeOthers"));
  store.activateEditorTab(group, a.id, "all");
  assert(store.invokeAction("local.editor.close"));
  assertEquals(ids(), [a.id, "viewer3d", b.id]);
  assertFalse(store.invokeAction("local.editor.close"));
  store.openEditorTab(c);
  store.openEditorTab(d);
  store.openEditorTab({ ...a, id: "extra" });
  store.activateEditorTab(group, c.id);
  store.activateEditorTab(group, d.id, "toggle");
  assert(store.invokeAction("local.editor.closeOthers"));
  assertEquals(ids(), [a.id, "viewer3d", b.id, c.id, d.id]);
  assertEquals(store.activeEditorGroup().selectedTabIds, [c.id, d.id]);
});

Deno.test("Close to the Right uses the last selected tab only for selected invokers", () => {
  const store = createWorkbenchStore({ initialPrimaryViewport: false });
  const left = store.activeEditorGroupId();
  const end = { ...c, id: "end" };
  for (const item of [a, c, d, b, end]) store.openEditorTab(item);
  store.activateEditorTab(left, a.id);
  store.activateEditorTab(left, d.id, "toggle");
  store.splitEditorGroup("horizontal");
  const sibling = { ...a, id: "sibling" };
  store.openEditorTab(sibling);
  const ctx = { scope: "local.editor", view: left, item: a.id };
  assert(store.invokeAction("local.editor.closeRight", ctx));
  assertEquals(store.activeEditorGroupId(), left);
  assertEquals(store.editorLeaves().map((group) => group.tabs), [[a, c, d, b], [sibling]]);
  assertEquals(store.activeEditorGroup().selectedTabIds, [a.id, d.id]);
  assertFalse(store.invokeAction("local.editor.closeRight", ctx));
  assert(store.invokeAction("local.editor.closeRight", { ...ctx, item: c.id }));
  assertEquals(store.activeEditorGroup().tabs, [a, c, b]);
  assertEquals(store.activeEditorGroup().activeTabId, c.id);
  assert(store.invokeAction("local.editor.reopenClosed"));
  assertEquals(store.activeEditorGroup().tabs, [a, c, d, b]);
  assert(store.invokeAction("local.editor.reopenClosed"));
  assertEquals(store.activeEditorGroup().tabs, [a, c, d, b, end]);
});

Deno.test("Close Saved preserves all modifications; Close All can dismiss retained views but not drafts", () => {
  const store = createWorkbenchStore();
  const pin = { ...a, pinned: true };
  const modified = { ...c, id: "view", viewDirty: true };
  const retained = { ...b, id: "retained", retained: true };
  const fixed = { ...d, id: "fixed", viewId: "map", closable: false };
  for (const tab of [pin, c, b, retained, modified, d, fixed]) store.openEditorTab(tab);
  const viewport = store.activeEditorGroup().tabs[1];
  assert(store.invokeAction("local.editor.closeSaved"));
  assertEquals(store.activeEditorGroup().tabs, [pin, viewport, b, retained, modified, fixed]);
  assertFalse(store.invokeAction("local.editor.closeSaved"));
  assert(store.invokeAction("local.editor.closeAll"));
  assertEquals(store.activeEditorGroup().tabs, [pin, viewport, b, modified, fixed]);
  assertFalse(store.invokeAction("local.editor.closeAll"));
  assertEquals(store.quickPick(), null);
  assert(store.invokeAction("local.editor.reopenClosed"));
  assertEquals(store.activeEditorGroup().activeTabId, d.id);
  assert(store.invokeAction("local.editor.reopenClosed"));
  assertEquals(store.activeEditorGroup().activeTabId, c.id);
  assertFalse(store.invokeAction("local.editor.reopenClosed"));
});

Deno.test("reopening a collapsed group restores its split, documents, pin boundary and focus", () => {
  const store = createWorkbenchStore();
  const left = store.activeEditorGroupId();
  store.openEditorTab(b);
  store.splitEditorGroup("vertical");
  const right = store.activeEditorGroupId();
  store.resizeEditorSplit(store.editorGroups().id, 0.33);
  const document = { ...d, title: "$(history) Notes", source: { view: "files", item: "note" },
    icon: "history", split: "horizontal" as const };
  for (const tab of [a, c, document]) store.openEditorTab(tab);
  store.toggleEditorGroupLock(right);
  store.setActiveEditorGroup(left);
  assert(store.invokeAction("local.editor.closeAll", { scope: "local.editor", view: right, item: a.id }));
  assertEquals(store.editorLeaves().map((group) => group.id), [left]);
  assertEquals(store.activeEditorGroup().activeTabId, b.id);
  assert(store.invokeAction("local.editor.reopenClosed"));
  const split = store.editorGroups();
  assert(split.kind === "split");
  assertEquals([split.orientation, split.ratio, split.second.id], ["vertical", 0.33, right]);
  assertEquals(store.activeEditorGroupId(), right);
  assertEquals(store.activeEditorGroup().locked, true);
  assertStrictEquals(store.activeEditorGroup().tabs[0], document);
  assert(store.invokeAction("local.editor.reopenClosed"));
  assert(store.invokeAction("local.editor.reopenClosed"));
  assertEquals(store.activeEditorGroup().tabs, [a, c, document]);
  assertEquals(store.activeEditorGroup().activeTabId, a.id);
  assert(store.invokeAction("local.editor.pin"));
  assert(store.invokeAction("local.editor.close"));
  store.activateEditorTab(right, c.id);
  assert(store.invokeAction("local.editor.pin"));
  assert(store.invokeAction("local.editor.reopenClosed"));
  assertEquals(store.activeEditorGroup().tabs, [{ ...a, pinned: true }, { ...c, pinned: true }, document]);
  assertFalse(store.invokeAction("local.editor.reopenClosed"));
});

Deno.test("recovery forgets replacements, discarded drafts and unregistered views, not unrelated tabs", () => {
  const store = createWorkbenchStore({ initialPrimaryViewport: false });
  const group = store.activeEditorGroupId();
  const reopen = "local.editor.reopenClosed";
  store.openEditorTab(a);
  assert(store.invokeAction("local.editor.close"));
  store.openEditorTab({ ...a, dirty: true, title: "Replacement" });
  assert(store.invokeAction("local.editor.close"));
  const discard = store.quickPick()!.results.find(({ item }) => item.id === "discard")!;
  assert(store.acceptQuickPick(discard.index));
  assertFalse(store.invokeAction(reopen));
  store.openEditorTab({ ...c, preview: true });
  store.openEditorTab({ ...d, preview: true });
  assertFalse(store.invokeAction(reopen));
  assert(store.invokeAction("local.editor.close"));
  store.openEditorTab({ ...c, preview: true });
  assert(store.invokeAction(reopen));
  assertEquals(store.activeEditorGroup().tabs, [{ ...d, preview: false }, { ...c, preview: true }]);
  store.closeEditorTab(group, c.id, "unregister");
  assertFalse(store.invokeAction(reopen));
  store.closeEditorTab(group, d.id);
  const map = { ...a, viewId: "map", kind: "viewport2d" as const };
  store.setViewKinds({ map: "viewport2d" });
  store.openEditorTab(map);
  assert(store.invokeAction("local.editor.close"));
  assert(store.invokeAction(reopen));
  assertEquals(store.activeEditorGroup().tabs, [map]);
  assert(store.invokeAction("local.editor.close"));
  store.setViewKinds({});
  store.setViewKinds({ map: "viewport2d" });
  assert(store.invokeAction(reopen));
  assertEquals(store.activeEditorGroup().activeTabId, d.id);
  assertFalse(store.invokeAction(reopen));
  store.closeEditorTab(group, d.id);
  store.closeEditorTab(group, d.id, "unregister");
  assertFalse(store.invokeAction(reopen));
});

Deno.test("a closed scene remains available in View after bulk recovery expires, but never in another host", () => {
  const store = createWorkbenchStore({ initialPrimaryViewport: false });
  const view = { viewId: "volume", title: "Volume", closable: true };
  const show = "local.editor.showViewport";
  const reopen = "local.editor.reopenClosed";
  store.setViewKinds({ volume: "viewport3d" });
  store.setPrimaryViewportEnabled(true, view);
  store.setRemoteContextKeys({ "workbench.documentModified": true });
  assertEquals(store.editorPrompt().items[0].detail, "Modified");
  for (let index = 0; index < 24; index++) store.openEditorTab({ ...a, id: `note-${index}` });
  assert(store.invokeAction("local.editor.closeAll"));
  assertEquals(store.activeEditorGroup().tabs, []);
  store.setPrimaryViewportEnabled(true);
  assertEquals(store.activeEditorGroup().tabs, []);
  assert(store.actionsAt("menubar.view").some(({ definition }) => definition.id === show));
  store.applyEditorSession(createInitialEditorGroups(false));
  assertFalse(store.invokeAction(show));
  store.applyEditorSession(undefined);
  assert(store.invokeAction(show));
  assertEquals(store.activeEditorGroup().tabs.map((tab) => tab.viewId), [view.viewId]);
  store.openEditorTab(a);
  assert(store.invokeAction(show));
  assertEquals(store.activeEditorGroup().activeTabId, "viewer3d");
  assertEquals(store.activeEditorGroup().tabs.map((tab) => tab.id), ["viewer3d", a.id]);
  assert(store.invokeAction(reopen));
  assertEquals(store.activeEditorGroup().activeTabId, "note-23");
  store.closeEditorTab(store.activeEditorGroupId(), "viewer3d");
  store.setViewKinds({ volume: "viewport3d" });
  assertFalse(store.invokeAction(show));
  assert(store.invokeAction(reopen));
  assertEquals(store.activeEditorGroup().activeTabId, "note-22");
  assertFalse(store.primaryViewportEnabled());
});

Deno.test("host ownership parks local recovery without accepting dismissed host tabs or echoing a restore", () => {
  const store = createWorkbenchStore({ initialPrimaryViewport: false });
  const reopen = "local.editor.reopenClosed";
  store.openEditorTab(a);
  assert(store.invokeAction("local.editor.close"));
  assertEquals(store.activeEditorGroup().tabs, []);
  const sent: string[][] = [];
  store.onEditorSessionChange((model) => sent.push(listEditorGroups(model)[0].tabs.map(({ id }) => id)));
  const snapshot = openEditorTab(openEditorTab(createInitialEditorGroups(false), { ...b, retained: true }), c);
  store.applyEditorSession(snapshot);
  assertFalse(store.describeAction(reopen)?.status.visible);
  assert(store.invokeAction("local.editor.closeSaved"));
  assertEquals(store.activeEditorGroup().activeTabId, b.id);
  assert(store.invokeAction("local.editor.closeAll"));
  assertFalse(store.invokeAction(reopen));
  store.applyEditorSession(undefined);
  assert(store.invokeAction(reopen));
  assertEquals(store.activeEditorGroup().tabs, [a]);
  assertEquals(sent, [[b.id], []]);
  assertFalse(store.invokeAction(reopen));
  assert(store.invokeAction("local.editor.close"));
  store.preferences.setWorkspace("editorInteraction/other-workspace");
  assertFalse(store.invokeAction(reopen));
});

Deno.test("a large batch retains only recent closures in reverse tab order", () => {
  const store = createWorkbenchStore({ initialPrimaryViewport: false });
  for (let i = 0; i < 40; i++) store.openEditorTab({ ...a, id: `tab-${i}` });
  assert(store.invokeAction("local.editor.closeAll"));
  const reopened: string[] = [];
  for (let i = 0; i < 40 && store.invokeAction("local.editor.reopenClosed"); i++) {
    reopened.push(store.activeEditorGroup().activeTabId!);
  }
  assertEquals(reopened.slice(0, 3), ["tab-39", "tab-38", "tab-37"]);
  assertFalse(reopened.includes("tab-0"));
  assertEquals(store.activeEditorGroup().tabs.map(({ id }) => id), reopened.reverse());
});

Deno.test("noncontiguous tab actions keep order, pin partitions and drafts across splits and merges", () => {
  const store = createWorkbenchStore();
  store.setPrimaryViewportEnabled(false);
  const group = store.activeEditorGroupId();
  for (const tab of [a, b, c, d]) store.openEditorTab(tab);
  store.activateEditorTab(group, b.id, "toggle");
  assert(store.invokeAction("local.editor.moveLeft"));
  assertEquals(store.activeEditorGroup().tabs, [b, a, d, c]);
  assert(store.invokeAction("local.editor.pin"));
  assertEquals(store.activeEditorGroup().tabs.map((item) => item.id), [b.id, d.id, a.id, c.id]);
  assertFalse(store.invokeAction("local.editor.moveRight"));
  assert(store.invokeAction("local.editor.splitDown"));
  assertEquals(store.editorLeaves().map((leaf) => leaf.tabs.map((item) => item.id)), [[a.id, c.id], [b.id, d.id]]);
  const destination = store.activeEditorGroupId();
  assertEquals(store.activeEditorGroup().activeTabId, b.id);
  assertEquals(store.activeEditorGroup().selectedTabIds, [b.id, d.id]);
  assertFalse(store.invokeAction("local.editor.splitRight"));
  store.closeEditorGroup(destination);
  assertEquals(store.editorLeaves().length, 2);
  assert(store.invokeAction("local.editor.unpin"));
  store.closeEditorGroup(destination);
  assertEquals(store.editorLeaves().length, 2);
  assert(store.invokeAction("local.editor.movePreviousGroup"));
  assertEquals(store.editorLeaves().length, 1);
  assertEquals(store.activeEditorGroup().tabs.map((item) => item.id), [a.id, c.id, b.id, d.id]);
  assertEquals(store.activeEditorGroup().tabs[2].dirty, true);
  assertEquals(store.activeEditorGroup().activeTabId, b.id);
  assertEquals(store.activeEditorGroup().selectedTabIds, [b.id, d.id]);
});

Deno.test("dropping a nonactive selected tab moves the entire selection without crossing the pin boundary", () => {
  const store = createWorkbenchStore();
  const left = store.activeEditorGroupId();
  for (const tab of [a, { ...b, pinned: true }, c, d]) store.openEditorTab(tab);
  store.activateEditorTab(left, b.id, "toggle");
  store.splitEditorGroup("horizontal");
  const right = store.activeEditorGroupId();
  store.openEditorTab({ ...a, id: "target" });
  store.moveEditorTab(left, d.id, { groupId: right, anchorId: "target", after: true });
  assertEquals(store.editorLeaves().map((group) => group.tabs.map((item) => item.id)),
    [["viewer3d", a.id, c.id], [b.id, "target", d.id]]);
  assertEquals(store.activeEditorGroup().activeTabId, b.id);
  assertEquals(store.activeEditorGroup().selectedTabIds, [b.id, d.id]);
  assertEquals(store.activeEditorGroup().tabs[0].dirty, true);
  const current = store.editorGroups();
  store.moveEditorTab(right, d.id, { groupId: right, anchorId: b.id });
  assertStrictEquals(store.editorGroups(), current);
});

Deno.test("closing a host-retained view never discards or reuses a modified document", () => {
  const store = createWorkbenchStore();
  const retained = { ...b, retained: true, preview: true };
  store.openEditorTab(retained);
  store.openEditorTab({ ...a, preview: true });
  assertEquals(store.activeEditorGroup().tabs.map((tab) => tab.id), ["viewer3d", b.id, a.id]);
  assert(store.invokeAction("local.editor.closeOthers"));
  assertEquals(store.activeEditorGroup().tabs.map((tab) => tab.id), ["viewer3d", a.id]);
  store.openEditorTab(retained);
  assert(store.invokeAction("local.editor.close"));
  assertEquals(store.quickPick(), null);
  assertEquals(store.activeEditorGroup().activeTabId, a.id);
});

Deno.test("a stale discard confirmation cannot close a replacement draft", () => {
  const store = createWorkbenchStore();
  const group = store.activeEditorGroupId();
  store.openEditorTab(b);
  assert(store.invokeAction("local.editor.close"));
  store.closeEditorTab(group, b.id, "unregister");
  store.openEditorTab(b);
  const discard = store.quickPick()!.results.find((result) => result.item.id === "discard")!;
  assert(store.acceptQuickPick(discard.index));
  assertEquals(store.activeEditorGroup().activeTabId, b.id);
});

Deno.test("host editor acknowledgements preserve the range anchor and never echo or destroy parked history", () => {
  const store = createWorkbenchStore();
  store.openEditorTab(b);
  const local = store.activeEditorGroup();
  const host = [a, c, d].reduce((state, tab) => openEditorTab(state, tab),
    setPrimaryViewportEnabled(createInitialEditorGroups(), false));
  const changes: string[] = [];
  const stop = store.onEditorSessionChange((state) => {
    const [group] = listEditorGroups(state);
    changes.push(group.activeTabId!);
  });
  store.applyEditorSession(host);
  assertStrictEquals(store.parkedEditorLeaves()[0], local);
  assertFalse(store.invokeAction("local.editor.back"));
  store.activateEditorTab(host.activeGroupId, a.id, "range");
  const echo = structuredClone(store.activeEditorGroup());
  delete echo.selectionAnchorId;
  store.applyEditorSession({ root: echo, activeGroupId: echo.id });
  store.activateEditorTab(echo.id, c.id, "range");
  assertEquals(store.activeEditorGroup().selectedTabIds, [c.id, d.id]);
  assertEquals(changes, [a.id, c.id]);
  const single = structuredClone(store.activeEditorGroup());
  delete single.selectedTabIds;
  delete single.selectionAnchorId;
  store.applyEditorSession({ root: single, activeGroupId: single.id });
  assert(store.invokeAction("local.editor.close"));
  assertEquals(store.activeEditorGroup().tabs.map((tab) => tab.id), [a.id, d.id]);
  store.applyEditorSession(undefined);
  assertStrictEquals(store.activeEditorGroup(), local);
  assertEquals(store.parkedEditorLeaves().length, 0);
  assert(store.invokeAction("local.editor.back"));
  assertEquals(store.activeEditorGroup().activeTabId, "viewer3d");
  assertEquals(changes, [a.id, c.id, d.id]);
  stop();
});
