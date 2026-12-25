import { strict as assert } from "node:assert";
import { createSignal } from "solid-js";
import { WorkbenchActivityBar } from "../components/WorkbenchActivityBar.tsx";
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
import { mount, keydown, press } from "./layoutBehaviorHarness.tsx";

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
