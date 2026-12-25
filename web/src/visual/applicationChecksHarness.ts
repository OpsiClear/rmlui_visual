import { strict as assert } from "node:assert";
import type { Window as TestWindow } from "npm:happy-dom@20.8.9";
import { mountWorkbench, type WorkbenchSlots } from "./visual.ts";
import type { WorkbenchManifest } from "./controller.ts";

export const application = {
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

export function mount(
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

export function press(key: string, options: KeyboardEventInit = {}) {
  const event = new KeyboardEvent("keydown", {
    key,
    bubbles: true,
    cancelable: true,
    ...options,
  });
  document.activeElement!.dispatchEvent(event);
  return event.defaultPrevented;
}

export const settle = () => (window as unknown as TestWindow).happyDOM.waitUntilComplete();
