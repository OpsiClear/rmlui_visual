import { strict as assert } from "node:assert";
import type { Window as TestWindow } from "npm:happy-dom@20.8.9";
import { attachToolHelp, mountWorkbench, VSCODE_BUILTIN_THEMES, type WorkbenchSlots } from "./visual.ts";
import { mountCollection } from "./collection.tsx";
import type { WorkbenchManifest } from "./controller.ts";

const application = {
  ui: {
    schemaVersion: 1,
    workbench: {
      titleBar: {
        title: "Find a file",
        menus: [{ id: "view", title: "View", surface: "menubar.view" }],
      },
    },
    contributions: {
      containers: [
        {
          id: "project",
          title: "Project",
          defaultArea: "PrimarySideBar",
          views: ["files"],
          activityIcon: "folder",
          activityGroup: "navigation",
        },
        {
          id: "details",
          title: "Details",
          defaultArea: "SecondarySideBar",
          views: ["info"],
          activityIcon: "tune",
          activityGroup: "inspection",
        },
      ],
      views: [
        { id: "files", defaultArea: "PrimarySideBar", fixedContainer: true },
        { id: "info", defaultArea: "SecondarySideBar", fixedContainer: true },
        {
          id: "edit",
          title: "Document",
          defaultArea: "Editor",
          fixedContainer: true,
        },
      ],
      actions: [
        {
          id: "files.panel",
          title: "Move files to Panel",
          placements: [{ surface: "menubar.view" }],
        },
        { id: "files.home", title: "Move files to Primary Side Bar" },
        { id: "toggle.files", title: "Toggle files", shortcut: "Ctrl+B" },
        { id: "toggle.panel", title: "Toggle Panel", shortcut: "Ctrl+J" },
        { id: "bar.bottom", title: "Bottom" },
        { id: "zen.enter", title: "Enter Zen", shortcut: "Ctrl+Alt+Z" },
        { id: "zen.leave", title: "Leave Zen", shortcut: "Ctrl+Alt+Z" },
        {
          id: "appearance",
          title: "$(palette) Change colors",
          shortcut: "Ctrl+Alt+T",
          placements: [{ surface: "toolbar" }],
          toolbar: { role: "toggle" },
        },
        { id: "colors", title: "Color Theme…" },
        { id: "find", title: "Find", shortcut: "Ctrl+P" },
        { id: "back", title: "Back", shortcut: "Alt+Left" },
        { id: "forward", title: "Forward", shortcut: "Alt+Right" },
        {
          id: "clear",
          title: "Clear Selection",
          shortcut: "Escape",
          when: "!inZenMode",
        },
        {
          id: "preview",
          title: "Preview",
          shortcut: "G",
          placements: [{ surface: "toolbar" }],
        },
      ],
      statusBar: [{
        id: "run",
        text: "Preview file",
        alignment: "right",
        command: "preview",
      }],
    },
    views: {
      files: { kind: "collection" },
      info: { kind: "propertyPanel" },
      edit: { kind: "custom" },
    },
  },
  policy: [
    {
      id: "files.panel",
      operation: "dock",
      container: "project",
      area: "Panel",
    },
    {
      id: "files.home",
      operation: "dock",
      container: "project",
      area: "PrimarySideBar",
    },
    { id: "toggle.files", operation: "toggle", area: "PrimarySideBar" },
    { id: "toggle.panel", operation: "toggle", area: "Panel" },
    { id: "bar.bottom", operation: "activity", position: "Bottom" },
    { id: "zen.enter", operation: "enterZen" },
    { id: "zen.leave", operation: "exitZen" },
  ],
  layout: {
    layoutControls: ["toggle.panel", "toggle.files"],
    horizontalActivityBar: "InlineHeader",
    themeAction: "appearance",
    colorThemeAction: "colors",
    quickOpenAction: "find",
    panelCollapsed: true,
  },
} satisfies WorkbenchManifest;

function mount(
  width = 1360,
  manifest: WorkbenchManifest = application,
  options:
    & Pick<
      WorkbenchSlots,
      "layoutControlPresentation" | "hiddenActivityBarFallback" | "onShowingViews" | "breadcrumbsFor"
    >
    & { files?: HTMLElement; extraViews?: WorkbenchSlots["views"]; extraCommands?: WorkbenchSlots["commands"] } = {},
) {
  const {
    files = document.createElement("button"),
    extraViews,
    extraCommands,
    ...presentation
  } = options;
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
  const themeNames: string[] = [];
  const app = mountWorkbench(manifest, {
    root,
    views: { files, info, edit, ...extraViews },
    status,
    breadcrumbs,
    textRendering: "browser",
    ...presentation,
    commands: {
      preview: () => commands.push("preview"),
      find: () => commands.push("find"),
      back: () => commands.push("back"),
      forward: () => commands.push("forward"),
      clear: () => commands.push("clear"),
      ...extraCommands,
    },
    onThemeChange(mode, name) {
      modes.push(mode);
      themeNames.push(name);
    },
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
  return {
    root,
    app,
    files,
    info,
    edit,
    status,
    breadcrumbs,
    commands,
    modes,
    themeNames,
    button,
    cleanup,
  };
}

function press(key: string, options: KeyboardEventInit = {}) {
  const event = new KeyboardEvent("keydown", {
    key,
    bubbles: true,
    cancelable: true,
    ...options,
  });
  document.activeElement!.dispatchEvent(event);
  return event.defaultPrevented;
}

Deno.test("mounted workbench moves live content through a menu, inline activity and Zen", async () => {
  const { root, app, files, info, edit, status, breadcrumbs, button, cleanup } =
    mount();
  try {
    assert.ok(files.closest(".app-left-panel-area"));
    assert.ok(info.closest(".app-right-panel-area"));
    assert.ok(edit.closest(".app-canvas-area"));
    edit.value = "unsaved content";
    app.setViewTitle("edit", "Draft");
    assert.match(
      root.querySelector(".workbench-editor-tab-label")!.textContent!,
      /Draft/,
    );
    const controls = root.querySelectorAll('[aria-label="Layout"] button');
    assert.deepEqual(
      [...controls].map((element) => element.getAttribute("aria-label")),
      [
        "Toggle Panel",
        "Toggle Primary Side Bar",
      ],
    );
    button('[aria-label="Toggle Primary Side Bar"]').click();
    assert.ok(!files.isConnected);
    assert.ok(press("b", { ctrlKey: true }));
    app.setBadge("project", "9", true);
    assert.ok(app.controller.dispatch("bar.bottom"));
    assert.equal(
      root.querySelector(
        ".workbench-sidebar-header .workbench-activity-badge.alert",
      )?.textContent,
      "9",
    );
    button(".workbench-menubar-titles button").click();
    const move = [
      ...document.querySelectorAll<HTMLButtonElement>('[role="menu"] button'),
    ]
      .find((item) => item.textContent?.includes("Move files to Panel"));
    assert.ok(move && !move.disabled);
    move.click();
    assert.ok(files.closest(".app-workbench-panel-area"));
    assert.ok(press("z", { ctrlKey: true, altKey: true }));
    assert.ok(!files.isConnected || files.closest("[hidden]"));
    for (
      const node of [
        status,
        edit,
        breadcrumbs,
        button(".workbench-command-palette"),
      ]
    ) {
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
    layout: {
      ...application.layout,
      hideSingleEditorTab: true,
      compoundEditorHeader: true,
      breadcrumbHeight: 64,
    },
  }, { extraViews: { review: document.createElement("textarea") } });
  const { store } = app.controller;
  const tabs = () =>
    root.querySelectorAll<HTMLButtonElement>(".workbench-editor-tab-label");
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
    assert.deepEqual([...tabs()].map((tab) => tab.getAttribute("aria-label")), [
      "Draft",
      "Review",
    ]);
    store.splitEditorGroup("horizontal", group.id, "review");
    assert.equal(
      root.querySelectorAll(".workbench-editor-group [role=tablist]").length,
      2,
    );
    store.closeEditorTab(store.activeEditorGroupId(), "review", "unregister");
    assert.equal(root.querySelector(".workbench-editor-tabs"), null);
    assert.ok(edit.isConnected && edit.value === "keep this draft");
  } finally {
    await cleanup();
  }
});

const reviewApplication = {
  ...application,
  layout: { ...application.layout, hideSingleEditorTab: true },
  ui: {
    ...application.ui,
    contributions: {
      ...application.ui.contributions,
      views: [...application.ui.contributions.views, {
        id: "review", title: "Review", defaultArea: "Editor", openByDefault: false,
      }],
    },
    views: { ...application.ui.views, review: { kind: "custom" } },
  },
};

Deno.test("a secondary editor opens once, retains live slots and reports keyboard close and restore", async () => {
  const review = document.createElement("button");
  const visible: ReadonlySet<string>[] = [];
  const { app, root, edit, breadcrumbs, cleanup } = mount(1360, reviewApplication, {
    breadcrumbsFor: "edit",
    extraViews: { review },
    onShowingViews: (views) => visible.push(views),
  });
  try {
    assert.ok(!app.isEditorOpen("review") && !visible.at(-1)!.has("review"));
    assert.ok(!app.openEditor("files", { beside: "edit" }));
    assert.ok(!app.openEditor("review", { beside: "missing" }));
    edit.value = "live draft";
    assert.ok(app.openEditor("review", { beside: "edit", focus: true }));
    assert.equal(document.activeElement, review);
    assert.ok(visible.at(-1)!.has("edit") && visible.at(-1)!.has("review"));
    assert.ok(edit.closest(".workbench-editor-body")!.contains(breadcrumbs));
    assert.ok(!review.closest(".workbench-editor-body")!.contains(breadcrumbs));
    assert.ok(app.openEditor("review", { beside: "edit" }));
    assert.equal(root.querySelectorAll(".workbench-editor-group").length, 2);
    assert.ok(press("w", { ctrlKey: true }));
    assert.ok(!app.isEditorOpen("review") && !visible.at(-1)!.has("review"));
    assert.ok(visible.at(-1)!.has("edit") && !review.isConnected);
    assert.equal(root.querySelector(".workbench-editor-tabs"), null);
    edit.closest<HTMLElement>('.workbench-editor-body[role="region"]')!.focus();
    assert.ok(press("T", { ctrlKey: true, shiftKey: true }));
    assert.ok(app.isEditorOpen("review") && review.isConnected);
    assert.ok(visible.at(-1)!.has("review"));
    assert.ok(!app.closeEditor("edit"));
    assert.ok(app.closeEditor("review"));
    assert.equal(root.querySelector(".workbench-editor-tabs"), null);
    assert.ok(app.openEditor("review", { beside: "edit", direction: "down" }));
    const tree = app.controller.store.editorGroups();
    assert.ok(tree.kind === "split" && tree.orientation === "vertical");
    assert.equal(edit.value, "live draft");
  } finally {
    await cleanup();
  }
});

Deno.test("host split commands reuse live editors across shortcuts, group menus and repeated clicks", async () => {
  const { ui, layout } = reviewApplication;
  const review = document.createElement("button");
  const requests: string[] = [];
  function split(direction: "right" | "down") {
    requests.push(direction);
    assert.ok(app.openEditor("review", { beside: "edit", direction, focus: true }));
  }
  const { app, root, edit, button, cleanup } = mount(1360, {
    ...reviewApplication,
    layout: { ...layout, splitEditorActions: { right: "review.right", down: "review.down" } },
    ui: {
      ...ui,
      contributions: {
        ...ui.contributions,
        actions: [
          ...ui.contributions.actions,
          { id: "review.right", title: "Split Editor Right", shortcut: "Ctrl+\\", placements: [{ surface: "menubar.view" }] },
          { id: "review.down", title: "Split Editor Down", shortcut: "Ctrl+Shift+\\", placements: [{ surface: "menubar.view" }] },
        ],
      },
    },
  }, {
    extraViews: { review },
    extraCommands: { "review.right": () => split("right"), "review.down": () => split("down") },
  });
  const { store } = app.controller;
  try {
    edit.value = "draft";
    edit.closest<HTMLElement>(".workbench-editor-body")!.focus();
    assert.ok(press("\\", { ctrlKey: true }));
    const initial = store.editorGroups();
    assert.ok(initial.kind === "split" && initial.orientation === "horizontal");
    store.resizeEditorSplit(initial.id, 0.62);
    const liveReview = review.closest(".workbench-editor-body");
    button('[aria-label="More Editor Actions"]').click();
    const down = document.querySelector<HTMLButtonElement>('[role="menuitem"][aria-label="Split Editor Down"]');
    assert.ok(down);
    down.click();
    const stacked = store.editorGroups();
    assert.ok(stacked.kind === "split" && stacked.orientation === "vertical");
    assert.equal(stacked.ratio, 0.62);
    assert.equal(review.closest(".workbench-editor-body"), liveReview);
    const right = button('.workbench-editor-group.active [aria-label="Split Editor Right"]');
    right.click();
    right.click();
    assert.equal(root.querySelectorAll(".workbench-editor-group").length, 2);
    assert.equal(root.querySelector(".workbench-editor-start"), null);
    assert.ok(press("|", { ctrlKey: true, shiftKey: true }));
    assert.deepEqual(requests, ["right", "down", "right", "right", "down"]);
    assert.equal(root.querySelector('[aria-label="Resize Editor Groups"]')?.getAttribute("aria-orientation"), "horizontal");
    assert.equal(edit.value, "draft");
    assert.ok(press("w", { ctrlKey: true }));
    assert.ok(edit.isConnected && !review.isConnected && !root.querySelector(".workbench-editor-split"));
  } finally {
    await cleanup();
  }
});

Deno.test("compact rail and host icon controls share accessible hints without moving the control", async () => {
  const { ui } = application;
  const files = document.createElement("button");
  const { app, root, edit, button, commands, cleanup } = mount(1360, {
    ...application,
    ui: {
      ...ui,
      contributions: {
        ...ui.contributions,
        actions: [
          ...ui.contributions.actions,
          { id: "compact", title: "Use Compact Rail", toolbar: { role: "toggle" } },
          { id: "files", title: "Browse", shortcut: "Ctrl+2" },
        ],
      },
    },
    layout: {
      ...application.layout, activityBarLabels: true, compactRailAction: "compact",
      toolHelp: { project: "Browse the files in this workspace", appearance: "Switch light and dark" },
    },
  }, { files, extraCommands: { files: () => files.focus() } });
  const target = document.createElement("button");
  const parked = document.createElement("div");
  parked.hidden = true;
  parked.setAttribute("role", "dialog");
  root.append(parked, target);
  target.title = "Original";
  target.setAttribute("aria-describedby", "other");
  const detach = attachToolHelp(target, { label: "Pin", shortcut: "Ctrl+P", description: "Keep this result" });
  try {
    const rail = button('[data-container-id="project"]');
    assert.equal(rail.querySelector(".workbench-activity-label")?.textContent, "Project");
    assert.ok(app.controller.dispatch("compact"));
    assert.equal(rail.querySelector(".workbench-activity-label"), null);
    assert.equal(app.controller.store.describeAction("compact")?.status.checked, true);
    assert.equal(app.controller.store.describeAction("local.layout.compactRail"), undefined);
    assert.equal(rail.getAttribute("aria-label"), "Project");
    edit.focus();
    for (const [trigger, message] of [
      [rail, "Project (Ctrl+2)\nBrowse the files in this workspace"],
      [button('[data-chrome-tool="appearance"]'), "Change colors (Ctrl+Alt+T)\nSwitch light and dark"],
      [target, "Pin (Ctrl+P)\nKeep this result"],
    ] as const) {
      trigger.dispatchEvent(new MouseEvent("mouseover", { bubbles: true }));
      const hint = document.querySelector('[role="tooltip"]');
      assert.equal(hint?.textContent, message);
      assert.ok(trigger.getAttribute("aria-describedby")?.split(" ").includes(hint!.id));
      assert.ok(press("Escape"));
      assert.ok(!hint!.isConnected);
      assert.equal(document.activeElement, edit);
    }
    assert.deepEqual(commands, []);
    assert.equal(target.getAttribute("aria-describedby"), "other");
    assert.equal(target.getAttribute("aria-keyshortcuts"), "Control+P");
    rail.dispatchEvent(new MouseEvent("mouseover", { bubbles: true }));
    assert.ok(document.querySelector('[role="tooltip"]'));
    window.dispatchEvent(new Event("resize"));
    assert.equal(document.querySelector('[role="tooltip"]'), null);
    app.controller.store.preferences.set("compactRail", false);
    assert.equal(app.controller.store.describeAction("compact")?.status.checked, false);
    assert.equal(rail.querySelector(".workbench-activity-label")?.textContent, "Project");
  } finally {
    detach();
    await cleanup();
  }
  assert.equal(target.title, "Original");
  assert.equal(target.getAttribute("aria-keyshortcuts"), null);
});

Deno.test("activity groups divide the side rail without interrupting activation or inline navigation", async () => {
  const { app, root, files, info, button, cleanup } = mount();
  const { store } = app.controller;
  const order = () =>
    [...root.querySelectorAll<HTMLElement>(
      ".workbench-activity-views button, .workbench-activity-separator",
    )]
      .map((node) => node.dataset.containerId ?? "|");
  try {
    assert.deepEqual(order(), ["project"]);
    assert.equal(root.querySelector(".workbench-activity-label"), null);
    assert.ok(store.dockContainer("details", "PrimarySideBar"));
    assert.deepEqual(order(), ["project", "|", "details"]);
    const line = root.querySelector<HTMLElement>(
      ".workbench-activity-views > .workbench-activity-separator",
    )!;
    assert.equal(line.getAttribute("aria-hidden"), "true");
    assert.equal(line.tabIndex, -1);
    const project = button('.workbench-activity-views [aria-label="Project"]');
    const details = button('.workbench-activity-views [aria-label="Details"]');
    project.click();
    assert.ok(files.isConnected && !info.isConnected);
    assert.ok(press("ArrowDown"));
    app.setBadge("details", "3");
    assert.equal(
      details.querySelector(".workbench-activity-badge")?.textContent,
      "3",
    );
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
      assert.equal(
        button('.workbench-sidebar-header [data-container-id="details"]')
          .getAttribute("aria-current"),
        "true",
      );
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

Deno.test("side labels follow placement and keep roving focus, accessible names and badges separate", async () => {
  const { app, root, button, cleanup } = mount(1360, {
    ...application,
    layout: { ...application.layout, activityBarLabels: true },
  });
  const { store } = app.controller;
  const labels = () => [...root.querySelectorAll(".workbench-activity-label")].map((label) => label.textContent);
  try {
    assert.deepEqual(labels(), ["Project"]);
    assert.ok(store.dockContainer("details", "PrimarySideBar"));
    assert.deepEqual(labels(), ["Project", "Details"]);
    const project = button('.workbench-activity-item[aria-label="Project"]');
    const details = button('.workbench-activity-item[aria-label="Details"]');
    project.click();
    assert.ok(press("End"));
    app.setBadge("details", "123", true);
    assert.equal(document.activeElement, details);
    assert.equal(project.getAttribute("aria-current"), "true");
    assert.equal(details.getAttribute("aria-label"), "Details");
    assert.equal(document.getElementById(details.getAttribute("aria-describedby")!)?.textContent, "123");
    assert.deepEqual(labels(), ["Project", "Details"]);
    store.setSideBarPosition("Right");
    store.preferences.set("compactRail", true);
    assert.deepEqual(labels(), []);
    assert.equal(document.activeElement, details);
    assert.ok(press("Home"));
    assert.equal(document.activeElement, project);
    store.preferences.set("compactRail", false);
    assert.deepEqual(labels(), ["Project", "Details"]);
    store.setActivityBarPosition("Bottom");
    assert.deepEqual(labels(), []);
    assert.ok(button('.workbench-sidebar-header [data-container-id="details"]'));
    store.setActivityBarPosition("Side");
    assert.ok(store.dockContainer("details", "SecondarySideBar"));
    assert.deepEqual(labels(), ["Project"]);
  } finally {
    await cleanup();
  }
});

Deno.test("showing view snapshots track actual drawer and Zen changes, not unrelated layout edits", async () => {
  const updates: { views: ReadonlySet<string>; zen: boolean }[] = [];
  const { app, button, cleanup } = mount(600, {
    ...application,
    layout: { ...application.layout, activityBarLabels: true },
  }, { onShowingViews: (views, zen) => updates.push({ views, zen }) });
  try {
    button('.workbench-activity-item[aria-label="Project"]').click();
    app.setBadge("project", "1");
    app.controller.store.setSideBarPosition("Right");
    assert.ok(app.reveal("info"));
    assert.ok(press("Escape"));
    assert.ok(app.controller.dispatch("zen.enter"));
    assert.ok(app.controller.dispatch("zen.leave"));
    assert.deepEqual(updates.map(({ views, zen }) => [
      views.has("files"), views.has("info"), zen,
    ]), [
      [false, false, false],
      [true, false, false],
      [false, true, false],
      [false, false, false],
      [false, false, true],
      [false, false, false],
    ]);
  } finally {
    await cleanup();
  }
});

Deno.test("a hidden activity bar can switch primary containers from a single named heading", async () => {
  const { app, root, files, info, button, cleanup } = mount(1360, application, {
    hiddenActivityBarFallback: "title",
  });
  const { store } = app.controller;
  const heading = () =>
    root.querySelector(".app-left-panel-area [role=heading]");
  try {
    store.setActivityBarPosition("Hidden");
    assert.ok(store.dockContainer("details", "PrimarySideBar"));
    assert.equal(heading()?.textContent, "Details");
    assert.equal(
      root.querySelector(".app-left-panel-area [role=tablist]"),
      null,
    );
    assert.ok(info.isConnected);
    button('[aria-label="Primary Side Bar Layout"]').click();
    await Promise.resolve();
    document.querySelector<HTMLButtonElement>(
      '[role="menuitemradio"][aria-label="Project"]',
    )!.click();
    assert.equal(heading()?.textContent, "Project");
    assert.ok(files.isConnected && !info.isConnected);
    store.setActivityBarPosition("Side");
    assert.ok(
      root.querySelector(
        '.workbench-activity-item[data-container-id="details"]',
      ),
    );
  } finally {
    await cleanup();
  }
});

Deno.test("Layout menu follows the visible container, command state and keyboard focus", async () => {
  const { root, app, files, info, commands, button, cleanup } = mount(
    1360,
    application,
    { layoutControlPresentation: "menu" },
  );
  const menu = () =>
    document.querySelector('[role="menu"][aria-label="Layout"]');
  const entry = (id: string) =>
    menu()?.querySelector<HTMLButtonElement>(`[data-menu-id="${id}"]`);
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
    assert.ok(
      !files.isConnected && !menu() && document.activeElement === trigger,
    );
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
    assert.equal(
      entry("toggle.files")?.getAttribute("aria-label"),
      "Primary Side Bar",
    );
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
    assert.ok(
      document.querySelector(
        '[role="dialog"] [aria-label="Primary Side Bar Menu Item"]',
      ),
    );
    press("Escape");
    await Promise.resolve();
  } finally {
    await cleanup();
  }
});

Deno.test("Layout menu opens a compact drawer and dismisses before exiting Zen", async () => {
  const { app, files, button, commands, cleanup } = mount(280, application, {
    layoutControlPresentation: "menu",
    files: document.createElement("div"),
  });
  const tree = mountCollection(files, {
    snapshot: {
      id: "files",
      label: "Files",
      state: "Ready",
      tree: true,
      rows: [{ id: "file", title: "File", depth: 0 }],
    },
  });
  const primary = () =>
    document.querySelector<HTMLButtonElement>(
      '[role="menu"] [data-menu-id="toggle.files"]',
    )!;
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
    assert.ok(
      !files.closest(".app-side-drawer") && !commands.includes("clear"),
    );
    assert.ok(press("z", { ctrlKey: true, altKey: true }));
    trigger.click();
    await Promise.resolve();
    assert.ok(primary().disabled);
    assert.ok(press("Escape"));
    assert.ok(
      app.controller.store.zenMode() && document.activeElement === trigger,
    );
    assert.equal(trigger.getAttribute("aria-expanded"), "false");
  } finally {
    tree.dispose();
    await cleanup();
  }
});

Deno.test("embedded color theme picker checks the active preset and notifies same-mode changes", async () => {
  const { app, button, modes, themeNames, cleanup } = mount(1360, {
    ...application,
    ui: {
      ...application.ui as object,
      theme: {
        builtin: "Dark2026",
        inlineColors: { "editor.background": "#123456" },
        colorCustomizations: { focusBorder: "#369" },
      },
    },
  });
  const { store } = app.controller;
  const toggle = button('[data-chrome-tool="appearance"]');
  const palette = button(".workbench-command-palette");
  try {
    assert.equal(themeNames.at(-1), "Dark 2026");
    palette.focus();
    palette.click();
    store.setQuickPickQuery("Color Theme");
    assert.ok(press("Enter"));
    assert.deepEqual(
      store.quickPick()?.prompt.items.map((item) => item.title),
      Object.values(VSCODE_BUILTIN_THEMES).map((data) => data.label),
    );
    const checked = document.querySelector('.workbench-quick-pick-row[aria-checked="true"] .workbench-quick-pick-label');
    assert.equal(checked?.textContent, "Dark 2026");
    assert.ok(press("Escape"));
    assert.equal(document.activeElement, palette);
    assert.ok(app.controller.dispatch("colors"));
    store.setQuickPickQuery("Abyss");
    assert.ok(press("Enter"));
    assert.equal(themeNames.at(-1), "Abyss");
    assert.equal(modes.at(-1), "dark");
    assert.equal(document.documentElement.style.getPropertyValue("--vscode-editor-background"), "#000c18ff");
    assert.equal(document.documentElement.style.getPropertyValue("--vscode-focusBorder"), "#336699ff");
    assert.equal(toggle.getAttribute("aria-pressed"), "false");
    assert.equal(app.setBuiltinColorTheme("dracula"), false);
    assert.equal(themeNames.at(-1), "Abyss");
    assert.ok(app.setBuiltinColorTheme("visual-studio-dark"));
    assert.equal(themeNames.at(-1), "Dark (Visual Studio)");
    app.showColorThemePicker();
    const pick = store.quickPick()!;
    assert.equal(pick.prompt.items[pick.selectedIndex!].id, "visual-studio-dark");
    assert.deepEqual(pick.prompt.items.filter((item) => item.checked).map((item) => item.id), ["visual-studio-dark"]);
    assert.ok(press("Escape"));
    assert.ok(app.setBuiltinColorTheme("high-contrast-light"));
    assert.equal(document.documentElement.dataset.vscodeThemeKind, "vscode-high-contrast-light");
    assert.equal(toggle.getAttribute("aria-pressed"), "true");
    toggle.click();
    assert.equal(themeNames.at(-1), "Dark 2026");
    assert.equal(toggle.getAttribute("aria-pressed"), "false");
  } finally {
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
    app.setCommandStates({
      preview: { enabled: false, disabledReason: "No selection" },
    });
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
    assert.equal(
      theme.getAttribute("aria-pressed"),
      String(modes.at(-1) === "light"),
    );
    button(".workbench-command-palette").click();
    assert.ok(document.querySelector(".workbench-quick-pick-row"));
    assert.ok(press("Escape"));
    assert.equal(document.querySelector(".workbench-quick-pick-row"), null);
    assert.ok(!commands.includes("clear"));
  } finally {
    await cleanup();
  }
});

function doubleClick(target: Element) {
  for (const detail of [1, 2]) {
    target.dispatchEvent(new MouseEvent("click", { bubbles: true, detail }));
  }
  target.dispatchEvent(
    new MouseEvent("dblclick", { bubbles: true, detail: 2 }),
  );
}

for (const options of [{}, { rowActivation: true }]) {
  const enter = options.rowActivation ? "activate" : "select";
  Deno.test(`focused collection tree routes history and uses Enter to ${enter}`, async () => {
    const { files, commands, cleanup } = mount(1360, application, {
      files: document.createElement("div"),
    });
    const tree = mountCollection(files, {
      ...options,
      autoTree: true,
      snapshot: {
        id: "files",
        label: "Files",
        state: "Ready",
        tree: true,
        rows: [
          { id: "folder", title: "Folder", depth: 0 },
          { id: "file", title: "File", parent: "folder", depth: 1 },
        ],
      },
      onInteract: ({ action, row }) => commands.push(`${action}:${row.id}`),
    });
    const row = (level: number) =>
      files.querySelector<HTMLElement>(
        `[role="treeitem"][aria-level="${level}"]`,
      );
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
      doubleClick(row(2)!);
      doubleClick(row(1)!.querySelector(".workbench-collection-disclosure")!);
      assert.equal(document.activeElement, row(1));
      assert.ok(row(2));
      assert.deepEqual(commands, [
        "back",
        "toggle:folder",
        "forward",
        "toggle:folder",
        `${enter}:file`,
        "select:file",
        "select:file",
        `${enter}:file`,
        "toggle:folder",
        "toggle:folder",
      ]);
    } finally {
      tree.dispose();
      await cleanup();
    }
  });
}

Deno.test("collection snapshot changes activation without enabling unavailable rows", async () => {
  const { files, commands, cleanup } = mount(1360, application, {
    files: document.createElement("div"),
  });
  const snapshot = {
    id: "files",
    label: "Files",
    state: "Ready" as const,
    rowActivation: false,
    rows: [
      { id: "a", title: "Alpha", depth: 0 },
      { id: "b", title: "Beta", depth: 0, disabledReason: "Missing" },
    ],
  };
  const list = mountCollection(files, {
    rowActivation: true,
    snapshot,
    onInteract: ({ action, row }) => commands.push(`${action}:${row.id}`),
  });
  try {
    const [a, b] = files.querySelectorAll<HTMLElement>('[role="option"]');
    doubleClick(a);
    assert.ok(press("Enter"));
    list.update({ ...snapshot, rowActivation: true });
    assert.equal(document.activeElement, a);
    assert.ok(press("Enter"));
    doubleClick(a);
    doubleClick(b);
    assert.equal(document.activeElement, b);
    assert.ok(press("Enter") && press(" "));
    assert.equal(a.getAttribute("aria-selected"), "true");
    assert.deepEqual(commands, [
      "select:a",
      "select:a",
      "select:a",
      "activate:a",
      "select:a",
      "activate:a",
    ]);
    commands.length = 0;
    const current = { ...snapshot, rowActivation: undefined, scope: "another" };
    a.dispatchEvent(new MouseEvent("click", { bubbles: true, detail: 1 }));
    list.update(current);
    a.dispatchEvent(new MouseEvent("click", { bubbles: true, detail: 2 }));
    a.dispatchEvent(new MouseEvent("click", { bubbles: true, detail: 1 }));
    list.update({ ...current, rowActivation: true, selectedIds: ["a"] });
    a.dispatchEvent(new MouseEvent("click", { bubbles: true, detail: 2 }));
    assert.deepEqual(commands, [
      "select:a",
      "select:a",
      "select:a",
      "activate:a",
    ]);
  } finally {
    list.dispose();
    await cleanup();
  }
});

Deno.test("invalid collection mounts leave the host content intact", () => {
  const host = document.createElement("div");
  host.textContent = "Previous";
  const item = { id: "file", title: "File", depth: 0 };
  const snapshot = { id: "files", label: "Files", state: "Ready" as const };
  for (const rows of [[item, item], [{ ...item, id: "" }]]) {
    assert.throws(
      () => mountCollection(host, { snapshot: { ...snapshot, rows } }),
      /nonempty and unique/,
    );
  }
  assert.throws(
    () =>
      mountCollection(host, {
        autoTree: true,
        snapshot: {
          ...snapshot,
          tree: true,
          rows: [{ ...item, parent: item.id }],
        },
      }),
    /cycle/,
  );
  assert.equal(host.textContent, "Previous");
});

for (const autoTree of [false, true]) {
  Deno.test(`invalid trees preserve the mounted collection (autoTree=${autoTree})`, async () => {
    const { files, commands, cleanup } = mount(1360, application, {
      files: document.createElement("div"),
    });
    const root = { id: "root", title: "Root", depth: 0, expanded: true };
    const child = { id: "file", title: "File", depth: 1, parent: "root" };
    const cycle = [{ ...root, parent: "file" }, child];
    const snapshot = {
      id: "files",
      label: "Files",
      state: "Ready" as const,
      tree: true,
      rows: autoTree ? [child, root] : [root, child],
    };
    const current = () => files.querySelector<HTMLElement>('[tabindex="0"]')!;
    const tree = mountCollection(files, {
      snapshot,
      autoTree,
      onInteract: ({ action, row }) => commands.push(`${action}:${row.id}`),
    });
    try {
      current().focus();
      assert.ok(press("ArrowRight"));
      assert.equal(current().textContent, "File");
      for (const rows of [
        [child],
        [root, root],
        [{ ...root, id: "" }],
        [{ ...root, parent: "root" }],
        cycle,
        [{ ...root, id: "visible" }, ...cycle],
      ]) {
        assert.throws(() => tree.update({ ...snapshot, rows }), /Collection/);
        assert.equal(document.activeElement, current());
        assert.equal(current().textContent, "File");
      }
      assert.ok(press("Enter"));
      assert.deepEqual(commands, ["select:file"]);
      if (autoTree) {
        assert.ok(tree.toggle("root"));
        assert.equal(document.activeElement, current());
        assert.equal(current().getAttribute("aria-expanded"), "false");
        assert.throws(
          () => tree.update({ ...snapshot, filtering: true, rows: cycle }),
          /cycle/,
        );
        assert.equal(files.querySelector('[aria-level="2"]'), null);
        assert.ok(tree.toggle("root"));
        assert.ok(press("ArrowRight"));
        assert.equal(current().textContent, "File");
      }
    } finally {
      tree.dispose();
      await cleanup();
    }
  });
}

Deno.test("collection refresh retains keyboard navigation without taking focus from the editor", async () => {
  const { files, edit, commands, cleanup } = mount(1360, application, {
    files: document.createElement("div"),
  });
  const folder = { id: "folder", title: "Folder", depth: 0 };
  const file = { id: "file", title: "File", parent: "folder", depth: 1 };
  const snapshot = {
    id: "files",
    label: "Files",
    state: "Ready" as const,
    tree: true,
    rows: [folder, file],
  };
  const tree = mountCollection(files, {
    autoTree: true,
    snapshot,
    onInteract: ({ action, row }) => commands.push(`${action}:${row.title}`),
  });
  const current = () =>
    files.querySelector<HTMLElement>('[role="treeitem"][tabindex="0"]')!;
  try {
    current().focus();
    assert.ok(press("ArrowRight"));
    const renamed = { ...file, title: "Renamed" };
    tree.update({
      ...snapshot,
      rows: [folder, { ...file, id: "new" }, renamed],
    });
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
    tree.update({
      ...snapshot,
      rows: [folder, { ...file, parent: undefined, depth: 0 }],
    });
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

Deno.test("nested collection keeps hidden selection and recovers the nearest visible keyboard target", async () => {
  const { files, edit, commands, cleanup } = mount(1360, application, {
    files: document.createElement("div"),
  });
  const rows = [
    { id: "other", title: "Other", depth: 0 },
    { id: "workload", title: "Workload", depth: 0, expanded: true },
    {
      id: "recording",
      title: "Recording",
      depth: 1,
      parent: "workload",
      expanded: true,
    },
    {
      id: "path",
      title: "Path",
      depth: 2,
      parent: "recording",
      expanded: true,
    },
    { id: "call", title: "Call", depth: 3, parent: "path" },
  ];
  const snapshot = {
    id: "runs",
    label: "Runs",
    state: "Ready" as const,
    tree: true,
    rows,
    selectedIds: ["call"],
  };
  const tree = mountCollection(files, {
    snapshot,
    onInteract: ({ action, row }) => commands.push(`${action}:${row.id}`),
  });
  const current = () => files.querySelector<HTMLElement>('[tabindex="0"]')!;
  try {
    current().focus();
    assert.equal(current().textContent, "Call");
    tree.update({
      ...snapshot,
      rows: [...rows.slice(0, 2), { ...rows[2], expanded: false }],
    });
    assert.equal(document.activeElement, current());
    assert.equal(current().getAttribute("aria-level"), "2");
    assert.equal(current().getAttribute("aria-selected"), "false");
    assert.ok(press("Enter"));
    assert.deepEqual(commands, ["select:recording"]);
    tree.update(snapshot);
    assert.equal(document.activeElement, current());
    assert.equal(
      files.querySelector('[aria-selected="true"]')?.textContent,
      "Call",
    );
    assert.ok(press("ArrowRight") && press("ArrowRight"));
    assert.equal(document.activeElement?.textContent, "Call");
    tree.update({ ...snapshot, state: "Empty", rows: [], message: "No runs" });
    assert.equal(document.activeElement?.textContent, "No runs");
    tree.update(snapshot);
    assert.equal(document.activeElement?.textContent, "Call");
    edit.focus();
    tree.setSelection(["path"]);
    assert.equal(document.activeElement, edit);
    assert.equal(current().getAttribute("aria-level"), "3");
    current().focus();
    tree.setSelection(["other"]);
    assert.equal(document.activeElement, current());
    assert.equal(current().getAttribute("aria-level"), "3");
    tree.update({ ...snapshot, scope: "another", selectedIds: ["workload"] });
    assert.equal(document.activeElement, current());
    assert.equal(current().getAttribute("aria-level"), "1");
    assert.equal(current().getAttribute("aria-selected"), "true");
  } finally {
    tree.dispose();
    await cleanup();
  }
});

Deno.test("filtered collection exposes matches without losing nested disclosure state", async () => {
  const { files, commands, cleanup } = mount(1360, application, {
    files: document.createElement("div"),
  });
  const rows = [
    { id: "other", title: "Other", depth: 0 },
    { id: "root", title: "Root", depth: 0 },
    { id: "path", title: "Path", parent: "root", depth: 1 },
    { id: "leaf", title: "Match", parent: "path", depth: 2 },
  ];
  const snapshot = {
    id: "runs",
    label: "Runs",
    state: "Ready" as const,
    tree: true,
    rows,
    selectedIds: ["leaf"],
  };
  const tree = mountCollection(files, {
    snapshot,
    autoTree: true,
    onInteract: ({ action, row }) => commands.push(`${action}:${row.id}`),
  });
  const current = () => files.querySelector<HTMLElement>('[tabindex="0"]')!;
  try {
    assert.ok(tree.toggle("path"));
    assert.equal(current().getAttribute("aria-level"), "2");
    tree.update({ ...snapshot, filtering: true, rows: [rows[0]] });
    tree.update({ ...snapshot, filtering: true });
    assert.equal(current().textContent, "Match");
    current().focus();
    assert.ok(press("ArrowLeft"));
    assert.equal(current().getAttribute("aria-expanded"), "true");
    assert.ok(!tree.toggle("path"));
    current().querySelector<HTMLElement>(".workbench-collection-disclosure")!
      .click();
    assert.ok(press("ArrowLeft"));
    assert.equal(current().getAttribute("aria-level"), "1");
    assert.ok(press("ArrowRight"));
    tree.update(snapshot);
    assert.equal(current().getAttribute("aria-expanded"), "false");
    assert.equal(files.querySelector('[aria-level="3"]'), null);
    assert.deepEqual(commands, ["toggle:path"]);
    tree.update({ ...snapshot, scope: "fresh" });
    assert.equal(document.activeElement?.textContent, "Match");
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
    const destination = button(
      '.workbench-activity-views [aria-current="true"]',
    );
    assert.equal(toggle.getAttribute("aria-label"), "Change colors");
    assert.equal(toggle.getAttribute("aria-keyshortcuts"), "Control+Alt+T");
    assert.equal(toggle.getAttribute("aria-haspopup"), null);
    const palette = toggle.querySelector<HTMLElement>(
      '[data-symbol="palette"]',
    );
    const initial = modes.at(-1);
    assert.equal(
      toggle.getAttribute("aria-pressed"),
      String(initial === "light"),
    );
    destination.focus();
    toggle.dispatchEvent(new MouseEvent("click", { bubbles: true, detail: 1 }));
    await Promise.resolve();
    assert.ok(
      palette?.style.getPropertyValue("--wb-symbol-mask"),
      "the palette has a mask without a canvas surface",
    );
    assert.equal(toggle.dataset.workbenchFocus, "pointer");
    assert.equal(modes.at(-1), initial === "light" ? "dark" : "light");
    assert.equal(
      toggle.getAttribute("aria-pressed"),
      String(modes.at(-1) === "light"),
    );
    assert.equal(
      toolbar.getAttribute("aria-pressed"),
      toggle.getAttribute("aria-pressed"),
    );
    assert.ok(
      document.activeElement === toggle &&
        destination.getAttribute("aria-current") === "true",
    );
    assert.ok(press("t", { ctrlKey: true, altKey: true }));
    assert.equal(modes.at(-1), initial);
    assert.equal(
      toggle.getAttribute("aria-pressed"),
      String(initial === "light"),
    );
    app.setCommandStates({
      appearance: { enabled: false, disabledReason: "Theme locked" },
    });
    assert.ok(toggle.disabled && toolbar.disabled);
    assert.equal(toggle.getAttribute("aria-description"), "Theme locked");
    toggle.click();
    assert.equal(modes.at(-1), initial);
    app.setCommandStates({ appearance: { visible: false } });
    assert.equal(root.querySelector(utility), null);
    app.setCommandStates({});
    assert.equal(
      button(utility).getAttribute("aria-pressed"),
      String(initial === "light"),
    );
  } finally {
    await cleanup();
  }
});

Deno.test("without a theme utility the rail opens Settings as a dialog", async () => {
  const { button, cleanup } = mount(1360, {
    ...application,
    layout: { ...application.layout, themeAction: undefined },
  });
  try {
    const settings = button(
      '.workbench-activity-utilities button[aria-label="Settings"]',
    );
    assert.equal(settings.getAttribute("aria-haspopup"), "dialog");
    assert.ok(settings.querySelector('[data-symbol="settings"]'));
    assert.equal(settings.getAttribute("aria-pressed"), null);
    settings.focus();
    settings.click();
    await Promise.resolve();
    assert.ok(
      document.querySelector('[role="dialog"] [aria-label="Settings scope"]'),
    );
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
