import AppShell from "../layout/AppShell.tsx";
import { strict as assert } from "node:assert";
import { type Window as TestWindow } from "npm:happy-dom@20.8.9";
import { createSignal, Show } from "solid-js";
import { WorkbenchActivityBar } from "../components/WorkbenchActivityBar.tsx";
import { WorkbenchPanelArea } from "../components/WorkbenchPanelArea.tsx";
import { createAreaTabs, SideBarTabs, WorkbenchViewContainer } from "../components/WorkbenchViewContainer.tsx";
import { ViewLayout } from "../viewLayout.ts";
import { createWorkbenchStore } from "../workbenchStore.ts";
import { useWorkbenchAppearance } from "../workbenchAppearance.ts";
import { mount, selectedPanel, tabKey } from "./workbenchViewsHarness.tsx";

Deno.test("WorkbenchActivityBar follows live primary placement independently of the secondary toggle", () => {
  const store = createWorkbenchStore();
  store.replaceLayout(
    new ViewLayout([
      { id: "v.proj", defaultArea: "PrimarySideBar", title: "Project", openByDefault: true },
      { id: "v.ann", defaultArea: "PrimarySideBar", title: "Objects", openByDefault: true },
      { id: "v.sel", defaultArea: "SecondarySideBar", title: "Selection", openByDefault: true },
    ], [
      { id: "c.proj", defaultArea: "PrimarySideBar", views: ["v.proj"], title: "Project" },
      { id: "c.ann", defaultArea: "PrimarySideBar", views: ["v.ann"], title: "Objects" },
      { id: "c.sel", defaultArea: "SecondarySideBar", views: ["v.sel"], title: "Selection" },
    ]),
  );
  store.setActivityDestinations([
    { id: "c.proj", area: "PrimarySideBar", title: "Project", icon: "folder_open" },
    { id: "c.ann", area: "PrimarySideBar", title: "Objects", icon: "layers" },
    { id: "c.sel", area: "SecondarySideBar", title: "Selection", icon: "tune" },
  ]);
  const { host, cleanup } = mount(() => <WorkbenchActivityBar store={store} />);
  try {
    const items = () => [...host.querySelectorAll<HTMLButtonElement>(".workbench-activity-item")];
    assert.deepEqual(items().map((el) => el.getAttribute("aria-label")), ["Project", "Objects"]);
    const checkCurrent = (id?: string) => {
      for (const item of items()) {
        const current = item.dataset.containerId === id;
        assert.equal(item.classList.contains("active"), current);
        assert.equal(item.getAttribute("aria-current"), current ? "true" : null);
        assert.equal(item.getAttribute("aria-expanded"), String(current));
      }
    };
    assert.equal(host.querySelector("nav [aria-pressed]"), null);
    checkCurrent("c.proj");
    items()[1].click();
    assert.equal(store.selectedContainer("PrimarySideBar"), "c.ann");
    store.invokeAction("workbench.action.toggleAuxiliaryBar");
    assert.ok(store.secondarySideBarCollapsed());
    checkCurrent("c.ann");
    items()[1].click();
    assert.ok(store.primarySideBarCollapsed());
    store.invokeAction("workbench.action.toggleAuxiliaryBar");
    assert.equal(store.selectedContainer("SecondarySideBar"), "c.sel");
    checkCurrent();
    items()[1].click();
    assert.equal(store.selectedContainer("PrimarySideBar"), "c.ann");
    checkCurrent("c.ann");

    assert.ok(store.moveContainer("c.sel", "PrimarySideBar", "c.ann"));
    assert.deepEqual(items().map((el) => el.getAttribute("aria-label")), ["Project", "Selection", "Objects"]);
    checkCurrent("c.sel");
    assert.ok(store.resetContainerLocation("c.sel"));
    assert.deepEqual(items().map((el) => el.getAttribute("aria-label")), ["Project", "Objects"]);
    assert.equal(store.selectedContainer("SecondarySideBar"), "c.sel");
  } finally {
    cleanup();
  }
});

Deno.test("rail presses keep roving focus but only keyboard navigation and activation request the ring", async () => {
  const store = createWorkbenchStore();
  store.configureLayout([
    { id: "files", defaultArea: "PrimarySideBar", title: "Files" },
    { id: "issues", defaultArea: "PrimarySideBar", title: "Issues" },
  ]);
  const { host, cleanup } = mount(() => {
    useWorkbenchAppearance(store);
    return <><WorkbenchActivityBar store={store} /><input /></>;
  });
  try {
    const [files, issues] = host.querySelectorAll<HTMLButtonElement>(".workbench-activity-item");
    files.focus();
    assert.ok(tabKey(files, "ArrowDown"));
    assert.equal(document.activeElement, issues);
    issues.dispatchEvent(new PointerEvent("pointermove", { bubbles: true }));
    assert.equal(issues.dataset.workbenchFocus, "keyboard");
    assert.equal(files.getAttribute("aria-current"), "true");
    for (const type of ["pointerdown", "pointerup"]) {
      issues.dispatchEvent(new PointerEvent(type, { bubbles: true, cancelable: true, pointerId: 1 }));
      assert.equal(issues.dataset.workbenchFocus, "pointer");
    }
    issues.dispatchEvent(new MouseEvent("click", { bubbles: true, detail: 1 }));
    assert.equal(document.activeElement, issues);
    assert.equal(issues.getAttribute("aria-current"), "true");
    assert.equal(issues.tabIndex, 0);
    tabKey(issues, "=", { ctrlKey: true });
    assert.equal(issues.dataset.workbenchFocus, "pointer");
    tabKey(issues, " ");
    assert.equal(issues.dataset.workbenchFocus, "keyboard");
    files.dispatchEvent(new MouseEvent("click", { bubbles: true, detail: 1 }));
    assert.equal(document.activeElement, files);
    assert.equal(files.dataset.workbenchFocus, "pointer");
    assert.equal(issues.dataset.workbenchFocus, undefined);
    tabKey(files, "p", { ctrlKey: true });
    assert.equal(files.dataset.workbenchFocus, "pointer");
    issues.focus();
    assert.equal(issues.dataset.workbenchFocus, "keyboard");
    const input = host.querySelector("input")!;
    input.dispatchEvent(new PointerEvent("pointerdown", { bubbles: true }));
    input.focus();
    assert.equal(input.dataset.workbenchFocus, undefined);
    assert.equal(files.dataset.workbenchFocus, undefined);
  } finally {
    cleanup();
    await (window as unknown as TestWindow).happyDOM.waitUntilComplete();
  }
});

Deno.test("closing a portalled menu returns focus using the dismissal gesture, not the opening gesture", async () => {
  const store = createWorkbenchStore();
  store.configureLayout([{ id: "files", defaultArea: "PrimarySideBar", title: "Files" }]);
  const { host, cleanup } = mount(() => {
    useWorkbenchAppearance(store);
    const tabs = createAreaTabs(store, "PrimarySideBar");
    return <SideBarTabs tabs={tabs} />;
  });
  try {
    const trigger = host.querySelector<HTMLButtonElement>(".workbench-sidebar-layout")!;
    trigger.focus();
    assert.ok(tabKey(trigger, "F10", { shiftKey: true }));
    await Promise.resolve();
    const overlay = document.querySelector<HTMLElement>(".wb-context-overlay")!;
    assert.ok(overlay.contains(document.activeElement));
    overlay.dispatchEvent(new PointerEvent("pointerdown", { bubbles: true, cancelable: true }));
    assert.equal(document.activeElement, trigger);
    assert.equal(trigger.dataset.workbenchFocus, "pointer");
    trigger.dispatchEvent(new MouseEvent("click", { bubbles: true, detail: 1 }));
    await Promise.resolve();
    const row = document.activeElement as HTMLButtonElement;
    assert.ok(row.matches(".wb-context-menu-item"));
    assert.equal(row.dataset.workbenchFocus, "pointer");
    assert.ok(tabKey(row, "Escape"));
    assert.equal(document.activeElement, trigger);
    assert.equal(trigger.dataset.workbenchFocus, "keyboard");
  } finally {
    cleanup();
    await (window as unknown as TestWindow).happyDOM.waitUntilComplete();
  }
});
Deno.test("primary headings follow the mounted rail without duplicating its tabs or replacing the body", async () => {
  const store = createWorkbenchStore();
  const area = "PrimarySideBar";
  store.replaceLayout(new ViewLayout([
    { id: "catalog", title: "Catalog", defaultArea: area },
    { id: "image", title: "Image", defaultArea: area },
    { id: "layers", title: "Layers", defaultArea: area },
  ], [
    { id: "files", defaultArea: area, views: ["catalog"] },
    { id: "inspect", title: "Inspect", defaultArea: area, views: ["image", "layers"], stacked: true },
  ]));
  store.setActivityDestinations([{ id: "files", area, title: "Project", icon: "folder_open", badge: "2" }]);
  const [showRail, setShowRail] = createSignal(false);
  const { host, cleanup } = mount(() => {
    const tabs = createAreaTabs(store, area);
    return (
      <div class="app-workspace-area">
        <Show when={showRail()}><WorkbenchActivityBar store={store} /></Show>
        <div class="app-left-panel-area">
          <SideBarTabs tabs={tabs} />
          <WorkbenchViewContainer tabs={tabs} renderView={(id) => <input aria-label={id} />} />
        </div>
      </div>
    );
  });
  try {
    const tab = () => host.querySelector<HTMLButtonElement>('[role="tab"][aria-selected="true"]')!;
    const heading = () => host.querySelector<HTMLElement>('[role="heading"]')!;
    const body = selectedPanel(tab());
    const field = body.querySelector("input")!;
    field.value = "pending";
    tab().focus();
    setShowRail(true);
    const menu = host.querySelector<HTMLButtonElement>('[aria-label="Primary Side Bar Layout"]')!;
    assert.equal(document.activeElement, menu);
    assert.equal(host.querySelector('[role="tablist"], [role="tab"]'), null);
    assert.equal(heading().textContent, "Project");
    assert.equal(heading().getAttribute("aria-label"), "Project");
    assert.equal(heading().getAttribute("aria-level"), "2");
    assert.equal(body.getAttribute("role"), "region");
    assert.equal(document.getElementById(body.getAttribute("aria-labelledby")!), heading());
    assert.ok(tabKey(menu, "F10", { shiftKey: true }));
    await Promise.resolve();
    const checked = document.querySelector<HTMLButtonElement>('[role="menuitemradio"][aria-checked="true"]')!;
    assert.equal(checked.getAttribute("aria-label"), "Project");
    assert.ok(tabKey(checked, "Escape"));
    assert.equal(document.activeElement, menu);
    field.focus();
    store.setActivityBarPosition("Hidden");
    assert.equal(selectedPanel(tab()), body);
    assert.equal(document.activeElement, field);
    store.setActivityBarPosition("Bottom");
    assert.equal(field.value, "pending");
    assert.equal(document.activeElement, field);
    assert.equal(heading().textContent, "Project");
    menu.click();
    await Promise.resolve();
    document.querySelector<HTMLButtonElement>('[role="menuitemradio"][aria-label="Inspect"]')!.click();
    const inspect = host.querySelector<HTMLButtonElement>('[data-container-id="inspect"]')!;
    assert.equal(inspect.getAttribute("aria-current"), "true");
    assert.equal(heading().textContent, "Inspect");
    const sections = body.querySelectorAll<HTMLButtonElement>(".workbench-section-header");
    assert.deepEqual([...sections].map((section) => section.title), ["Image", "Layers"]);
    const controlled = document.getElementById(sections[0].getAttribute("aria-controls")!)!;
    assert.ok(controlled.querySelector('[aria-label="image"]'));
    sections[0].click();
    assert.equal(sections[0].hasAttribute("aria-controls"), false);
    assert.equal(body.querySelector('[aria-label="image"]'), null);
    assert.ok(body.querySelector('[aria-label="layers"]'));
    inspect.focus();
    setShowRail(false);
    await Promise.resolve();
    assert.equal(document.activeElement, tab());
    assert.equal(tab().title, "Inspect");
    assert.equal(selectedPanel(tab()), body);
    assert.equal(sections[0].getAttribute("aria-expanded"), "false");
  } finally {
    cleanup();
    await (window as unknown as TestWindow).happyDOM.waitUntilComplete();
  }
});

Deno.test("sidebar tabs follow rail selection and keep nested views reachable when the rail hides", async () => {
  const store = createWorkbenchStore();
  const area = "PrimarySideBar";
  store.replaceLayout(new ViewLayout([
    { id: "catalog", title: "Catalog", defaultArea: area },
    { id: "details", title: "Details", defaultArea: area },
    { id: "closed", title: "Closed", defaultArea: area, openByDefault: false },
    { id: "image", title: "Image", defaultArea: area },
    { id: "notes", title: "Notes", defaultArea: area, openByDefault: false },
  ], [
    { id: "empty", defaultArea: area, views: [] },
    { id: "project", title: "Project", defaultArea: area, views: ["catalog", "details", "closed"] },
  ]));
  const { host, cleanup } = mount(() => {
    const tabs = createAreaTabs(store, area);
    return (
      <>
        <WorkbenchActivityBar store={store} />
        <SideBarTabs tabs={tabs} />
        <WorkbenchViewContainer tabs={tabs} renderView={(id) => <span>{id}</span>} />
      </>
    );
  });
  try {
    const list = host.querySelector<HTMLElement>('[role="tablist"][aria-label="Primary Side Bar"]')!;
    const views = [...list.querySelectorAll<HTMLButtonElement>('[role="tab"]')];
    assert.deepEqual(views.map((tab) => tab.title), ["Catalog", "Details"]);
    assert.equal(selectedPanel(views[0]).textContent, "catalog");
    const image = host.querySelector<HTMLButtonElement>('.workbench-activity-item[aria-label="Image"]')!;
    image.click();
    assert.equal(host.querySelector('[role="heading"]')?.textContent, "Image");
    assert.equal(host.querySelector('[role="tab"]'), null);
    assert.equal(host.querySelector('[role="region"]')?.textContent, "image");
    assert.ok(document.activeElement === host.querySelector('[role="region"]'), "a view without a control");
    store.setActivityBarPosition("Hidden");
    const tabs = [...list.querySelectorAll<HTMLButtonElement>('[role="tab"]')];
    assert.deepEqual(tabs.map((tab) => tab.title), ["Project", "Image", "Notes"]);
    Object.defineProperty(list, "clientWidth", { value: 90 });
    for (const tab of tabs) Object.defineProperty(tab, "offsetWidth", { value: 64 });
    tabs[0].click();
    tabs[1].click();
    assert.equal(selectedPanel(tabs[1]).textContent, "image");
    assert.equal(tabs[0].getAttribute("aria-hidden"), "true");
    tabs[1].focus();
    assert.equal(tabKey(tabs[1], "End", { ctrlKey: true }), false);
    assert.equal(document.activeElement, tabs[1]);
    assert.equal(tabKey(tabs[1], "End"), true);
    assert.equal(document.activeElement, tabs[2]);
    assert.equal(selectedPanel(tabs[2]).textContent, "notes");
    assert.equal(tabs[2].hasAttribute("aria-hidden"), false);
    assert.equal(store.selectedContainer(area), "notes");
    const menu = host.querySelector<HTMLButtonElement>('[aria-label="Primary Side Bar Layout"]')!;
    assert.equal(tabKey(tabs[2], "F10", { shiftKey: true }), true);
    await Promise.resolve();
    const choices = () => [...document.querySelectorAll<HTMLButtonElement>('[role="menuitemradio"]')];
    const selection = () => choices().filter((item) => item.getAttribute("aria-checked") === "true")
      .map((item) => item.getAttribute("aria-label"));
    assert.deepEqual(selection(), ["Notes"]);
    const project = choices()[0];
    assert.equal(project.getAttribute("aria-label"), "Project");
    assert.equal(project.getAttribute("aria-checked"), "false");
    assert.equal(document.activeElement, project);
    assert.ok(tabKey(project, "Enter"));
    assert.equal(document.activeElement, tabs[0]);
    menu.click();
    await Promise.resolve();
    assert.equal(document.querySelector('[role="menu"] [aria-label="Closed"]'), null);
    assert.deepEqual(selection(), ["Project", "Catalog"]);
    const catalog = choices().find((item) => item.getAttribute("aria-label") === "Catalog")!;
    assert.equal(catalog.previousElementSibling?.getAttribute("role"), "separator");
    assert.ok(catalog.querySelector(".workbench-menu-check .workbench-icon"));
    catalog.focus();
    assert.ok(tabKey(catalog, "ArrowDown"));
    const details = choices().find((item) => item.getAttribute("aria-label") === "Details")!;
    assert.equal(document.activeElement, details);
    assert.equal(details.getAttribute("aria-checked"), "false");
    assert.ok(tabKey(details, " "));
    const children = selectedPanel(tabs[0]).querySelectorAll<HTMLButtonElement>('[role="tab"]');
    assert.deepEqual([...children].map((item) => item.title), ["Catalog", "Details"]);
    assert.equal(selectedPanel(children[1]).textContent, "details");
    assert.equal(selectedPanel(tabs[0]).tabIndex, -1);
    assert.equal(tabs[0].hasAttribute("aria-hidden"), false);
  } finally {
    cleanup();
    await (window as unknown as TestWindow).happyDOM.waitUntilComplete();
  }
});

Deno.test("a saved panel extent occupies no workspace until a view is open and the panel is visible", async () => {
  const store = createWorkbenchStore();
  store.configureLayout(
    [{ id: "jobs", defaultArea: "Panel", openByDefault: false }],
    [{ id: "empty", defaultArea: "Panel", views: [] }],
  );
  const { host, cleanup } = mount(() => (
    <AppShell
      leftPanelWidth="0px"
      rightPanelWidth="0px"
      canvas={<canvas />}
      panelSize="30%"
      panel={
        <Show when={store.selectedContainer("Panel")}>
          <WorkbenchPanelArea store={store} renderView={(id) => <span>{id}</span>} />
        </Show>
      }
    />
  ));
  try {
    const workspace = host.querySelector<HTMLElement>(".app-workspace-area")!;
    const emptyRows = workspace.style.getPropertyValue("grid-template-rows");
    assert.ok(!workspace.querySelector(".app-workbench-panel-area"));
    store.revealContainer("Panel", "jobs");
    assert.equal(workspace.querySelector(".workbench-panel-tab")?.textContent, "jobs");
    assert.notEqual(workspace.style.getPropertyValue("grid-template-rows"), emptyRows);
    workspace.querySelector<HTMLButtonElement>('[aria-label="Close Panel"]')!.click();
    assert.ok(!workspace.querySelector(".app-workbench-panel-area"));
    assert.equal(workspace.style.getPropertyValue("grid-template-rows"), emptyRows);
    store.toggleArea("Panel");
    assert.equal(workspace.querySelector(".workbench-view-content")?.textContent, "jobs");
  } finally {
    cleanup();
    await (window as unknown as TestWindow).happyDOM.waitUntilComplete();
  }
});

Deno.test("WorkbenchPanelArea flattens single non-stacked container views into one tab bar", () => {
  const store = createWorkbenchStore();
  store.replaceLayout(
    new ViewLayout([
      { id: "v.meas", defaultArea: "Panel", title: "Measurements", openByDefault: true },
      { id: "v.jobs", defaultArea: "Panel", title: "Jobs", openByDefault: true },
    ], [
      { id: "c.analysis", defaultArea: "Panel", views: ["v.meas", "v.jobs"], title: "Analysis" },
    ]),
  );
  const { host, cleanup } = mount(() => (
    <WorkbenchPanelArea store={store} renderView={(id) => <span>{id}</span>} />
  ));
  try {
    assert.equal(host.querySelectorAll('[role="tablist"]').length, 1);
    const list = host.querySelector<HTMLElement>('[role="tablist"][aria-label="Panel views"]')!;
    const tabs = [...list.querySelectorAll<HTMLButtonElement>('[role="tab"]')];
    assert.deepEqual(tabs.map((el) => el.textContent?.trim()), ["Measurements", "Jobs"]);
    const panel = selectedPanel(tabs[0]);
    assert.equal(panel.tabIndex, 0);
    Object.defineProperties(list, { clientWidth: { value: 64 }, scrollWidth: { value: 128 } });
    tabs.forEach((tab, i) => {
      Object.defineProperties(tab, { offsetLeft: { value: i * 64 }, offsetWidth: { value: 64 } });
    });
    tabs[1].click();
    assert.equal(selectedPanel(tabs[1]), panel);
    assert.equal(panel.textContent, "v.jobs");
    assert.equal(list.scrollLeft, 64);
    tabs[1].focus();
    assert.equal(tabKey(tabs[1], "ArrowRight"), true);
    assert.equal(document.activeElement, tabs[0]);
    assert.equal(list.scrollLeft, 0);
    assert.equal(selectedPanel(tabs[0]).textContent, "v.meas");
    assert.equal(tabKey(tabs[0], "ArrowLeft"), true);
    assert.equal(document.activeElement, tabs[1]);
    assert.equal(selectedPanel(tabs[1]).textContent, "v.jobs");
  } finally {
    cleanup();
  }
});

Deno.test("container and nested view tabs navigate independently and reveal closed views", () => {
  const store = createWorkbenchStore();
  store.replaceLayout(new ViewLayout([
    { id: "one", title: "First", defaultArea: "Panel" },
    { id: "two #2", title: "$(search) Second", defaultArea: "Panel" },
    { id: "log", title: "Log", defaultArea: "Panel", openByDefault: false },
  ], [{ id: "group", title: "Group", defaultArea: "Panel", views: ["one", "two #2"] }]));
  const { host, cleanup } = mount(() => (
    <WorkbenchPanelArea store={store} renderView={(id) => <span>{id}</span>} />
  ));
  try {
    const [group, log] = host.querySelectorAll<HTMLButtonElement>('[aria-label="Panel views"] [role="tab"]');
    const inner = () => host.querySelectorAll<HTMLButtonElement>('[aria-label="Views"] [role="tab"]');
    const [first, second] = inner();
    const parent = selectedPanel(group);
    assert.equal(parent.tabIndex, -1);
    assert.equal(parent.contains(selectedPanel(first)), true);
    assert.equal(selectedPanel(first).tabIndex, 0);
    assert.equal(second.getAttribute("aria-label"), "Second");
    first.focus();
    for (const modifier of [{ shiftKey: true }, { altKey: true }, { metaKey: true }, { isComposing: true }]) {
      assert.equal(tabKey(first, "End", modifier), false);
      assert.equal(document.activeElement, first);
    }
    assert.equal(tabKey(first, "End"), true);
    assert.equal(document.activeElement, second);
    assert.equal(selectedPanel(second).textContent, "two #2");
    assert.equal(selectedPanel(group), parent);
    store.setViewCollapsed("two #2", true);
    assert.equal(selectedPanel(second).textContent, "");
    second.click();
    assert.equal(selectedPanel(second).textContent, "two #2");

    group.focus();
    assert.equal(tabKey(group, "ArrowRight"), true);
    assert.equal(document.activeElement, log);
    assert.equal(selectedPanel(log).textContent, "log");
    assert.equal(inner().length, 0);
    assert.equal(tabKey(log, "Home"), true);
    assert.equal(document.activeElement, group);
    assert.equal(selectedPanel(group), parent);
    assert.equal(selectedPanel(inner()[1]).textContent, "two #2");
    inner()[1].focus();
    assert.equal(tabKey(inner()[1], "Home"), true);
    assert.equal(document.activeElement, inner()[0]);
    assert.equal(selectedPanel(inner()[0]).textContent, "one");
  } finally {
    cleanup();
  }
});

Deno.test("Inset panel actions operate on the selected view without replacing its saved tabs", async () => {
  const store = createWorkbenchStore();
  store.configureLayout([
    { id: "records", defaultArea: "Panel", title: "Records" },
    { id: "queue", defaultArea: "Panel", title: "Queue" },
  ], [{ id: "tools", defaultArea: "Panel", views: ["records", "queue"] }]);
  store.revealView("queue");
  const saved = store.serializeLayout();
  store.setInsetSidebars(true);
  const { host, cleanup } = mount(() => (
    <WorkbenchPanelArea store={store} renderView={(id) => <span>{id}</span>} />
  ));
  try {
    const queue = host.querySelector<HTMLButtonElement>('[aria-label="Panel views"] [aria-label="Queue"]')!;
    const body = selectedPanel(queue);
    assert.ok(tabKey(queue, "F10", { shiftKey: true }));
    await Promise.resolve();
    document.querySelector<HTMLButtonElement>('[role="menu"][aria-label="View actions"] [aria-label="Collapse View"]')!.click();
    assert.equal(body.textContent, "");
    queue.click();
    assert.equal(body.textContent, "queue");
    host.querySelector<HTMLButtonElement>('button[aria-label="View actions"]')!.click();
    await Promise.resolve();
    document.querySelector<HTMLButtonElement>('[role="menuitem"][aria-label="Focus panel content"]')!.click();
    assert.equal(document.activeElement, body);
    host.querySelector<HTMLButtonElement>('[aria-label="Maximize Panel"]')!.click();
    assert.ok(store.panelExtent().maximized);
    host.querySelector<HTMLButtonElement>('[aria-label="Restore Panel"]')!.click();
    assert.ok(tabKey(queue, "ArrowLeft"));
    assert.equal(body.textContent, "records");
    assert.ok(store.restoreLayout(saved));
    assert.equal(body.textContent, "queue");
  } finally {
    cleanup();
  }
});

Deno.test("inset panels keep both keyboard stops in the header and restore the chosen view after switching groups", async () => {
  const store = createWorkbenchStore();
  store.configureLayout([
    { id: "results", defaultArea: "Panel", title: "Results" },
    { id: "queue", defaultArea: "Panel", title: "Jobs" },
    { id: "selection", defaultArea: "Panel", title: "Selection" },
    { id: "notices", defaultArea: "Panel", title: "Notifications" },
  ], [
    { id: "analysis", defaultArea: "Panel", title: "Analysis", views: ["results", "queue", "selection"] },
    { id: "activity", defaultArea: "Panel", title: "Activity", views: ["notices"] },
  ]);
  store.setInsetSidebars(true);
  store.revealView("queue");
  const saved = store.serializeLayout();
  const { host, cleanup } = mount(() => (
    <WorkbenchPanelArea store={store} renderView={(id) => <span>{id}</span>} />
  ));
  try {
    const header = host.querySelector("header")!;
    const [analysis, activity, results, jobs, selection] = header.querySelectorAll<HTMLButtonElement>('[role="tab"]');
    assert.deepEqual([analysis, activity, results, jobs, selection].map((button) => button.title),
      ["Analysis", "Activity", "Results", "Jobs", "Selection"]);
    assert.equal(host.querySelectorAll('[role="tablist"]').length, 2);
    const body = selectedPanel(jobs);
    assert.ok(selectedPanel(analysis).contains(body));
    assert.equal(body.textContent, "queue");

    const strip = header.querySelector<HTMLElement>(".workbench-panel-tabs")!;
    Object.defineProperty(strip, "clientWidth", { value: 140 });
    for (const tab of strip.querySelectorAll("button")) Object.defineProperty(tab, "offsetWidth", { value: 64 });
    assert.ok(tabKey(jobs, "End"));
    assert.equal(document.activeElement, selection);
    assert.equal(selectedPanel(selection).textContent, "selection");
    assert.equal(analysis.hasAttribute("aria-hidden"), false);
    assert.equal(selection.hasAttribute("aria-hidden"), false);
    assert.equal(results.getAttribute("aria-hidden"), "true");
    assert.ok(tabKey(selection, "F10", { shiftKey: true }));
    await Promise.resolve();
    document.querySelector<HTMLButtonElement>('[role="menuitemradio"][aria-label="Results"]')!.click();
    assert.equal(selectedPanel(results).textContent, "results");
    assert.equal(results.hasAttribute("aria-hidden"), false);
    assert.ok(tabKey(analysis, "ArrowRight"));
    assert.equal(document.activeElement, activity);
    assert.equal(selectedPanel(activity).textContent, "notices");
    assert.equal(header.querySelectorAll('[role="tablist"]').length, 1);
    assert.ok(tabKey(activity, "Home"));
    assert.equal(selectedPanel(analysis).textContent, "results");
    assert.ok(store.restoreLayout(saved));
    const restored = header.querySelector<HTMLButtonElement>('[aria-label="Jobs"]')!;
    assert.equal(selectedPanel(restored).textContent, "queue");
    header.querySelector<HTMLButtonElement>('[aria-label="View actions"]')!.click();
    await Promise.resolve();
    document.querySelector<HTMLButtonElement>('[role="menuitem"][aria-label="Focus panel content"]')!.click();
    assert.equal(document.activeElement, selectedPanel(restored));
  } finally {
    cleanup();
    await (window as unknown as TestWindow).happyDOM.waitUntilComplete();
  }
});

Deno.test("default panel context gestures target inactive tabs without revealing them or invoking the active view", async () => {
  const store = createWorkbenchStore();
  store.configureLayout([
    { id: "a", title: "First", defaultArea: "Panel" },
    { id: "b", title: "Second", defaultArea: "Panel", moveTargets: ["other"] },
    { id: "c", title: "Third", defaultArea: "Panel" },
  ], [
    { id: "group", title: "Group", defaultArea: "Panel", views: ["a", "b"] },
    { id: "other", title: "Other", defaultArea: "Panel", views: ["c"] },
  ]);
  const invoked: string[] = [];
  store.addAction({
    id: "test.inspect", title: "Inspect target", placements: [{ surface: "view.title", group: 0, order: 0 }],
  }, ({ view }) => { invoked.push(view!); });
  const { host, cleanup } = mount(() => <WorkbenchPanelArea store={store} renderView={(id) => <input aria-label={id} />} />);
  try {
    const second = host.querySelector<HTMLButtonElement>('[role="tab"][aria-label="Second"]')!;
    const other = host.querySelector<HTMLButtonElement>('[role="tab"][aria-label="Other"]')!;
    const action = (name: string) => document.querySelector<HTMLButtonElement>(`[role="menuitem"][aria-label="${name}"]`)!;
    const original = store.serializeLayout();
    second.dispatchEvent(new MouseEvent("contextmenu", { bubbles: true, cancelable: true }));
    await Promise.resolve();
    action("Inspect target").click();
    assert.deepEqual(invoked, ["b"]);
    assert.equal(store.serializeLayout(), original);
    assert.ok(!tabKey(second, "F10", { ctrlKey: true, shiftKey: true }));
    assert.ok(tabKey(second, "F10", { shiftKey: true }));
    await Promise.resolve();
    assert.equal(action("Reset View Location"), null);
    action("Move View…").click();
    assert.equal(store.serializeLayout(), original);
    assert.ok(store.quickPick()?.results.some(({ item }) => item.title === "Move Before First"));
    store.dismissQuickPick();

    assert.ok(tabKey(other, "ContextMenu"));
    await Promise.resolve();
    assert.equal(store.serializeLayout(), original);
    assert.equal(action("Move Group to Primary Side Bar"), null);
    action("Move Other to Primary Side Bar").click();
    assert.equal(store.containerArea("other"), "PrimarySideBar");
    assert.equal(store.preferredView("group"), "a");

    const active = host.querySelector<HTMLButtonElement>('[role="tab"][aria-selected="true"]')!;
    assert.ok(tabKey(active, "ContextMenu"));
    await Promise.resolve();
    const stale = action("Collapse View");
    store.revealView("b");
    assert.equal(document.querySelector('[role="menu"]'), null);
    stale.click();
    assert.equal(store.viewCollapsed("a"), false);
    assert.equal(store.viewCollapsed("b"), false);
  } finally {
    cleanup();
  }
});

Deno.test("a moved pane's merged heading can reset just that view without moving its new neighbours", async () => {
  const store = createWorkbenchStore();
  store.configureLayout([
    { id: "records", title: "Records", defaultArea: "Panel", moveTargets: ["mount"] },
    { id: "queue", title: "Queue", defaultArea: "Panel", fixedContainer: true },
    { id: "files", title: "Files", defaultArea: "PrimarySideBar" },
  ], [
    { id: "home", defaultArea: "Panel", views: ["records", "queue"] },
    { id: "mount", title: "Primary Side Bar", defaultArea: "PrimarySideBar", views: [], policy: { explicitMembers: true } },
  ]);
  const { host, cleanup } = mount(() => {
    const tabs = createAreaTabs(store, "PrimarySideBar");
    return <>
      <WorkbenchActivityBar store={store} />
      <SideBarTabs tabs={tabs} />
      <WorkbenchViewContainer tabs={tabs} />
      <WorkbenchPanelArea store={store} />
    </>;
  });
  try {
    assert.ok(store.moveView("records", "mount"));
    const heading = host.querySelector<HTMLElement>('[role="heading"]')!;
    assert.equal(heading.textContent, "Records");
    assert.equal(heading.dataset.dockView, "records");
    assert.equal(heading.dataset.dockContainer, "mount");
    assert.ok(tabKey(heading, "F10", { shiftKey: true }));
    await Promise.resolve();
    document.querySelector<HTMLButtonElement>('[role="menuitem"][aria-label="Reset View Location"]')!.click();
    assert.equal(store.viewContainer("records"), "home");
    assert.equal(store.viewContainer("queue"), "home");
    assert.equal(store.viewContainer("files"), "files");
    assert.equal(heading.textContent, "Files");
    const tab = host.querySelector<HTMLButtonElement>('[role="tab"][aria-label="Records"]')!;
    assert.equal(document.activeElement, selectedPanel(tab));
  } finally {
    cleanup();
  }
});

Deno.test("stack resizing skips collapsed siblings, commits once and preserves the chosen section when unstacking", async () => {
  const published: string[] = [];
  const store = createWorkbenchStore({ onLayoutChange: (snapshot) => published.push(snapshot) });
  store.configureLayout([
    { id: "one", title: "One", defaultArea: "Panel" },
    { id: "two", title: "Two", defaultArea: "Panel" },
    { id: "three", title: "Three", defaultArea: "Panel" },
  ], [{ id: "group", title: "Group", defaultArea: "Panel", views: ["one", "two", "three"] }]);
  const { host, cleanup } = mount(() => <WorkbenchPanelArea store={store} renderView={(id) => <input aria-label={id} />} />);
  try {
    const command = (label: string) => document.querySelector<HTMLButtonElement>(`[role="menuitem"][aria-label="${label}"]`)!;
    host.querySelector<HTMLButtonElement>('[aria-label="View actions"]')!.click();
    await Promise.resolve();
    command("Stack Views").click();
    const sections = host.querySelectorAll<HTMLElement>(".workbench-view-section");
    const headers = host.querySelectorAll<HTMLButtonElement>(".workbench-section-header");
    assert.equal(host.querySelectorAll(".workbench-stack-sash").length, 2);
    headers[1].click();
    assert.equal(headers[1].getAttribute("aria-expanded"), "false");
    assert.equal(host.querySelectorAll(".workbench-stack-sash").length, 1);
    const handle = host.querySelector<HTMLElement>('[role="separator"][aria-label="Resize One and Three"]')!;
    assert.ok(!tabKey(handle, "ArrowDown", { altKey: true }));
    assert.ok(tabKey(handle, "ArrowDown"));
    assert.equal(handle.getAttribute("aria-valuenow"), "55");
    assert.equal(store.stackWeight("two"), 1);
    assert.ok(store.stackWeight("one") > store.stackWeight("three"));
    const before = published.length;
    for (const section of [sections[0], sections[2]]) {
      section.getBoundingClientRect = () => new DOMRect(0, 0, 120, 100);
    }
    const pointer = (type: string, clientY: number) => handle.dispatchEvent(new PointerEvent(type, {
      pointerId: 7, bubbles: true, cancelable: true, clientY, button: 0,
    }));
    pointer("pointerdown", 100);
    pointer("pointermove", 130);
    assert.equal(published.length, before);
    assert.ok(tabKey(handle, "Escape"));
    pointer("pointerup", 130);
    assert.equal(published.length, before);
    pointer("pointerdown", 100);
    pointer("pointermove", 80);
    pointer("pointerup", 80);
    assert.equal(published.length, before + 1);
    assert.equal(handle.getAttribute("aria-valuenow"), "45");
    assert.equal(store.stackWeight("two"), 1);
    assert.equal(store.viewCollapsed("two"), true);
    assert.ok(tabKey(headers[1], "F10", { shiftKey: true }));
    await Promise.resolve();
    command("Unstack Views").click();
    const collapsed = host.querySelector<HTMLButtonElement>('[role="tab"][aria-label="Two"]')!;
    assert.equal(document.activeElement, collapsed);
    assert.equal(selectedPanel(collapsed).tabIndex, -1);
    assert.equal(store.viewCollapsed("two"), true);
    collapsed.click();
    assert.ok(selectedPanel(collapsed).querySelector('[aria-label="two"]'));
  } finally {
    cleanup();
  }
});

Deno.test("a cramped mixed header yields the parent stop to overflow and keeps provider pages selectable, not movable", async () => {
  const store = createWorkbenchStore();
  store.configureLayout([
    { id: "other", title: "Other", defaultArea: "Panel" },
    { id: "alpha", title: "Alpha", defaultArea: "Panel" },
    { id: "beta", title: "Beta", defaultArea: "Panel" },
  ], [
    { id: "output", title: "Output", defaultArea: "Panel", views: ["other"] },
    { id: "forms", title: "Forms", defaultArea: "Panel", views: ["alpha", "beta"], policy: { hostManaged: true } },
  ]);
  store.setInsetSidebars(true);
  store.revealView("alpha");
  const { host, cleanup } = mount(() => <WorkbenchPanelArea store={store} />);
  try {
    const strip = host.querySelector<HTMLElement>(".workbench-panel-tabs")!;
    const more = host.querySelector<HTMLButtonElement>('[aria-label="View actions"]')!;
    const choices = strip.querySelectorAll<HTMLButtonElement>('[role="tab"]');
    Object.defineProperty(strip, "clientWidth", { value: 38 });
    Object.defineProperty(more, "offsetWidth", { value: 24 });
    for (const tab of choices) Object.defineProperty(tab, "offsetWidth", { value: 36 });
    assert.ok(tabKey(choices[2], "End"));
    assert.equal(document.activeElement, choices[3]);
    assert.equal(choices[3].getAttribute("aria-selected"), "true");
    assert.deepEqual([...strip.querySelectorAll('[tabindex="0"]')], [choices[3]]);
    assert.equal(choices[1].getAttribute("aria-hidden"), "true");
    more.click();
    await Promise.resolve();
    const menu = document.querySelector('[role="menu"]')!;
    for (const label of ["Move View…", "Collapse View", "Stack Views", "Reset View Location"]) {
      assert.equal(menu.querySelector(`[aria-label="${label}"]`), null);
    }
    menu.querySelector<HTMLButtonElement>('[role="menuitemradio"][aria-label="Output"]')!.click();
    assert.equal(store.selectedContainer("Panel"), "output");
    assert.equal(choices[0].getAttribute("aria-hidden"), null);
    assert.equal(choices[0].tabIndex, 0);
  } finally {
    cleanup();
  }
});
