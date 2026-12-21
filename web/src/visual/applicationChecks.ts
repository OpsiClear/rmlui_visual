import { strict as assert } from "node:assert";
import type { Window as TestWindow } from "npm:happy-dom@20.8.9";
import { mountWorkbench, type WorkbenchSlots } from "./application.tsx";
import { mountCollection } from "./collection.tsx";
import type { WorkbenchManifest } from "./controller.ts";

const application: WorkbenchManifest = {
  ui: {
    schemaVersion: 1,
    workbench: {
      titleBar: { title: "Find a file", menus: [{ id: "view", title: "View", surface: "menubar.view" }] },
    },
    contributions: {
      containers: [
        {
          id: "project", title: "Project", defaultArea: "PrimarySideBar", views: ["files"],
          activityIcon: "folder", activityGroup: "navigation",
        },
        {
          id: "details", title: "Details", defaultArea: "SecondarySideBar", views: ["info"],
          activityIcon: "tune", activityGroup: "inspection",
        },
      ],
      views: [
        { id: "files", defaultArea: "PrimarySideBar", fixedContainer: true },
        { id: "info", defaultArea: "SecondarySideBar", fixedContainer: true },
        { id: "edit", title: "Document", defaultArea: "Editor", fixedContainer: true },
      ],
      actions: [
        { id: "files.panel", title: "Move files to Panel", placements: [{ surface: "menubar.view" }] },
        { id: "files.home", title: "Move files to Primary Side Bar" },
        { id: "toggle.files", title: "Toggle files", shortcut: "Ctrl+B" },
        { id: "toggle.panel", title: "Toggle Panel", shortcut: "Ctrl+J" },
        { id: "bar.bottom", title: "Bottom" },
        { id: "zen.enter", title: "Enter Zen", shortcut: "Ctrl+Alt+Z" },
        { id: "zen.leave", title: "Leave Zen", shortcut: "Ctrl+Alt+Z" },
        {
          id: "appearance", title: "$(palette) Change colors", shortcut: "Ctrl+Alt+T",
          placements: [{ surface: "toolbar" }], toolbar: { role: "toggle" },
        },
        { id: "find", title: "Find", shortcut: "Ctrl+P" },
        { id: "back", title: "Back", shortcut: "Alt+Left" },
        { id: "forward", title: "Forward", shortcut: "Alt+Right" },
        { id: "clear", title: "Clear Selection", shortcut: "Escape", when: "!inZenMode" },
        { id: "preview", title: "Preview", shortcut: "G", placements: [{ surface: "toolbar" }] },
      ],
      statusBar: [{ id: "run", text: "Preview file", alignment: "right", command: "preview" }],
    },
    views: { files: { kind: "collection" }, info: { kind: "propertyPanel" }, edit: { kind: "custom" } },
  },
  policy: [
    { id: "files.panel", operation: "dock", container: "project", area: "Panel" },
    { id: "files.home", operation: "dock", container: "project", area: "PrimarySideBar" },
    { id: "toggle.files", operation: "toggle", area: "PrimarySideBar" },
    { id: "toggle.panel", operation: "toggle", area: "Panel" },
    { id: "bar.bottom", operation: "activity", position: "Bottom" },
    { id: "zen.enter", operation: "enterZen" },
    { id: "zen.leave", operation: "exitZen" },
  ],
  layout: {
    layoutControls: ["toggle.panel", "toggle.files"], horizontalActivityBar: "InlineHeader",
    themeAction: "appearance", quickOpenAction: "find", panelCollapsed: true,
  },
};

function mount(
  width = 1360, manifest = application,
  options: Pick<WorkbenchSlots, "layoutControlPresentation" | "hiddenActivityBarFallback"> &
    { files?: HTMLElement; extraViews?: WorkbenchSlots["views"] } = {},
) {
  const { files = document.createElement("button"), extraViews, ...presentation } = options;
  const root = document.createElement("div");
  Object.defineProperty(root, "clientWidth", { value: width });
  document.body.append(root);
  const info = document.createElement("input");
  const edit = document.createElement("textarea");
  const status = document.createElement("span");
  const breadcrumbs = document.createElement("nav");
  files.textContent = "Selected file";
  root.append(files, info, edit, status, breadcrumbs);
  const commands: string[] = [];
  const modes: string[] = [];
  const app = mountWorkbench(manifest, {
    root, views: { files, info, edit, ...extraViews }, status, breadcrumbs, textRendering: "browser", ...presentation,
    commands: {
      preview: () => commands.push("preview"), find: () => commands.push("find"),
      back: () => commands.push("back"), forward: () => commands.push("forward"),
      clear: () => commands.push("clear"),
    },
    onThemeChange: (mode) => modes.push(mode),
  });
  function button(selector: string) {
    const element = root.querySelector<HTMLButtonElement>(selector);
    assert.ok(element, `Expected ${selector}`);
    return element;
  }
  async function cleanup() {
    app.dispose();
    root.remove();
    await (window as unknown as TestWindow).happyDOM.waitUntilComplete();
  }
  return { root, app, files, info, edit, status, breadcrumbs, commands, modes, button, cleanup };
}

function press(key: string, options: KeyboardEventInit = {}) {
  const event = new KeyboardEvent("keydown", { key, bubbles: true, cancelable: true, ...options });
  document.activeElement!.dispatchEvent(event);
  return event.defaultPrevented;
}

Deno.test("mounted workbench moves live content through a menu, inline activity and Zen", async () => {
  const { root, app, files, info, edit, status, breadcrumbs, button, cleanup } = mount();
  try {
    assert.ok(files.closest(".app-left-panel-area"));
    assert.ok(info.closest(".app-right-panel-area"));
    assert.ok(edit.closest(".app-canvas-area"));
    edit.value = "unsaved content";
    app.setViewTitle("edit", "Draft");
    assert.match(root.querySelector(".workbench-editor-tab-label")!.textContent!, /Draft/);
    const controls = root.querySelectorAll('[aria-label="Layout"] button');
    assert.deepEqual([...controls].map((element) => element.getAttribute("aria-label")), [
      "Toggle Panel", "Toggle Primary Side Bar",
    ]);
    button('[aria-label="Toggle Primary Side Bar"]').click();
    assert.ok(!files.isConnected);
    assert.ok(press("b", { ctrlKey: true }));
    app.setBadge("project", "9", true);
    assert.ok(app.controller.dispatch("bar.bottom"));
    assert.equal(root.querySelector(".workbench-sidebar-header .workbench-activity-badge.alert")?.textContent, "9");
    button(".workbench-menubar-titles button").click();
    const move = [...document.querySelectorAll<HTMLButtonElement>('[role="menu"] button')]
      .find((item) => item.textContent?.includes("Move files to Panel"));
    assert.ok(move && !move.disabled);
    move.click();
    assert.ok(files.closest(".app-workbench-panel-area"));
    assert.ok(press("z", { ctrlKey: true, altKey: true }));
    assert.ok(!files.isConnected || files.closest("[hidden]"));
    for (const node of [status, edit, breadcrumbs, button(".workbench-command-palette")]) {
      assert.ok(node.isConnected && !node.closest("[hidden]"));
    }
    assert.ok(press("z", { ctrlKey: true, altKey: true }));
    assert.ok(files.closest(".app-workbench-panel-area"));
    assert.ok(app.controller.dispatch("files.home"));
    assert.ok(files.closest(".app-left-panel-area"));
    assert.equal(edit.value, "unsaved content");
    app.setBadge("project");
    assert.equal(root.querySelector(".workbench-activity-badge"), null);
  } finally {
    await cleanup();
  }
});

Deno.test("a fixed editor without a strip remains named and focusable, and restores tabs for state and splits", async () => {
  const { root, app, edit, breadcrumbs, cleanup } = mount(1360, {
    ...application,
    layout: { ...application.layout, hideSingleEditorTab: true, compoundEditorHeader: true, breadcrumbHeight: 64 },
  }, { extraViews: { review: document.createElement("textarea") } });
  const { store } = app.controller;
  const tabs = () => root.querySelectorAll<HTMLButtonElement>(".workbench-editor-tab-label");
  try {
    const body = edit.closest<HTMLElement>(".workbench-editor-body")!;
    assert.equal(root.querySelector(".workbench-editor-tabs"), null);
    assert.equal(body.getAttribute("role"), "region");
    assert.equal(body.getAttribute("aria-labelledby"), null);
    assert.equal(body.tabIndex, 0);
    app.setViewTitle("edit", "Draft");
    assert.equal(body.getAttribute("aria-label"), "Draft");
    assert.ok(app.reveal("edit", { focus: true }));
    assert.equal(document.activeElement, edit);
    assert.equal(breadcrumbs.parentElement!.style.height, "64px");
    assert.ok(body.contains(breadcrumbs));
    edit.value = "keep this draft";
    const group = store.activeEditorGroup();
    store.updateEditorTab(group.id, { ...group.tabs[0], dirty: true });
    assert.equal(tabs()[0].getAttribute("aria-description"), "Modified");
    assert.equal(body.getAttribute("aria-labelledby"), tabs()[0].id);
    tabs()[0].focus();
    store.updateEditorTab(group.id, { ...group.tabs[0], dirty: false });
    assert.equal(tabs().length, 0);
    assert.equal(document.activeElement, body);
    store.openEditorTab({ id: "review", title: "Review", kind: "custom" });
    assert.deepEqual([...tabs()].map((tab) => tab.getAttribute("aria-label")), ["Draft", "Review"]);
    store.splitEditorGroup("horizontal", group.id, "review");
    assert.equal(root.querySelectorAll(".workbench-editor-group [role=tablist]").length, 2);
    store.closeEditorTab(store.activeEditorGroupId(), "review", "unregister");
    assert.equal(root.querySelector(".workbench-editor-tabs"), null);
    assert.ok(edit.isConnected && edit.value === "keep this draft");
  } finally {
    await cleanup();
  }
});

Deno.test("activity groups divide the side rail without interrupting activation or inline navigation", async () => {
  const { app, root, files, info, button, cleanup } = mount();
  const { store } = app.controller;
  const order = () => [...root.querySelectorAll<HTMLElement>(".workbench-activity-views button, .workbench-activity-separator")]
    .map((node) => node.dataset.containerId ?? "|");
  try {
    assert.deepEqual(order(), ["project"]);
    assert.ok(store.dockContainer("details", "PrimarySideBar"));
    assert.deepEqual(order(), ["project", "|", "details"]);
    const line = root.querySelector<HTMLElement>(".workbench-activity-views > .workbench-activity-separator")!;
    assert.equal(line.getAttribute("aria-hidden"), "true");
    assert.equal(line.tabIndex, -1);
    const project = button('.workbench-activity-views [aria-label="Project"]');
    const details = button('.workbench-activity-views [aria-label="Details"]');
    project.click();
    assert.ok(files.isConnected && !info.isConnected);
    assert.ok(press("ArrowDown"));
    app.setBadge("details", "3");
    assert.equal(details.querySelector(".workbench-activity-badge")?.textContent, "3");
    assert.ok(line.isConnected && document.activeElement === details);
    assert.equal(project.getAttribute("aria-current"), "true");
    details.click();
    assert.ok(!files.isConnected && info.isConnected);
    assert.equal(details.getAttribute("aria-current"), "true");

    store.setSideBarPosition("Right");
    store.preferences.set("compactRail", true);
    assert.deepEqual(order(), ["project", "|", "details"]);
    for (const position of ["Top", "Bottom"] as const) {
      store.setActivityBarPosition(position);
      assert.deepEqual(order(), ["project", "details"]);
      assert.equal(button('.workbench-sidebar-header [data-container-id="details"]').getAttribute("aria-current"), "true");
    }
    store.setActivityBarPosition("Hidden");
    assert.equal(root.querySelector(".workbench-activity-bar"), null);
    store.setActivityBarPosition("Side");
    assert.deepEqual(order(), ["project", "|", "details"]);
    assert.ok(store.closeContainer("project"));
    assert.deepEqual(order(), ["details"]);
  } finally {
    await cleanup();
  }
});

Deno.test("a hidden activity bar can switch primary containers from a single named heading", async () => {
  const { app, root, files, info, button, cleanup } = mount(1360, application, { hiddenActivityBarFallback: "title" });
  const { store } = app.controller;
  const heading = () => root.querySelector(".app-left-panel-area [role=heading]");
  try {
    store.setActivityBarPosition("Hidden");
    assert.ok(store.dockContainer("details", "PrimarySideBar"));
    assert.equal(heading()?.textContent, "Details");
    assert.equal(root.querySelector(".app-left-panel-area [role=tablist]"), null);
    assert.ok(info.isConnected);
    button('[aria-label="Primary Side Bar Layout"]').click();
    await Promise.resolve();
    document.querySelector<HTMLButtonElement>('[role="menuitemradio"][aria-label="Project"]')!.click();
    assert.equal(heading()?.textContent, "Project");
    assert.ok(files.isConnected && !info.isConnected);
    store.setActivityBarPosition("Side");
    assert.ok(root.querySelector('.workbench-activity-item[data-container-id="details"]'));
  } finally {
    await cleanup();
  }
});

Deno.test("Layout menu follows the visible container, command state and keyboard focus", async () => {
  const { root, app, files, info, commands, button, cleanup } = mount(1360, application, { layoutControlPresentation: "menu" });
  const menu = () => document.querySelector('[role="menu"][aria-label="Layout"]');
  const entry = (id: string) => menu()?.querySelector<HTMLButtonElement>(`[data-menu-id="${id}"]`);
  try {
    const trigger = button('button[aria-label="Layout"]');
    assert.equal(root.querySelector(".workbench-dock-toggle"), null);
    trigger.focus();
    assert.ok(press("ArrowDown"));
    await Promise.resolve();
    assert.equal(trigger.getAttribute("aria-expanded"), "true");
    assert.ok(entry("toggle.panel")?.disabled);
    const project = entry("toggle.files");
    assert.ok(project && document.activeElement === project);
    assert.equal(project.getAttribute("aria-label"), "Project");
    assert.equal(project.getAttribute("role"), "menuitemcheckbox");
    assert.equal(project.getAttribute("aria-checked"), "true");
    assert.equal(project.getAttribute("aria-keyshortcuts"), "Control+B");
    assert.ok(press("g"));
    assert.deepEqual(commands, []);
    assert.ok(press("Enter"));
    assert.ok(!files.isConnected && !menu() && document.activeElement === trigger);
    trigger.click();
    await Promise.resolve();
    assert.equal(entry("toggle.files")?.getAttribute("aria-checked"), "false");
    assert.equal(entry("toggle.files")?.getAttribute("aria-label"), "Project");
    assert.ok(press("Escape"));
    assert.ok(!menu() && document.activeElement === trigger);
    assert.ok(press("b", { ctrlKey: true }));
    assert.ok(app.controller.dispatch("files.panel"));
    trigger.click();
    await Promise.resolve();
    assert.equal(entry("toggle.panel")?.getAttribute("aria-label"), "Project");
    assert.ok(entry("toggle.files")?.disabled);
    assert.equal(entry("toggle.files")?.getAttribute("aria-label"), "Primary Side Bar");
    assert.ok(press("Escape"));
    assert.ok(app.controller.store.dockContainer("details", "Panel"));
    assert.ok(app.controller.dispatch("toggle.panel"));
    trigger.click();
    await Promise.resolve();
    const panel = entry("toggle.panel");
    assert.ok(panel && panel.getAttribute("aria-checked") === "false");
    assert.equal(panel.getAttribute("aria-label"), "Details");
    panel.click();
    assert.ok(info.closest(".app-workbench-panel-area"));
    trigger.click();
    await Promise.resolve();
    assert.ok(press("End") && press("Enter"));
    await Promise.resolve();
    assert.equal(menu(), null);
    assert.ok(document.querySelector('[role="dialog"] [aria-label="Primary Side Bar Menu Item"]'));
    press("Escape");
    await Promise.resolve();
  } finally {
    await cleanup();
  }
});

Deno.test("Layout menu opens a compact drawer and dismisses before exiting Zen", async () => {
  const { app, files, button, commands, cleanup } = mount(280, application, {
    layoutControlPresentation: "menu", files: document.createElement("div"),
  });
  const tree = mountCollection(files, {
    snapshot: { id: "files", label: "Files", state: "Ready", tree: true, rows: [{ id: "file", title: "File", depth: 0 }] },
  });
  const primary = () => document.querySelector<HTMLButtonElement>('[role="menu"] [data-menu-id="toggle.files"]')!;
  try {
    const trigger = button('button[aria-label="Layout"]');
    trigger.click();
    await Promise.resolve();
    assert.equal(primary().getAttribute("aria-checked"), "false");
    assert.equal(primary().getAttribute("aria-label"), "Project");
    primary().click();
    assert.ok(files.closest(".app-side-drawer"));
    assert.ok(press("Escape") && document.activeElement === trigger);
    trigger.click();
    await Promise.resolve();
    primary().click();
    const row = files.querySelector<HTMLElement>('[role="treeitem"]')!;
    row.focus();
    assert.ok(document.activeElement === row);
    assert.ok(press("Escape") && document.activeElement === trigger);
    assert.ok(!files.closest(".app-side-drawer") && !commands.includes("clear"));
    assert.ok(press("z", { ctrlKey: true, altKey: true }));
    trigger.click();
    await Promise.resolve();
    assert.ok(primary().disabled);
    assert.ok(press("Escape"));
    assert.ok(app.controller.store.zenMode() && document.activeElement === trigger);
    assert.equal(trigger.getAttribute("aria-expanded"), "false");
  } finally {
    tree.dispose();
    await cleanup();
  }
});

Deno.test("contributed shortcuts follow button focus, defer to typing and share runtime command state", async () => {
  const { app, commands, modes, files, edit, button, cleanup } = mount();
  try {
    files.focus();
    assert.ok(press("g"));
    assert.ok(press("p", { ctrlKey: true }));
    button(".workbench-quick-open").click();
    assert.ok(app.reveal("edit", { focus: true }));
    assert.equal(document.activeElement, edit);
    assert.ok(!press("g"));
    assert.ok(!press("Escape"));
    assert.deepEqual(commands, ["preview", "find", "find"]);
    app.setCommandStates({ preview: { enabled: false, disabledReason: "No selection" } });
    assert.ok(button('[data-chrome-tool="preview"]').disabled);
    assert.ok(button("button.workbench-status-item").disabled);
    files.focus();
    assert.ok(!press("g"));
    app.setCommandStates({});
    button("button.workbench-status-item").click();
    assert.deepEqual(commands, ["preview", "find", "find", "preview"]);
    const initial = modes.at(-1);
    const theme = button('[data-chrome-tool="appearance"]');
    theme.click();
    assert.equal(modes.at(-1), initial === "light" ? "dark" : "light");
    assert.equal(theme.getAttribute("aria-pressed"), String(modes.at(-1) === "light"));
    button(".workbench-command-palette").click();
    assert.ok(document.querySelector(".workbench-quick-pick-row"));
    assert.ok(press("Escape"));
    assert.equal(document.querySelector(".workbench-quick-pick-row"), null);
    assert.ok(!commands.includes("clear"));
  } finally {
    await cleanup();
  }
});

for (const options of [{}, { rowActivation: true }]) {
  const enter = options.rowActivation ? "activate" : "select";
  Deno.test(`focused collection tree routes history and uses Enter to ${enter}`, async () => {
    const { files, commands, cleanup } = mount(1360, application, { files: document.createElement("div") });
    const tree = mountCollection(files, {
      ...options, autoTree: true,
      snapshot: {
        id: "files", label: "Files", state: "Ready", tree: true,
        rows: [
          { id: "folder", title: "Folder", depth: 0 },
          { id: "file", title: "File", parent: "folder", depth: 1 },
        ],
      },
      onInteract: ({ action, row }) => commands.push(`${action}:${row.id}`),
    });
    const row = (level: number) => files.querySelector<HTMLElement>(`[role="treeitem"][aria-level="${level}"]`);
    try {
      row(1)!.focus();
      assert.ok(press("ArrowLeft", { altKey: true }));
      assert.ok(row(2));
      assert.ok(press("ArrowLeft"));
      assert.equal(row(2), null);
      assert.equal(document.activeElement, row(1));
      assert.equal(row(1)!.getAttribute("aria-expanded"), "false");
      assert.ok(press("ArrowRight", { altKey: true }));
      assert.equal(row(2), null);
      assert.ok(press("ArrowRight"));
      assert.equal(document.activeElement, row(1));
      assert.equal(row(1)!.getAttribute("aria-expanded"), "true");
      assert.ok(press("ArrowRight"));
      assert.equal(document.activeElement, row(2));
      assert.ok(press("Enter"));
      assert.ok(press(" "));
      assert.deepEqual(commands, [
        "back", "toggle:folder", "forward", "toggle:folder", `${enter}:file`, "select:file",
      ]);
    } finally {
      tree.dispose();
      await cleanup();
    }
  });
}

Deno.test("collection refresh retains keyboard navigation without taking focus from the editor", async () => {
  const { files, edit, commands, cleanup } = mount(1360, application, { files: document.createElement("div") });
  const folder = { id: "folder", title: "Folder", depth: 0 };
  const file = { id: "file", title: "File", parent: "folder", depth: 1 };
  const snapshot = {
    id: "files", label: "Files", state: "Ready" as const, tree: true, rows: [folder, file],
  };
  const tree = mountCollection(files, {
    autoTree: true, snapshot,
    onInteract: ({ action, row }) => commands.push(`${action}:${row.title}`),
  });
  const current = () => files.querySelector<HTMLElement>('[role="treeitem"][tabindex="0"]')!;
  try {
    current().focus();
    assert.ok(press("ArrowRight"));
    const renamed = { ...file, title: "Renamed" };
    tree.update({ ...snapshot, rows: [folder, { ...file, id: "new" }, renamed] });
    assert.equal(document.activeElement, current());
    assert.equal(current().textContent, "Renamed");
    assert.ok(press("Enter"));
    assert.deepEqual(commands, ["select:Renamed"]);
    assert.ok(press("ArrowUp"));
    assert.equal(current().textContent, "File");
    assert.ok(!press("g"));
    assert.ok(press("Escape"));
    assert.deepEqual(commands, ["select:Renamed", "clear"]);
    tree.update(snapshot);
    assert.equal(document.activeElement, current());
    assert.equal(current().getAttribute("aria-level"), "1");
    assert.ok(press("ArrowRight"));
    assert.equal(document.activeElement, current());
    assert.equal(current().textContent, "File");
    tree.update({ ...snapshot, rows: [{ ...folder, expanded: false }, file] });
    assert.ok(press("ArrowRight"));
    assert.ok(press("ArrowRight"));
    tree.update({ ...snapshot, rows: [folder, { ...file, parent: undefined, depth: 0 }] });
    assert.equal(document.activeElement, current());
    assert.equal(current().textContent, "File");
    tree.update(snapshot);
    files.hidden = true;
    tree.toggle("folder");
    assert.ok(!files.contains(document.activeElement));
    files.hidden = false;
    edit.focus();
    tree.toggle("folder");
    tree.update({ ...snapshot, rows: [folder] });
    assert.equal(document.activeElement, edit);
  } finally {
    tree.dispose();
    await cleanup();
  }
});

Deno.test("rail theme toggle shares the manifest command, shortcut and checked state without selecting a view", async () => {
  const { root, app, modes, button, cleanup } = mount();
  try {
    const utility = ".workbench-activity-utilities button";
    const toggle = button(utility);
    const toolbar = button('[data-chrome-tool="appearance"]');
    const destination = button('.workbench-activity-views [aria-current="true"]');
    assert.equal(toggle.getAttribute("aria-label"), "Change colors");
    assert.equal(toggle.getAttribute("aria-keyshortcuts"), "Control+Alt+T");
    assert.equal(toggle.getAttribute("aria-haspopup"), null);
    const palette = toggle.querySelector<HTMLElement>('[data-symbol="palette"]');
    const initial = modes.at(-1);
    assert.equal(toggle.getAttribute("aria-pressed"), String(initial === "light"));
    destination.focus();
    toggle.dispatchEvent(new MouseEvent("click", { bubbles: true, detail: 1 }));
    await Promise.resolve();
    assert.ok(palette?.style.getPropertyValue("--wb-symbol-mask"), "the palette has a mask without a canvas surface");
    assert.equal(toggle.dataset.workbenchFocus, "pointer");
    assert.equal(modes.at(-1), initial === "light" ? "dark" : "light");
    assert.equal(toggle.getAttribute("aria-pressed"), String(modes.at(-1) === "light"));
    assert.equal(toolbar.getAttribute("aria-pressed"), toggle.getAttribute("aria-pressed"));
    assert.ok(document.activeElement === toggle && destination.getAttribute("aria-current") === "true");
    assert.ok(press("t", { ctrlKey: true, altKey: true }));
    assert.equal(modes.at(-1), initial);
    assert.equal(toggle.getAttribute("aria-pressed"), String(initial === "light"));
    app.setCommandStates({ appearance: { enabled: false, disabledReason: "Theme locked" } });
    assert.ok(toggle.disabled && toolbar.disabled);
    assert.equal(toggle.getAttribute("aria-description"), "Theme locked");
    toggle.click();
    assert.equal(modes.at(-1), initial);
    app.setCommandStates({ appearance: { visible: false } });
    assert.equal(root.querySelector(utility), null);
    app.setCommandStates({});
    assert.equal(button(utility).getAttribute("aria-pressed"), String(initial === "light"));
  } finally {
    await cleanup();
  }
});

Deno.test("without a theme utility the rail opens Settings as a dialog", async () => {
  const { button, cleanup } = mount(1360, { ...application, layout: { ...application.layout, themeAction: undefined } });
  try {
    const settings = button('.workbench-activity-utilities button[aria-label="Settings"]');
    assert.equal(settings.getAttribute("aria-haspopup"), "dialog");
    assert.ok(settings.querySelector('[data-symbol="settings"]'));
    assert.equal(settings.getAttribute("aria-pressed"), null);
    settings.focus();
    settings.click();
    await Promise.resolve();
    assert.ok(document.querySelector('[role="dialog"] [aria-label="Settings scope"]'));
    press("Escape");
    await Promise.resolve();
    assert.equal(document.querySelector('[role="dialog"]'), null);
  } finally {
    await cleanup();
  }
});

Deno.test("automatic reveals respect the embedding width and cannot cover an active editor", async () => {
  const { app, info, edit, cleanup } = mount(280);
  try {
    edit.focus();
    assert.ok(!app.reveal("info", { allowDrawer: false }));
    assert.ok(!info.isConnected && document.activeElement === edit);
    assert.ok(app.reveal("info", { focus: true }));
    assert.ok(info.closest(".app-side-drawer"));
  } finally {
    await cleanup();
  }
});
