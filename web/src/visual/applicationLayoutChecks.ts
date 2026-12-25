import { strict as assert } from "node:assert";
import { mountCollection } from "./collection.tsx";
import { application, mount, press } from "./applicationChecksHarness.ts";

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
    assert.equal(open("project"), row("c"));
    assert.equal(openedBy, "keyboard");

    assert.ok(app.controller.dispatch("bar.bottom"));
    assert.ok(icon("details").closest(".workbench-sidebar-header"));
    assert.ok(open("details") === info && open("project") === row("c"));
  } finally {
    list.dispose();
    await cleanup();
  }
});
