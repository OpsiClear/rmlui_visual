import { strict as assert } from "node:assert";
import { attachToolHelp } from "./visual.ts";
import { application, mount, press } from "./applicationChecksHarness.ts";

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
