import {
  assertEquals,
  assertStrictEquals,
  assertThrows,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
// @deno-types="npm:solid-js@^1.9.10"
import {
  createMemo,
  createRoot,
  createSignal,
} from "npm:solid-js@^1.9.10/dist/solid.js";
import { createWorkbenchStore } from "./workbenchStore.ts";
import type { ActionContext, QuickPickPrompt } from "./types.ts";
import { ViewLayout } from "./viewLayout.ts";

Deno.test("workbench layout getters react to mutations and publish coherent snapshots", () => {
  createRoot((dispose: () => void) => {
    try {
      const snapshots: string[] = [];
      const workbench = createWorkbenchStore({
        onLayoutChange: (snapshot) => snapshots.push(snapshot),
      }, { createSignal });
      const selection = createMemo(() =>
        workbench.selectedContainer("PrimarySideBar")
      );
      const width = createMemo(() => workbench.primarySideBarWidthPx());
      const panel = createMemo(() => workbench.panelPosition());
      workbench.configureLayout([{
        id: "scene",
        defaultArea: "PrimarySideBar",
      }]);
      assertEquals(selection(), "scene");
      workbench.toggleArea("PrimarySideBar");
      assertEquals(selection(), "");
      workbench.revealView("scene");
      assertEquals(selection(), "scene");
      workbench.resizeSideBar("PrimarySideBar", 240, 800);
      assertEquals(width(), 240);
      assertEquals(workbench.primarySideBarWidthPx(1000), 300);
      workbench.resizePanel(200, 500);
      workbench.setPanelMaximized(true);
      workbench.setPanelPosition("Right");
      assertEquals(workbench.panelExtent(), { fraction: 0.4, maximized: true });
      assertEquals(panel(), "Right");
      const snapshot = workbench.serializeLayout();
      assertEquals(snapshots.length, 7);
      assertEquals(snapshots.at(-1), snapshot);
      assertEquals(workbench.restoreLayout("truncated"), false);
      assertEquals(workbench.layoutVersion(), 7);
      assertEquals(workbench.serializeLayout(), snapshot);
      assertEquals(workbench.restoreLayout(snapshots[0]), true);
      assertEquals(panel(), "Bottom");
      assertEquals(workbench.layoutVersion(), 8);
    } finally {
      dispose();
    }
  });
});

Deno.test("rail placements use live anchors, select moved containers and respect fixed areas", () => {
  const store = createWorkbenchStore();
  const layout = new ViewLayout();
  for (const id of ["project", "dormant", "image", "annotations", "fixed"]) {
    layout.addContainer(id, "PrimarySideBar", id, { fixedArea: id === "fixed" });
    layout.addView({ id, defaultArea: "PrimarySideBar" }, id);
  }
  layout.setContainerAvailable("dormant", false);
  layout.setCollapsed("SecondarySideBar", true);
  store.replaceLayout(layout);
  const initial = store.layoutVersion();
  assertEquals(store.canMoveContainer("fixed", "Panel"), false);
  assertEquals(store.canMoveContainer("fixed", "PrimarySideBar"), true);
  assertEquals(store.canMoveContainer("fixed", "PrimarySideBar", ""), false);
  assertEquals(store.moveContainer("fixed", "PrimarySideBar"), false);
  assertEquals(store.canMoveContainer("annotations", "PrimarySideBar", "image", true), false);
  assertEquals(store.moveContainer("project", "Editor"), false);
  assertEquals(store.moveContainer("image", "PrimarySideBar", "dormant"), false);
  assertEquals(store.moveContainer("annotations", "PrimarySideBar", "image", true), false);
  assertEquals(store.layoutVersion(), initial);
  assertEquals(store.moveContainer("annotations", "PrimarySideBar", "image"), true);
  assertEquals(store.selectedContainer("PrimarySideBar"), "annotations");
  const restored = store.viewLayout();
  restored.setContainerAvailable("dormant", true);
  assertEquals(restored.containers("PrimarySideBar"), [
    "project", "dormant", "annotations", "image", "fixed",
  ]);
  assertEquals(store.moveContainer("annotations", "SecondarySideBar"), true);
  assertEquals(store.selectedContainer("PrimarySideBar"), "project");
  assertEquals(store.selectedContainer("SecondarySideBar"), "annotations");
  assertEquals(store.moveContainer("image", "PrimarySideBar", "annotations"), false);
  assertEquals(store.resetContainerLocation("annotations"), true);
  assertEquals(store.containersInArea("PrimarySideBar"), ["project", "image", "annotations", "fixed"]);
  assertEquals(store.selectedContainer("PrimarySideBar"), "annotations");
});

Deno.test("moving a pane reveals an empty dock once and resetting it preserves its siblings and geometry", () => {
  const snapshots: string[] = [];
  const store = createWorkbenchStore({ onLayoutChange: (snapshot) => snapshots.push(snapshot) });
  const layout = new ViewLayout([
    { id: "notes", defaultArea: "Panel", moveTargets: ["slot"] },
    { id: "report", defaultArea: "Panel", moveTargets: ["slot", "private", "offline"] },
    { id: "log", defaultArea: "Panel", fixedContainer: true },
  ], [
    { id: "output", defaultArea: "Panel", views: ["notes", "report", "log"], policy: { fixedArea: true } },
    { id: "slot", defaultArea: "SecondarySideBar", views: [], policy: { explicitMembers: true } },
    { id: "private", defaultArea: "Panel", views: [], policy: { privateViews: true } },
    { id: "offline", defaultArea: "Panel", views: [] },
  ]);
  layout.setContainerAvailable("offline", false);
  layout.setCollapsed("SecondarySideBar", true);
  layout.setPanelPosition("Right");
  layout.setExtent("Panel", { fraction: 0.42, maximized: true });
  store.replaceLayout(layout);
  snapshots.length = 0;
  let visible = false;
  store.setAreaControls({
    SecondarySideBar: {
      available: () => store.containersInArea("SecondarySideBar", true).length > 0,
      visible: () => visible,
      onToggle: (open) => { visible = open; },
    },
  });
  const focused: string[] = [];
  store.bindViewFocus("report", () => focused.push(store.viewContainer("report")));
  assertEquals(store.viewDestinations("report"), ["slot"]);
  assertEquals(store.canMoveView("report", "slot"), true);
  assertEquals(store.moveView("report", "offline"), false);
  assertEquals(store.moveView("report", "private"), false);
  assertEquals(store.moveView("report", "slot", "log"), false);
  assertEquals(store.moveView("report", "output", "notes", true), false);
  assertEquals([visible, snapshots.length, focused.length], [false, 0, 0]);

  assertEquals(store.moveView("notes", "slot"), true);
  assertEquals(visible, true);
  assertEquals(store.moveView("report", "slot", "notes"), true);
  assertEquals(store.selectedContainer("SecondarySideBar"), "slot");
  assertEquals(store.preferredView("slot"), "report");
  assertEquals(store.viewHomeIn("report", "Panel"), "output");
  assertEquals(store.viewsInContainer("slot"), ["report", "notes"]);
  assertEquals(store.invokeAction("local.resetViewLocation"), true);
  assertEquals(store.viewsInContainer("output"), ["report", "log"]);
  assertEquals(store.viewsInContainer("slot"), ["notes"]);
  assertEquals(store.preferredView("output"), "report");
  assertEquals(store.panelPosition(), "Right");
  assertEquals(store.panelExtent(), { fraction: 0.42, maximized: true });
  assertEquals(store.resetViewLocation("report"), false);
  assertEquals(focused, ["slot", "output"]);
  assertEquals(snapshots.length, 3);
  assertEquals(snapshots.at(-1), store.serializeLayout());
});

Deno.test("Move View separates grouping and whole-container moves, keeps palette focus and ignores stale choices", () => {
  const forwarded: string[] = [];
  const store = createWorkbenchStore({ onActionInvoke: (id) => forwarded.push(id) });
  const layout = new ViewLayout([
    { id: "first", title: "First", defaultArea: "PrimarySideBar", moveTargets: ["side"] },
    { id: "second", title: "Second", defaultArea: "PrimarySideBar", moveTargets: ["side"] },
    { id: "closed", title: "Closed", defaultArea: "PrimarySideBar", openByDefault: false, fixedContainer: true },
    { id: "form", title: "Managed", defaultArea: "Panel" },
    { id: "inactive", title: "Inactive", defaultArea: "Panel", openByDefault: false },
    { id: "document", title: "Document", defaultArea: "Editor" },
  ], [
    { id: "tools", title: "Tools", defaultArea: "PrimarySideBar", stacked: true,
      views: ["first", "second", "closed"], policy: { sidebarsOnly: true } },
    { id: "side", title: "Review", defaultArea: "SecondarySideBar", views: [], policy: { explicitMembers: true } },
    { id: "forms", defaultArea: "Panel", views: ["form", "inactive"], policy: { hostManaged: true } },
  ]);
  store.replaceLayout(layout);
  store.addAction({ id: "workbench.action.moveView", title: "Host Move", placements: [] });
  const titles = () => store.quickPick()!.results.map(({ item }) => item.title);
  assertEquals(store.invokeAction("local.openView"), true);
  assertEquals(titles(), ["First", "Second", "Closed"]);
  store.dismissQuickPick();
  const original = store.layoutVersion();
  assertEquals(store.setContainerStacked("forms", true), false);
  store.setViewCollapsed("form", true);
  assertEquals(store.viewCollapsed("form"), false);
  assertEquals(store.showMoveView("form"), false);
  assertEquals(store.invokeAction("local.moveView"), true);
  assertEquals(titles(), ["First", "Second"]);
  store.setQuickPickQuery("Second");
  store.acceptQuickPick();
  assertEquals(titles().sort(), ["Move Before First", "Move Container to Secondary Side Bar", "Move View to Review"]);
  store.dismissQuickPick();
  assertEquals(store.layoutVersion(), original);

  store.setFocusedView("second");
  store.openQuickAccess(">");
  store.setQuickPickQuery("Move Focused View");
  assertEquals(store.acceptQuickPick(), true);
  store.setQuickPickQuery("Move Container to Secondary");
  assertEquals(store.acceptQuickPick(), true);
  assertEquals(store.layoutVersion(), original + 1);
  assertEquals(store.containerArea("tools"), "SecondarySideBar");
  assertEquals(store.preferredView("tools"), "second");
  assertEquals(store.viewsInContainer("tools", true), ["first", "second"]);

  store.showMoveView("second");
  store.setQuickPickQuery("Move Before First");
  assertEquals(store.acceptQuickPick(), true);
  assertEquals(store.viewsInContainer("tools", true), ["second", "first"]);
  store.showMoveView("second");
  store.setQuickPickQuery("Move View to Review");
  store.replaceLayout(layout);
  const replacement = store.layoutVersion();
  store.acceptQuickPick();
  assertEquals(store.layoutVersion(), replacement);
  assertEquals(store.viewContainer("second"), "tools");
  assertEquals(store.invokeAction("local.moveFocusedView"), false);
  assertEquals(store.invokeAction("local.moveFocusedView", { view: "second" }), true);
  store.setQuickPickQuery("Move View to Review");
  assertEquals(store.acceptQuickPick(), true);
  assertEquals(store.viewContainer("second"), "side");
  assertEquals(store.viewContainer("first"), "tools");
  assertEquals(store.containerTitle("side"), "Second");
  store.showMoveView("first");
  store.setQuickPickQuery("Move View to Review");
  assertEquals(store.acceptQuickPick(), true);
  assertEquals(store.containerTitle("side"), "First");
  store.revealView("second");
  assertEquals(store.containerTitle("side"), "Second");
  store.configureLayout((current) => {
    current.reveal("first");
    current.close("first");
    current.close("second");
  });
  let focuses = 0;
  store.bindViewFocus("first", () => focuses++);
  store.focusView("first");
  assertEquals(focuses, 0);
  assertEquals(store.containerTitle("side"), "First");
  assertEquals(store.preferredView("side"), "");
  assertEquals(store.revealContainer("SecondarySideBar", "side"), true);
  const revealed = store.layoutVersion();
  store.focusView("first");
  assertEquals(focuses, 1);
  assertEquals(store.layoutVersion(), revealed);
  assertEquals(forwarded, []);
  assertEquals(store.invokeAction("workbench.action.moveView"), true);
  assertEquals(forwarded, ["workbench.action.moveView"]);
});

Deno.test("stack edits respect the active group, adjacency, collapsed sections and unchanged ratios", () => {
  const store = createWorkbenchStore();
  store.configureLayout([
    { id: "a", defaultArea: "Panel" }, { id: "b", defaultArea: "Panel" },
    { id: "c", defaultArea: "Panel" }, { id: "other", defaultArea: "Panel" },
  ], [{ id: "stack", defaultArea: "Panel", views: ["a", "b", "c"] }]);
  assertEquals(store.setContainerStacked("stack", true, "other"), false);
  assertEquals(store.setContainerStacked("stack", true, "c"), true);
  assertEquals(store.viewShowing("a"), true);
  assertEquals(store.resizeStackPair("a", "c", 0.25), false);
  store.setViewCollapsed("b", true);
  assertEquals(store.resizeStackPair("a", "c", 0.25), true);
  assertEquals(["a", "b", "c"].map(store.stackWeight), [0.5, 1, 1.5]);
  const resized = store.layoutVersion();
  assertEquals(store.resizeStackPair("a", "c", 0.25), false);
  assertEquals(store.resizeStackPair("a", "c", NaN), false);
  assertEquals(store.resizeStackPair("a", "b", 0.75), false);
  assertEquals(store.setContainerStacked("stack", true), false);
  assertEquals(store.layoutVersion(), resized);
  assertEquals(store.setContainerStacked("stack", false, "b"), true);
  assertEquals(store.layoutVersion(), resized + 1);
  assertEquals(store.preferredView("stack"), "b");
  assertEquals(store.viewCollapsed("b"), true);
  store.setContainerStacked("stack", true);
  store.selectContainer("Panel", "other");
  assertEquals(store.viewShowing("a"), false);
  assertEquals(store.resizeStackPair("a", "c", 0.75), false);
  assertEquals(["a", "b", "c"].map(store.stackWeight), [0.5, 1, 1.5]);
});

Deno.test("a responsive-hidden selection can be revealed without collapsing the other region", () => {
  const store = createWorkbenchStore();
  store.configureLayout([
    { id: "project", defaultArea: "PrimarySideBar" },
    { id: "info", defaultArea: "SecondarySideBar" },
  ]);
  let visible: "primary" | "secondary" | undefined = "secondary";
  store.setAreaControls({
    PrimarySideBar: {
      visible: () => visible === "primary",
      available: () => true,
      onToggle: (open) => { visible = open ? "primary" : undefined; },
    },
    SecondarySideBar: {
      visible: () => visible === "secondary",
      available: () => true,
      onToggle: (open) => { visible = open ? "secondary" : undefined; },
    },
  });
  assertEquals(store.selectedContainer("PrimarySideBar"), "project");
  assertEquals(store.areaToggleStatus("PrimarySideBar").checked, false);
  assertEquals(store.revealContainer("PrimarySideBar", "project"), true);
  assertEquals(store.areaToggleStatus("PrimarySideBar").checked, true);
  assertEquals(store.secondarySideBarCollapsed(), false);
  store.setAreaCollapsed("SecondarySideBar", true);
  assertEquals(store.areaToggleStatus("PrimarySideBar").checked, true);
  store.selectContainer("SecondarySideBar", "info");
  assertEquals(store.areaToggleStatus("SecondarySideBar").checked, true);
  assertEquals(store.primarySideBarCollapsed(), false);
});

Deno.test("workbench restores dormant contributions across configuration updates", () => {
  const workbench = createWorkbenchStore();
  const views = [{ id: "logs", defaultArea: "Panel" as const }];
  workbench.configureLayout(views);
  workbench.configureLayout((layout) => {
    layout.moveContainer("logs", "SecondarySideBar");
    layout.reveal("logs");
  });
  workbench.configureLayout([]);
  assertEquals(workbench.containersInArea("SecondarySideBar"), []);
  workbench.configureLayout({ views });
  assertEquals(workbench.selectedContainer("SecondarySideBar"), "logs");
  workbench.viewLayout().close("logs");
  assertEquals(workbench.selectedContainer("SecondarySideBar"), "logs");
});

Deno.test("workbench actions react to context, order placements, and dispatch only enabled actions", () => {
  createRoot((dispose: () => void) => {
    try {
      const invoked: [string, ActionContext][] = [];
      const workbench = createWorkbenchStore({}, { createSignal });
      const unsubscribe = workbench.onActionInvoke((id, ctx) =>
        invoked.push([id, ctx])
      );
      const result = createMemo(() => workbench.actionsAt("viewport"));
      const definition = {
        id: "inspect",
        title: "Inspect",
        placements: [{ surface: "viewport", group: 1, order: 1 }],
        when: "hasSelection",
        enablement: "!locked",
      };
      let handled: ActionContext | undefined;
      workbench.addAction(definition, (ctx) => {
        handled = ctx;
      });
      workbench.addAction({
        id: "open",
        title: "Open",
        placements: [{ surface: "viewport", group: 0, order: 2 }],
      });
      assertThrows(() => workbench.addAction(definition));
      assertEquals(result().map(({ definition }) => definition.id), ["open"]);
      workbench.setContextKeys({ hasSelection: true, locked: true });
      assertEquals(result().map(({ status }) => status.enabled), [true, false]);
      assertEquals(workbench.invokeAction("inspect"), false);
      workbench.setContextKey("locked", false);
      const ctx = { view: "scene", item: "node" };
      assertEquals(workbench.invokeAction("inspect", ctx), true);
      assertStrictEquals(handled, ctx);
      assertEquals(invoked, [["inspect", ctx]]);
      unsubscribe();
      assertEquals(workbench.invokeAction("open"), true);
      assertEquals(invoked.length, 1);
      assertEquals(workbench.removeAction("inspect"), true);
      assertEquals(result().map(({ definition }) => definition.id), ["open"]);
    } finally {
      dispose();
    }
  });
});

Deno.test("workbench built-ins open the command picker, change chrome and split editors", () => {
  const workbench = createWorkbenchStore();
  const prefix = "workbench.action.";
  assertEquals(workbench.invokeAction(prefix + "showCommands"), true);
  workbench.setQuickPickQuery("move panel left");
  assertEquals(
    workbench.quickPick()?.results[0].item.id,
    prefix + "positionPanelLeft",
  );
  assertEquals(workbench.acceptQuickPick(), true);
  assertEquals(workbench.quickPick(), null);
  assertEquals(workbench.panelPosition(), "Left");
  assertEquals(
    workbench.describeAction(prefix + "positionPanelLeft")?.status.checked,
    true,
  );
  workbench.invokeAction(prefix + "togglePanel");
  assertEquals(workbench.panelCollapsed(), true);
  workbench.invokeAction(prefix + "splitEditorRight");
  assertEquals(workbench.editorGroups().kind, "split");
  assertEquals(workbench.activeEditorGroupId(), "group-1");
  workbench.invokeAction(prefix + "resetLayout");
  const root = workbench.editorGroups();
  assertEquals(root.kind, "leaf");
  if (root.kind === "leaf") {
    assertEquals(root.activeTabId, "viewer3d");
    assertEquals(workbench.activeEditorGroupId(), root.id);
  }
  assertEquals(workbench.panelCollapsed(), false);
  assertEquals(workbench.panelPosition(), "Bottom");
});

Deno.test("reset restores the host layout, not the latest live snapshot or generic defaults", () => {
  const snapshots: string[] = [];
  const workbench = createWorkbenchStore({
    onLayoutChange: (snapshot) => snapshots.push(snapshot),
  });
  const host = new ViewLayout(
    [{ id: "tree", defaultArea: "PrimarySideBar" }],
    [{
      id: "outliner",
      defaultArea: "PrimarySideBar",
      views: ["tree"],
      stacked: true,
    }],
  );
  host.setStacked("outliner", false);
  host.setActivityBarPosition("Hidden");
  host.setPanelAlignment("EditorWidth");
  host.setCollapsed("Panel", true);
  const initial = host.serialize();
  workbench.replaceLayout(host);
  host.setActivityBarPosition("Top");
  host.setStacked("outliner", true);
  assertEquals(workbench.restoreLayout(host.serialize()), true);
  workbench.setPanelPosition("Right");
  workbench.invokeAction("workbench.action.resetLayout");
  assertEquals(workbench.serializeLayout(), initial);
  assertEquals(snapshots.at(-1), initial);
  assertEquals(workbench.containerStacked("outliner"), false);
  workbench.setAreaCollapsed("PrimarySideBar", true);
  workbench.invokeAction("workbench.action.resetLayout");
  assertEquals(workbench.selectedContainer("PrimarySideBar"), "outliner");
  workbench.replaceLayout(host);
  workbench.setActivityBarPosition("Side");
  workbench.invokeAction("workbench.action.resetLayout");
  assertEquals(workbench.activityBarPosition(), "Top");
  assertEquals(workbench.containerStacked("outliner"), true);
});

Deno.test("reset joins nested groups without discarding dirty tabs or reviving a disabled viewport", () => {
  const workbench = createWorkbenchStore();
  workbench.setPrimaryViewportEnabled(false);
  const pinned = {
    id: "map",
    title: "Map",
    kind: "viewport2d" as const,
    closable: false,
  };
  const draft = {
    id: "draft",
    title: "Draft",
    kind: "custom" as const,
    dirty: true,
  };
  workbench.openEditorTab(pinned);
  workbench.splitEditorGroup("horizontal");
  workbench.openEditorTab(draft);
  const group = workbench.activeEditorGroupId();
  const path = [{ id: "draft", label: "Draft" }];
  workbench.setGroupBreadcrumbs(group, path);
  workbench.splitEditorGroup("vertical");
  workbench.setActiveEditorGroup(group);
  workbench.invokeAction("workbench.action.resetLayout");
  const root = workbench.editorGroups();
  if (root.kind !== "leaf") throw new Error("Reset left split editors");
  assertEquals(root.tabs, [pinned, draft]);
  assertEquals(root.activeTabId, draft.id);
  assertEquals(root.breadcrumbs, path);
  assertEquals(workbench.activeEditorGroupId(), root.id);
});

Deno.test("workbench quick pick skips disabled entries and dismisses once", () => {
  const workbench = createWorkbenchStore();
  const dismissed: string[] = [];
  workbench.showQuickPick({
    placeholder: "Choose",
    empty: "No choices",
    presentation: "Menu",
    items: [{ id: "a", title: "A", enabled: false }, { id: "b", title: "B" }, {
      id: "c",
      title: "C",
    }],
    onAccept: (id) => dismissed.push(id),
    onDismiss: () => dismissed.push("dismiss"),
  });
  assertEquals(workbench.quickPick()?.selectedIndex, 1);
  assertEquals(workbench.acceptQuickPick(0), false);
  workbench.navigateQuickPick(1);
  assertEquals(workbench.quickPick()?.selectedIndex, 2);
  workbench.dismissQuickPick();
  workbench.dismissQuickPick();
  assertEquals(dismissed, ["dismiss"]);
});

Deno.test("an incoming session dialog dismisses the picker and owns the modal slot until closed", () => {
  const workbench = createWorkbenchStore();
  const palette = "workbench.action.showCommands";
  const events: string[] = [];
  const prompt: QuickPickPrompt = {
    presentation: "Search",
    placeholder: "Select an editor",
    empty: "No editors",
    items: [{ id: "scene", title: "Scene" }],
    onAccept: (id) => events.push(id),
    onDismiss: () => {
      events.push("dismiss");
      workbench.showQuickPick(prompt);
    },
  };
  workbench.showQuickPick(prompt);
  workbench.setDialog({
    id: "save",
    kind: "confirm",
    title: "Save changes",
    message: "Save before closing?",
    promptValue: "",
    placeholder: "",
    filters: "",
    defaultPath: "",
    fileMode: "openFile",
    actions: [],
    revision: 1,
    open: true,
  });
  assertEquals(events, ["dismiss"]);
  workbench.configureLayout([
    { id: "one", defaultArea: "PrimarySideBar" }, { id: "two", defaultArea: "PrimarySideBar" },
  ]);
  const version = workbench.layoutVersion();
  assertEquals(workbench.showMoveView("one"), false);
  assertEquals(workbench.moveView("one", "two"), false);
  assertEquals(workbench.moveContainer("one", "Panel"), false);
  assertEquals(workbench.layoutVersion(), version);
  assertEquals(workbench.quickPick(), null);
  assertEquals(workbench.invokeAction(palette), false);
  assertEquals(workbench.quickPick(), null);
  workbench.setDialog(null);
  assertEquals(workbench.quickPick(), null);
  assertEquals(workbench.invokeAction(palette), true);
  assertEquals(workbench.quickPick()?.prompt.presentation, "Search");
});
