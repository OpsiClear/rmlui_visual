import { strict as assert } from "node:assert";
import type { Window as TestWindow } from "npm:happy-dom@20.8.9";
import { createSignal, onCleanup } from "solid-js";
import { render } from "solid-js/web";
import { bindLayer1Workbench } from "../../protocol/index.ts";
import { useViewer, type ViewerContextValue, ViewerProvider } from "../../session/ViewerContext.tsx";
import {
  type Notification,
  type NotificationContextValue,
  NotificationProvider,
  useNotifications,
} from "../../session/stores/NotificationProvider.tsx";
import { type EditorToolbarModel, EditorToolbarRow } from "../../workbench/components/EditorToolbar.tsx";
import { WorkbenchQuickPick } from "../../workbench/components/WorkbenchQuickPick.tsx";
import { CustomizeLayout } from "../../workbench/layout/CustomizeLayout.tsx";
import { useLayoutCommands } from "../../workbench/layout/layoutCommands.ts";
import { selectPseudoLocale } from "../../workbench/locale.ts";
import { bindWorkbenchShortcuts } from "../../workbench/shortcutDispatcher.ts";
import { WorkbenchAccessibility } from "../../workbench/ui/WorkbenchAccessibility.tsx";
import { NotificationContainer } from "./NotificationContainer.tsx";
import { StatusPanel } from "./StatusPanel.tsx";
import { createTitleChrome, TopPanel } from "./TopPanel.tsx";

function mountChrome(editor?: { bar: EditorToolbarModel; view: string }) {
  const host = document.createElement("div");
  document.body.append(host);
  const [compact, setCompact] = createSignal(false);
  let viewer!: ViewerContextValue;
  let notifications!: NotificationContextValue;
  function Chrome() {
    viewer = useViewer();
    const store = viewer.workbenchStore;
    notifications = useNotifications();
    const layout = useLayoutCommands(store);
    const title = createTitleChrome();
    onCleanup(bindWorkbenchShortcuts(store, document, () => false));
    return (
      <>
        <TopPanel compact={compact()} chrome={title} />
        <title.Toolbar editor compact={compact()} />
        {editor && <EditorToolbarRow store={store} bar={editor.bar} view={editor.view} />}
        <StatusPanel />
        <WorkbenchQuickPick store={store} />
        <CustomizeLayout store={store} open={layout.customizing()} onOpenChange={layout.setCustomizing} />
        <NotificationContainer />
        <WorkbenchAccessibility
          store={store}
          history={notifications.history}
          notifications={notifications.notifications}
        />
      </>
    );
  }
  const dispose = render(() => (
    <ViewerProvider>
      <NotificationProvider><Chrome /></NotificationProvider>
    </ViewerProvider>
  ), host);
  return {
    host, viewer, store: viewer.workbenchStore, notifications, setCompact,
    async cleanup() {
      await viewer.workbenchStore.preferences.flushStorage();
      dispose();
      host.remove();
      await (window as unknown as TestWindow).happyDOM.waitUntilComplete();
    },
  };
}

function button(name: string, scope: ParentNode = document) {
  const result = scope.querySelector<HTMLButtonElement>(`button[aria-label="${name}"]`);
  assert.ok(result, `missing ${name} button`);
  return result;
}

function press(key: string, options: KeyboardEventInit = {}) {
  const event = new KeyboardEvent("keydown", { key, bubbles: true, cancelable: true, ...options });
  document.activeElement!.dispatchEvent(event);
  return event.defaultPrevented;
}

async function contextMenu(target: Element) {
  const event = new MouseEvent("contextmenu", { bubbles: true, cancelable: true, button: 2 });
  target.dispatchEvent(event);
  assert.ok(event.defaultPrevented);
  await Promise.resolve();
  const popup = document.querySelector<HTMLElement>('[role="menu"]');
  assert.ok(popup);
  return popup;
}

function searchFor(query: string) {
  const input = document.querySelector<HTMLInputElement>('.workbench-quick-pick [role="combobox"]')!;
  input.value = query;
  input.dispatchEvent(new Event("input", { bubbles: true }));
  return input;
}

function accept(query: string) {
  searchFor(query).focus();
  assert.ok(press("Enter"));
}

function searchSession(viewer: ViewerContextValue) {
  const sent: unknown[] = [];
  viewer.setLayer1Transport((message) => { sent.push(message); return true; });
  viewer.layer1State.setLayer1Active(true);
  viewer.setWebsocketConnected(true);
  const release = bindLayer1Workbench(
    viewer.workbenchStore, viewer.layer1State, viewer.layer1Sender, viewer.websocketConnected, viewer.documentStore,
  );
  return { sent, release };
}

Deno.test("Developer Settings offers 3D controls only while the primary viewport is present", async () => {
  const { store, cleanup } = mountChrome();
  try {
    assert.ok(store.invokeAction("local.chrome.developer"));
    await Promise.resolve();
    const settings = document.querySelector(".rvis-settings")!;
    assert.ok(settings.querySelector('[aria-label="Interface"]'));
    const viewport = () => settings.querySelector('[aria-label="3D viewport"]');
    assert.equal(viewport(), null);
    store.setPrimaryViewportEnabled(true);
    assert.match(viewport()!.textContent!, /Pixel ratio/);
    store.setPrimaryViewportEnabled(false);
    assert.equal(viewport(), null);
  } finally {
    await cleanup();
  }
});

Deno.test("Command Palette labels recent commands once, filters by category and explains disabled matches", async () => {
  const { store, cleanup } = mountChrome();
  try {
    const id = "host.inspect";
    let runs = 0;
    store.addAction({ id, title: "Inspect Frame", category: "Capture", shortcut: "Alt+9", placements: [] }, () => runs++);
    const open = () => button("Command Palette").click();
    const headings = () => Array.from(document.querySelectorAll(".workbench-quick-pick-separator"),
      (heading) => heading.textContent);
    open();
    assert.deepEqual(headings(), []);
    assert.ok(!document.querySelector('[role="listbox"]')!.textContent!.includes("Command Palette"));
    accept(">Capture Alt+9");
    open();
    assert.deepEqual(headings(), ["Recently Used", "Other Commands"]);
    const input = document.querySelector<HTMLInputElement>(".workbench-quick-pick-input")!;
    const active = document.getElementById(input.getAttribute("aria-activedescendant")!)!;
    assert.equal(active.querySelector(".workbench-quick-pick-label")!.textContent, "Capture · Inspect Frame");
    assert.equal(document.getElementById(active.getAttribute("aria-describedby")!)!.textContent, "Recently Used");
    assert.equal(active.querySelector("kbd")!.textContent, "Alt+9");
    searchFor(">Capture");
    assert.deepEqual(headings(), []);
    assert.equal(document.querySelector(".workbench-quick-pick-category .workbench-quick-pick-match")!.textContent, "Capture");
    store.setRemoteActionStatuses({ [id]: { enabled: false, disabledReason: "Select a specimen" } });
    searchFor(">specimen");
    assert.equal(input.hasAttribute("aria-activedescendant"), false);
    assert.equal(document.querySelector('[role="option"][aria-disabled="true"] .workbench-quick-pick-detail')!.textContent,
      "Select a specimen");
    accept(">specimen");
    assert.equal(runs, 1);
    assert.equal(document.activeElement, input);
    accept(">Clear Command History");
    open();
    assert.deepEqual(headings(), []);
    assert.equal(store.describeAction("local.clearCommandHistory")!.status.visible, false);
  } finally {
    await cleanup();
  }
});

Deno.test("Quick Open navigates across groups while Command Palette runs an identically named action", async () => {
  const { store, setCompact, cleanup } = mountChrome();
  try {
    let runs = 0;
    store.addAction({ id: "review", title: "Review Report", placements: [] }, () => runs++);
    store.setPrimaryViewportEnabled(true);
    store.openEditorTab({ id: "report", title: "Review Report", kind: "custom", dirty: true });
    const origin = store.activeEditorGroupId();
    store.splitEditorGroup("horizontal", origin, "report");
    store.activateEditorTab(origin, "viewer3d");
    button("Quick Open").click();
    accept("Review Report");
    assert.equal(store.activeEditorGroup().activeTabId, "report");
    assert.equal(store.activeEditorGroup().tabs[0].dirty, true);
    assert.equal(runs, 0);
    store.activateEditorTab(origin, "viewer3d");
    button("Command Palette").click();
    accept("Review Report");
    assert.equal(store.activeEditorGroup().activeTabId, "report", "replacing the entire prefix searches editors");
    assert.equal(runs, 0);
    button("Command Palette").click();
    const input = document.querySelector<HTMLInputElement>(".workbench-quick-pick-input")!;
    assert.equal(input.value, ">");
    assert.ok(press("Backspace"));
    assert.equal(input.value, "");
    assert.equal(store.quickPick()?.prompt.title, "Quick Open");
    button("Quick Open Help").click();
    assert.equal(input.value, "?");
    assert.equal(document.activeElement, input);
    accept("?command");
    assert.equal(input.value, ">");
    accept(">Review Report");
    assert.equal(runs, 1);
    setCompact(true);
    button("Quick Open").focus();
    assert.ok(press("p", { ctrlKey: true }));
    await Promise.resolve();
    assert.equal(store.quickPick()?.prompt.title, "Quick Open");
    assert.ok(press("Escape"));
    await Promise.resolve();
    assert.ok(press("P", { ctrlKey: true, shiftKey: true }));
    accept(">Review Report");
    assert.equal(runs, 2);
    button("Open navigation menu").click();
    await Promise.resolve();
    button("Customize Layout").click();
    await Promise.resolve();
    assert.ok(document.querySelector('[role="dialog"]')?.textContent?.includes("Customize Layout"));
  } finally {
    await cleanup();
  }
});

Deno.test("Open View restores menu focus, rejects replacement IDs and only sends the chosen layout", async () => {
  const { host, store, viewer, cleanup } = mountChrome();
  try {
    store.configureLayout([
      { id: "document", title: "Document", defaultArea: "Editor" },
      { id: "floating", title: "Floating", defaultArea: "Floating" },
    ]);
    const trigger = host.querySelector<HTMLButtonElement>(".workbench-menubar-trigger")!;
    trigger.focus();
    assert.ok(press("ArrowDown"));
    await Promise.resolve();
    button("Open View...").focus();
    assert.ok(press("Enter"));
    assert.equal(document.querySelector(".workbench-quick-pick-empty")?.textContent, "No views available");
    assert.ok(press("Escape"));
    assert.equal(document.activeElement, trigger);

    const view = { id: "viewer.internal", defaultArea: "Panel" as const, openByDefault: false };
    store.configureLayout([{ ...view, title: "Original" }]);
    store.invokeAction("local.openView");
    store.configureLayout([{ ...view, title: "Replacement" }]);
    assert.ok(press("Enter"));
    assert.equal(store.selectedContainer("Panel"), "");

    const { sent, release } = searchSession(viewer);
    try {
      store.invokeAction("local.openView");
      const option = document.querySelector(".workbench-quick-pick [role=option]")!;
      assert.match(option.textContent!, /Replacement/);
      assert.ok(!option.textContent?.includes(view.id));
      accept("Replacement");
      assert.equal(store.selectedContainer("Panel"), view.id);
      store.invokeAction("local.openView");
      const active = document.querySelector('.workbench-quick-pick [role=option][aria-selected="true"]')!;
      assert.match(active.textContent!, /Replacement/);
      assert.equal(active.querySelector(".workbench-icon"), null, "Open View navigates, it does not toggle visible views");
      assert.ok(press("Escape"));
      assert.deepEqual(sent, [{ type: "WorkbenchLayoutUpdateMessage", snapshot: store.serializeLayout() }]);
    } finally {
      release();
    }
  } finally {
    await cleanup();
  }
});

Deno.test("View and compact menus keep closed regions and host toggles checkable", async () => {
  const { host, store, setCompact, cleanup } = mountChrome();
  const [guides, setGuides] = createSignal(false);
  const open = async (trigger: HTMLButtonElement, label: string) => {
    trigger.focus();
    assert.ok(press("ArrowDown"));
    await Promise.resolve();
    return document.querySelector(`[role="menu"][aria-label="${label}"]`)!;
  };
  const toggle = (menu: Element, name: string, checked: boolean) => {
    const item = button(name, menu);
    assert.equal(item.getAttribute("role"), "menuitemcheckbox");
    assert.equal(item.getAttribute("aria-checked"), String(checked));
    assert.equal(!!item.querySelector(".workbench-menu-check .workbench-icon"), checked);
    return item;
  };
  try {
    store.setAreaCollapsed("Panel", true);
    store.setPanelPosition("Left");
    store.addAction({
      id: "guides", title: "Show Guides", toolbar: { role: "toggle" },
      placements: [{ surface: "menubar.view", group: 5, order: 0 }, { surface: "toolbar", group: 0, order: 0 }],
    }, () => setGuides(!guides()), () => ({ checked: guides() }));
    const view = host.querySelector<HTMLButtonElement>(".workbench-menubar-trigger")!;
    const menu = await open(view, "View");
    const command = button("Command Palette", menu);
    assert.equal(command.getAttribute("role"), "menuitem");
    assert.equal(command.hasAttribute("aria-checked"), false);
    assert.equal(button("Move Panel Left", menu).getAttribute("role"), "menuitemradio");
    assert.equal(button("Move Panel Left", menu).getAttribute("aria-checked"), "true");
    assert.equal(button("Move Panel Bottom", menu).getAttribute("aria-checked"), "false");
    toggle(menu, "Toggle Zen Mode", false);
    toggle(menu, "Show Guides", false);
    toggle(menu, "Toggle Panel", false).focus();
    assert.ok(press(" "));
    assert.equal(store.panelCollapsed(), false);
    assert.equal(document.activeElement, view);

    setCompact(true);
    const navigation = button("Open navigation menu", host);
    const compact = await open(navigation, "Navigation menu");
    toggle(compact, "Show Guides", false);
    toggle(compact, "Toggle Panel", true).focus();
    assert.ok(press("Enter"));
    assert.equal(store.panelCollapsed(), true);
    const reopened = await open(navigation, "Navigation menu");
    toggle(reopened, "Toggle Panel", false);
    toggle(reopened, "Show Guides", false).click();
    assert.equal(guides(), true);
    setCompact(false);
    toggle(await open(view, "View"), "Show Guides", true);
  } finally {
    await cleanup();
  }
});

Deno.test("Menu controls are opt-in, independent of View and Help, and reset without remounting", async () => {
  const { host, store, cleanup } = mountChrome();
  try {
    store.setTitleBar({
      ...store.titleBar(), layoutControls: false, title: "Workspace",
      menus: [
        { id: "view", title: "View", surface: "menubar.view" },
        { id: "help", title: "Help", surface: "menubar.help" },
      ],
    });
    const customize = button("Customize Status Bar", host);
    assert.ok(button("Customize Layout", host));
    assert.equal(customize.hidden, false);
    assert.equal(button("Quick Open", host).querySelector(".workbench-command-center-label")?.textContent, "Workspace");

    store.setTitleBar({ ...store.titleBar(), menus: [store.titleBar().menus[0]] });
    store.setMenuControls(true);
    assert.equal(host.querySelector('button[aria-label="Customize Layout"]'), null);
    assert.equal(customize.hidden, true);
    host.querySelector<HTMLButtonElement>(".workbench-menubar-trigger")!.click();
    await Promise.resolve();
    const menu = document.querySelector('[role="menu"][aria-label="View"]')!;
    [...menu.querySelectorAll("button")].find((item) => item.textContent === "Customize Status Bar")!.click();
    await Promise.resolve();
    assert.ok(button("Connection Alerts"));
    assert.ok(press("Escape"));

    store.setMenuControls(false);
    assert.ok(button("Customize Layout", host));
    assert.equal(customize.hidden, false);
  } finally {
    await cleanup();
  }
});

Deno.test("Layout buttons follow the side bars and the independently positioned panel", async () => {
  const { host, store, cleanup } = mountChrome();
  try {
    const symbol = (area: string) =>
      button(`Toggle ${area}`, host).querySelector("[data-symbol]")?.getAttribute("data-symbol");
    store.setPanelPosition("Right");
    assert.equal(symbol("Primary Side Bar"), "dock_to_right");
    assert.equal(symbol("Secondary Side Bar"), "dock_to_left");
    assert.equal(symbol("Panel"), "dock_to_left");
    store.setSideBarPosition("Right");
    assert.equal(symbol("Primary Side Bar"), "dock_to_left");
    assert.equal(symbol("Secondary Side Bar"), "dock_to_right");
    assert.equal(symbol("Panel"), "dock_to_left");
    store.setPanelPosition("Left");
    assert.equal(symbol("Panel"), "dock_to_right");
    store.setPanelPosition("Top");
    assert.equal(symbol("Panel"), "dock_to_bottom");
    assert.ok(button("Toggle Panel", host).querySelector(".workbench-panel-icon-top"));
    store.setPanelPosition("Bottom");
    assert.equal(symbol("Panel"), "dock_to_bottom");
    assert.equal(button("Toggle Panel", host).querySelector(".workbench-panel-icon-top"), null);
  } finally {
    await cleanup();
  }
});

Deno.test("A title dock button follows its view and toggles independently of the host reveal command", async () => {
  const { host, store, viewer, setCompact, cleanup } = mountChrome();
  const id = "details";
  const side = "SecondarySideBar";
  try {
    store.setMenuControls(true);
    store.configureLayout([
      { id: "files", defaultArea: "PrimarySideBar" },
      { id: "notes", defaultArea: "PrimarySideBar" },
      { id, defaultArea: side, openByDefault: false },
      { id: "preview", defaultArea: side },
    ], [{ id: "review", defaultArea: side, views: [id, "preview"] }]);
    store.revealView("notes");
    store.openEditorTab({ id: "report", title: "Report", kind: "custom", dirty: true });
    store.setAreaCollapsed(side, true);
    store.addAction({
      id, title: "Details", shortcut: "Ctrl+4", toolbar: { role: "command" },
      placements: [{ surface: "menubar.view", group: 5, order: 0 }, { surface: "titlebar.layout", group: 1, order: 0 }],
    });
    const header = host.querySelector("header")!;
    assert.equal(header.querySelector('button[aria-label="Details"]'), null);
    store.setTitleBar({ ...store.titleBar(), layoutControls: false });
    assert.equal(header.querySelector('button[aria-label="Toggle Secondary Side Bar"]'), null);
    const toggle = button("Details", header);
    const pressed = () => toggle.getAttribute("aria-pressed");
    toggle.dispatchEvent(new MouseEvent("mouseover", { bubbles: true }));
    const hint = document.querySelector('[role="tooltip"]');
    assert.equal(hint?.textContent, "Details (Ctrl+4)");
    assert.equal(toggle.getAttribute("aria-describedby"), hint?.id);
    assert.ok(toggle.querySelector('[data-symbol="dock_to_left"]'));
    assert.equal(pressed(), "false");
    const { sent, release } = searchSession(viewer);
    try {
      toggle.click();
      assert.ok(!hint!.isConnected);
      assert.equal(store.preferredView("review"), id);
      assert.equal(pressed(), "true");
      assert.equal(document.activeElement, toggle);
      assert.deepEqual(sent, [{ type: "WorkbenchLayoutUpdateMessage", snapshot: store.serializeLayout() }]);
      const [shown, setShown] = createSignal(false);
      store.setAreaControls({ [side]: { available: () => true, visible: shown, onToggle: setShown } });
      setCompact(true);
      assert.equal(pressed(), "false", "a narrow shell can hide the saved selection");
      assert.ok(press("4", { ctrlKey: true }));
      assert.equal(pressed(), "true");
      assert.deepEqual(sent.slice(1), [{ type: "WorkbenchActionInvokeMessage", id, context: {} }]);
      store.setAreaControls({});
      setCompact(false);
    } finally {
      release();
    }
    store.revealView("preview");
    assert.equal(pressed(), "false");
    toggle.click();
    assert.equal(store.preferredView("review"), id);
    toggle.click();
    assert.equal(store.secondarySideBarCollapsed(), true);
    assert.equal(store.selectedContainer("PrimarySideBar"), "notes");
    assert.equal(store.activeEditorGroup().tabs.find((tab) => tab.id === "report")?.dirty, true);
    store.setSideBarPosition("Right");
    assert.ok(toggle.querySelector('[data-symbol="dock_to_right"]'));
    const snapshot = store.serializeLayout();
    store.moveContainer("review", "PrimarySideBar");
    assert.equal(header.querySelector('button[aria-label="Details"]'), null);
    store.restoreLayout(snapshot);
    assert.equal(button("Details", header).getAttribute("aria-pressed"), "false");
  } finally {
    await cleanup();
  }
});

Deno.test("Moving commands to the editor keeps one customizable toolbar and live viewport choices", async () => {
  const { host, store, setCompact, cleanup } = mountChrome();
  const [shown, setShown] = createSignal(false);
  try {
    store.addAction({
      id: "draw", title: "Draw", placements: [{ surface: "toolbar", group: 0, order: 0 }],
    }, () => setShown(true));
    store.addAction({
      id: "guides", title: "Guides", toolbar: { role: "toggle" },
      placements: [{ surface: "viewport.tools", group: 0, order: 0 }],
    }, () => setShown(!shown()), () => ({ checked: shown() }));
    store.setTitleBar({ ...store.titleBar(), title: "Workbench" });
    store.setEditorToolbar(true);
    store.setRemoteContextKeys({ "workbench.documentTitle": "• $(add) plan", "workbench.documentModified": true });
    const header = host.querySelector("header")!;
    const row = host.querySelector(".workbench-editor-command-bar")!;
    const quick = button("Quick Open", header);
    assert.equal(quick.querySelector(".workbench-command-center-label")?.textContent, "• $(add) plan");
    assert.match(quick.getAttribute("aria-description")!, /Modified/);
    assert.ok(!header.contains(row) && !header.contains(button("Draw", host)));
    assert.equal(host.querySelectorAll('[aria-label="Toolbar"]').length, 1);
    assert.equal(header.querySelector('button[aria-label="Help"]'), null);
    button("Hide Draw", await contextMenu(button("Draw", row))).click();
    const more = button("More Actions", row);
    assert.equal(document.activeElement, more);
    more.click();
    await Promise.resolve();
    assert.equal(document.activeElement, button("Draw"), "the hidden command remains directly accessible");
    assert.equal(button("Accessibility Help").getAttribute("aria-keyshortcuts"), "Alt+F1");
    assert.equal(document.querySelector('[aria-label="Guides"], [aria-label="Show Draw"]'), null);
    button("Preferences...").click();
    await Promise.resolve();
    assert.ok(button("Theme"));
    assert.equal(button("Help").getAttribute("aria-keyshortcuts"), "Shift+/");
    button("Back to More Actions").click();
    await Promise.resolve();
    assert.equal(document.activeElement, button("Draw"));
    button("Viewport Tools...").focus();
    assert.ok(press("Enter"));
    await Promise.resolve();
    const guides = button("Guides");
    assert.equal(document.activeElement, guides);
    assert.equal(guides.getAttribute("aria-checked"), "false");
    guides.click();
    assert.ok(shown());
    assert.equal(document.activeElement, more);
    setCompact(true);
    button("Open navigation menu", row).click();
    await Promise.resolve();
    assert.ok(button("Toggle Panel"));
    button("Viewport Tools...").click();
    await Promise.resolve();
    assert.equal(button("Guides").getAttribute("aria-checked"), "true");
    button("Back to Navigation").click();
    await Promise.resolve();
    button("Customize Toolbar...").click();
    await Promise.resolve();
    assert.ok(button("Hide Panel Button"));
    button("Show Draw").click();
    assert.ok(button("Draw", row));
    await Promise.resolve();
    assert.ok(document.activeElement?.closest('[role="menu"][aria-label="Navigation menu"]'));
    assert.ok(press("Escape"));
    assert.equal(document.activeElement, button("Open navigation menu", row));
    setCompact(false);
    store.setRemoteContextKeys({});
    assert.equal(quick.querySelector(".workbench-command-center-label")?.textContent, "Workbench");
    store.setEditorToolbar(false);
    assert.ok(header.contains(button("Draw", host)));
    assert.ok(button("Help", header));
  } finally {
    await cleanup();
  }
});

Deno.test("Editor toolbar Help distinguishes the active menu, the toolbar and the shortcut reference", async () => {
  const { host, store, cleanup } = mountChrome();
  const browser = window as unknown as TestWindow;
  try {
    store.setEditorToolbar(true);
    const more = button("More Actions", host);
    more.click();
    await Promise.resolve();
    const help = button("Accessibility Help");
    help.focus();
    assert.ok(press("F1", { altKey: true }));
    await browser.happyDOM.waitUntilComplete();
    assert.match((document.activeElement as HTMLTextAreaElement).value, /^Menu\n/);
    press("Escape");
    await browser.happyDOM.waitUntilComplete();
    assert.equal(document.activeElement, help);

    assert.ok(press("Enter"));
    await browser.happyDOM.waitUntilComplete();
    assert.match((document.activeElement as HTMLTextAreaElement).value, /Focus: More Actions/);
    press("Escape");
    await browser.happyDOM.waitUntilComplete();
    assert.equal(document.activeElement, more);
    more.click();
    await Promise.resolve();
    button("Preferences...").click();
    await Promise.resolve();
    button("Help").click();
    await browser.happyDOM.waitUntilComplete();
    assert.ok(document.querySelector('.rvis-help-sections[aria-label="Shortcut reference"]'));
  } finally {
    await cleanup();
  }
});

Deno.test("Viewport tools track live choices and dismiss back to the invoking toolbar", async () => {
  const { host, store, cleanup } = mountChrome();
  const [ready, setReady] = createSignal(true);
  let rotations = 0;
  try {
    store.setEditorToolbar(true);
    store.addAction({
      id: "rotate", title: "Rotate", shortcut: "E", toolbar: { role: "choice", group: "mode" },
      placements: [{ surface: "viewport.tools", group: 0, order: 0 }],
    }, () => rotations++, () => ({ checked: true, enabled: ready(), disabledReason: ready() ? "" : "Dragging" }));
    const more = button("More Actions", host);
    more.focus();
    assert.ok(press("ArrowDown"));
    await Promise.resolve();
    assert.equal(document.activeElement, button("Viewport Tools..."));
    assert.ok(press("Enter"));
    await Promise.resolve();
    const rotate = button("Rotate");
    assert.equal(rotate.getAttribute("role"), "menuitemradio");
    assert.equal(rotate.getAttribute("aria-keyshortcuts"), "E");
    assert.equal(rotate.getAttribute("aria-checked"), "true");
    setReady(false);
    assert.equal(rotate.disabled, true);
    assert.equal(rotate.getAttribute("aria-description"), "Dragging");
    rotate.click();
    assert.equal(rotations, 0);
    await Promise.resolve();
    assert.equal(document.activeElement, button("Back to More Actions"));
    assert.ok(press("Escape"));
    assert.equal(document.activeElement, more);
    setReady(true);
    more.click();
    await Promise.resolve();
    button("Viewport Tools...").click();
    await Promise.resolve();
    assert.ok(press("Enter"));
    assert.equal(rotations, 1);

    assert.ok(store.invokeAction("local.toolbar.customize"));
    await Promise.resolve();
    assert.ok(button("Hide Command Center"));
    assert.ok(press("Escape"));
    assert.equal(document.activeElement, more);
    store.removeAction("rotate");
    more.click();
    await Promise.resolve();
    assert.equal(document.querySelector('[aria-label="Viewport Tools..."]'), null);
    assert.ok(press("Escape"));
  } finally {
    await cleanup();
  }
});

Deno.test("Editor toolbar status keeps a lost connection visible even with a hidden connection preference", async () => {
  const { viewer, host, store, cleanup } = mountChrome();
  const previous = store.preferences.values().hiddenStatus;
  try {
    store.setEditorToolbar(true);
    store.preferences.setEffective("hiddenStatus", [...previous, "local.connection"]);
    viewer.setWebsocketConnected(true);
    const slot = host.querySelector<HTMLElement>(".workbench-connection-slot")!;
    assert.ok(slot.hidden);
    assert.equal(button("Notifications", host).querySelector(".workbench-notification-label")?.textContent, "Notifications");
    button("Customize Status Bar", host).click();
    await Promise.resolve();
    assert.ok(button("Connected · Server Settings"));
    assert.ok(press("Escape"));
    viewer.setWebsocketConnected(false);
    assert.ok(!slot.hidden && !slot.inert);
    assert.match(slot.querySelector('[role="status"]')!.getAttribute("aria-label")!, /^Reconnecting/);
    viewer.setWebsocketConnected(true);
    assert.ok(slot.hidden);
  } finally {
    store.preferences.setEffective("hiddenStatus", previous);
    await cleanup();
  }
});

Deno.test("The command center and Ctrl+P merge only the configured gallery with open editors", async () => {
  const { host, viewer, store, cleanup } = mountChrome();
  const sent: unknown[] = [];
  const gallery = (id: string) => ({
    id, label: id, state: "Ready" as const, rows: [{ id: "same", title: id, depth: 0 }],
    gallery: {
      title: "Project", filterHint: `Find ${id}`, section: "Entries",
      detailsTitle: "", details: [], search: [], thumbnails: [],
    },
  });
  try {
    viewer.setLayer1Transport((message) => { sent.push(message); return true; });
    viewer.layer1State.setLayer1Active(true);
    viewer.setWebsocketConnected(true);
    store.setMenuControls(true);
    store.setCollections({ first: gallery("first"), second: gallery("second") });
    store.openEditorTab({ id: "notes", title: "Notes", kind: "custom" });
    store.setTitleBar({ ...store.titleBar(), title: "Workspace" });
    button("Quick Open", host).click();
    assert.equal(store.quickPick()?.prompt.title, "Quick Open");
    store.dismissQuickPick();

    store.setMenuControls(false);
    store.setTitleBar({ ...store.titleBar(), title: "" });
    store.setQuickOpenCollection("second");
    const search = button("Find second", host);
    assert.equal(search.querySelector(".workbench-command-center-label")?.textContent, "Find second");
    search.click();
    accept("second");
    assert.deepEqual(sent, [{ type: "WorkbenchCollectionInteractionMessage", viewId: "second", rowId: "same" }]);

    search.focus();
    assert.ok(press("p", { ctrlKey: true }));
    await Promise.resolve();
    const picker = document.querySelector('[role="dialog"][aria-label="Quick Open"]')!;
    assert.match(picker.textContent!, /second \(#same\)/);
    assert.doesNotMatch(picker.textContent!, /first \(#same\)/);
    assert.match(picker.textContent!, /Open Editors/);
    store.dismissQuickPick();
    search.click();
    store.setQuickOpenCollection("first");
    accept("second");
    assert.equal(sent.length, 1, "an old choice cannot target the new gallery even when row IDs match");
    assert.match(store.quickPick()!.error!, /target changed/);
    assert.ok(press("Escape"));
    assert.ok(button("Find first", host));
    store.setQuickOpenCollection("missing");
    assert.ok(button("Quick Open", host));
    store.setQuickOpenCollection("second");
    store.setQuickOpenCollection("");
    button("Quick Open", host).click();
    assert.equal(store.quickPick()?.prompt.title, "Quick Open");
  } finally {
    await cleanup();
  }
});

Deno.test("Quick Open checks documents across filters, keeps host scope and opens to the side only by capability", async () => {
  const { host, viewer, store, cleanup } = mountChrome();
  const { sent, release } = searchSession(viewer);
  const view = "catalog";
  const rows = [
    { id: 'a"1', title: "Alpha", depth: 0 },
    { id: "b,2", title: "Beta", depth: 0 },
    { id: "missing", title: "Offline", depth: 0, disabledReason: "File unavailable" },
  ];
  const catalog = {
    id: "documents", scope: "project:7", label: "Documents", state: "Ready" as const, rows,
    gallery: { title: "Project", section: "Documents", filterHint: "Find documents",
      details: [], detailsTitle: "", search: [["b,2", "oak grove"]] as [string, string][], thumbnails: [] },
  };
  try {
    store.setQuickOpenCollection(view);
    store.setCollections({ [view]: catalog });
    const launcher = button("Find documents", host);
    launcher.focus();
    launcher.click();
    assert.equal(document.querySelector('[aria-label="Open to the Side"]'), null);
    assert.equal(document.querySelector(".workbench-quick-pick-mark"), null);
    assert.ok(press("Enter", { ctrlKey: true }));
    assert.equal(sent.length, 0, "a missing side-open capability must not replace the active editor");
    assert.ok(press("Escape"));
    for (const kind of ["multi", "side"]) {
      store.addAction({ id: kind, title: `Open ${kind}`,
        placements: [{ surface: `quickOpen.${kind}.${view}`, group: 0, order: 0 }] });
    }
    launcher.click();
    const input = searchFor("Alpha");
    assert.equal(document.activeElement, input);
    assert.ok(press(" ", { ctrlKey: true }));
    searchFor("oak grove");
    document.querySelector<HTMLElement>(".workbench-quick-pick-mark")!.click();
    assert.equal(document.activeElement, input);
    assert.match(button("Open to the Side").title, /Ctrl\+Enter/);
    assert.ok(press("P", { ctrlKey: true, shiftKey: true }));
    assert.equal(input.value, ">");
    assert.ok(press("p", { ctrlKey: true }));
    searchFor("no matches");
    assert.match(document.querySelector(".workbench-quick-pick-footer")!.textContent!, /2 selected/);
    store.setCollections({ [view]: { ...catalog, rows: [...rows].reverse() } });
    assert.ok(press("Enter"));
    assert.deepEqual(sent, [{
      type: "WorkbenchActionInvokeMessage", id: "multi",
      context: { view, scope: catalog.scope, item: JSON.stringify(['a"1', "b,2"]) },
    }]);
    assert.equal(document.activeElement, launcher);

    launcher.click();
    searchFor("Offline");
    assert.match(document.querySelector(".workbench-quick-pick-results")!.textContent!, /File unavailable/);
    assert.ok(press("Enter"));
    assert.equal(sent.length, 1);
    searchFor("Beta");
    assert.ok(press("Enter", { ctrlKey: true }));
    assert.deepEqual(sent[1], {
      type: "WorkbenchActionInvokeMessage", id: "side", context: { view, scope: catalog.scope, item: "b,2" },
    });

    launcher.click();
    searchFor("Alpha");
    assert.ok(press(" ", { ctrlKey: true }));
    store.setCollections({ [view]: { ...catalog, scope: "project:8" } });
    assert.ok(press("Enter"));
    assert.equal(sent.length, 2, "reused row IDs in another project must not receive a batch");
    assert.ok(press("Escape"));
    assert.equal(document.activeElement, launcher);
  } finally {
    release();
    await cleanup();
  }
});

Deno.test("Quick Open ranks recent documents, visits open tabs once and respects preview opt-in", async () => {
  const { host, viewer, store, cleanup } = mountChrome();
  const { sent, release } = searchSession(viewer);
  const view = "library";
  const catalog = {
    id: view, scope: "library:42", label: "Documents", state: "Ready" as const,
    rows: [{ id: "a", title: "Atlas", depth: 0 }, { id: "b", title: "Book", depth: 0 }],
    gallery: { title: "Library", section: "Books", filterHint: "Find books",
      details: [], detailsTitle: "", search: [], thumbnails: [] },
  };
  try {
    store.setQuickOpenCollection(view);
    store.setCollections({ [view]: { ...catalog, primaryId: "b" } });
    store.setCollections({ [view]: catalog });
    store.addAction({ id: "preview", title: "Preview File",
      placements: [{ surface: `quickOpen.preview.${view}`, group: 0, order: 0 }] });
    store.preferences.setEffective("enablePreview", true);
    const launcher = button("Find books", host);
    launcher.click();
    assert.match(document.querySelector('[role="option"]')!.textContent!, /Book/);
    accept("Atlas");
    assert.deepEqual(sent, [{
      type: "WorkbenchActionInvokeMessage", id: "preview", context: { view, scope: catalog.scope, item: "a" },
    }]);
    store.openEditorTab({ id: "editor-a", title: "Atlas", kind: "custom", source: { view, item: "a" } });
    store.openEditorTab({ id: "notes", title: "Notes", kind: "custom" });
    launcher.click();
    searchFor("Atlas");
    assert.equal(store.quickPick()!.results.length, 1);
    assert.ok(press("Enter"));
    assert.equal(store.activeEditorGroup().activeTabId, "editor-a");
    assert.equal(sent.length, 1);
    store.preferences.setEffective("enablePreview", false);
    launcher.click();
    accept("Book");
    assert.deepEqual(sent[1], { type: "WorkbenchCollectionInteractionMessage", viewId: view, rowId: "b" });
    const empty = () => {
      launcher.click();
      searchFor("no such title");
      const text = document.querySelector(".workbench-quick-pick-results")!.textContent;
      store.dismissQuickPick();
      return text;
    };
    assert.equal(empty(), "No matching books");
    try {
      selectPseudoLocale((source) => source);
      assert.equal(empty(), "No matching Books", "another language keeps the host's capitals, as German nouns need");
    } finally {
      selectPseudoLocale();
    }
  } finally {
    release();
    await cleanup();
  }
});

Deno.test("Quick Open Help switches in place and ignores delayed or foreign object-search pages", async () => {
  const { host, viewer, store, cleanup } = mountChrome();
  const { sent, release } = searchSession(viewer);
  const view = "measurements";
  const scope = (text: string) => JSON.stringify(["page:8", text]);
  function page(text: string, ids: string[]) {
    store.setCollections({ [view]: {
      id: view, label: "Measurements", scope: scope(text), state: "Ready",
      rows: ids.map((id) => ({ id, title: `Feature ${id}`, depth: 0 })),
    } });
  }
  try {
    page("", ["x"]);
    const launcher = button("Quick Open", host);
    launcher.focus();
    assert.equal(press("O", { ctrlKey: true, shiftKey: true }), false);
    for (const kind of ["objects", "query"]) {
      store.addAction({ id: kind, title: `Internal ${kind}`,
        placements: [{ surface: `quickOpen.${kind}.${view}`, group: 0, order: 0 }] });
    }
    store.setRemoteActionStatuses({ objects: { enabled: false, disabledReason: "Page not ready" } });
    assert.equal(press("O", { ctrlKey: true, shiftKey: true }), false);
    launcher.click();
    searchFor("?object");
    assert.match(document.querySelector('[role="option"][aria-disabled="true"]')!.textContent!, /Page not ready/);
    assert.ok(press("Enter"));
    assert.equal(sent.length, 0);
    assert.ok(press("Escape"));
    store.clearRemoteActionStatuses();
    assert.ok(press("p", { ctrlKey: true }));
    const input = searchFor("?object");
    assert.ok(press("Enter"));
    assert.equal(input.value, "@");
    assert.equal(document.activeElement, input);
    searchFor("@11.9");
    searchFor("@12.8");
    page("11.9", ["old"]);
    assert.equal(store.quickPick()!.results.length, 0);
    page("12.8", ["x", "y"]);
    assert.deepEqual(sent, ["11.9", "12.8"].map((item) => ({
      type: "WorkbenchActionInvokeMessage", id: "query", context: { view, scope: scope(""), item },
    })));
    assert.ok(press("ArrowDown"));
    page("other client", ["z"]);
    assert.match(document.querySelector(".workbench-quick-pick-results")!.textContent!, /Edit the query/);
    assert.ok(press("Enter"));
    assert.equal(sent.length, 2, "a superseded result cannot be accepted and does not reissue a query");
    page("12.8", ["y", "x"]);
    const active = document.getElementById(input.getAttribute("aria-activedescendant")!)!;
    assert.match(active.textContent!, /Feature y/);
    assert.equal(document.activeElement, input);
    assert.ok(press("Enter"));
    assert.deepEqual(sent[2], {
      type: "WorkbenchActionInvokeMessage", id: "objects", context: { view, scope: scope("12.8"), item: "y" },
    });
    assert.equal(sent.length, 3);
    assert.ok(press("F1"));
    searchFor("Internal objects");
    assert.equal(store.quickPick()!.results.length, 0, "provider callbacks cannot be invoked as unscoped commands");
    assert.ok(press("Escape"));
    assert.equal(document.activeElement, launcher);
  } finally {
    release();
    await cleanup();
  }
});

Deno.test("Object search follows a newly drawn region in the same document but rejects a replaced target", async () => {
  const { host, viewer, store, cleanup } = mountChrome();
  const { sent, release } = searchSession(viewer);
  const view = "features";
  const tab = { id: "surface:2", viewId: "canvas", kind: "viewport2d" as const, title: "Map" };
  const page = (target: string, query: string, row?: string) => store.setCollections({ [view]: {
    id: view, label: "Features", scope: JSON.stringify([target, query]), state: row ? "Ready" : "Empty",
    rows: row ? [{ id: row, title: "Region 1", depth: 0 }] : [],
  } });
  try {
    store.openEditorTab(tab);
    for (const kind of ["objects", "query"]) {
      store.addAction({ id: kind, title: kind, placements: [
        { surface: `quickOpen.${kind}.${view}`, group: 0, order: 0 },
      ] });
    }
    page("map:2", "");
    button("Quick Open", host).focus();
    assert.ok(press("p", { ctrlKey: true }));
    const input = searchFor("@Region");
    // The draw acknowledgement can arrive after the user has already started searching.
    store.updateEditorTab(store.activeEditorGroupId(), { ...tab, dirty: true });
    page("map:2", "", "shape/1/1");
    page("map:2", "Region", "shape/1/1");
    assert.match(document.querySelector(".workbench-quick-pick-results")!.textContent!, /Region 1/);
    page("map:2", "Region", "shape/1/2");
    assert.equal(document.activeElement, input);
    assert.ok(press("Enter"));
    assert.deepEqual(sent, [
      { type: "WorkbenchActionInvokeMessage", id: "query",
        context: { view, scope: '["map:2",""]', item: "Region" } },
      { type: "WorkbenchActionInvokeMessage", id: "objects",
        context: { view, scope: '["map:2","Region"]', item: "shape/1/2" } },
    ]);
    assert.ok(press("p", { ctrlKey: true }));
    searchFor("@Region");
    page("map:3", "Region", "shape/1/2");
    assert.ok(press("Enter"));
    assert.equal(sent.length, 2, "a different document may reuse the same query and row ID");
    assert.match(document.querySelector(".workbench-quick-pick-results")!.textContent!, /target changed/);
  } finally {
    release();
    await cleanup();
  }
});

Deno.test("Workspace search distinguishes equal IDs, hides unlisted data and navigates views", async () => {
  const { host, viewer, store, cleanup } = mountChrome();
  const { sent, release } = searchSession(viewer);
  try {
    store.configureLayout([{ id: "history", defaultArea: "Panel", title: "Event History", openByDefault: false }]);
    store.setAreaCollapsed("Panel", true);
    sent.length = 0;
    const data = ["East", "West", "Private"];
    store.setCollections(Object.fromEntries(data.map((view) => [view, {
      id: view, label: view, scope: `scope:${view}`, state: "Ready" as const,
      rows: [{ id: "history", title: "Review", depth: 0 }],
    }])));
    for (const view of data.slice(0, 2)) {
      store.addAction({ id: view, title: `Visit ${view}`,
        placements: [{ surface: `quickOpen.workspace.${view}`, group: 0, order: 0 }] });
    }
    button("Quick Open", host).focus();
    assert.ok(press("t", { ctrlKey: true }));
    searchFor("#review");
    assert.equal(store.quickPick()!.results.length, 2);
    assert.ok(press("ArrowDown"));
    assert.ok(press("Enter"));
    assert.deepEqual(sent, [{
      type: "WorkbenchActionInvokeMessage", id: "West", context: { view: "West", scope: "scope:West", item: "history" },
    }]);
    assert.ok(press("p", { ctrlKey: true }));
    accept("#Event History");
    assert.equal(store.selectedContainer("Panel"), "history");
    assert.equal(store.panelCollapsed(), false);
  } finally {
    release();
    await cleanup();
  }
});

Deno.test("Go to Location validates document bounds and changes only the active camera center", async () => {
  const { host, viewer, store, cleanup } = mountChrome();
  const { sent, release } = searchSession(viewer);
  const camera = { centerX: 2, centerY: 4, zoom: 1.25, rotationDeg: 15, planeZ: 3, planeT: 4 };
  const viewId = "page:7";
  try {
    store.openEditorTab({ id: viewId, viewId: "image", kind: "viewport2d", title: "Map" });
    store.addAction({ id: "fit", title: "Fit Map",
      placements: [{ surface: "quickOpen.location.image", group: 0, order: 0 }] });
    const state = {
      viewId, revision: 1, camera, activeTool: "select" as const, unitName: "px", unitsPerWorld: 1,
      vectors: [], layers: [{
        id: "raster", label: "Map", kind: "pyramid" as const, width: 120, height: 80, pixelSize: 0.5,
        visible: true, opacity: 1, blend: "normal" as const, tileSize: 64, levelScales: [1], maxLevel: 0,
        channels: [], palette: [], outlineWidthPx: 1, tileUrlTemplate: "", revision: 1,
      }],
    };
    store.setViewport2d({ [viewId]: state });
    button("Quick Open", host).focus();
    assert.ok(press("g", { ctrlKey: true, altKey: true }));
    for (const query of [":NaN,2", ":1e2,1", ":1,2,3", ":-1,5", ":60,1", ":1 40"]) {
      searchFor(query);
      assert.ok(press("Enter"));
      assert.equal(sent.length, 0, query);
    }
    searchFor(": 25.5  4");
    store.setViewport2d({ [viewId]: { ...state, camera: { ...camera, zoom: 3 } } });
    assert.ok(press("Enter"));
    assert.deepEqual(sent, [{
      type: "WorkbenchViewport2DCommandMessage", command: "setCamera", viewId,
      camera: { ...camera, zoom: 3, centerX: 25.5, centerY: 4 },
    }]);
    assert.ok(press("p", { ctrlKey: true }));
    searchFor(":3,5");
    store.openEditorTab({ id: "different", title: "Other", kind: "custom" });
    assert.ok(press("Enter"));
    assert.equal(sent.length, 1, "coordinates must never be redirected into another active document");
  } finally {
    release();
    await cleanup();
  }
});

Deno.test("Help leaves typed question marks alone but opens on a focused title control", async () => {
  const { host, cleanup } = mountChrome();
  try {
    const input = document.createElement("input");
    host.append(input);
    input.focus();
    assert.equal(press("?", { shiftKey: true }), false);
    assert.equal(document.querySelector('[role="dialog"]'), null);
    button("Command Palette").focus();
    assert.ok(press("?", { shiftKey: true }));
    await Promise.resolve();
    assert.ok(document.querySelector(".rvis-help-sections"));
  } finally {
    await cleanup();
  }
});

Deno.test("Accessibility Help returns to the same menu item before Escape returns to the trigger", async () => {
  const { host, cleanup } = mountChrome();
  const browser = window as unknown as TestWindow;
  try {
    const view = host.querySelector<HTMLButtonElement>(".workbench-menubar-trigger")!;
    for (const trigger of [view, button("More Actions", host)]) {
      const name = trigger.getAttribute("aria-label") ?? trigger.textContent;
      trigger.focus();
      assert.ok(press("ArrowDown"), `${name}: Down opens the menu`);
      await browser.happyDOM.waitUntilComplete();
      const first = document.activeElement;
      assert.ok(first?.closest('[role="menu"]'), `${name}: opening focuses a menu item`);
      assert.ok(press("ArrowDown"), `${name}: Down navigates`);
      const invoker = document.activeElement!;
      assert.ok(invoker !== first && invoker.closest('[role="menu"]'), `${name}: another item owns focus`);
      assert.ok(press("F1", { altKey: true }), `${name}: Alt+F1 opens Accessibility Help`);
      await browser.happyDOM.waitUntilComplete();
      const reader = document.activeElement as HTMLTextAreaElement;
      assert.equal(reader.getAttribute("aria-label"), "Accessibility help text");
      assert.match(reader.value, /^Menu\n/);
      press("Escape");
      await browser.happyDOM.waitUntilComplete();
      assert.ok(document.activeElement === invoker, "the selected menu item regains focus");
      assert.equal(trigger.getAttribute("aria-expanded"), "true");
      assert.ok(press("Escape"), `${name}: Escape closes the menu`);
      assert.ok(document.activeElement === trigger, `${name}: the trigger regains focus`);
    }
  } finally {
    await cleanup();
  }
});

Deno.test("More Actions executes a hidden command, tracks enablement and restores host order", async () => {
  const { store, host, cleanup, setCompact } = mountChrome();
  try {
    const [available, setAvailable] = createSignal(true);
    const invoked: string[] = [];
    for (const [order, title] of ["Paint", "Fill", "Erase"].entries()) {
      store.addAction({
        id: `tools.${title}`, title,
        placements: [{ surface: "toolbar", group: 0, order }],
      }, () => invoked.push(title), () => ({ enabled: title !== "Fill" || available() }));
    }
    const visible = () => Array.from(host.querySelectorAll(".workbench-toolbar-commands button"),
      (node) => node.getAttribute("aria-label"));
    button("Fill").focus();
    assert.ok(press("F10", { shiftKey: true }));
    await Promise.resolve();
    assert.ok(document.activeElement === button("Hide Fill"));
    assert.ok(press("Enter"));
    assert.deepEqual(visible(), ["Paint", "Erase"]);
    assert.ok(document.activeElement === button("More Actions"));
    button("More Actions").click();
    await Promise.resolve();
    assert.ok(document.activeElement === button("Fill"));
    assert.ok(press("Enter"));
    assert.deepEqual(invoked, ["Fill"]);
    setAvailable(false);
    button("More Actions").click();
    await Promise.resolve();
    assert.ok(button("Fill").disabled);
    button("Fill").click();
    assert.deepEqual(invoked, ["Fill"]);
    button("Reset Toolbar").click();
    assert.deepEqual(visible(), ["Paint", "Fill", "Erase"]);
    setCompact(true);
    button("Open navigation menu").click();
    await Promise.resolve();
    button("Erase").click();
    assert.deepEqual(invoked, ["Fill", "Erase"]);
  } finally {
    await cleanup();
  }
});

Deno.test("Title and layout actions share More; hiding the last command-center button keeps a way back", async () => {
  const { host, store, cleanup } = mountChrome();
  try {
    const help = button("Help", host);
    const menu = await contextMenu(help);
    assert.ok(document.activeElement === button("Hide Help", menu));
    assert.ok(press("Escape"));
    assert.ok(document.activeElement === help);
    help.focus();
    assert.ok(press("ContextMenu"));
    await Promise.resolve();
    assert.ok(press("Enter"));
    assert.equal(host.querySelector('button[aria-label="Help"]'), null);
    assert.ok(document.activeElement === button("More Actions", host));
    button("Toggle Panel", host).focus();
    assert.ok(press("F10", { shiftKey: true }));
    await Promise.resolve();
    assert.ok(press("Enter"));
    assert.equal(host.querySelector('[aria-label="Toggle Panel"]'), null);
    const before = store.panelCollapsed();
    button("More Actions", host).click();
    await Promise.resolve();
    button("Toggle Panel").click();
    assert.equal(store.panelCollapsed(), !before);
    button("Customize Layout", host).click();
    await Promise.resolve();
    const panel = document.querySelector<HTMLInputElement>('input[aria-label="Panel Button"]')!;
    assert.equal(panel.checked, false);
    panel.click();
    assert.ok(button("Toggle Panel", host));
    const done = [...document.querySelectorAll<HTMLButtonElement>('[role="dialog"] button')]
      .find((item) => item.textContent === "Done")!;
    done.click();
    await (window as unknown as TestWindow).happyDOM.waitUntilComplete();
    store.setTitleBar({ ...store.titleBar(), layoutControls: false });
    store.setMenuControls(true);
    const quick = button("Quick Open", host);
    button("Hide Command Center", await contextMenu(quick)).click();
    await Promise.resolve();
    assert.equal(host.querySelector(".workbench-command-center-group"), null);
    const more = button("More Actions", host);
    assert.ok(document.activeElement === more, "hiding Command Center focuses the newly mounted More button");
    assert.ok(press("P", { ctrlKey: true, shiftKey: true }), "the hidden Command Center retains its keyboard shortcut");
    assert.ok(store.quickPick(), "the keyboard shortcut opens the command palette");
    store.dismissQuickPick();
    more.click();
    await Promise.resolve();
    button("Reset Toolbar").click();
    assert.ok(button("Quick Open", host));
    assert.ok(host.contains(document.activeElement), "resetting the last hidden title item keeps focus in the title");
  } finally {
    await cleanup();
  }
});

Deno.test("Editor visibility persists per view without moving the active choice or resetting title tools", async () => {
  const saved = new Set(Array.from({ length: localStorage.length }, (_, i) => localStorage.key(i)));
  const [view, setView] = createSignal("drawing");
  const [enabled, setEnabled] = createSignal(true);
  const invoked: string[] = [];
  const start = () => {
    const mounted = mountChrome({
      get view() { return view(); },
      bar: {
        label: "Drawing",
        tools: [
          { id: "pen", label: "Pen", checked: true, icon: "edit", toolbar: { role: "choice", group: "mode" },
            run: () => invoked.push("pen") },
          { id: "fill", label: "Fill", checked: true, icon: "add", toolbar: { role: "choice", group: "mode" },
            run: () => invoked.push("fill") },
        ],
        overflow: [{ id: "export", label: "Export", run: () => invoked.push("export") }],
      },
    });
    mounted.store.preferences.setWorkspace("ChromeDomChecks/editor");
    mounted.store.addAction({
      id: "fit", title: "$(fit_screen) Fit image", placements: [{ surface: "editor.title", group: 1, order: 0 }],
    }, ({ view }) => invoked.push(view!), () => ({ enabled: enabled() }));
    return mounted;
  };
  try {
    const first = start();
    try {
      button("Hide Help", await contextMenu(button("Help", first.host))).click();
      const menu = await contextMenu(button("Pen", first.host));
      assert.ok(document.activeElement === button("Hide Pen", menu));
      assert.equal(menu.querySelector('[aria-label="Hide Export"]'), null);
      assert.ok(press("Enter"));
      assert.ok(document.activeElement === button("More tools", first.host));
      assert.equal(first.host.querySelector('[aria-label="Pen"]'), null);
      assert.equal(button("Fill", first.host).getAttribute("aria-pressed"), "false");
      button("Fit image", first.host).focus();
      assert.ok(press("F10", { shiftKey: true }));
      await Promise.resolve();
      assert.ok(press("Enter"));
      setView("other");
      assert.ok(button("Pen", first.host) && button("Fit image", first.host));
      setView("drawing");
    } finally {
      await first.cleanup();
    }
    const second = start();
    try {
      assert.equal(second.host.querySelector('[aria-label="Pen"], [aria-label="Fit image"]'), null);
      const more = button("More tools", second.host);
      more.focus();
      assert.ok(press("ArrowDown"));
      await Promise.resolve();
      assert.equal(button("Pen").getAttribute("aria-checked"), "true");
      setEnabled(false);
      assert.ok(button("Fit image").disabled);
      setEnabled(true);
      button("Fit image").click();
      assert.deepEqual(invoked, ["drawing"]);
      more.click();
      await Promise.resolve();
      button("Show Pen").click();
      assert.ok(document.activeElement === more);
      assert.equal(button("Pen", second.host).getAttribute("aria-pressed"), "true");
      more.click();
      await Promise.resolve();
      button("Reset Editor Toolbar").click();
      assert.ok(button("Fit image", second.host));
      assert.equal(second.host.querySelector('[aria-label="Help"]'), null);
    } finally {
      await second.cleanup();
    }
  } finally {
    for (let i = localStorage.length - 1; i >= 0; i--) {
      const key = localStorage.key(i)!;
      if (!saved.has(key)) localStorage.removeItem(key);
    }
  }
});

Deno.test("Status items can be hidden by keyboard, stay hidden after remount and can be restored", async () => {
  const saved = new Set(Array.from({ length: localStorage.length }, (_, i) => localStorage.key(i)));
  const start = () => {
    const mounted = mountChrome();
    mounted.store.preferences.setWorkspace("ChromeDomChecks/status");
    mounted.store.setStatusBarItems([
      { id: "progress", text: "Build progress", alignment: "right", command: "local.quickOpen" },
      { id: "document", text: "Report", alignment: "left" },
    ]);
    return mounted;
  };
  try {
    const first = start();
    try {
      button("Build progress", first.host).focus();
      assert.ok(press("F10", { shiftKey: true }));
      await Promise.resolve();
      assert.ok(press("ArrowDown"));
      const choice = button("Build progress", document.querySelector('[role="menu"]')!);
      assert.ok(document.activeElement === choice);
      assert.ok(press(" "));
      await first.store.preferences.flushStorage();
      const hidden = button("Build progress", document.querySelector('[role="menu"]')!);
      assert.equal(hidden.getAttribute("aria-checked"), "false");
      assert.ok(document.activeElement === hidden);
      assert.equal(first.host.querySelector('[aria-label="Build progress"]'), null);
      assert.ok(first.host.textContent?.includes("Report"));
      assert.ok(press("Escape"));
      assert.ok(document.activeElement === button("Customize Status Bar"));
    } finally {
      await first.cleanup();
    }
    const second = start();
    try {
      assert.equal(second.host.querySelector('[aria-label="Build progress"]'), null);
      button("Customize Status Bar").click();
      await Promise.resolve();
      button("Build progress").click();
      assert.ok(button("Build progress", second.host));
    } finally {
      await second.cleanup();
    }
  } finally {
    for (let i = localStorage.length - 1; i >= 0; i--) {
      const key = localStorage.key(i)!;
      if (!saved.has(key)) localStorage.removeItem(key);
    }
  }
});

Deno.test("Status customization can hide the bell, run hidden commands and recover from an empty bar", async () => {
  const { host, store, cleanup } = mountChrome();
  try {
    let runs = 0;
    store.addAction({ id: "save", title: "Save", placements: [] }, () => runs++);
    store.setStatusBarItems([{ id: "save", text: "Save changes", alignment: "left", command: "save" }]);
    const popup = await contextMenu(button("Notification Center", host));
    button("Notification Center", popup).click();
    button("Save changes", popup).click();
    assert.equal(host.querySelector(".workbench-notification-trigger"), null);
    assert.equal(host.querySelector('[aria-label="Save changes"]'), null);
    button("Run Save changes", popup).click();
    assert.equal(runs, 1);
    assert.ok(document.activeElement === button("Customize Status Bar", host));
    button("Customize Status Bar", host).click();
    await Promise.resolve();
    button("Show All Status Items").click();
    assert.ok(button("Save changes", host));
    assert.ok(button("Notification Center", host));
  } finally {
    await cleanup();
  }
});

Deno.test("Status packing keeps whole labels on both sides and routes overflow commands separately", async () => {
  const { host, store, cleanup } = mountChrome();
  try {
    const [available, setAvailable] = createSignal(true);
    const calls: string[] = [];
    store.addAction({ id: "fit", title: "Fit", placements: [] }, () => calls.push("fit"), () => ({
      enabled: available(), disabledReason: available() ? undefined : "No slide open",
    }));
    const entries = [
      { id: "slide", text: "Slide", priority: 100, alignment: "left", command: "local.quickOpen" },
      { id: "tool", text: "Tool", priority: 90, alignment: "left" },
      { id: "fit", text: "Fit Slide", priority: 20, alignment: "right", command: "fit", tooltip: "Zoom to fit" },
      { id: "warning", text: "Offline", priority: 10, alignment: "left", warning: true },
    ] as const;
    store.setStatusBarItems(entries);
    const strip = host.querySelector<HTMLElement>(".workbench-status-items")!;
    const more = button("Customize Status Bar", host);
    const slide = button("Slide", strip);
    const fit = button("Fit Slide", strip);
    const tool = strip.querySelector('[aria-label="Tool"]')!;
    const warning = strip.querySelector('[aria-label="Offline"]')!;
    // Happy DOM has no layout. Supply only the available and intrinsic widths.
    let budget = 215;
    strip.getBoundingClientRect = () => new DOMRect(0, 0, budget, 22);
    const measure = (node: Element, width: number) => {
      node.closest(".workbench-status-slot")!.getBoundingClientRect = () => new DOMRect(0, 0, width, 22);
    };
    measure(slide, 65);
    measure(tool, 65);
    measure(fit, 100);
    measure(warning, 50);
    measure(strip.querySelector(".workbench-connection-slot")!, 110);
    const refresh = () => store.setStatusBarItems([...entries]);
    fit.focus();
    refresh();
    assert.ok(document.activeElement === fit, "repacking keeps focus on an action that fits");
    assert.ok(tool.closest("[inert]"), "the lower-priority left item yields to the right action");
    assert.ok(!warning.closest("[inert]") && !slide.closest("[inert]") && !fit.closest("[inert]"),
      "warning and both outer actions fit exactly");

    budget = 115;
    refresh();
    assert.ok(fit.closest("[inert]") && fit.disabled, "the overflowed action cannot receive focus");
    assert.ok(document.activeElement === more, "overflow moves focus to the menu trigger");
    assert.ok(press("Home") && document.activeElement === slide, "Home moves to the first action");
    assert.ok(press("ArrowRight") && document.activeElement === button("Notification Center"),
      "Right skips overflowed actions");
    assert.ok(press("End") && document.activeElement === more, "End reaches the trigger");
    assert.ok(press("ArrowDown"), "Down opens the menu");
    await Promise.resolve();
    const menu = document.querySelector('[role="menu"]')!;
    const run = button("Run Fit Slide", menu);
    assert.ok(document.activeElement === run, "overflow commands precede checkboxes");
    assert.equal(run.getAttribute("role"), "menuitem");
    assert.equal(run.title, "Zoom to fit");
    assert.equal(button("Fit Slide", menu).getAttribute("aria-checked"), "true");
    setAvailable(false);
    assert.ok(run.disabled);
    assert.equal(run.title, "No slide open");
    run.click();
    assert.deepEqual(calls, []);
    store.setStatusBarItems(entries.map((item) =>
      item.id === "fit" ? { ...item, text: "Fit image", tooltip: "Fit current image" } : item
    ));
    setAvailable(true);
    assert.ok(button("Run Fit image", menu) === run, "renaming preserves the live command");
    assert.equal(run.title, "Fit current image");
    run.focus();
    assert.ok(press("Enter"), "Enter runs the overflow command");
    assert.deepEqual(calls, ["fit"]);
    assert.ok(document.activeElement === more, "running the command returns focus to the trigger");

    budget = 390;
    refresh();
    assert.ok(!fit.disabled && !fit.closest("[inert]"), "widening restores the action");
    assert.ok(!tool.closest("[inert]"), "widening restores the text item");
    assert.ok(press("Home") && document.activeElement === slide, "Home still reaches the first action");
    assert.ok(press("ArrowRight"), "Right is handled after widening");
    assert.ok(document.activeElement === fit,
      `expected the restored action, focused ${document.activeElement?.getAttribute("aria-label")}`);
  } finally {
    await cleanup();
  }
});

const message: Omit<Notification, "createdAt"> = {
  id: "job", title: "Export", message: "Report saved", color: "blue",
  withCloseButton: true, loading: false, autoClose: false,
};

Deno.test("Expired notifications retain actions; dismissals and Clear All complete live entries once", async () => {
  const { notifications, cleanup } = mountChrome();
  try {
    const calls: string[] = [];
    const expiry = Promise.withResolvers<void>();
    notifications.show({
      ...message, autoClose: 0,
      onClose: () => { calls.push("expired"); expiry.resolve(); },
      action: { label: "Open Report", onClick: () => calls.push("opened") },
    });
    assert.ok(document.querySelector(".workbench-toast-stack")?.textContent?.includes(message.message));
    await expiry.promise;
    assert.equal(document.querySelector(".workbench-toast-stack .workbench-toast"), null);
    notifications.show({ ...message, id: "sync", title: "Syncing" });
    notifications.show({ ...message, id: "sync", title: "Synced", onClose: () => calls.push("closed") });
    button("Notification Center").click();
    await Promise.resolve();
    const center = document.querySelector(".workbench-notification-center")!;
    assert.deepEqual(Array.from(center.querySelectorAll("strong"), (node) => node.textContent), ["Synced", "Export"]);
    button("Open Report", center).click();
    assert.deepEqual(calls, ["expired", "opened"]);
    button("Clear notification: Synced", center).click();
    assert.deepEqual(calls, ["expired", "opened", "closed"]);
    assert.ok(center.textContent?.includes("No notifications"));
    notifications.show({ ...message, onClose: () => calls.push("cleared") });
    notifications.show({ ...message, id: "log" });
    button("Clear All", center).click();
    notifications.update({ ...message, title: "Late progress" });
    assert.deepEqual(calls, ["expired", "opened", "closed", "cleared"]);
    assert.equal(notifications.history.length, 0);
    assert.equal(notifications.notifications.length, 0);
    assert.ok(button("Clear All", center).disabled);
  } finally {
    await cleanup();
  }
});

Deno.test("A notification action may replace itself; history eviction retires callbacks once", async () => {
  const { notifications, store, cleanup } = mountChrome();
  try {
    let closed = 0;
    notifications.show({
      ...message,
      action: {
        label: "Retry",
        onClick: () => notifications.show({
          ...message, title: "Retrying", loading: true, onClose: () => closed++,
        }),
      },
    });
    button("Retry").click();
    assert.equal(notifications.history[0].title, "Retrying");
    assert.equal(notifications.notifications[0].title, "Retrying");
    store.preferences.set("doNotDisturb", true);
    for (let index = 0; index < 100; index++) {
      notifications.show({ ...message, id: String(index) });
    }
    assert.equal(closed, 1);
    assert.equal(notifications.history[0].id, "0");
    assert.equal(notifications.history.at(-1)!.id, "99");
    notifications.clear();
    assert.equal(closed, 1);
  } finally {
    await cleanup();
  }
});

Deno.test("Do Not Disturb mutes routine toasts without replaying them or silencing errors", async () => {
  const { notifications, store, cleanup } = mountChrome();
  try {
    store.preferences.set("doNotDisturb", false, "workspace");
    notifications.show(message);
    button("Notification Center").click();
    await Promise.resolve();
    button("Do Not Disturb").click();
    assert.equal(button("Do Not Disturb").getAttribute("aria-pressed"), "true");
    assert.ok(button("Notification Center").textContent?.includes("DND"));
    button("Close").click();
    await Promise.resolve();
    notifications.show({ ...message, id: "routine", message: "Upload complete" });
    assert.equal(document.querySelector(".workbench-toast-stack .workbench-toast"), null);
    notifications.show({ ...message, id: "error", color: "red", message: "Transfer failed" });
    assert.ok(document.querySelector('.workbench-toast-stack [role="alert"]')?.textContent?.includes("Transfer failed"));
    button("Close notification").click();
    button("Notification Center").click();
    await Promise.resolve();
    const center = document.querySelector(".workbench-notification-center")!;
    assert.ok(center.textContent?.includes("Upload complete"));
    assert.ok(center.textContent?.includes("Report saved"));
    assert.ok(!center.textContent?.includes("Transfer failed"));
    button("Do Not Disturb").click();
    button("Close").click();
    await Promise.resolve();
    notifications.update({ ...message, id: "routine", message: "Done" });
    assert.equal(document.querySelector(".workbench-toast-stack .workbench-toast"), null);
    assert.ok(!button("Notification Center").textContent?.includes("DND"));
    notifications.show({ ...message, id: "new", message: "Saved again" });
    assert.ok(document.querySelector(".workbench-toast-stack")?.textContent?.includes("Saved again"));
  } finally {
    await cleanup();
  }
});
