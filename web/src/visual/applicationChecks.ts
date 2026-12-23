import { strict as assert } from "node:assert";
import type { Window as TestWindow } from "npm:happy-dom@20.8.9";
import { vscodeThemePresets } from "../theme/index.ts";
import { locales, selectPseudoLocale } from "../workbench/locale.ts";
import { defaultProfile } from "../workbench/workbenchPreferences.ts";
import {
  attachToolHelp,
  createStoryGuide,
  language,
  mountWorkbench,
  VSCODE_BUILTIN_THEMES,
  type WorkbenchSlots,
} from "./visual.ts";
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
      | "layoutControlPresentation" | "hiddenActivityBarFallback" | "onShowingViews" | "breadcrumbsFor" | "stories"
      | "workspace" | "messages" | "onSettingsChange"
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

Deno.test("each control reports its own trigger, and layout updates keep the host's context keys", async () => {
  const actions = application.ui.contributions.actions.map(({ id }) => id);
  const text = { role: "reader", want: "arrange the window", benefit: "I can read more" };
  const { app, button, cleanup } = mount(1360, {
    ...application,
    layout: { ...application.layout, activityActions: { project: "files.home" } },
  }, {
    stories: {
      stories: [
        {
          id: "hide", ...text,
          steps: [{ actions: ["files.home"], triggers: ["click"], result: "Files hide", expect: "!sideBarVisible" }],
        },
        { id: "rest", ...text, steps: [{ actions, result: "The host reacts", changes: ["host.revision"] }] },
      ],
    },
  });
  const { store, stories } = app.controller;
  assert.ok(stories);
  stories.follow("hide");
  const last = () => {
    const { action, trigger } = stories.records().at(-1)!;
    return [action, trigger];
  };
  try {
    store.setContextKey("host.revision", 1);
    button('.workbench-activity-item[data-container-id="project"]').click();
    assert.deepEqual(last(), ["files.home", "click"]);
    assert.equal(stories.progress()[0].state, "completed");
    assert.equal(store.contextKeys()["host.revision"], 1);
    assert.equal(store.contextKeys()["viewContainer.project.location"], "PrimarySideBar");
    button('[data-chrome-tool="preview"]').click();
    assert.deepEqual(last(), ["preview", "click"]);
    assert.ok(press("b", { ctrlKey: true }));
    assert.deepEqual(last(), ["toggle.files", "shortcut"]);
    button(".workbench-menubar-titles button").click();
    [...document.querySelectorAll<HTMLButtonElement>('[role="menu"] button')]
      .find((item) => item.textContent?.includes("Move files to Panel"))!.click();
    assert.deepEqual(last(), ["files.panel", "menu"]);
    button(".workbench-command-palette").click();
    assert.deepEqual(last(), ["workbench.action.showCommands", "click"]);
    store.setQuickPickQuery("Move files to Primary");
    assert.ok(store.acceptQuickPick());
    assert.deepEqual(last(), ["files.home", "palette"]);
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
    document.defaultView!.dispatchEvent(new Event("resize"));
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
    project.focus();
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
    project.focus();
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
    assert.ok(document.activeElement === files, "the chosen container has the focus");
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

Deno.test("a side bar or panel that closes gives its focus to the active editor, and leaves any other focus alone", async () => {
  const { app, files, info, edit, breadcrumbs, button, cleanup } = mount();
  const { store } = app.controller;
  const crumb = document.createElement("button");
  breadcrumbs.append(crumb);
  const chord = (key: string, altKey = false) => () => press(key, { ctrlKey: true, altKey });
  const run = (title: string) => () => {
    store.invokeAction("workbench.action.showCommands");
    store.setQuickPickQuery(title);
    return press("Enter");
  };
  const click = (label: string) => () => {
    const close = button(`[aria-label="${label}"]`);
    close.focus();
    close.click();
    return true;
  };
  const zen = chord("z", true);
  const ways: Record<string, Record<string, () => boolean>> = {
    PrimarySideBar: {
      shortcut: chord("b"), palette: run("Toggle files"), button: click("Close Primary Side Bar"), zen,
    },
    // Shortcuts stay with the text field in it.
    SecondarySideBar: { button: click("Close Secondary Side Bar"), zen: run("Enter Zen") },
    Panel: { shortcut: chord("j"), palette: run("Toggle Panel"), button: click("Close Panel"), zen },
  };
  /** Close the area while the focus is on a control, see where it goes, and open the area again. */
  async function close(area: "PrimarySideBar" | "SecondarySideBar" | "Panel", way: string, from: HTMLElement, to: Element) {
    from.focus();
    assert.ok(document.activeElement === from, `focus before closing ${area} by ${way}`);
    assert.ok(ways[area][way](), `${way} is handled`);
    assert.ok(!store.areaOpen(area), `${way} closes ${area}`);
    await Promise.resolve();
    assert.ok(document.activeElement === to, `focus after closing ${area} by ${way}`);
    store.setZenMode(false);
    store.setAreaCollapsed(area, false);
  }
  try {
    for (const way in ways.PrimarySideBar) await close("PrimarySideBar", way, files, edit);
    assert.ok(document.activeElement === files, "leaving Zen gives the focus back");
    for (const way in ways.SecondarySideBar) await close("SecondarySideBar", way, info, edit);

    const search = button(".workbench-command-palette");
    await close("PrimarySideBar", "palette", info, info);
    await close("PrimarySideBar", "zen", search, search);
    search.blur();
    assert.ok(app.controller.dispatch("toggle.files"));
    await Promise.resolve();
    assert.ok(document.activeElement === document.body, "a part without the focus gives none away");
    store.setAreaCollapsed("PrimarySideBar", false);

    crumb.focus();
    await close("PrimarySideBar", "shortcut", files, crumb);
    crumb.remove();

    files.focus();
    assert.ok(app.controller.dispatch("files.panel"));
    await Promise.resolve();
    assert.ok(document.activeElement?.closest(".app-workbench-panel-area"), "a view that moves keeps the focus");
    for (const way in ways.Panel) await close("Panel", way, files, edit);
  } finally {
    await cleanup();
  }
});

Deno.test("opening a container from the Activity Bar goes on where the user left its view", async () => {
  let openedBy: string | undefined;
  const { app, files, info, button, cleanup } = mount(1360, application, {
    files: document.createElement("div"),
    onShowingViews: () => openedBy = (document.activeElement as HTMLElement).dataset.workbenchFocus,
  });
  const { store } = app.controller;
  const filter = document.createElement("input");
  const rows = document.createElement("div");
  files.replaceChildren(filter, rows);
  const list = mountCollection(rows, {
    snapshot: {
      id: "files", label: "Files", state: "Ready",
      rows: ["a", "b", "c"].map((id) => ({ id, title: id, depth: 0 })),
    },
  });
  const row = (id: string) => rows.querySelectorAll<HTMLElement>('[role="option"]')["abc".indexOf(id)];
  const icon = (id: string) => button(`.workbench-activity-item[data-container-id="${id}"]`);
  const open = (id: string) => {
    icon(id).click();
    assert.equal(store.selectedContainer("PrimarySideBar"), id);
    return document.activeElement;
  };
  try {
    assert.ok(store.dockContainer("details", "PrimarySideBar"));
    assert.ok(open("project") === filter, "the first control");
    assert.ok(open("details") === info);
    filter.focus();
    assert.ok(open("project") === filter);
    row("b").focus();
    assert.ok(open("details") === info);
    assert.ok(open("project") === row("b"), "the control used last");
    open("details");
    list.setSelection(["c"]);
    assert.ok(open("project") === row("c"), "the list's current row");

    icon("project").click();
    assert.ok(!store.areaOpen("PrimarySideBar") && document.activeElement === icon("project"));
    assert.ok(open("project") === row("c"), "also after the side bar was closed");
    icon("project").focus();
    assert.ok(press("ArrowDown") && document.activeElement === icon("details"));
    assert.equal(store.selectedContainer("PrimarySideBar"), "project");

    // Hosts restore the scroll position of a list after a mouse click, and show the current row after a key.
    icon("details").dispatchEvent(new MouseEvent("click", { bubbles: true, detail: 1 }));
    assert.ok(document.activeElement === info && openedBy === "pointer");
    icon("project").focus();
    press("Enter");
    assert.ok(open("project") === row("c") && openedBy === "keyboard");

    assert.ok(app.controller.dispatch("bar.bottom"));
    assert.ok(icon("details").closest(".workbench-sidebar-header"));
    assert.ok(open("details") === info && open("project") === row("c"));
  } finally {
    list.dispose();
    await cleanup();
  }
});

Deno.test("a grouped picker heads its categories until something is typed, and can ask for words as typed", async () => {
  const { app, cleanup } = mount();
  const { store } = app.controller;
  const headings = () => [...document.querySelectorAll(".workbench-quick-pick-separator")].map((item) => item.textContent);
  const rows = () => [...document.querySelectorAll('.workbench-quick-pick [role="option"]')];
  const labels = () => rows().map((row) => row.querySelector(".workbench-quick-pick-label")!.textContent);
  const prompt = {
    placeholder: "Choose a goal", empty: "No goals", onAccept() {},
    items: [
      { id: "compare", title: "Compare two reports", category: "Reports" },
      { id: "send", title: "Send a report", category: "Reports" },
      { id: "hide", title: "Hide the panel", category: "Window" },
    ],
  };
  try {
    app.showQuickPick({ ...prompt, grouped: true, presentation: "Picker" });
    assert.deepEqual(headings(), ["Reports", "Window"]);
    assert.deepEqual(labels(), ["Compare two reports", "Send a report", "Hide the panel"]);
    assert.deepEqual(rows().map((row) => row.getAttribute("aria-description")), ["Reports", "Reports", "Window"]);
    store.setQuickPickQuery("report");
    assert.deepEqual(headings(), []);
    assert.deepEqual(labels(), ["Reports · Compare two reports", "Reports · Send a report"]);
    assert.ok(rows().every((row) => !row.hasAttribute("aria-description")));
    store.setQuickPickQuery("hdpnl");
    assert.deepEqual(labels(), []);
    store.setQuickPickQuery(" ");
    assert.deepEqual(headings(), ["Reports", "Window"]);

    app.showQuickPick(prompt);
    assert.deepEqual(headings(), ["Window"], "an ordinary picker separates its categories");
    assert.equal(labels()[0], "Reports · Compare two reports");
    store.setQuickPickQuery("hdpnl");
    assert.deepEqual(labels(), ["Window · Hide the panel"]);
  } finally {
    await cleanup();
  }
});

Deno.test("confirm answers for its button, Cancel, Escape and a takeover, and returns the focus", async () => {
  const { app, edit, cleanup } = mount();
  const { store } = app.controller;
  const ask = (destructive: boolean) =>
    app.confirm({ title: "Remove notes", message: "All notes will be lost.", action: "Remove All", destructive });
  const click = (label: string) =>
    [...document.querySelectorAll<HTMLButtonElement>('[role="dialog"] button')]
      .find((item) => item.textContent === label)!.click();
  let answer = Promise.resolve(true);
  try {
    edit.focus();
    answer = ask(true);
    await settle();
    assert.equal(document.querySelector('[role="dialog"] .rvis-dialog-title')!.textContent, "Remove notes");
    assert.equal(document.activeElement!.textContent, "Cancel", "a destructive action needs a deliberate choice");
    store.quickOpen();
    assert.equal(store.quickPick(), null);
    press("Escape");
    assert.equal(await answer, false);
    await settle();
    assert.ok(!document.querySelector('[role="dialog"]'));
    assert.ok(document.activeElement === edit);

    answer = ask(false);
    await settle();
    assert.equal(document.activeElement!.textContent, "Remove All");
    press("Enter");
    assert.equal(await answer, true);
    await settle();
    assert.ok(document.activeElement === edit);

    for (const [label, expected] of [["Cancel", false], ["Remove All", true]] as const) {
      answer = ask(true);
      await settle();
      click(label);
      assert.equal(await answer, expected, label);
      await settle();
      assert.ok(document.activeElement === edit);
    }

    const replaced = ask(false);
    answer = ask(false);
    assert.equal(await replaced, false);
    store.setDialog(null);
    assert.equal(await answer, false);
    answer = ask(false);
  } finally {
    await cleanup();
  }
  assert.equal(await answer, false, "nobody can answer once the workbench is gone");
});

Deno.test("announce puts a text into the polite live region, also when it repeats", async () => {
  const { app, root, cleanup } = mount();
  try {
    const region = root.querySelector('.workbench-activity-announcement[role="status"][aria-live="polite"]')!;
    app.announce("Done: Pick a row");
    assert.equal(region.textContent, "Done: Pick a row");
    const said = region.firstElementChild;
    app.announce("Done: Pick a row");
    assert.equal(region.textContent, "Done: Pick a row");
    assert.notEqual(region.firstElementChild, said, "a new node is read again");
  } finally {
    await cleanup();
  }
});

Deno.test("a Help menu keeps the workbench's own help below the host's items", async () => {
  const { ui } = application;
  const { app, root, cleanup } = mount(1360, {
    ...application,
    ui: {
      ...ui,
      workbench: {
        titleBar: {
          ...ui.workbench.titleBar,
          menus: [...ui.workbench.titleBar.menus, { id: "help", title: "Help", surface: "menubar.help" }],
        },
      },
      contributions: {
        ...ui.contributions,
        actions: [
          ...ui.contributions.actions,
          { id: "guide", title: "User Guide", placements: [{ surface: "menubar.help", group: 4 }] },
        ],
      },
    },
  });
  try {
    const help = [...root.querySelectorAll<HTMLButtonElement>(".workbench-menubar-titles button")]
      .find((item) => item.textContent === "Help")!;
    help.click();
    const items = [...document.querySelectorAll<HTMLButtonElement>('[role="menu"] button')];
    assert.deepEqual(items.map((item) => item.getAttribute("aria-label")), [
      "User Guide", "Command Palette", "Accessibility Help",
    ]);
    items[1].click();
    assert.equal(app.controller.store.quickPick()?.prefix, ">");
  } finally {
    await cleanup();
  }
});

Deno.test("a story guide asks for a redraw only when its rows change, whatever changed them", async () => {
  const actions = application.ui.contributions.actions.map(({ id }) => id).filter((id) => id !== "preview");
  const text = { role: "reader", want: "look at a file", benefit: "I know what is in it" };
  const { app, cleanup } = mount(1360, application, {
    stories: {
      interactions: [{ id: "row.pick", title: "Pick a row" }],
      stories: [
        {
          id: "look", ...text, given: "Open a folder", when: "files > 0",
          steps: [
            { actions: ["row.pick"], result: "The row is marked", changes: ["row"] },
            { actions: ["preview"], result: "The file is shown", changes: ["shown"] },
          ],
        },
        { id: "rest", ...text, steps: [{ actions, result: "The host reacts", changes: ["host.revision"] }] },
      ],
    },
  });
  const { store, stories } = app.controller;
  assert.ok(stories);
  let redraws = 0;
  const guide = createStoryGuide({
    stories, store, colors: () => ({ done: "green", action: "blue" }), announce: app.announce, onChange: () => redraws++,
  });
  function redrawn() {
    const changed = redraws > 0;
    redraws = 0;
    return changed;
  }
  const ids = () => guide.rows().map(({ id }) => id);
  try {
    assert.ok(!redrawn());
    guide.open("look");
    assert.ok(redrawn());
    assert.ok(ids().includes("story:given"));
    store.setContextKey("files", 1);
    assert.ok(redrawn(), "the story can start now");
    assert.ok(!ids().includes("story:given"));
    store.setContextKey("host.revision", 1);
    assert.ok(!redrawn());
    guide.select("story:step:1");
    assert.ok(redrawn());
    assert.ok(ids().includes("story:run"));
    app.setCommandStates({ preview: { enabled: false, disabledReason: "Select a file first" } });
    assert.ok(redrawn());
    assert.ok(!ids().includes("story:run"));
    stories.perform("row.pick", "click", () => store.setContextKey("row", "a"));
    assert.ok(redrawn());
    assert.equal(document.querySelector(".workbench-activity-announcement")!.textContent,
      "Done: Pick a row. Next: Preview");
    selectPseudoLocale((source) => `⟦${source}⟧`);
    assert.ok(redrawn());
    guide.dispose();
    selectPseudoLocale();
    guide.close();
    assert.ok(!redrawn());
  } finally {
    selectPseudoLocale();
    guide.dispose();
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

Deno.test("a one-key shortcut works from a list row, but not from a menu, a text field or a select", async () => {
  const { app, files, info, breadcrumbs, commands, button, cleanup } = mount(1360, application, {
    files: document.createElement("div"),
  });
  const list = mountCollection(files, {
    snapshot: { id: "files", label: "Files", state: "Ready", rows: [{ id: "a", title: "Graph", depth: 0 }] },
    onInteract: ({ action, row }) => commands.push(`${action}:${row.id}`),
  });
  const select = document.createElement("select");
  breadcrumbs.append(select);
  const row = files.querySelector<HTMLElement>('[role="option"]')!;
  try {
    row.focus();
    assert.ok(press("g"));
    assert.ok(document.activeElement === row);
    assert.ok(press(" "));
    assert.ok(!press("x"), "a key without a command stays with the browser");
    assert.deepEqual(commands, ["preview", "select:a"]);
    app.setCommandStates({ preview: { enabled: false } });
    assert.ok(!press("g"));
    app.setCommandStates({});

    for (const field of [info, select]) {
      field.focus();
      assert.ok(!press("g"));
    }
    button(".workbench-menubar-titles button").click();
    document.querySelector<HTMLElement>('[role="menu"] button')!.focus();
    press("g");
    assert.deepEqual(commands, ["preview", "select:a"]);
  } finally {
    list.dispose();
    await cleanup();
  }
});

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
    assert.ok(document.querySelector('[role="dialog"] .wb-preferences'));
    press("Escape");
    await Promise.resolve();
    assert.equal(document.querySelector('[role="dialog"]'), null);
  } finally {
    await cleanup();
  }
});

const settingsApplication = {
  ...application,
  ui: {
    ...application.ui,
    title: "Sketches",
    contributions: {
      ...application.ui.contributions,
      actions: [...application.ui.contributions.actions, { id: "settings.open", title: "Sketch Settings" }],
      settings: [
        {
          id: "sketch.grid", title: "Canvas grid", section: "Drawing", default: "dots",
          choices: [{ value: "dots", label: "Dots" }, { value: "lines", label: "Lines" }],
        },
        { id: "sketch.depth", title: "Link depth", section: "Drawing", default: 2, minimum: 1, maximum: 5 },
      ],
    },
  },
  layout: { ...application.layout, settingsAction: "settings.open" },
} satisfies WorkbenchManifest;

const settle = () => (window as unknown as TestWindow).happyDOM.waitUntilComplete();
const settingsPanel = () => document.querySelector('[role="dialog"] .wb-preferences');
const settingRow = (id: string) => document.querySelector(`.wb-setting[data-setting="${id}"]`)!;
const modified = (id: string) => settingRow(id).classList.contains("wb-setting-modified");

function choose(id: string, value: string) {
  const select = settingRow(id).querySelector("select")!;
  select.value = value;
  select.dispatchEvent(new Event("change", { bubbles: true }));
}

function savedText(workspace: string) {
  const keys = Array.from({ length: localStorage.length }, (_, index) => localStorage.key(index)!);
  return keys.filter((key) => key.includes(workspace)).map((key) => localStorage.getItem(key)).join("\n");
}

function forget(workspace: string) {
  const keys = Array.from({ length: localStorage.length }, (_, index) => localStorage.key(index)!);
  for (const key of keys) if (key.includes(workspace)) localStorage.removeItem(key);
}

Deno.test("a host's settings command owns the rail gear and shortcut, and closing returns focus", async () => {
  const { root, app, modes, button, cleanup } = mount(1360, settingsApplication);
  const { controller } = app;
  try {
    const utilities = root.querySelectorAll<HTMLButtonElement>(".workbench-activity-utilities button");
    assert.deepEqual([...utilities].map((item) => item.getAttribute("aria-label")), ["Settings"]);
    assert.equal(controller.store.describeAction("local.settings"), undefined, "only one command opens Settings");
    const [gear] = utilities;
    assert.equal(gear.getAttribute("aria-keyshortcuts"), "Control+,");
    gear.focus();
    gear.click();
    await settle();
    assert.ok(settingsPanel()?.contains(document.activeElement));
    press("Escape");
    await settle();
    assert.equal(settingsPanel(), null);
    assert.ok(document.activeElement === gear);
    assert.ok(press(",", { ctrlKey: true }));
    assert.ok(settingsPanel());
    press("Escape");
    await settle();
    assert.ok(controller.dispatch("settings.open"));
    assert.ok(settingsPanel());
    press("Escape");
    await settle();

    const initial = modes.at(-1);
    button('[data-chrome-tool="appearance"]').click();
    assert.notEqual(modes.at(-1), initial, "the theme command still works outside the rail");
  } finally {
    await cleanup();
  }
});

Deno.test("openSettings goes to a section or page, and refuses an unknown title or a session dialog", async () => {
  const { app, cleanup } = mount(1360, settingsApplication);
  const { store } = app.controller;
  const current = () => document.querySelector('.wb-settings-entry[aria-current="true"]')?.textContent;
  try {
    assert.ok(!app.openSettings("Missing"));
    assert.equal(settingsPanel(), null);
    assert.ok(app.openSettings("Drawing"));
    await settle();
    assert.equal(current(), "Drawing");
    assert.ok(app.openSettings("Accessibility"));
    assert.equal(current(), "Accessibility");
    assert.ok(app.openSettings("Keyboard Shortcuts"));
    assert.equal(current(), "Keyboard Shortcuts");
    store.setDialog({
      id: "confirm", kind: "confirm", title: "Confirm", message: "Sure?", promptValue: "", placeholder: "",
      filters: "", defaultPath: "", fileMode: "openFile", actions: [], revision: 1, open: true,
    });
    await settle();
    assert.equal(settingsPanel(), null, "a session dialog takes over");
    assert.ok(!app.openSettings());
    assert.ok(!app.controller.dispatch("settings.open"));
    assert.equal(settingsPanel(), null);
    store.setDialog(null);
    assert.ok(app.openSettings());
  } finally {
    await cleanup();
  }
});

Deno.test("setSetting and the panel share one value, and a session value is neither saved nor modified", async () => {
  const workspace = "settings-values-check";
  const { app, cleanup } = mount(1360, settingsApplication, { workspace });
  try {
    assert.ok(app.openSettings());
    assert.ok(app.setSetting("sketch.grid", "lines"));
    assert.equal(settingRow("sketch.grid").querySelector("select")!.value, "lines");
    assert.ok(modified("sketch.grid"));
    choose("sketch.grid", "dots");
    assert.equal(app.setting("sketch.grid"), "dots");
    assert.ok(!modified("sketch.grid"));

    for (const [id, value] of [["sketch.grid", "stripes"], ["sketch.depth", 9], ["sketch.depth", "3"], ["missing", 1]] as const) {
      assert.ok(!app.setSetting(id, value), `${id} = ${value}`);
    }
    assert.equal(app.setting("sketch.grid"), "dots");
    assert.equal(app.setting("sketch.depth"), 2);

    assert.ok(app.setSetting("sketch.grid", "lines"));
    assert.ok(app.setSetting("sketch.depth", 4, { session: true }));
    await settle();
    assert.equal(app.setting("sketch.depth"), 4);
    assert.equal(settingRow("sketch.depth").querySelector("input")!.value, "4");
    assert.ok(!modified("sketch.depth"));
    assert.match(savedText(workspace), /sketch\.grid/);
    assert.doesNotMatch(savedText(workspace), /sketch\.depth/);
  } finally {
    await cleanup();
    forget(workspace);
  }
});

Deno.test("onSettingsChange starts from the saved values and reports each change once, with matching context keys", async () => {
  const workspace = "settings-change-check";
  const first = mount(1360, settingsApplication, { workspace });
  try {
    assert.ok(first.app.setSetting("sketch.grid", "lines"));
    await settle();
  } finally {
    await first.cleanup();
  }
  const reported: unknown[] = [];
  const { app, cleanup } = mount(1360, settingsApplication, {
    workspace,
    onSettingsChange: (values) => reported.push([values["sketch.grid"], values["sketch.depth"]]),
  });
  const keys = () => app.controller.store.contextKeys();
  try {
    assert.deepEqual(reported, [["lines", 2]]);
    assert.equal(keys()["config.sketch.grid"], "lines");
    assert.equal(keys().settingsOpen, false);
    assert.ok(app.openSettings());
    assert.equal(keys().settingsOpen, true);
    choose("sketch.grid", "dots");
    assert.ok(app.setSetting("sketch.grid", "dots"));
    assert.ok(app.setSetting("sketch.depth", 3, { session: true }));
    assert.deepEqual(reported, [["lines", 2], ["dots", 2], ["dots", 3]]);
    assert.equal(keys()["config.sketch.grid"], "dots");
    assert.equal(keys()["config.sketch.depth"], 3);
  } finally {
    await cleanup();
    forget(workspace);
  }
});

Deno.test("changes made in the Settings panel reach the stories that declare them", async () => {
  const actions = settingsApplication.ui.contributions.actions.map(({ id }) => id);
  const text = { role: "artist", want: "set up the canvas", benefit: "it suits my drawing" };
  const rest = { id: "rest", ...text, steps: [{ actions, result: "The host reacts", changes: ["host.revision"] }] };
  const changes = ["config.sketch.grid"];
  const declared = {
    interactions: [
      { id: "settings.change", title: "Change a setting" }, { id: "settings.reset", title: "Reset a setting" },
    ],
    stories: [{
      id: "grid", ...text,
      steps: [
        { actions: ["settings.change"], result: "The grid shows lines", expect: "config.sketch.grid == 'lines'", changes },
        { actions: ["settings.reset"], result: "The grid shows dots", expect: "config.sketch.grid == 'dots'", changes },
      ],
    }, rest],
  };
  for (const stories of [declared, { stories: [rest] }]) {
    const { app, cleanup } = mount(1360, settingsApplication, { stories });
    const recorder = app.controller.stories!;
    if (stories === declared) recorder.follow("grid");
    try {
      assert.ok(app.openSettings());
      choose("sketch.grid", "lines");
      assert.equal(app.setting("sketch.grid"), "lines");
      settingRow("sketch.grid").querySelector<HTMLButtonElement>(".wb-setting-reset")!.click();
      assert.equal(app.setting("sketch.grid"), "dots");
      assert.ok(app.setSetting("sketch.grid", "lines"));
      assert.deepEqual(
        recorder.records().map(({ action, trigger }) => [action, trigger]),
        stories === declared ? [["settings.change", "click"], ["settings.reset", "click"]] : [],
      );
      if (stories === declared) assert.equal(recorder.progress()[0].state, "completed");
    } finally {
      await cleanup();
    }
  }
});

Deno.test("a language switch updates an open workbench with the host's texts, and dispose restores the page", async () => {
  const page = document.documentElement;
  const before = page.getAttribute("lang");
  page.setAttribute("lang", "en-GB");
  // Host tables outlive a workbench, so this uses a language that no other check selects.
  const messages = {
    languages: ["nl"],
    messages: {
      Settings: ["Voorkeuren"], "Canvas grid": ["Raster"], Lines: ["Lijnen"], Project: ["Projectmap"],
      View: ["Weergave"], Preview: ["Voorbeeld"],
    },
  };
  const { root, app, cleanup } = mount(1360, settingsApplication, { messages });
  const rail = () => root.querySelector('.workbench-activity-item[data-container-id="project"]')!.getAttribute("aria-label");
  const shown = () => [
    rail(),
    root.querySelector(".workbench-menubar-titles button")!.textContent,
    root.querySelector('[data-chrome-tool="preview"]')!.getAttribute("aria-label"),
    settingsPanel()!.querySelector(".wb-settings-title")!.textContent,
    settingRow("sketch.grid").querySelector(".wb-setting-title")!.textContent,
    settingRow("sketch.grid").querySelectorAll("option")[1].textContent,
  ];
  const english = ["Project", "View", "Preview", "Settings", "Canvas grid", "Lines"];
  try {
    assert.ok(app.openSettings());
    assert.deepEqual(shown(), english);
    choose("appearance.language", "nl");
    assert.deepEqual(shown(), ["Projectmap", "Weergave", "Voorbeeld", "Voorkeuren", "Raster", "Lijnen"]);
    assert.deepEqual([page.lang, root.lang], ["nl", "nl"]);
    choose("appearance.language", "en");
    assert.deepEqual(shown(), english);
    assert.deepEqual([page.lang, root.lang], ["en", "en"]);
    assert.ok(app.setSetting("appearance.language", "nl"));
    assert.equal(rail(), "Projectmap");
  } finally {
    await cleanup();
  }
  try {
    assert.equal(language(), "en");
    assert.equal(page.getAttribute("lang"), "en-GB");
    assert.equal(root.getAttribute("lang"), null);
  } finally {
    if (before === null) page.removeAttribute("lang");
    else page.setAttribute("lang", before);
  }
});

Deno.test("the light/dark command saves a theme, and going back leaves the setting unmodified", async () => {
  const { app, modes, cleanup } = mount(1360, settingsApplication);
  try {
    assert.equal(app.setting("appearance.theme"), "");
    assert.equal(modes.at(-1), "dark");
    assert.ok(app.controller.dispatch("appearance"));
    assert.equal(app.setting("appearance.theme"), "light-2026");
    assert.equal(modes.at(-1), "light");
    assert.ok(app.controller.dispatch("appearance"));
    assert.equal(app.setting("appearance.theme"), "");
    assert.equal(modes.at(-1), "dark");
    assert.ok(app.openSettings());
    assert.ok(!modified("appearance.theme"));
  } finally {
    await cleanup();
  }
});

Deno.test("the light/dark command goes back to the last theme of the other mode, also after a reload", async () => {
  const workspace = "theme-switch-check";
  /** Open the page, choose a theme and switch once. */
  async function visit(chosen?: string) {
    const { app, cleanup } = mount(1360, settingsApplication, { workspace });
    try {
      if (chosen) assert.ok(app.setSetting("appearance.theme", chosen));
      assert.ok(app.controller.dispatch("appearance"));
      await settle();
      return app.setting("appearance.theme");
    } finally {
      await cleanup();
    }
  }
  try {
    assert.equal(await visit("nord"), "light-2026");
    assert.equal(await visit(), "nord");
    // Now the last theme is a light one, which is no way back from another light theme.
    assert.equal(await visit("quiet-light"), "");
    assert.equal(await visit(), "quiet-light");
  } finally {
    forget(workspace);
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

// Text the fixture supplies as data. Everything else on screen belongs to an interface and must pass through t().
const hostText = [
  "Selected file", "Draft.txt", "Results.csv",
  ...Object.values(VSCODE_BUILTIN_THEMES).map(({ label }) => label),
  ...Object.values(vscodeThemePresets).map(({ name }) => name),
  ...locales.flatMap(({ name, english }) => [name, english]),
].sort((a, b) => b.length - a.length);
// Command and setting IDs, such as appearance.scale.
const identifier = /(?<![\p{L}.])[a-z]\w*(?:\.\w+)+/gu;
const spokenAttributes = [
  "aria-label", "aria-description", "aria-valuetext", "aria-roledescription", "title", "placeholder", "alt",
  "data-workbench-hover",
];
const shortcutText = /\(\S\)|(?:(?:Ctrl|Alt|Shift|Meta) ?\+ ?)*(?:Arrow(?:Left|Right|Up|Down)|F\d+|Escape|Esc|Enter|Delete|Backspace|Space|(?<=\+ ?)\S)(?!\p{L})/gu;

/** The part of a text that did not come from t(), apart from data, shortcuts and punctuation. */
function untranslated(text: string) {
  let rest = text;
  for (let previous = ""; previous !== rest;) {
    previous = rest;
    rest = rest.replace(/⟦[^⟦⟧]*⟧/g, " ");
  }
  if (rest.trim() === defaultProfile) return "";
  for (const data of hostText) rest = rest.replaceAll(data, " ");
  return /\p{L}/u.test(rest.replace(identifier, " ").replace(shortcutText, " ")) ? rest.trim() : "";
}

function bypassedText() {
  const found = new Set<string>();
  for (const element of document.body.querySelectorAll("*")) {
    if (element.closest("[hidden], [data-closed], script, style, kbd, .workbench-symbol")) continue;
    for (const name of spokenAttributes) {
      const value = element.getAttribute(name);
      if (value && untranslated(value)) found.add(`${name}: ${value}`);
    }
    // Highlighted matches split one label between several elements.
    const label = element.closest(".workbench-quick-pick-label");
    const nodes = label ? element === label ? [element] : [] : element.childNodes;
    for (const node of nodes) {
      if ((label || node.nodeType === Node.TEXT_NODE) && untranslated(node.textContent!)) {
        found.add(node.textContent!.trim());
      }
    }
    if (element instanceof HTMLTextAreaElement && element.readOnly && untranslated(element.value)) {
      found.add(element.value);
    }
  }
  return [...found];
}

Deno.test("every label, tooltip and accessible name of a workbench passes through t()", async () => {
  const collection = document.createElement("div");
  const { app, button, cleanup } = mount(1360, {
    ...application,
    layout: { ...application.layout, toolHelp: { preview: "Open the selected file beside the list" } },
  }, { extraViews: { draft: document.createElement("div"), results: collection } });
  const rows = mountCollection(collection, {
    snapshot: { id: "results", label: "Results.csv", state: "Loading", rows: [] },
  });
  const { store } = app.controller;
  const failures: Record<string, string[]> = {};
  async function sweep(surface: string, close?: () => void) {
    await Promise.resolve();
    const found = bypassedText();
    if (found.length) failures[surface] = found;
    close?.();
    await Promise.resolve();
  }
  function contextMenu(selector: string) {
    button(selector).dispatchEvent(new MouseEvent("contextmenu", { bubbles: true, cancelable: true }));
  }
  const dismissMenu = () => assert.ok(press("Escape"));
  const dismissPicker = () => store.dismissQuickPick();
  selectPseudoLocale((source) => `⟦${source.replace(/^[a-z-]+\|/, "")}⟧`);
  try {
    await sweep("shell");
    app.setBadge("project", "3", true);
    app.setCommandStates({ preview: { enabled: false, disabledReason: "Select a file first" } });
    await sweep("disabled commands");
    app.setCommandStates({});

    button(".workbench-menubar-titles button").click();
    await sweep("View menu", dismissMenu);
    for (const selector of [
      ".app-left-panel-area .workbench-sidebar-layout", ".app-right-panel-area .workbench-sidebar-layout",
      ".rvis-application-toolbar button[aria-haspopup]",
    ]) {
      button(selector).click();
      await sweep(selector, dismissMenu);
    }
    contextMenu(".workbench-status-bar button");
    await sweep("status bar menu", dismissMenu);

    store.openEditorTab({ id: "draft", title: "Draft.txt", kind: "log", dirty: true, pinned: true });
    store.openEditorTab({ id: "results", title: "Results.csv", kind: "log", preview: true });
    await sweep("editor tabs");
    contextMenu('[data-tab-id="results"]');
    await sweep("editor tab menu", dismissMenu);
    store.splitEditorGroup("horizontal");
    store.toggleEditorGroupLock(store.activeEditorGroupId());
    await sweep("split and locked groups");
    contextMenu('.workbench-editor-group:not(.active) [data-tab-id="results"]');
    await sweep("tab menu with groups", dismissMenu);
    button(".workbench-editor-group.active .workbench-editor-actions button[aria-haspopup]").click();
    await sweep("editor group menu", dismissMenu);
    store.openQuickAccess();
    await sweep("open editors", dismissPicker);
    store.invokeAction("local.editor.close", {
      scope: "local.editor", view: store.editorLeaves()[0].id, item: "draft",
    });
    await sweep("discard changes", dismissPicker);

    store.openQuickAccess(">");
    await sweep("Command Palette");
    store.setQuickPickQuery("toggle");
    await sweep("Command Palette search", dismissPicker);
    store.openQuickAccess("?");
    await sweep("Quick Open help", dismissPicker);
    store.openQuickAccess("@");
    await sweep("unavailable search", dismissPicker);
    for (const id of ["local.openView", "local.editor.pinnedSizing", "colors"]) {
      assert.ok(store.invokeAction(id), id);
      await sweep(id, dismissPicker);
    }

    for (const id of [
      "local.layout.customize", "local.accessibilityHelp", "local.accessibleView",
      "local.settings", "local.shortcuts", "local.profiles", "local.settingsSync",
    ]) {
      button(".workbench-command-palette").focus();
      assert.ok(store.invokeAction(id), id);
      const dialog = () => document.querySelector('[role="dialog"]:not([data-closed])');
      await sweep(id, () => dialog()!.querySelector<HTMLButtonElement>(".rvis-dialog-close-button")!.click());
      assert.equal(dialog(), null, `${id} closes`);
    }

    rows.update({ id: "results", label: "Results.csv", state: "Error", rows: [] });
    await sweep("collection error");
    rows.update({ id: "results", label: "Results.csv", state: "Ready", rows: [{
      id: "a", title: "Results.csv", depth: 0, progress: { completed: 1, total: 2 },
    }] });
    await sweep("collection rows");
    assert.deepEqual(failures, {});
  } finally {
    selectPseudoLocale();
    rows.dispose();
    await cleanup();
  }
});

Deno.test("names that belong to the host are never translated, even when they are interface words", async () => {
  const { root, app, cleanup } = mount(1360, application, { extraViews: { note: document.createElement("div") } });
  const { store } = app.controller;
  const label = (id: string) => root.querySelector(`[data-tab-id="${id}"] [role="tab"]`)?.getAttribute("aria-label");
  selectPseudoLocale((source) => `⟦${source}⟧`);
  try {
    store.openEditorTab({ id: "note", title: "Panel", kind: "log" });
    assert.equal(label("edit"), "⟦Document⟧");
    assert.equal(label("note"), "Panel");
    app.setViewTitle("edit", "Details");
    assert.equal(label("edit"), "Details");
    assert.equal(store.viewTitle("edit"), "Details");
  } finally {
    selectPseudoLocale();
    await cleanup();
  }
});

Deno.test("an open palette follows the language and finds commands by either title", async () => {
  const { app, cleanup } = mount();
  const { store } = app.controller;
  const german = { "Toggle Status Bar": "Statusleiste umschalten", View: "Ansicht" } as Record<string, string>;
  const first = () => store.quickPick()!.results[0]?.item.title;
  try {
    store.openQuickAccess(">");
    store.setQuickPickQuery("toggle status bar");
    assert.equal(first(), "Toggle Status Bar");
    selectPseudoLocale((source) => german[source] ?? source);
    await Promise.resolve();
    assert.equal(first(), "Statusleiste umschalten", "the English title still matches");
    store.setQuickPickQuery("statusleiste");
    assert.equal(first(), "Statusleiste umschalten");
    selectPseudoLocale();
    await Promise.resolve();
    assert.equal(store.quickPick()!.results.length, 0);
  } finally {
    selectPseudoLocale();
    await cleanup();
  }
});
