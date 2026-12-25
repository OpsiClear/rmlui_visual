import {
  assert,
  assertEquals,
  assertFalse,
  assertNotEquals,
  assertThrows,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
import { createWorkbenchController, type WorkbenchController } from "./controller.ts";

const policy = [
  { id: "dock.tools", operation: "dock", container: "tools", area: "Panel" },
  { id: "return.tools", operation: "dock", container: "tools", area: "PrimarySideBar" },
  { id: "close.tools", operation: "close", container: "tools" },
  { id: "move.info", operation: "dock", container: "info", area: "PrimarySideBar" },
  { id: "return.info", operation: "dock", container: "info", area: "SecondarySideBar" },
  { id: "toggle.left", operation: "toggle", area: "PrimarySideBar" },
  { id: "toggle.right", operation: "toggle", area: "SecondarySideBar" },
  { id: "toggle.panel", operation: "toggle", area: "Panel" },
  { id: "bar.top", operation: "activity", position: "Top" },
  { id: "bar.bottom", operation: "activity", position: "Bottom" },
  { id: "bar.hide", operation: "activity", position: "Hidden" },
  { id: "bar.side", operation: "activity", position: "Side" },
  { id: "zen.enter", operation: "enterZen" },
  { id: "zen.exit", operation: "exitZen" },
];

function manifest() {
  return {
    ui: {
      schemaVersion: 1,
      contributions: {
        containers: [
          {
            id: "tools", defaultArea: "PrimarySideBar", views: ["first", "second"],
            stacked: true, policy: { explicitMembers: true }, activityIcon: "folder",
          },
          {
            id: "info", defaultArea: "SecondarySideBar", views: ["size"],
            policy: { sidebarsOnly: true }, activityIcon: "",
          },
        ],
        views: [
          { id: "first", defaultArea: "PrimarySideBar", fixedContainer: true },
          { id: "second", defaultArea: "PrimarySideBar", fixedContainer: true },
          { id: "size", defaultArea: "SecondarySideBar", fixedContainer: true },
          { id: "sheet", defaultArea: "Editor", fixedContainer: true, title: "Sheet" },
        ],
        actions: policy.map(({ id }) => ({ id, title: id, placements: [{ surface: "palette" }] })),
      },
      views: { sheet: { kind: "custom" } },
    },
    layout: {
      primaryContainer: "tools", panelCollapsed: true, primaryFraction: 0.25,
      horizontalActivityBar: "InlineHeader", stackFractions: { first: 0.75, second: 0.25 },
    },
    policy,
  };
}

Deno.test("docking a closed provider retains section choices, not the former region's visibility", () => {
  const { dispatch, presentation, store, key } = createWorkbenchController(manifest());
  assertEquals(store.activeEditorGroup().activeTabId, "sheet");
  assertFalse(store.canMoveView("first", "info"));
  assert(store.revealView("second"));
  store.setViewCollapsed("first", true);
  const portable = store.serializeLayout();
  const before = key();
  assert(store.invokeAction("close.tools"));
  assertEquals(store.serializeLayout(), portable);
  assertNotEquals(key(), before);
  assertEquals(presentation().containers.tools, { area: "Closed", eligible: true, button: false });
  assertEquals(presentation().regions.PrimarySideBar, {
    occupied: false, open: false, selected: "", expanded: true,
  });
  assertFalse(presentation().activity.rail);
  assertFalse(dispatch("toggle.left"));
  assertFalse(dispatch("close.tools"));
  assertFalse(store.moveContainer("tools", "Panel"));
  assert(dispatch("return.tools"));
  assertEquals(key(), before);
  assert(dispatch("dock.tools"));
  assertEquals(store.selectedContainer("Panel"), "tools");
  assertEquals(store.preferredView("tools"), "second");
  assert(store.viewCollapsed("first"));
  assertEquals(store.stackWeight("first"), 1.5);
  assertFalse(dispatch("dock.tools"));
  assert(dispatch("return.tools"));
  assertEquals(presentation().regions.Panel, { occupied: false, open: false, selected: "", expanded: true });
  assertFalse(dispatch("toggle.panel"));
  assert(store.invokeAction("workbench.action.resetLayout"));
  assert(store.panelCollapsed());
  assertFalse(store.viewCollapsed("first"));
  assertEquals(store.primarySideBarWidthPx(800), 200);
});

Deno.test("all-closed panes remain discoverable; docking reopens just the preferred pane", () => {
  const { store, dispatch, presentation } = createWorkbenchController(manifest());
  const layout = store.viewLayout();
  layout.reveal("second");
  layout.close("first");
  layout.close("second");
  assert(store.restoreLayout(layout.serialize()));
  assertEquals(presentation().regions.PrimarySideBar, {
    occupied: true, open: false, expanded: true, selected: "",
  });
  assert(presentation().activity.rail);
  assert(dispatch("toggle.left"));
  assertEquals(store.viewsInContainer("tools", true), ["second"]);
  assert(store.restoreLayout(layout.serialize()));
  assert(dispatch("dock.tools"));
  assertEquals(store.viewsInContainer("tools", true), ["second"]);
  assertFalse(store.dockContainer("info", "Panel"));
  assertFalse(store.dockContainer("info", "Editor"));
});

Deno.test("reopening a mount cannot revive a foreign view whose provider is closed", () => {
  const controller = createWorkbenchController({
    ui: {
      schemaVersion: 1,
      contributions: {
        containers: [
          { id: "source", defaultArea: "PrimarySideBar", views: ["one"] },
          { id: "mount", defaultArea: "Panel", views: [] },
        ],
        views: [{ id: "one", defaultArea: "PrimarySideBar", moveTargets: ["mount"] }],
      },
    },
  });
  const { store } = controller;
  assert(store.moveView("one", "mount"));
  assert(store.closeContainer("mount"));
  assert(store.closeContainer("source"));
  const closed = controller.key();
  assertFalse(store.dockContainer("mount", "SecondarySideBar"));
  assertFalse(controller.reveal("one"));
  assertEquals(controller.key(), closed);
  assertFalse(store.containerAvailable("mount"));
});

Deno.test("host split commands replace default palette entries and discard legacy empty panes only", () => {
  const legacy = createWorkbenchController(manifest());
  assert(legacy.dispatch("workbench.action.splitEditorRight"));
  assert(legacy.dispatch("workbench.action.splitEditorDown"));
  const oldTree = legacy.store.editorGroups();
  assertEquals(legacy.store.editorLeaves().length, 3);

  const config = manifest();
  const splitEditorActions = { right: "sheet.right", down: "sheet.down" };
  config.ui.contributions.actions.push(
    { id: "sheet.right", title: "Split Editor Right", placements: [{ surface: "menubar.view" }] },
    { id: "sheet.down", title: "Split Editor Down", placements: [{ surface: "menubar.view" }] },
  );
  const { store, dispatch } = createWorkbenchController({
    ...config, layout: { ...config.layout, splitEditorActions },
  });
  store.applyEditorSession({ root: oldTree, activeGroupId: legacy.store.activeEditorGroupId() });
  assertEquals(store.editorLeaves().map((group) => group.activeTabId), ["sheet"]);
  const invoked: string[] = [];
  store.onActionInvoke((id) => invoked.push(id));
  assert(dispatch("workbench.action.splitEditorDown"));
  assertEquals(invoked, ["sheet.down"]);
  assertEquals(store.editorGroups().kind, "leaf");
  assert(dispatch("workbench.action.showCommands"));
  store.setQuickPickQuery("Split Editor");
  assertEquals(store.quickPick()!.results.map(({ item }) => item.id).sort(), ["sheet.down", "sheet.right"]);
});

Deno.test("registration rejects a string that would accidentally enable activity labels", () => {
  const config = manifest();
  Object.assign(config.layout, { activityBarLabels: "false" });
  assertThrows(() => createWorkbenchController(config), Error, "Invalid activityBarLabels");
});

Deno.test("logical destinations, horizontal mode and actual shelf visibility follow live placement", () => {
  const { store, dispatch, presentation } = createWorkbenchController(manifest());
  const invocations: string[] = [];
  store.onActionInvoke((id) => invocations.push(id));
  assertFalse(dispatch("bar.side"));
  assertEquals(invocations, ["bar.side"]);
  assert(dispatch("bar.top"));
  assert(presentation().activity.inline);
  assertFalse(presentation().activity.external);
  assert(dispatch("toggle.left"));
  assertFalse(presentation().activity.inline);
  assertEquals(presentation().activity.items.map(({ id }) => id), ["tools"]);
  assert(dispatch("move.info"));
  assert(presentation().activity.inline);
  assertEquals(presentation().activity.items.map(({ id }) => id), ["tools", "info"]);
  assertEquals(presentation().activity.items[1].icon, "view_sidebar");
  assertEquals(presentation().containers.info, { area: "PrimarySideBar", eligible: true, button: true });
  assertFalse(dispatch("toggle.right"));
  assert(dispatch("bar.hide"));
  assertFalse(presentation().activity.inline);
  assert(store.invokeAction("workbench.action.toggleActivityBarVisibility"));
  assertEquals(presentation().activity.position, "Top");
  assert(dispatch("bar.side"));
  assert(dispatch("toggle.left"));
  assert(presentation().activity.rail);

  const config = manifest();
  config.layout.horizontalActivityBar = "ExternalStrip";
  const external = createWorkbenchController(config);
  assert(external.dispatch("bar.bottom"));
  assert(external.dispatch("toggle.left"));
  assert(external.presentation().activity.external);
  assertFalse(external.presentation().activity.inline);
});

Deno.test("Panel position and alignment choices follow the visible panel and its orientation", () => {
  const { store, dispatch, presentation } = createWorkbenchController(manifest());
  function choices(close: boolean, align: boolean) {
    assertEquals(presentation().panelCloseVisible, close);
    const check = (id: string, visible: boolean) => {
      const action = store.describeAction(id);
      assert(action, id);
      assertEquals(action.status.visible, visible, id);
      assertEquals(action.status.enabled, visible, id);
      if (!visible) assertFalse(store.invokeAction(id), id);
    };
    for (const name of ["Left", "Right", "Top", "Bottom"]) {
      check("workbench.action.positionPanel" + name, close);
    }
    for (const name of ["Left", "Right", "FullWidth", "EditorWidth"]) {
      check("local.layout.align." + name, align);
    }
  }
  choices(false, false);
  assert(dispatch("dock.tools"));
  choices(true, true);
  assert(dispatch("local.layout.align.EditorWidth"));
  assert(dispatch("workbench.action.positionPanelLeft"));
  choices(true, false);
  assert(dispatch("workbench.action.positionPanelTop"));
  assertEquals(store.panelAlignment(), "EditorWidth");
  choices(true, true);
  assert(dispatch("toggle.panel"));
  choices(false, false);
  assert(dispatch("toggle.panel"));
  assert(dispatch("zen.enter"));
  choices(false, false);
  assert(dispatch("zen.exit"));
  choices(true, true);
  assert(dispatch("close.tools"));
  choices(false, false);
});

Deno.test("Zen rejects layout commands and restores saved chrome even after a portable layout update", () => {
  const { store, dispatch, presentation, snapshot, restore, key } = createWorkbenchController(manifest());
  const empty = presentation().saved;
  assert(dispatch("bar.bottom"));
  assert(dispatch("toggle.right"));
  assert(dispatch("dock.tools"));
  const before = key();
  const visible = presentation();
  assert(dispatch("zen.enter"));
  const zen = snapshot();
  const state = presentation();
  assertEquals(state.activity.position, "Hidden");
  assertEquals(state.saved, {
    activityBarPosition: "Bottom",
    expanded: { PrimarySideBar: true, SecondarySideBar: false, Panel: true },
  });
  assert(state.regions.Panel.occupied);
  for (const region of Object.values(state.regions)) {
    assertFalse(region.expanded);
    assertFalse(region.open);
  }
  for (const { id } of policy) {
    if (id === "zen.exit") continue;
    assertFalse(dispatch(id), id);
    assertEquals(key(), zen.key, id);
  }
  assertFalse(store.invokeAction("workbench.action.toggleActivityBarVisibility"));
  const changed = store.viewLayout();
  changed.setActivityBarPosition("Side");
  changed.setCollapsed("PrimarySideBar", true);
  changed.setCollapsed("Panel", true);
  changed.setCollapsed("SecondarySideBar", false);
  assert(store.restoreLayout(changed.serialize()));
  assert(dispatch("zen.exit"));
  assertEquals(presentation(), visible);
  assertEquals(presentation().saved, empty);
  restore(zen);
  assertEquals(key(), zen.key);
  assertEquals(presentation(), state);
  assert(dispatch("zen.exit"));
  assertEquals(key(), before);
});

Deno.test("contributed commands receive the selected item only when their action is enabled", () => {
  const opened: string[] = [];
  const controller = createWorkbenchController({
    ui: {
      schemaVersion: 1,
      contributions: {
        actions: [{ id: "open", title: "Open item", enablement: "available" }],
      },
    },
  }, {
    commands: { open: ({ view, item }) => opened.push(`${view}:${item}`) },
  });
  assertFalse(controller.dispatch("open", { view: "tree", item: "unavailable" }));
  controller.store.setContextKey("available", true);
  assert(controller.dispatch("open", { view: "tree", item: "chapter" }));
  assertEquals(opened, ["tree:chapter"]);
});

Deno.test("session checkpoints preserve focus, availability, hidden bar memory and reset defaults", () => {
  const controller = createWorkbenchController(manifest());
  const { store, dispatch, snapshot, restore, key } = controller;
  const initial = snapshot();
  const requests: string[] = [];
  store.bindViewFocus("second", () => requests.push(store.viewContainer("second")));
  assert(controller.reveal("second", true));
  assertNotEquals(key(), initial.key);
  assert(dispatch("bar.top"));
  assert(dispatch("bar.hide"));
  const top = snapshot();
  const layout = store.serializeLayout();
  assert(dispatch("bar.bottom"));
  assert(dispatch("bar.hide"));
  assertEquals(store.serializeLayout(), layout);
  assertNotEquals(key(), top.key);
  assert(dispatch("close.tools"));
  const closed = snapshot();
  assertEquals(store.focusedView(), "");
  assertFalse(controller.reveal("unknown", true));
  restore(top);
  assertEquals(store.focusedView(), "second");
  assertEquals(requests, ["tools", "tools"]);
  assert(dispatch("workbench.action.toggleActivityBarVisibility"));
  assertEquals(store.activityBarPosition(), "Top");
  assert(dispatch("dock.tools"));
  restore(closed);
  assertEquals(key(), closed.key);
  assertFalse(store.containerAvailable("tools"));
  assert(controller.reveal("first"));
  assert(store.viewShowing("first"));
  assert(dispatch("workbench.action.toggleActivityBarVisibility"));
  assertEquals(store.activityBarPosition(), "Bottom");
  restore(top);
  assertEquals(key(), top.key);
  restore(initial);
  assertEquals(key(), initial.key);
  assert(dispatch("workbench.action.resetLayout"));
  assertEquals(key(), initial.key);
  assertThrows(() => restore(createWorkbenchController(manifest()).snapshot()), Error, "another workbench");
});

type Story = Record<string, unknown> & { steps: Record<string, unknown>[] };

/** Cover the commands a test does not care about with one more story. */
function storyDocument(commands: string[], steps: Story["steps"], interactions?: { id: string; title: string }[]) {
  const text = { role: "tester", want: "check a command", benefit: "I can trust it" };
  return {
    interactions,
    stories: [
      { id: "tested", ...text, steps },
      { id: "other", ...text, steps: [{ actions: commands, result: "Nothing", changes: ["unused"] }] },
    ],
  };
}

const commandIds = policy.map(({ id }) => id);

Deno.test("stories record the command that ran, for split redirects and local actions", () => {
  const config = manifest();
  config.ui.contributions.actions.push(
    { id: "sheet.right", title: "Split Editor Right", placements: [{ surface: "menubar.view" }] },
    { id: "sheet.down", title: "Split Editor Down", placements: [{ surface: "menubar.view" }] },
  );
  const align = "local.layout.align.EditorWidth";
  const controller: WorkbenchController = createWorkbenchController({
    ...config, layout: { ...config.layout, splitEditorActions: { right: "sheet.right", down: "sheet.down" } },
  }, {
    commands: { "sheet.down": () => controller.store.setContextKey("split", "down") },
    stories: storyDocument([...commandIds, "sheet.right"], [
      { actions: ["sheet.down"], triggers: ["click"], result: "The sheet splits", expect: "split == 'down'" },
      { actions: [align], result: "The panel follows the editor", expect: "panelAlignment == 'editor'" },
    ], [{ id: align, title: "Align Panel" }]),
  });
  const { dispatch, stories } = controller;
  assert(stories);
  stories.follow("tested");
  assert(dispatch("workbench.action.splitEditorDown", "click"));
  assert(dispatch("dock.tools"));
  assert(dispatch(align, {}, "menu"));
  assertEquals(stories.records().map(({ action, trigger, match }) => [action, trigger, match]), [
    ["sheet.down", "click", { story: "tested", step: 0, state: "met" }],
    ["dock.tools", "program", undefined],
    [align, "menu", { story: "tested", step: 1, state: "met" }],
  ]);
  assertEquals(stories.progress()[0], { story: "tested", state: "completed", steps: ["met", "met"] });
});

Deno.test("story results include post-dispatch listeners and later context or layout changes", () => {
  const { store, dispatch, stories } = createWorkbenchController(manifest(), {
    stories: storyDocument(commandIds, [
      { actions: ["bar.top"], result: "The listener applies it", expect: "applied" },
      { actions: ["bar.side"], result: "The reply arrives", expect: "reply == 1" },
      { actions: ["bar.bottom"], result: "Zen starts", expect: "inZenMode" },
      { actions: ["zen.exit"], result: "The panel opens", expect: "activePanel == 'tools' && viewContainer.tools.location == 'Panel'" },
    ]),
  });
  assert(stories);
  stories.follow("tested");
  const states = () => stories.progress()[0].steps;
  store.onActionInvoke((id) => {
    if (id === "bar.top") store.setContextKey("applied", true);
  });
  assert(dispatch("bar.top", "click"));
  assertEquals(states(), ["met", "idle", "idle", "idle"]);
  assert(dispatch("bar.side", "click"));
  assertEquals(states(), ["met", "pending", "idle", "idle"]);
  let notified = 0;
  const stop = stories.subscribe(() => notified++);
  store.setRemoteContextKeys({ reply: 0 });
  assertEquals(notified, 0);
  store.setRemoteContextKeys({ reply: 1 });
  assertEquals(notified, 1);
  stop();
  assertEquals(states(), ["met", "met", "idle", "idle"]);
  assert(dispatch("bar.bottom", "click"));
  store.setZenMode(true);
  assertEquals(states(), ["met", "met", "met", "idle"]);
  assert(dispatch("zen.exit", "click"));
  assertEquals(states(), ["met", "met", "met", "pending"]);
  assert(store.dockContainer("tools", "Panel"));
  assertEquals(stories.progress()[0].state, "completed");
});

Deno.test("a performed interaction returns its value and reports the actions it runs as nested", () => {
  const { dispatch, stories } = createWorkbenchController(manifest(), {
    stories: storyDocument(commandIds, [{ actions: ["row.pick"], result: "The bar moves", expect: "activityBarPosition == 'top'" }],
      [{ id: "row.pick", title: "Pick a row" }]),
  });
  assert(stories);
  stories.follow("tested");
  assertEquals(stories.perform("row.pick", "gesture", () => dispatch("bar.top", "click") && "picked"), "picked");
  assertEquals(stories.records(), [
    { sequence: 1, parent: 0, action: "row.pick", trigger: "gesture", match: { story: "tested", step: 0, state: "met" } },
    { sequence: 2, parent: 1, action: "bar.top", trigger: "program" },
  ]);
});

Deno.test("registration rejects malformed or incomplete stories with every problem, and needs none", () => {
  assertEquals(createWorkbenchController(manifest()).stories, undefined);
  const steps = [{ actions: ["missing"], result: "Nothing", expect: "x" }];
  const incomplete = assertThrows(() => createWorkbenchController(manifest(), {
    stories: storyDocument(commandIds.slice(2), steps),
  }), Error);
  assertEquals(incomplete.message.split("\n").sort(), [
    "command dock.tools: no story on web",
    "command return.tools: no story on web",
    'story tested step 1: unknown action "missing" on web',
  ]);
  assertThrows(() => createWorkbenchController(manifest(), { stories: null }), Error, "document: must be an object");
});

function settingsManifest(settingsAction: string, shortcuts: Record<string, string> = {}) {
  const config = manifest();
  const actions = [
    ...config.ui.contributions.actions, { id: "settings.open", title: "Settings", placements: [{ surface: "palette" }] },
  ].map((action) => ({ ...action, shortcut: shortcuts[action.id] }));
  return {
    ...config, layout: { ...config.layout, settingsAction },
    ui: { ...config.ui, contributions: { ...config.ui.contributions, actions } },
  };
}

Deno.test("the settings command works without a mounted panel, and is off behind a session dialog", () => {
  const { store, dispatch } = createWorkbenchController(settingsManifest("settings.open"));
  const invoked: string[] = [];
  store.onActionInvoke((id) => invoked.push(id));
  assert(dispatch("settings.open"));
  store.setDialog({
    id: "confirm", kind: "confirm", title: "Confirm", message: "Sure?", promptValue: "", placeholder: "",
    filters: "", defaultPath: "", fileMode: "openFile", actions: [], revision: 1, open: true,
  });
  assertFalse(dispatch("settings.open"));
  store.setDialog(null);
  assert(dispatch("settings.open"));
  assertEquals(invoked, ["settings.open", "settings.open"]);
});

Deno.test("the settings command takes Ctrl+, only when neither it nor another command chose a shortcut", () => {
  const shortcut = (shortcuts?: Record<string, string>) =>
    createWorkbenchController(settingsManifest("settings.open", shortcuts)).store
      .describeAction("settings.open")!.definition.shortcut;
  assertEquals(shortcut(), "Ctrl+,");
  assertEquals(shortcut({ "settings.open": "Ctrl+Alt+S" }), "Ctrl+Alt+S");
  assertEquals(shortcut({ "bar.top": "ctrl+," }), undefined);
});

Deno.test("registration rejects a settings command that is unknown or already has a behavior", () => {
  for (const id of ["missing", "bar.top"]) {
    assertThrows(() => createWorkbenchController(settingsManifest(id)), Error, "Unknown or repeated settings action " + id);
  }
  assertThrows(
    () => createWorkbenchController(settingsManifest("settings.open"), { commands: { "settings.open": () => {} } }),
    Error, "settings.open",
  );
  const config = settingsManifest("settings.open");
  Object.assign(config.layout, { workspaceSettings: "false" });
  assertThrows(() => createWorkbenchController(config), Error, "Invalid workspaceSettings");
});

Deno.test("activityActions needs a known container and contributed command", () => {
  for (const [activityActions, message] of [
    [[], "activityActions must be an object"],
    [{ tools: "" }, "Invalid activityActions entry: tools"],
    [{ missing: "bar.top" }, "Unknown activityActions container: missing"],
    [{ tools: "missing" }, "Unknown activityActions action: missing"],
  ] as const) {
    const config = manifest();
    Object.assign(config.layout, { activityActions });
    assertThrows(() => createWorkbenchController(config), Error, message);
  }
});

Deno.test("manifest rejects unknown keys, wrapped/unknown icons, and editor views in containers", () => {
  const unknownUi = manifest();
  Object.assign(unknownUi.ui, { bogusKey: 1 });
  assertThrows(() => createWorkbenchController(unknownUi), Error, "bogusKey");

  const unknownLayout = manifest();
  Object.assign(unknownLayout.layout, { primarySideBarFraction: 0.2 });
  assertThrows(() => createWorkbenchController(unknownLayout), Error, "Unknown layout key: primarySideBarFraction");

  const wrappedIcon = manifest();
  wrappedIcon.ui.contributions.containers[0].activityIcon = "$(folder)";
  assertThrows(() => createWorkbenchController(wrappedIcon), Error, "bare Material Symbol name");

  const missingIcon = manifest();
  missingIcon.ui.contributions.containers[0].activityIcon = "definitely_not_an_icon";
  assertThrows(() => createWorkbenchController(missingIcon), Error, "Unknown Material Symbol icon");

  const editorInContainer = manifest();
  editorInContainer.ui.contributions.containers[0].views.push("sheet");
  assertThrows(() => createWorkbenchController(editorInContainer), Error, "must not belong to a container");
});
