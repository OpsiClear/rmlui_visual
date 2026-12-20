import { strict as assert } from "node:assert";
import type { Window as TestWindow } from "npm:happy-dom@20.8.9";
import { mountWorkbench } from "./application.tsx";
import type { WorkbenchManifest } from "./controller.ts";

const application: WorkbenchManifest = {
  ui: {
    schemaVersion: 1,
    workbench: {
      titleBar: { title: "Find a file", menus: [{ id: "view", title: "View", surface: "menubar.view" }] },
    },
    contributions: {
      containers: [
        { id: "project", title: "Project", defaultArea: "PrimarySideBar", activityIcon: "folder", views: ["files"] },
        { id: "details", title: "Details", defaultArea: "SecondarySideBar", activityIcon: "tune", views: ["info"] },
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

function mount(width = 1360, manifest = application) {
  const root = document.createElement("div");
  Object.defineProperty(root, "clientWidth", { value: width });
  document.body.append(root);
  const files = document.createElement("button");
  const info = document.createElement("input");
  const edit = document.createElement("textarea");
  const status = document.createElement("span");
  const breadcrumbs = document.createElement("nav");
  files.textContent = "Selected file";
  root.append(files, info, edit, status, breadcrumbs);
  const commands: string[] = [];
  const modes: string[] = [];
  const app = mountWorkbench(manifest, {
    root, views: { files, info, edit }, status, breadcrumbs, textRendering: "browser",
    commands: { preview: () => commands.push("preview"), find: () => commands.push("find") },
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
  } finally {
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
