import { strict as assert } from "node:assert";
import { createSignal } from "solid-js";
import { WorkbenchActivityBar } from "../components/WorkbenchActivityBar.tsx";
import { WorkbenchEditorArea } from "../components/WorkbenchEditorArea.tsx";
import { WorkbenchPanelArea } from "../components/WorkbenchPanelArea.tsx";
import { WorkbenchQuickPick } from "../components/WorkbenchQuickPick.tsx";
import { createWorkbenchStore } from "../workbenchStore.ts";
import { ViewLayout } from "../viewLayout.ts";
import AppShell from "./AppShell.tsx";
import { useLayoutCommands } from "./layoutCommands.ts";
import { useShellLayoutState } from "./useShellLayoutState.ts";
import { createAreaTabs, WorkbenchViewContainer } from "../components/WorkbenchViewContainer.tsx";
import { mount, press } from "./layoutBehaviorHarness.tsx";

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
