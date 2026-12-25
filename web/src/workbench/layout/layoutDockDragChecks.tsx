import { strict as assert } from "node:assert";
import type { Window as TestWindow } from "npm:happy-dom@20.8.9";
import { WorkbenchActivityBar } from "../components/WorkbenchActivityBar.tsx";
import { WorkbenchEditorArea } from "../components/WorkbenchEditorArea.tsx";
import { WorkbenchPanelArea } from "../components/WorkbenchPanelArea.tsx";
import { WorkbenchQuickPick } from "../components/WorkbenchQuickPick.tsx";
import { createWorkbenchStore } from "../workbenchStore.ts";
import { ViewLayout } from "../viewLayout.ts";
import AppShell from "./AppShell.tsx";
import { useLayoutCommands } from "./layoutCommands.ts";
import { createAreaTabs, SideBarTabs, WorkbenchViewContainer } from "../components/WorkbenchViewContainer.tsx";
import { mount, press, box, dockPointer, dockClick, dockCue } from "./layoutBehaviorHarness.tsx";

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
    assert.deepEqual([panel.left, panel.top, panel.width, panel.height], ["210px", "20px", "600px", "96px"]);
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
    assert.equal(dockCue()?.style.width, "108px");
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
