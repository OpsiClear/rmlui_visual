import { strict as assert } from "node:assert";
import type { Window as TestWindow } from "npm:happy-dom@20.8.9";
import { createSignal, type JSX } from "solid-js";
import { render } from "solid-js/web";
import { WorkbenchActivityBar } from "../components/WorkbenchActivityBar.tsx";
import { WorkbenchEditorArea } from "../components/WorkbenchEditorArea.tsx";
import { WorkbenchPanelArea } from "../components/WorkbenchPanelArea.tsx";
import { WorkbenchQuickPick } from "../components/WorkbenchQuickPick.tsx";
import { WorkbenchTitleBar } from "../components/WorkbenchTitleBar.tsx";
import { bindWorkbenchShortcuts } from "../shortcutDispatcher.ts";
import { useWorkbenchAppearance } from "../workbenchAppearance.ts";
import { createWorkbenchStore } from "../workbenchStore.ts";
import { ViewLayout } from "../viewLayout.ts";
import AppShell from "./AppShell.tsx";
import { CustomizeLayout } from "./CustomizeLayout.tsx";
import { useLayoutCommands } from "./layoutCommands.ts";
import { useShellLayoutState } from "./useShellLayoutState.ts";
import { createAreaTabs, SideBarTabs, WorkbenchViewContainer } from "../components/WorkbenchViewContainer.tsx";

function mount(component: () => JSX.Element) {
  const host = document.createElement("div");
  document.body.append(host);
  const dispose = render(component, host);
  return {
    host,
    cleanup: async () => {
      dispose();
      host.remove();
      await (window as unknown as TestWindow).happyDOM.waitUntilComplete();
    },
  };
}

function keydown(key: string, options: KeyboardEventInit = {}) {
  const event = new KeyboardEvent("keydown", { key, bubbles: true, cancelable: true, ...options });
  document.activeElement!.dispatchEvent(event);
  return event.defaultPrevented;
}

function press(key: string, options?: KeyboardEventInit) {
  assert.ok(keydown(key, options), `expected ${key} to be handled`);
}

Deno.test("Inset sidebars follow the host flag and text size, not title and status bar heights", async () => {
  const store = createWorkbenchStore();
  const { host, cleanup } = mount(() => {
    useWorkbenchAppearance(store);
    const layout = useShellLayoutState({
      store, messageSource: "websocket", hasSideRail: () => false,
      primaryAvailable: () => true, secondaryAvailable: () => false,
      hasFallbackControls: () => false, showPanel: () => false,
    });
    return (
      <AppShell
        leftPanelWidth={layout.leftPanelWidth()} rightPanelWidth={layout.rightPanelWidth()}
        sideBarSashPx={layout.sideBarSashPx()} leftPanel={<aside />} canvas={null}
      />
    );
  });
  try {
    const workspace = host.querySelector<HTMLElement>(".app-workspace-area")!;
    const sash = () => workspace.style.getPropertyValue("--sidebar-sash");
    store.setTitleBarHeightDp(28);
    store.setStatusBarHeightDp(28);
    assert.equal(sash(), "");
    store.setInsetSidebars(true);
    const inset = sash();
    assert.ok(Number.parseFloat(inset) > 0);
    store.setTitleBarHeightDp(0);
    store.setStatusBarHeightDp(0);
    assert.equal(sash(), inset);
    const size = (name: string) => Number.parseFloat(document.documentElement.style.getPropertyValue(name));
    store.preferences.set("textSize", 0.9);
    const body = size("--font-inset-body");
    const caption = size("--font-inset-caption");
    store.preferences.set("textSize", 1.2);
    assert.ok(Math.abs(size("--font-inset-body") / body - 1.2 / 0.9) < 0.001);
    assert.ok(Math.abs(size("--font-inset-caption") / caption - 1.2 / 0.9) < 0.001);
    assert.equal(sash(), inset);
    store.setInsetSidebars(false);
    assert.equal(sash(), "");
  } finally {
    await cleanup();
  }
});

Deno.test("dock shortcuts follow the visible drawer, effective keybinding and modal owner", async () => {
  const store = createWorkbenchStore();
  const layout = new ViewLayout([
    { id: "files", defaultArea: "PrimarySideBar" },
    { id: "outline", defaultArea: "SecondarySideBar" },
    { id: "console", defaultArea: "Panel" },
  ]);
  layout.setPanelPosition("Right");
  layout.setExtent("Panel", { fraction: 0.3, maximized: true });
  store.replaceLayout(layout);
  const [compact, setCompact] = createSignal(false);
  const { host, cleanup } = mount(() => {
    const ui = useLayoutCommands(store);
    const shell = useShellLayoutState({
      store, messageSource: "websocket", hasSideRail: () => false,
      primaryAvailable: () => store.hasView("files"), secondaryAvailable: () => store.hasView("outline"),
      hasFallbackControls: () => false, showPanel: () => !!store.selectedContainer("Panel"),
    });
    return (
      <AppShell
        leftPanelWidth={shell.leftPanelWidth()}
        rightPanelWidth={shell.rightPanelWidth()}
        drawer={shell.drawer()}
        zenMode={ui.zenMode()}
        topBar={<WorkbenchTitleBar store={store} compact={compact()} />}
        leftPanel={shell.primaryVisible() ? <aside tabIndex={-1} aria-label="Files" /> : undefined}
        rightPanel={shell.secondaryVisible() ? <aside tabIndex={-1} aria-label="Outline" /> : undefined}
        canvas={<input />}
      />
    );
  });
  const unbind = bindWorkbenchShortcuts(store, document, () => true);
  const chord = (key: string, options?: KeyboardEventInit) => keydown(key, { ctrlKey: true, ...options });
  const toggle = (name: string) => host.querySelector<HTMLButtonElement>(`button[aria-label="Toggle ${name}"]`)!;
  try {
    const primary = toggle("Primary Side Bar");
    const secondary = toggle("Secondary Side Bar");
    const panel = toggle("Panel");
    assert.equal(primary.getAttribute("aria-pressed"), "false");
    primary.focus();
    const tooltip = () => document.querySelector('[role="tooltip"]');
    assert.equal(tooltip()?.textContent, "Toggle Primary Side Bar (Ctrl+B)");
    assert.equal(primary.getAttribute("aria-describedby"), tooltip()?.id);
    press("Escape");
    assert.equal(tooltip(), null);
    assert.equal(document.activeElement, primary);
    assert.ok(!store.primarySideBarCollapsed() && chord("b"));
    assert.equal(document.activeElement?.getAttribute("aria-label"), "Files");
    assert.equal(primary.getAttribute("aria-pressed"), "true");
    assert.ok(chord("b", { altKey: true }));
    assert.equal(document.activeElement?.getAttribute("aria-label"), "Outline");
    assert.equal(primary.getAttribute("aria-pressed"), "false");
    assert.equal(secondary.getAttribute("aria-pressed"), "true");
    assert.ok(!store.primarySideBarCollapsed());
    assert.ok(store.revealView("console"));
    assert.equal(host.querySelector(".app-side-drawer"), null);
    assert.ok(chord("j"));
    assert.equal(panel.getAttribute("aria-pressed"), "false");
    assert.ok(!chord("j", { repeat: true }) && store.panelCollapsed());
    assert.ok(store.preferences.setShortcut("workbench.action.togglePanel", "Ctrl+Alt+J"));
    assert.equal(panel.getAttribute("aria-keyshortcuts"), "Control+Alt+J");
    panel.dispatchEvent(new MouseEvent("mouseover", { bubbles: true }));
    assert.equal(tooltip()?.textContent, "Toggle Panel (Ctrl+Alt+J)");
    assert.equal(panel.getAttribute("aria-describedby"), tooltip()?.id);
    panel.dispatchEvent(new MouseEvent("mouseout", { bubbles: true }));
    assert.ok(!chord("j") && store.panelCollapsed());
    host.querySelector("input")!.focus();
    assert.ok(!chord("j", { altKey: true }) && store.panelCollapsed());
    primary.focus();
    store.invokeAction("workbench.action.showCommands");
    assert.ok(!chord("j", { altKey: true }) && store.panelCollapsed());
    store.dismissQuickPick();
    assert.ok(chord("j", { altKey: true }) && !store.panelCollapsed());
    assert.ok(chord("z", { altKey: true }));
    assert.equal(panel.getAttribute("aria-pressed"), "false");
    assert.ok(chord("j", { altKey: true }) && !store.zenMode());
    assert.equal(panel.getAttribute("aria-pressed"), "true");
    store.replaceLayout(new ViewLayout());
    assert.ok(primary.disabled && secondary.disabled && panel.disabled);
    assert.ok(!chord("b") && !chord("j", { altKey: true }));
    assert.equal(panel.getAttribute("aria-pressed"), "false");
    setCompact(true);
    assert.equal(toggle("Panel"), null);
  } finally {
    unbind();
    await cleanup();
  }
});

Deno.test("host shortcuts cannot steal F6 between Quick Open and the activity rail", async () => {
  const store = createWorkbenchStore();
  store.configureLayout([{ id: "files", title: "Files", defaultArea: "PrimarySideBar" }]);
  const invoked: string[] = [];
  for (const [id, shortcut] of [["export", "F6"], ["import", "Shift + f6"]]) {
    store.addAction({ id, title: id, shortcut, placements: [] }, () => invoked.push(id));
  }
  // Studio can register the command listener before the shell mounts.
  const unbind = bindWorkbenchShortcuts(store, document, () => true);
  const { host, cleanup } = mount(() => <>
    <AppShell
      leftPanelWidth="0px" rightPanelWidth="0px" canvas={null}
      topBar={<WorkbenchTitleBar store={store} />}
      activityBar={<WorkbenchActivityBar store={store} />}
    />
    <WorkbenchQuickPick store={store} />
  </>);
  try {
    for (const node of host.querySelectorAll(".app-top-bar-area, .app-activity-bar-area, button")) {
      Object.defineProperties(node, { offsetWidth: { value: 48 }, offsetHeight: { value: 32 } });
    }
    const files = host.querySelector<HTMLButtonElement>('[data-container-id="files"]')!;
    const palette = host.querySelector<HTMLButtonElement>(".workbench-command-palette")!;
    const launcher = host.querySelector<HTMLButtonElement>(".workbench-quick-open")!;
    palette.focus();
    files.focus();
    press("F6", { shiftKey: true });
    assert.ok(document.activeElement === palette);
    launcher.focus();
    launcher.click();
    const input = document.querySelector('[role="dialog"] [role="combobox"]');
    assert.ok(input && document.activeElement === input);
    press("F6");
    assert.ok(document.activeElement === input);
    press("Escape");
    assert.ok(document.activeElement === launcher);
    press("F6");
    assert.ok(document.activeElement === files);
    press("F6", { shiftKey: true });
    assert.ok(document.activeElement === launcher && !store.quickPick());
    assert.deepEqual(invoked, []);
    assert.equal(store.describeAction("export")!.definition.shortcut, undefined);
    assert.ok(store.preferences.setShortcut("export", "Ctrl+F6"));
    press("F6", { ctrlKey: true });
    assert.deepEqual(invoked, ["export"]);
  } finally {
    unbind();
    await cleanup();
  }
});

Deno.test("Command Palette borrows field focus without taking typing or editing shortcuts", async () => {
  const store = createWorkbenchStore();
  const { host, cleanup } = mount(() => {
    useLayoutCommands(store);
    return <><input type="number" /><WorkbenchQuickPick store={store} /></>;
  });
  const unbind = bindWorkbenchShortcuts(store, document, () => true);
  const palette = "workbench.action.showCommands";
  try {
    const field = host.querySelector("input")!;
    field.focus();
    field.value = "-2.5";
    field.dispatchEvent(new Event("input", { bubbles: true }));
    assert.ok(!keydown("F1", { isComposing: true }) && !keydown("F1", { repeat: true }));
    field.addEventListener("keydown", (event) => event.preventDefault(), { once: true });
    press("F1");
    assert.equal(store.quickPick(), null);
    host.setAttribute("role", "menu");
    assert.ok(!keydown("F1"));
    host.setAttribute("role", "dialog");
    host.setAttribute("aria-modal", "true");
    assert.ok(!keydown("p", { ctrlKey: true, shiftKey: true }));
    host.removeAttribute("aria-modal");
    host.removeAttribute("role");

    press("F1");
    const search = document.querySelector<HTMLInputElement>(".workbench-quick-pick-input")!;
    assert.equal(document.activeElement, search);
    search.value = ">Toggle Centered Layout";
    search.dispatchEvent(new Event("input", { bubbles: true }));
    press("Enter");
    assert.ok(store.preferences.values().centeredLayout);
    assert.equal(document.activeElement, field);
    press("p", { ctrlKey: true, shiftKey: true });
    assert.equal(store.quickPick()?.prefix, ">");
    press("Escape");
    assert.equal(document.activeElement, field);
    assert.equal(field.value, "-2.5");

    assert.ok(store.preferences.setShortcut(palette, "Ctrl+Shift+K"));
    assert.ok(!keydown("F1") && !keydown("p", { ctrlKey: true, shiftKey: true }));
    press("k", { ctrlKey: true, shiftKey: true });
    press("Escape");
    assert.ok(store.preferences.setShortcut(palette, "7"));
    assert.ok(!keydown("7"));
    assert.ok(store.preferences.setShortcut(palette, "Shift+P"));
    assert.ok(!keydown("P", { shiftKey: true }));
    assert.ok(store.preferences.setShortcut(palette, "Ctrl+V"));
    assert.ok(!keydown("v", { ctrlKey: true }));
    assert.ok(store.preferences.setShortcut(palette, "Meta+Shift+Z"));
    assert.ok(!keydown("z", { metaKey: true, shiftKey: true }));
    assert.equal(store.quickPick(), null);
  } finally {
    unbind();
    await cleanup();
  }
});

Deno.test("View and Command Palette share the panel header extent and reject stale maximize commands", async () => {
  const snapshots: string[] = [];
  const store = createWorkbenchStore({ onLayoutChange: (snapshot) => snapshots.push(snapshot) });
  const layout = new ViewLayout([{ id: "console", defaultArea: "Panel", openByDefault: false }]);
  layout.setPanelPosition("Left");
  layout.setCollapsed("Panel", true);
  layout.setExtent("Panel", { fraction: 0.41, maximized: false });
  store.replaceLayout(layout);
  const { host, cleanup } = mount(() => {
    useLayoutCommands(store);
    return <WorkbenchPanelArea store={store} />;
  });
  const command = (title: string) => store.actionsAt("menubar.view").find((item) => item.definition.title === title);
  try {
    const maximize = command("Maximize Panel")!;
    assert.ok(maximize.status.enabled && !command("Restore Panel"));
    const before = snapshots.length;
    store.invokeAction("workbench.action.showCommands");
    store.setQuickPickQuery("Maximize Panel");
    assert.ok(store.acceptQuickPick());
    assert.equal(snapshots.length, before + 1);
    assert.equal(store.selectedContainer("Panel"), "console");
    assert.deepEqual(store.panelExtent(), { fraction: 0.41, maximized: true });
    assert.ok(!store.invokeAction(maximize.definition.id));
    const restore = command("Restore Panel")!;
    assert.ok(restore.status.enabled && !command("Maximize Panel"));
    host.querySelector<HTMLButtonElement>('button[aria-label="Restore Panel"]')!.click();
    assert.deepEqual(store.panelExtent(), { fraction: 0.41, maximized: false });
    assert.ok(!store.invokeAction(restore.definition.id));
    store.setPanelPosition("Top");
    host.querySelector<HTMLButtonElement>('button[aria-label="Maximize Panel"]')!.click();
    assert.ok(store.invokeAction(restore.definition.id));
    assert.deepEqual(store.panelExtent(), { fraction: 0.41, maximized: false });
    store.replaceLayout(new ViewLayout());
    const empty = store.serializeLayout();
    assert.ok(!command("Maximize Panel")!.status.enabled && !store.invokeAction(maximize.definition.id));
    assert.equal(store.serializeLayout(), empty);
  } finally {
    await cleanup();
  }
});

Deno.test("Customize Layout edits live regions and resets to the host layout without losing work", async () => {
  const store = createWorkbenchStore();
  const original = new ViewLayout([
    { id: "tree", defaultArea: "PrimarySideBar" },
    { id: "inspector", defaultArea: "SecondarySideBar" },
    { id: "log", defaultArea: "Panel" },
  ]);
  original.setPanelPosition("Right");
  original.setPanelAlignment("EditorWidth");
  original.setActivityBarPosition("Top");
  original.setCollapsed("SecondarySideBar", true);
  store.replaceLayout(original);
  store.openEditorTab({ id: "notes", title: "Notes", kind: "custom", dirty: true });
  const { cleanup } = mount(() => {
    const ui = useLayoutCommands(store);
    return <CustomizeLayout store={store} open={ui.customizing()} onOpenChange={ui.setCustomizing} />;
  });
  try {
    store.invokeAction("workbench.action.showCommands");
    store.setQuickPickQuery("Customize Layout");
    assert.ok(store.acceptQuickPick());
    await Promise.resolve();
    const dialog = document.querySelector<HTMLElement>('[role="dialog"]')!;
    const choose = (label: string, value: string) => {
      const select = dialog.querySelector<HTMLSelectElement>(`select[aria-label="${label}"]`)!;
      assert.ok(!select.disabled, label);
      select.value = value;
      select.dispatchEvent(new Event("change", { bubbles: true }));
    };
    const toggle = (label: string) => {
      dialog.querySelector<HTMLInputElement>(`input[aria-label="${label}"]`)!.click();
    };
    const button = (text: string) => [...dialog.querySelectorAll("button")]
      .find((item) => item.textContent === text)!;
    const alignment = dialog.querySelector<HTMLSelectElement>('[aria-label="Panel Alignment"]')!;
    assert.ok(alignment.disabled);
    choose("Panel Position", "Top");
    choose("Panel Alignment", "Left");
    choose("Activity Bar Position", "Bottom");
    choose("Primary Side Bar Position", "Right");
    toggle("Primary Side Bar");
    toggle("Secondary Side Bar");
    toggle("Panel");
    toggle("Status Bar");
    toggle("Centered Layout");
    assert.equal(store.panelPosition(), "Top");
    assert.equal(store.panelAlignment(), "Left");
    assert.equal(store.activityBarPosition(), "Bottom");
    assert.equal(store.sideBarPosition(), "Right");
    assert.ok(store.primarySideBarCollapsed() && store.panelCollapsed());
    assert.ok(!store.secondarySideBarCollapsed());
    assert.ok(!store.preferences.values().statusBarVisible);
    assert.ok(store.preferences.values().centeredLayout);
    choose("Quick Input Position", "center");
    assert.equal(store.preferences.values().quickInput, "center");
    button("Reset Quick Input Position").click();
    assert.equal(store.preferences.values().quickInput, "top");
    assert.ok(!store.preferences.has("quickInput", "user"));
    assert.equal(store.panelPosition(), "Top");
    store.preferences.set("quickInput", "center", "user");
    store.preferences.set("quickInput", "center", "workspace");
    button("Reset Layout").click();
    assert.equal(store.serializeLayout(), original.serialize());
    assert.equal(alignment.value, "EditorWidth");
    assert.ok(alignment.disabled);
    assert.ok(store.preferences.values().statusBarVisible);
    assert.ok(!store.preferences.values().centeredLayout);
    assert.equal(store.preferences.values().quickInput, "top");
    store.preferences.reset("quickInput", "workspace");
    assert.equal(store.preferences.values().quickInput, "center");
    const group = store.editorGroups();
    assert.ok(group.kind === "leaf" && group.tabs.some((tab) => tab.id === "notes" && tab.dirty));
  } finally {
    await cleanup();
  }
});

Deno.test("bottom and compact rails keep badge descriptions, selection and arrow navigation", async () => {
  const store = createWorkbenchStore();
  store.replaceLayout(new ViewLayout([
    { id: "tree", defaultArea: "PrimarySideBar" },
    { id: "changes", defaultArea: "PrimarySideBar" },
    { id: "console", defaultArea: "Panel" },
  ]));
  store.setActivityDestinations([
    { id: "tree", title: "Project", area: "PrimarySideBar" },
    { id: "changes", title: "Changes", area: "PrimarySideBar", badge: "24" },
  ]);
  const { host, cleanup } = mount(() => {
    useLayoutCommands(store);
    return (
      <>
        <WorkbenchActivityBar store={store} />
        <WorkbenchPanelArea store={store} />
      </>
    );
  });
  try {
    store.invokeAction("local.layout.activity.Bottom");
    assert.equal(store.activityBarPosition(), "Bottom");
    const [first, second] = host.querySelectorAll<HTMLButtonElement>("nav button");
    first.focus();
    assert.ok(document.activeElement === first);
    press("ArrowLeft");
    assert.ok(document.activeElement === second);
    second.click();
    assert.equal(store.selectedContainer("PrimarySideBar"), "changes");
    assert.equal(second.getAttribute("aria-current"), "true");
    const badge = second.querySelector(".workbench-activity-badge")!;
    assert.equal(badge.textContent, "24");
    assert.ok(second.getAttribute("aria-describedby")!.split(" ").includes(badge.id));
    store.invokeAction("local.layout.compactRail");
    assert.equal(store.activityBarPosition(), "Side");
    assert.ok(store.preferences.values().compactRail);
    const rail = host.querySelector("nav")!;
    assert.ok(rail.classList.contains("workbench-activity-bar--compact"));
    assert.equal(rail.querySelector(".workbench-activity-label"), null);
    store.invokeAction("local.layout.compactRail");
    assert.ok(!rail.classList.contains("workbench-activity-bar--compact"));
    assert.equal(rail.querySelector(".workbench-activity-label"), null);
    assert.equal(second.getAttribute("aria-label"), "Changes");
    assert.equal(second.getAttribute("aria-current"), "true");
    second.focus();
    press("ArrowDown");
    assert.ok(document.activeElement === first);

    store.invokeAction("workbench.action.positionPanelTop");
    const sash = host.querySelector<HTMLElement>('[aria-label="Resize Panel"]')!;
    assert.equal(sash.getAttribute("aria-orientation"), "horizontal");
    sash.focus();
    press("ArrowDown");
    assert.equal(sash.getAttribute("aria-valuenow"), "35");
    store.invokeAction("workbench.action.positionPanelBottom");
    press("ArrowDown");
    assert.equal(sash.getAttribute("aria-valuenow"), "30");
  } finally {
    await cleanup();
  }
});

Deno.test("Open View searches moved closed panes, exits Zen and transfers focus between a drawer and Panel", async () => {
  const store = createWorkbenchStore({ initialPrimaryViewport: false });
  const layout = new ViewLayout([
    { id: "summary.one", title: "Summary", defaultArea: "Panel" },
    { id: "summary.two", title: "Summary", defaultArea: "Panel", openByDefault: false },
    { id: "labels", title: "Labels", defaultArea: "Panel" },
    { id: "private", title: "Unavailable", defaultArea: "PrimarySideBar" },
  ], [
    { id: "left", title: "Documents", defaultArea: "Panel", views: ["summary.one"] },
    { id: "right", title: "Analysis", defaultArea: "Panel", views: ["labels", "summary.two"], stacked: true },
  ]);
  layout.setContainerAvailable("private", false);
  layout.moveContainer("right", "SecondarySideBar");
  layout.setCollapsed("SecondarySideBar", true);
  layout.setViewCollapsed("summary.two", true);
  layout.setPanelPosition("Right");
  layout.setExtent("Panel", { fraction: 0.4, maximized: true });
  store.replaceLayout(layout);
  const { host, cleanup } = mount(() => {
    const ui = useLayoutCommands(store);
    const shell = useShellLayoutState({
      store, messageSource: "standalone", hasSideRail: () => false,
      primaryAvailable: () => false, secondaryAvailable: () => true,
      hasFallbackControls: () => false, showPanel: () => !!store.selectedContainer("Panel"),
    });
    return <>
      <AppShell
        leftPanelWidth={shell.leftPanelWidth()} rightPanelWidth={shell.rightPanelWidth()}
        drawer={shell.drawer()} onCloseDrawer={shell.closeDrawer}
        zenMode={ui.zenMode()} onExitZen={ui.exitZen}
        rightPanel={shell.secondaryVisible() &&
          <WorkbenchViewContainer store={store} containerId={store.selectedContainer("SecondarySideBar")} />}
        panel={<WorkbenchPanelArea store={store} />} panelSize={shell.panelSize()} panelPosition="Right" panelMaximized
        canvas={<WorkbenchEditorArea store={store} viewport={null} />}
      />
      <WorkbenchQuickPick store={store} />
    </>;
  });
  try {
    store.invokeAction("local.layout.zen");
    store.invokeAction("workbench.action.showCommands");
    store.setQuickPickQuery("Open View...");
    press("Enter");
    assert.equal(store.quickPick()?.prefix, undefined);
    assert.deepEqual(store.quickPick()?.results.filter(({ item }) => item.title === "Summary").map(
      ({ item }) => item.detail,
    ), ["Secondary Side Bar · Analysis", "Panel · Documents"]);
    assert.ok(!store.quickPick()?.results.some(({ item }) => item.title === "Unavailable"));
    store.setQuickPickQuery("Smmry Analysis");
    press("Enter");
    const drawer = host.querySelector(".app-side-drawer")!;
    assert.ok(drawer && !drawer.closest("[hidden]"));
    assert.equal(store.preferredView("right"), "summary.two");
    assert.equal(store.viewCollapsed("summary.two"), false);
    assert.equal(document.activeElement, drawer.querySelector('button[title="Summary"]'));
    assert.equal(document.activeElement?.getAttribute("aria-expanded"), "true");

    store.invokeAction("local.openView");
    store.setQuickPickQuery("Summary Documents");
    press("Enter");
    assert.equal(host.querySelector(".app-side-drawer"), null);
    const body = host.querySelector(".workbench-panel-content [role=tabpanel]")!;
    assert.equal(body.textContent, "Summary");
    assert.equal(body.closest("[inert]"), null);
    assert.equal(document.activeElement, body);
    assert.equal(store.secondarySideBarCollapsed(), false);
  } finally {
    await cleanup();
  }
});

Deno.test("rail reveals responsive-hidden and closed primary views, not other docks", async () => {
  const store = createWorkbenchStore();
  const layout = new ViewLayout([
    { id: "files", defaultArea: "PrimarySideBar" },
    { id: "hidden", defaultArea: "PrimarySideBar" },
    { id: "outline", defaultArea: "SecondarySideBar" },
    { id: "tasks", defaultArea: "Panel", openByDefault: false },
    { id: "log", defaultArea: "Panel" },
    { id: "editor", defaultArea: "Editor" },
    { id: "floating", defaultArea: "Floating" },
  ], [{ id: "empty", defaultArea: "PrimarySideBar", views: [] }]);
  layout.setContainerAvailable("hidden", false);
  layout.setCollapsed("Panel", true);
  store.replaceLayout(layout);
  store.setActivityDestinations([
    { id: "tasks", title: "Tasks", area: "PrimarySideBar", order: -1 },
    { id: "outline", title: "Outline", area: "SecondarySideBar" },
    { id: "editor", title: "Editor", area: "Editor" },
    { id: "floating", title: "Floating", area: "Floating" },
    { id: "hidden", title: "Hidden", area: "PrimarySideBar" },
    { id: "missing", title: "Missing", area: "PrimarySideBar" },
    { id: "empty", title: "Empty", area: "PrimarySideBar" },
    { id: "files", title: "Files", area: "PrimarySideBar" },
    { id: "files", title: "Duplicate", area: "PrimarySideBar" },
  ]);
  const [visible, setVisible] = createSignal(false);
  store.setAreaControls({
    PrimarySideBar: { available: () => true, visible, onToggle: setVisible },
  });
  const { host, cleanup } = mount(() => <WorkbenchActivityBar store={store} />);
  try {
    const buttons = () => [...host.querySelectorAll<HTMLButtonElement>("nav button")];
    assert.deepEqual(buttons().map((button) => button.getAttribute("aria-label")), ["Files"]);
    const [files] = buttons();
    assert.equal(store.selectedContainer("PrimarySideBar"), "files");
    assert.equal(files.getAttribute("aria-expanded"), "false");
    assert.equal(host.querySelector("nav [aria-current], nav .active"), null);
    files.click();
    assert.ok(visible() && !store.primarySideBarCollapsed());
    assert.equal(files.getAttribute("aria-current"), "true");
    assert.equal(files.getAttribute("aria-expanded"), "true");
    assert.ok(store.revealContainer("Panel", "tasks"));
    assert.equal(store.selectedContainer("Panel"), "tasks");
    assert.equal(files.getAttribute("aria-current"), "true");
    assert.deepEqual(buttons().map((button) => button.dataset.containerId), ["files"]);
    store.invokeAction("workbench.action.togglePanel");
    assert.ok(store.panelCollapsed());

    store.configureLayout((layout) => layout.close("tasks"));
    assert.ok(store.moveContainer("tasks", "PrimarySideBar"));
    assert.deepEqual(buttons().map((button) => button.getAttribute("aria-label")), ["Files", "Tasks"]);
    const tasks = buttons()[1];
    assert.equal(tasks.getAttribute("aria-expanded"), "false");
    tasks.click();
    assert.ok(store.viewLayout().open("tasks") && store.panelCollapsed());
    assert.equal(store.selectedContainer("PrimarySideBar"), "tasks");
    assert.equal(tasks.getAttribute("aria-current"), "true");
    assert.equal(files.getAttribute("aria-current"), null);
    tasks.click();
    assert.ok(!visible() && store.primarySideBarCollapsed());
    assert.equal(host.querySelector("nav [aria-current], nav .active"), null);
    assert.equal(tasks.getAttribute("aria-expanded"), "false");
  } finally {
    await cleanup();
  }
});

Deno.test("the rail returns to the section used last in a stacked container, and to a closed section's heading", async () => {
  const store = createWorkbenchStore();
  store.replaceLayout(new ViewLayout([
    { id: "tree", defaultArea: "PrimarySideBar" },
    { id: "outline", defaultArea: "PrimarySideBar" },
    { id: "find", defaultArea: "PrimarySideBar" },
  ], [
    { id: "explorer", defaultArea: "PrimarySideBar", views: ["tree", "outline"], stacked: true },
    { id: "search", defaultArea: "PrimarySideBar", views: ["find"] },
  ]));
  const { host, cleanup } = mount(() => {
    const tabs = createAreaTabs(store, "PrimarySideBar");
    return (
      <>
        <WorkbenchActivityBar store={store} />
        <WorkbenchViewContainer tabs={tabs} renderView={(id) => <input aria-label={id} />} />
      </>
    );
  });
  const open = (id: string) => {
    host.querySelector<HTMLButtonElement>(`nav [data-container-id="${id}"]`)!.click();
    return document.activeElement!.getAttribute("aria-label") ?? document.activeElement!.className;
  };
  try {
    assert.equal(open("search"), "find");
    assert.equal(open("explorer"), "tree");
    host.querySelector<HTMLInputElement>('input[aria-label="outline"]')!.focus();
    open("search");
    assert.equal(open("explorer"), "outline");
    open("search");
    store.setViewCollapsed("outline", true);
    assert.equal(open("explorer"), "workbench-section-header");
    assert.equal((document.activeElement as HTMLElement).dataset.dockView, "outline");
  } finally {
    await cleanup();
  }
});

Deno.test("rail navigation reveals clipped destinations and keeps live badges separate from Settings", async () => {
  const store = createWorkbenchStore();
  store.configureLayout([
    { id: "files", defaultArea: "PrimarySideBar", title: "Files" },
    { id: "issues", defaultArea: "PrimarySideBar", title: "Issues" },
  ]);
  const { host, cleanup } = mount(() => <WorkbenchActivityBar store={store} settingsAction="local.settings" />);
  try {
    const list = host.querySelector<HTMLElement>(".workbench-activity-views")!;
    const [files, issues] = list.querySelectorAll<HTMLButtonElement>("button");
    const settings = () => host.querySelector<HTMLButtonElement>('button[aria-label="Settings"]');
    assert.equal(settings(), null);
    let opened = 0;
    const unregister = store.registerLocalAction({
      id: "local.settings", title: "Open Settings", placements: [], shortcut: "Ctrl+,",
    }, () => opened++);
    assert.ok(settings() && !list.contains(settings()));
    Object.defineProperty(list, "clientHeight", { value: 48 });
    for (const [i, button] of [files, issues].entries()) {
      Object.defineProperties(button, {
        offsetTop: { get: () => i * 48 + (i && list.querySelector(".workbench-activity-separator") ? 8 : 0) },
        offsetHeight: { value: 48 },
      });
    }
    files.focus();
    press("End");
    assert.ok(document.activeElement === issues, "End focuses the final destination");
    assert.equal(list.scrollTop, 48);
    assert.equal(store.selectedContainer("PrimarySideBar"), "files");
    store.setActivityDestinations([
      { id: "files", title: "Files", area: "PrimarySideBar", activityGroup: "navigation" },
      { id: "issues", title: "Issues", area: "PrimarySideBar", activityGroup: "review" },
    ]);
    assert.ok(document.activeElement === issues);
    assert.equal(list.scrollTop, 56, "regrouping reveals the focused button, not the selected one");
    store.setActivityDestinations([]);
    assert.equal(list.scrollTop, 48, "removing the gap keeps the whole button visible");
    store.setCollections({
      issues: { id: "issues", label: "Issues", state: "Ready", rows: [], activityBadge: "12", activityBadgeAlert: true },
    });
    const badge = issues.querySelector(".workbench-activity-badge.alert")!;
    assert.equal(badge.textContent, "12");
    assert.ok(document.activeElement === issues, "badge updates preserve focus");
    assert.match(document.querySelector('[role="tooltip"]')!.textContent!, /Issues.*12/);
    press("Home");
    assert.ok(document.activeElement === files, "Home focuses the first destination");
    assert.equal(list.scrollTop, 0);
    store.setCollections({});
    assert.equal(issues.querySelector(".workbench-activity-badge"), null);
    settings()!.focus();
    assert.ok(document.activeElement === settings(), "Settings accepts focus");
    settings()!.click();
    assert.equal(opened, 1);
    issues.focus();
    store.configureLayout((layout) => layout.setContainerAvailable("issues", false));
    assert.ok(document.activeElement === files, "hiding the focused item returns to the active destination");
    store.configureLayout((layout) => layout.setContainerAvailable("files", false));
    assert.ok(document.activeElement === settings(), "hiding the last destination transfers focus to Settings");
    unregister();
    assert.equal(settings(), null);
  } finally {
    await cleanup();
  }
});

function box(node: Element, x: number, y: number, width: number, height: number) {
  Object.defineProperty(node, "getBoundingClientRect", {
    configurable: true, value: () => new DOMRect(x, y, width, height),
  });
}

function dockPointer(node: Element, type: string, clientX: number, clientY: number) {
  node.dispatchEvent(new PointerEvent(type, { clientX, clientY, button: 0, pointerId: 1, bubbles: true, cancelable: true }));
}

function dockClick(node: Element) {
  return node.dispatchEvent(new MouseEvent("click", { detail: 1, bubbles: true, cancelable: true }));
}

function dockCue() {
  const cues = document.querySelectorAll<HTMLElement>(".workbench-dock-drop");
  assert.ok(cues.length <= 1, "a pointer owns at most one drop preview");
  return cues.item(0);
}

Deno.test("rail groups follow visible neighbors and the divider is not an append target", async () => {
  const store = createWorkbenchStore();
  const destinations = [
    { id: "files", activityGroup: "navigation" },
    { id: "search", activityGroup: "navigation" },
    { id: "notes", activityGroup: "" },
    { id: "issues", activityGroup: "review" },
  ].map((item) => ({ ...item, title: item.id, area: "PrimarySideBar" as const }));
  store.configureLayout(destinations.map(({ id, area }) => ({ id, defaultArea: area })));
  const { host, cleanup } = mount(() => <WorkbenchActivityBar store={store} />);
  const order = () => [...host.querySelectorAll<HTMLElement>("nav button, .workbench-activity-separator")]
    .map((node) => node.dataset.containerId ?? "|");
  try {
    assert.deepEqual(order(), ["files", "search", "notes", "issues"]);
    store.setActivityDestinations(destinations.toReversed());
    assert.deepEqual(order(), ["files", "search", "notes", "issues"]);
    store.configureLayout((layout) => layout.setContainerAvailable("notes", false));
    assert.deepEqual(order(), ["files", "search", "|", "issues"]);

    const [files, search, issues] = host.querySelectorAll<HTMLButtonElement>("nav button");
    box(host.querySelector("nav")!, 0, 0, 48, 400);
    box(host.querySelector(".workbench-activity-views")!, 0, 0, 47, 400);
    box(files, 0, 0, 47, 48);
    box(search, 0, 48, 47, 48);
    box(issues, 0, 104, 47, 48);
    dockPointer(files, "pointerdown", 24, 24);
    dockPointer(files, "pointermove", 24, 100);
    assert.equal(dockCue(), null);
    dockPointer(files, "pointerup", 24, 100);
    dockClick(files);
    assert.deepEqual(order(), ["files", "search", "|", "issues"]);
    assert.ok(store.moveContainer("issues", "PrimarySideBar", "search"));
    assert.deepEqual(order(), ["files", "|", "issues", "|", "search"]);
    assert.ok(store.moveContainer("issues", "SecondarySideBar"));
    assert.deepEqual(order(), ["files", "search"]);
  } finally {
    await cleanup();
  }
});

Deno.test("rail drags commit one live reorder or dock; cancellation never activates the pressed source", async () => {
  const store = createWorkbenchStore();
  store.configureLayout([
    { id: "files", defaultArea: "PrimarySideBar" },
    { id: "search", defaultArea: "PrimarySideBar" },
    { id: "inspect", defaultArea: "SecondarySideBar" },
  ]);
  store.setActivityDestinations([{ id: "files", area: "PrimarySideBar", title: "Files" }]);
  const { host, cleanup } = mount(() => (
    <div class="app-workspace-area">
      <WorkbenchActivityBar store={store} />
      <div class="app-right-panel-area" />
    </div>
  ));
  try {
    const [files, search] = host.querySelectorAll<HTMLButtonElement>("nav button");
    box(host.firstElementChild!, 0, 0, 800, 400);
    box(host.querySelector("nav")!, 0, 0, 48, 400);
    box(host.querySelector(".workbench-activity-views")!, 0, 0, 47, 400);
    box(host.querySelector(".app-right-panel-area")!, 600, 0, 200, 400);
    box(files, 0, 0, 47, 48);
    box(search, 0, 48, 47, 48);
    const pointer = (type: string, x: number, y: number) => dockPointer(files, type, x, y);
    const original = store.serializeLayout();
    files.focus();
    pointer("pointerdown", 24, 24);
    pointer("pointermove", 24, 40);
    assert.equal(dockCue(), null, "self");
    pointer("pointermove", 24, 58);
    assert.equal(dockCue(), null, "already before Search");
    pointer("pointermove", 24, 80);
    assert.equal(dockCue()?.style.top, "96px");
    assert.equal(store.serializeLayout(), original);
    press("Escape");
    assert.equal(dockCue(), null);
    pointer("pointerup", 24, 80);
    dockClick(files);
    assert.equal(store.serializeLayout(), original);
    pointer("pointerdown", 24, 24);
    pointer("pointermove", 680, 160);
    pointer("pointercancel", 680, 160);
    assert.equal(dockCue(), null);
    assert.equal(store.serializeLayout(), original);
    pointer("pointerdown", 24, 24);
    pointer("pointermove", 24, 80);
    pointer("pointerup", 24, 80);
    dockClick(files);
    assert.deepEqual(store.containersInArea("PrimarySideBar"), ["search", "files"]);
    assert.equal(store.selectedContainer("PrimarySideBar"), "files");
    assert.ok(host.querySelectorAll("nav button")[1] === files, "reordering keeps the Files button");
    assert.ok(document.activeElement === files, "reordering preserves focus");
    pointer("pointerdown", 24, 80);
    pointer("pointermove", 680, 160);
    pointer("pointerup", 680, 160);
    dockClick(files);
    assert.equal(store.selectedContainer("SecondarySideBar"), "files");
    assert.equal(store.selectedContainer("PrimarySideBar"), "search");
    assert.ok(!files.isConnected && document.activeElement === search, "docking returns focus to the primary selection");
    assert.equal(search.getAttribute("aria-current"), "true");
    assert.equal(search.tabIndex, 0);
    store.revealContainer("SecondarySideBar", "inspect");
    files.click();
    assert.equal(store.selectedContainer("SecondarySideBar"), "inspect");
    assert.ok(store.restoreLayout(original));
    const restored = host.querySelector<HTMLButtonElement>('[data-container-id="files"]')!;
    assert.equal(restored.getAttribute("aria-current"), "true");
    assert.equal(search.getAttribute("aria-current"), null);
    press("ArrowUp");
    assert.equal(document.activeElement, restored);
    assert.equal(restored.tabIndex, 0);
    assert.equal(search.tabIndex, -1);
    restored.addEventListener("click", () => {
      store.moveContainer("files", "SecondarySideBar");
      store.revealContainer("SecondarySideBar", "inspect");
    }, { once: true });
    restored.click();
    assert.equal(store.selectedContainer("SecondarySideBar"), "inspect", "a stale click followed Files to another dock");
  } finally {
    await cleanup();
  }
});

Deno.test("container tabs without a rail use live insertion anchors and swapped, zoomed dock edges", async () => {
  const store = createWorkbenchStore();
  const layout = new ViewLayout([
    { id: "a", title: "Tools", defaultArea: "PrimarySideBar", fixedContainer: true },
    { id: "b", title: "Fixed", defaultArea: "PrimarySideBar", fixedContainer: true },
    { id: "c", title: "First", defaultArea: "SecondarySideBar" },
    { id: "d", title: "Last", defaultArea: "SecondarySideBar" },
  ], [
    { id: "tools", title: "Tools", defaultArea: "PrimarySideBar", views: ["a"] },
    { id: "fixed", title: "Fixed", defaultArea: "PrimarySideBar", views: ["b"], policy: { fixedArea: true } },
    { id: "first", title: "First", defaultArea: "SecondarySideBar", views: ["c"] },
    { id: "last", title: "Last", defaultArea: "SecondarySideBar", views: ["d"] },
  ]);
  layout.setSideBarPosition("Right");
  layout.setPanelPosition("Top");
  layout.setPanelAlignment("EditorWidth");
  layout.setCollapsed("Panel", true);
  store.replaceLayout(layout);
  store.preferences.set("zoom", 1.5);
  const { host, cleanup } = mount(() => {
    const primary = createAreaTabs(store, "PrimarySideBar");
    const secondary = createAreaTabs(store, "SecondarySideBar");
    return (
      <div class="app-workspace-area">
        <div class="app-left-panel-area"><SideBarTabs tabs={primary} /></div>
        <div class="app-right-panel-area" hidden={store.secondarySideBarCollapsed()}>
          <SideBarTabs tabs={secondary} />
        </div>
      </div>
    );
  });
  try {
    const tab = (label: string) => host.querySelector<HTMLElement>(`[role="tab"][aria-label="${label}"]`)!;
    const original = store.serializeLayout();
    box(host.firstElementChild!, 10, 20, 1000, 600);
    box(host.querySelector(".app-left-panel-area")!, 810, 20, 200, 600);
    box(host.querySelector(".app-right-panel-area")!, 10, 20, 200, 600);
    box(tab("Tools"), 810, 20, 90, 36);
    box(tab("Fixed"), 900, 20, 90, 36);
    box(tab("First"), 10, 20, 90, 36);
    box(tab("Last"), 100, 20, 90, 36);
    dockPointer(tab("Fixed"), "pointerdown", 950, 40);
    dockPointer(tab("Fixed"), "pointermove", 110, 40);
    assert.equal(dockCue(), null);
    dockPointer(tab("Fixed"), "pointerup", 110, 40);
    assert.equal(store.serializeLayout(), original);

    const tools = tab("Tools");
    dockPointer(tools, "pointerdown", 840, 40);
    dockPointer(tools, "pointermove", 500, 88);
    const panel = dockCue()!.style;
    assert.deepEqual([panel.left, panel.top, panel.width, panel.height], ["210px", "20px", "600px", "84px"]);
    dockPointer(tools, "pointermove", 110, 40);
    assert.equal(dockCue()?.style.left, "100px");
    assert.equal(store.serializeLayout(), original);
    dockPointer(tools, "pointerup", 110, 40);
    assert.deepEqual(store.containersInArea("SecondarySideBar"), ["first", "tools", "last"]);
    assert.equal(store.selectedContainer("SecondarySideBar"), "tools");
    assert.ok(store.panelCollapsed());

    assert.ok(store.restoreLayout(original));
    store.setAreaCollapsed("SecondarySideBar", true);
    const restored = tab("Tools");
    dockPointer(restored, "pointerdown", 840, 40);
    dockPointer(restored, "pointermove", 90, 250);
    assert.equal(dockCue()?.style.width, "96px");
    dockPointer(restored, "pointerup", 90, 250);
    assert.equal(store.selectedContainer("SecondarySideBar"), "tools");
  } finally {
    await cleanup();
  }
});

Deno.test("view drops reorder tabs, insert at a section and return from a fixed side mount by its merged heading", async () => {
  const store = createWorkbenchStore();
  store.replaceLayout(new ViewLayout([
    { id: "table", title: "Table", defaultArea: "Panel", moveTargets: ["stack", "slot"] },
    { id: "log", title: "Log", defaultArea: "Panel" },
    { id: "tree", title: "Tree", defaultArea: "PrimarySideBar" },
    { id: "outline", title: "Outline", defaultArea: "SecondarySideBar" },
    { id: "detail", title: "Detail", defaultArea: "SecondarySideBar" },
  ], [
    { id: "output", defaultArea: "Panel", views: ["table", "log"], policy: { fixedArea: true } },
    { id: "private", title: "Private", defaultArea: "PrimarySideBar", views: ["tree"], policy: { privateViews: true } },
    { id: "slot", title: "Side", defaultArea: "PrimarySideBar", views: [], policy: { fixedArea: true, explicitMembers: true } },
    { id: "stack", defaultArea: "SecondarySideBar", views: ["outline", "detail"], stacked: true },
  ]));
  const { host, cleanup } = mount(() => {
    const primary = createAreaTabs(store, "PrimarySideBar");
    return (
      <div class="app-workspace-area">
        <WorkbenchActivityBar store={store} />
        <div class="app-left-panel-area"><SideBarTabs tabs={primary} /></div>
        <div class="app-right-panel-area"><WorkbenchViewContainer store={store} containerId="stack" /></div>
        <div class="app-workbench-panel-area"><WorkbenchPanelArea store={store} /></div>
      </div>
    );
  });
  try {
    const tab = (name: string) => host.querySelector<HTMLElement>(`[role="tab"][aria-label="${name}"]`)!;
    const header = (name: string) => host.querySelector<HTMLElement>(`.workbench-section-header[title="${name}"]`)!;
    box(host.firstElementChild!, 0, 0, 900, 500);
    box(host.querySelector("nav")!, 0, 0, 48, 500);
    box(host.querySelector(".workbench-activity-views")!, 0, 0, 48, 450);
    box(host.querySelector("nav button")!, 0, 0, 48, 48);
    box(host.querySelector(".app-left-panel-area")!, 48, 0, 200, 350);
    box(host.querySelector(".app-right-panel-area")!, 700, 0, 200, 350);
    box(host.querySelector(".app-workbench-panel-area")!, 48, 350, 852, 150);
    box(header("Outline"), 700, 0, 200, 24);
    box(header("Detail"), 700, 170, 200, 24);
    box(tab("Table"), 48, 350, 100, 32);
    box(tab("Log"), 148, 350, 100, 32);
    dockPointer(tab("Table"), "pointerdown", 80, 366);
    dockPointer(tab("Table"), "pointermove", 155, 366);
    assert.equal(dockCue(), null, "already before Log");
    dockPointer(tab("Table"), "pointermove", 220, 366);
    assert.equal(dockCue()?.style.left, "248px");
    dockPointer(tab("Table"), "pointerup", 220, 366);
    assert.deepEqual(store.viewsInContainer("output"), ["log", "table"]);

    dockPointer(tab("Table"), "pointerdown", 210, 366);
    dockPointer(tab("Table"), "pointermove", 24, 24);
    assert.equal(dockCue(), null, "an explicit private target cannot silently redirect to Side");
    dockPointer(tab("Table"), "pointermove", 800, 173);
    assert.equal(dockCue()?.style.top, "170px");
    dockPointer(tab("Table"), "pointerup", 800, 173);
    assert.deepEqual(store.viewsInContainer("stack"), ["outline", "table", "detail"]);
    assert.equal(store.preferredView("stack"), "table");

    const table = header("Table");
    dockPointer(table, "pointerdown", 800, 100);
    dockPointer(table, "pointermove", 120, 180);
    assert.equal(dockCue()?.style.width, "200px");
    dockPointer(table, "pointerup", 120, 180);
    assert.equal(store.selectedContainer("PrimarySideBar"), "slot");
    assert.equal(store.viewContainer("table"), "slot");
    const heading = host.querySelector<HTMLElement>('[role="heading"]')!;
    dockPointer(heading, "pointerdown", 120, 15);
    dockPointer(heading, "pointermove", 400, 420);
    dockPointer(heading, "pointerup", 400, 420);
    assert.equal(store.viewContainer("table"), "output");
    assert.equal(store.preferredView("output"), "table");
    assert.equal(store.containerArea("slot"), "PrimarySideBar");
  } finally {
    await cleanup();
  }
});

Deno.test("the horizontal rail orders groups and accepts a drawer's only movable pane without moving its group", async () => {
  const store = createWorkbenchStore();
  const layout = new ViewLayout([
    { id: "tree", defaultArea: "PrimarySideBar" },
    { id: "files", defaultArea: "PrimarySideBar" },
    { id: "note", defaultArea: "SecondarySideBar", moveTargets: ["library"] },
  ], [
    { id: "library", defaultArea: "PrimarySideBar", views: ["tree"] },
    { id: "project", defaultArea: "PrimarySideBar", views: ["files"] },
    { id: "notes", defaultArea: "SecondarySideBar", views: ["note"] },
  ]);
  layout.setActivityBarPosition("Bottom");
  store.replaceLayout(layout);
  const { host, cleanup } = mount(() => {
    const secondary = createAreaTabs(store, "SecondarySideBar");
    return (
      <AppShell
        leftPanelWidth="0px" rightPanelWidth="0px" drawer="SecondarySideBar"
        activityBarPosition="Bottom" activityBar={<WorkbenchActivityBar store={store} />}
        rightPanel={<SideBarTabs tabs={secondary} />} canvas={null}
      />
    );
  });
  try {
    const [library, project] = host.querySelectorAll<HTMLElement>(".workbench-activity-views button");
    const notes = host.querySelector<HTMLElement>('.app-side-drawer :is([role="tab"], [role="heading"])')!;
    box(host.querySelector(".app-workspace-area")!, 0, 0, 540, 400);
    box(host.querySelector("nav")!, 0, 360, 540, 40);
    box(host.querySelector(".workbench-activity-views")!, 0, 360, 500, 40);
    box(host.querySelector(".app-side-drawer")!, 340, 0, 200, 360);
    box(library, 0, 360, 40, 40);
    box(project, 40, 360, 40, 40);
    box(notes, 340, 0, 100, 32);
    dockPointer(library, "pointerdown", 20, 380);
    dockPointer(library, "pointermove", 440, 340);
    assert.equal(dockCue()?.style.width, "200px", "the open drawer covers the collapsed panel edge");
    dockPointer(library, "pointermove", 70, 380);
    assert.equal(dockCue()?.style.left, "80px");
    dockPointer(library, "pointerup", 70, 380);
    assert.deepEqual(store.containersInArea("PrimarySideBar"), ["project", "library"]);
    box(library, 40, 360, 40, 40);
    box(project, 0, 360, 40, 40);
    dockPointer(notes, "pointerdown", 390, 16);
    dockPointer(notes, "pointermove", 60, 380);
    dockPointer(notes, "pointerup", 60, 380);
    assert.equal(store.viewContainer("note"), "library");
    assert.equal(store.containerArea("notes"), "SecondarySideBar");
    assert.deepEqual(store.containersInArea("PrimarySideBar"), ["project", "library"]);
  } finally {
    await cleanup();
  }
});

Deno.test("an interrupted tab gesture never commits or clicks through, but the next click still activates", async () => {
  const store = createWorkbenchStore();
  store.configureLayout([
    { id: "one", defaultArea: "Panel" },
    { id: "two", defaultArea: "Panel" },
  ], [{ id: "output", defaultArea: "Panel", views: ["one", "two"] }]);
  const { host, cleanup } = mount(() => <WorkbenchPanelArea store={store} />);
  const original = store.serializeLayout();
  const dialog = document.createElement("dialog");
  function start() {
    const [one, two] = host.querySelectorAll<HTMLElement>('[role="tab"]');
    box(one.closest('[role="tablist"]')!, 0, 0, 200, 32);
    box(one, 0, 0, 100, 32);
    box(two, 100, 0, 100, 32);
    dockPointer(one, "pointerdown", 50, 16);
    dockPointer(one, "pointermove", 175, 16);
    assert.ok(dockCue());
    return { one, two };
  }
  try {
    for (const reason of ["blur", "capture", "echo", "picker", "modal", "reflow"]) {
      const { one, two } = start();
      if (reason === "blur") host.ownerDocument.defaultView!.dispatchEvent(new Event("blur"));
      if (reason === "capture") dockPointer(one, "lostpointercapture", 175, 16);
      if (reason === "echo") assert.ok(store.restoreLayout(original));
      if (reason === "picker") store.invokeAction("workbench.action.showCommands");
      if (reason === "modal") {
        dialog.open = true;
        document.body.append(dialog);
        await (window as unknown as TestWindow).happyDOM.waitUntilComplete();
      }
      if (reason === "reflow") box(two, 100, 0, 180, 32);
      else assert.equal(dockCue(), null, reason);
      dockPointer(one, "pointerup", 175, 16);
      dockClick(two);
      dialog.remove();
      store.dismissQuickPick();
      assert.equal(dockCue(), null);
      assert.equal(store.serializeLayout(), original, reason);
    }
    const { two } = start();
    press("Escape");
    two.click();
    assert.equal(store.preferredView("output"), "two", "keyboard activation is not a pointer click");
    assert.ok(store.restoreLayout(original));
    const second = host.querySelectorAll<HTMLElement>('[role="tab"]')[1];
    dockPointer(second, "pointerdown", 140, 16);
    dockPointer(second, "pointerup", 143, 16);
    dockClick(second);
    assert.equal(store.preferredView("output"), "two");
    start();
  } finally {
    dialog.remove();
    await cleanup();
  }
  assert.equal(dockCue(), null, "unmount removes the cue");
  assert.equal(dockClick(document.body), false, "unmount cannot click through to the workspace");
});

Deno.test("Zen Mode defers Escape to Quick Input, restores chrome and focus, and keeps independent centering", async () => {
  const store = createWorkbenchStore();
  store.setActivityBarPosition("Bottom");
  store.setAreaCollapsed("SecondarySideBar", true);
  store.resizePanel(0.42);
  store.splitEditorGroup("horizontal");
  store.openEditorTab({ id: "notes", title: "Notes", kind: "custom" });
  store.resizeEditorSplit(store.editorGroups().id, 0.38);
  const before = store.serializeLayout();
  const groups = structuredClone(store.editorGroups());
  const { host, cleanup } = mount(() => {
    const layout = useLayoutCommands(store);
    return (
      <>
        <AppShell
          leftPanelWidth="230px"
          rightPanelWidth="0px"
          zenMode={layout.zenMode()}
          onExitZen={layout.exitZen}
          centeredLayout={store.preferences.values().centeredLayout}
          leftPanel={<input aria-label="Explorer filter" />}
          panelSize="42%"
          panel={<WorkbenchPanelArea store={store} />}
          canvas={<WorkbenchEditorArea store={store} viewport={<canvas />} />}
        />
        <WorkbenchQuickPick store={store} />
      </>
    );
  });
  try {
    const filter = host.querySelector<HTMLInputElement>('[aria-label="Explorer filter"]')!;
    filter.value = "draft";
    filter.focus();
    store.invokeAction("workbench.action.showCommands");
    store.setQuickPickQuery("Toggle Zen Mode");
    press("Enter");
    await Promise.resolve();
    assert.ok(filter.closest("[hidden]"));
    assert.ok(document.activeElement?.closest(".workbench-editor-group.active"));
    store.invokeAction("local.layout.centered");
    store.invokeAction("workbench.action.showCommands");
    press("Escape");
    assert.equal(store.quickPick(), null);
    assert.ok(filter.closest("[hidden]"), "dismissing the palette must not leave Zen Mode");
    press("Escape");
    assert.ok(!filter.closest("[hidden]"));
    assert.ok(document.activeElement === filter);
    assert.equal(filter.value, "draft");
    assert.equal(store.serializeLayout(), before);
    assert.deepEqual(store.editorGroups(), groups);
    assert.ok(store.preferences.values().centeredLayout);
    store.invokeAction("local.layout.centered");
    assert.ok(!store.preferences.values().centeredLayout);
    assert.ok(!filter.closest("[hidden]"));
  } finally {
    await cleanup();
  }
});
