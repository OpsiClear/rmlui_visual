import { strict as assert } from "node:assert";
import { mountCollection } from "./collection.tsx";
import { application, mount, press } from "./applicationChecksHarness.ts";

function doubleClick(target: Element) {
  for (const detail of [1, 2]) {
    target.dispatchEvent(new MouseEvent("click", { bubbles: true, detail }));
  }
  target.dispatchEvent(
    new MouseEvent("dblclick", { bubbles: true, detail: 2 }),
  );
}

for (const options of [{}, { rowActivation: true }]) {
  const enter = options.rowActivation ? "activate" : "select";
  Deno.test(`focused collection tree routes history and uses Enter to ${enter}`, async () => {
    const { files, commands, cleanup } = mount(1360, application, {
      files: document.createElement("div"),
    });
    const tree = mountCollection(files, {
      ...options,
      autoTree: true,
      snapshot: {
        id: "files",
        label: "Files",
        state: "Ready",
        tree: true,
        rows: [
          { id: "folder", title: "Folder", depth: 0 },
          { id: "file", title: "File", parent: "folder", depth: 1 },
        ],
      },
      onInteract: ({ action, row }) => commands.push(`${action}:${row.id}`),
    });
    const row = (level: number) =>
      files.querySelector<HTMLElement>(
        `[role="treeitem"][aria-level="${level}"]`,
      );
    try {
      row(1)!.focus();
      assert.ok(press("ArrowLeft", { altKey: true }));
      assert.ok(row(2));
      assert.ok(press("ArrowLeft"));
      assert.equal(row(2), null);
      assert.equal(document.activeElement, row(1));
      assert.equal(row(1)!.getAttribute("aria-expanded"), "false");
      assert.ok(press("ArrowRight", { altKey: true }));
      assert.equal(row(2), null);
      assert.ok(press("ArrowRight"));
      assert.equal(document.activeElement, row(1));
      assert.equal(row(1)!.getAttribute("aria-expanded"), "true");
      assert.ok(press("ArrowRight"));
      assert.equal(document.activeElement, row(2));
      assert.ok(press("Enter"));
      assert.ok(press(" "));
      doubleClick(row(2)!);
      doubleClick(row(1)!.querySelector(".workbench-collection-disclosure")!);
      assert.equal(document.activeElement, row(1));
      assert.ok(row(2));
      assert.deepEqual(commands, [
        "back",
        "toggle:folder",
        "forward",
        "toggle:folder",
        `${enter}:file`,
        "select:file",
        "select:file",
        `${enter}:file`,
        "toggle:folder",
        "toggle:folder",
      ]);
    } finally {
      tree.dispose();
      await cleanup();
    }
  });
}

Deno.test("a one-key shortcut works from a list row, but not from a menu, a text field or a select", async () => {
  const { app, files, info, breadcrumbs, commands, button, cleanup } = mount(1360, application, {
    files: document.createElement("div"),
  });
  const list = mountCollection(files, {
    snapshot: { id: "files", label: "Files", state: "Ready", rows: [{ id: "a", title: "Graph", depth: 0 }] },
    onInteract: ({ action, row }) => commands.push(`${action}:${row.id}`),
  });
  const select = document.createElement("select");
  breadcrumbs.append(select);
  const row = files.querySelector<HTMLElement>('[role="option"]')!;
  try {
    row.focus();
    assert.ok(press("g"));
    assert.ok(document.activeElement === row);
    assert.ok(press(" "));
    assert.ok(!press("x"), "a key without a command stays with the browser");
    assert.deepEqual(commands, ["preview", "select:a"]);
    app.setCommandStates({ preview: { enabled: false } });
    assert.ok(!press("g"));
    app.setCommandStates({});

    for (const field of [info, select]) {
      field.focus();
      assert.ok(!press("g"));
    }
    button(".workbench-menubar-titles button").click();
    document.querySelector<HTMLElement>('[role="menu"] button')!.focus();
    press("g");
    assert.deepEqual(commands, ["preview", "select:a"]);
  } finally {
    list.dispose();
    await cleanup();
  }
});

Deno.test("collection snapshot changes activation without enabling unavailable rows", async () => {
  const { files, commands, cleanup } = mount(1360, application, {
    files: document.createElement("div"),
  });
  const snapshot = {
    id: "files",
    label: "Files",
    state: "Ready" as const,
    rowActivation: false,
    rows: [
      { id: "a", title: "Alpha", depth: 0 },
      { id: "b", title: "Beta", depth: 0, disabledReason: "Missing" },
    ],
  };
  const list = mountCollection(files, {
    rowActivation: true,
    snapshot,
    onInteract: ({ action, row }) => commands.push(`${action}:${row.id}`),
  });
  try {
    const [a, b] = files.querySelectorAll<HTMLElement>('[role="option"]');
    doubleClick(a);
    assert.ok(press("Enter"));
    list.update({ ...snapshot, rowActivation: true });
    assert.equal(document.activeElement, a);
    assert.ok(press("Enter"));
    doubleClick(a);
    doubleClick(b);
    assert.equal(document.activeElement, b);
    assert.ok(press("Enter") && press(" "));
    assert.equal(a.getAttribute("aria-selected"), "true");
    assert.deepEqual(commands, [
      "select:a",
      "select:a",
      "select:a",
      "activate:a",
      "select:a",
      "activate:a",
    ]);
    commands.length = 0;
    const current = { ...snapshot, rowActivation: undefined, scope: "another" };
    a.dispatchEvent(new MouseEvent("click", { bubbles: true, detail: 1 }));
    list.update(current);
    a.dispatchEvent(new MouseEvent("click", { bubbles: true, detail: 2 }));
    a.dispatchEvent(new MouseEvent("click", { bubbles: true, detail: 1 }));
    list.update({ ...current, rowActivation: true, selectedIds: ["a"] });
    a.dispatchEvent(new MouseEvent("click", { bubbles: true, detail: 2 }));
    assert.deepEqual(commands, [
      "select:a",
      "select:a",
      "select:a",
      "activate:a",
    ]);
  } finally {
    list.dispose();
    await cleanup();
  }
});

Deno.test("invalid collection mounts leave the host content intact", () => {
  const host = document.createElement("div");
  host.textContent = "Previous";
  const item = { id: "file", title: "File", depth: 0 };
  const snapshot = { id: "files", label: "Files", state: "Ready" as const };
  for (const rows of [[item, item], [{ ...item, id: "" }]]) {
    assert.throws(
      () => mountCollection(host, { snapshot: { ...snapshot, rows } }),
      /nonempty and unique/,
    );
  }
  assert.throws(
    () =>
      mountCollection(host, {
        autoTree: true,
        snapshot: {
          ...snapshot,
          tree: true,
          rows: [{ ...item, parent: item.id }],
        },
      }),
    /cycle/,
  );
  assert.equal(host.textContent, "Previous");
});

for (const autoTree of [false, true]) {
  Deno.test(`invalid trees preserve the mounted collection (autoTree=${autoTree})`, async () => {
    const { files, commands, cleanup } = mount(1360, application, {
      files: document.createElement("div"),
    });
    const root = { id: "root", title: "Root", depth: 0, expanded: true };
    const child = { id: "file", title: "File", depth: 1, parent: "root" };
    const cycle = [{ ...root, parent: "file" }, child];
    const snapshot = {
      id: "files",
      label: "Files",
      state: "Ready" as const,
      tree: true,
      rows: autoTree ? [child, root] : [root, child],
    };
    const current = () => files.querySelector<HTMLElement>('[tabindex="0"]')!;
    const tree = mountCollection(files, {
      snapshot,
      autoTree,
      onInteract: ({ action, row }) => commands.push(`${action}:${row.id}`),
    });
    try {
      current().focus();
      assert.ok(press("ArrowRight"));
      assert.equal(current().textContent, "File");
      for (const rows of [
        [child],
        [root, root],
        [{ ...root, id: "" }],
        [{ ...root, parent: "root" }],
        cycle,
        [{ ...root, id: "visible" }, ...cycle],
      ]) {
        assert.throws(() => tree.update({ ...snapshot, rows }), /Collection/);
        assert.equal(document.activeElement, current());
        assert.equal(current().textContent, "File");
      }
      assert.ok(press("Enter"));
      assert.deepEqual(commands, ["select:file"]);
      if (autoTree) {
        assert.ok(tree.toggle("root"));
        assert.equal(document.activeElement, current());
        assert.equal(current().getAttribute("aria-expanded"), "false");
        assert.throws(
          () => tree.update({ ...snapshot, filtering: true, rows: cycle }),
          /cycle/,
        );
        assert.equal(files.querySelector('[aria-level="2"]'), null);
        assert.ok(tree.toggle("root"));
        assert.ok(press("ArrowRight"));
        assert.equal(current().textContent, "File");
      }
    } finally {
      tree.dispose();
      await cleanup();
    }
  });
}

Deno.test("collection refresh retains keyboard navigation without taking focus from the editor", async () => {
  const { files, edit, commands, cleanup } = mount(1360, application, {
    files: document.createElement("div"),
  });
  const folder = { id: "folder", title: "Folder", depth: 0 };
  const file = { id: "file", title: "File", parent: "folder", depth: 1 };
  const snapshot = {
    id: "files",
    label: "Files",
    state: "Ready" as const,
    tree: true,
    rows: [folder, file],
  };
  const tree = mountCollection(files, {
    autoTree: true,
    snapshot,
    onInteract: ({ action, row }) => commands.push(`${action}:${row.title}`),
  });
  const current = () =>
    files.querySelector<HTMLElement>('[role="treeitem"][tabindex="0"]')!;
  try {
    current().focus();
    assert.ok(press("ArrowRight"));
    const renamed = { ...file, title: "Renamed" };
    tree.update({
      ...snapshot,
      rows: [folder, { ...file, id: "new" }, renamed],
    });
    assert.equal(document.activeElement, current());
    assert.equal(current().textContent, "Renamed");
    assert.ok(press("Enter"));
    assert.deepEqual(commands, ["select:Renamed"]);
    assert.ok(press("ArrowUp"));
    assert.equal(current().textContent, "File");
    assert.ok(press("Escape"));
    assert.deepEqual(commands, ["select:Renamed", "clear"]);
    tree.update(snapshot);
    assert.equal(document.activeElement, current());
    assert.equal(current().getAttribute("aria-level"), "1");
    assert.ok(press("ArrowRight"));
    assert.equal(document.activeElement, current());
    assert.equal(current().textContent, "File");
    tree.update({ ...snapshot, rows: [{ ...folder, expanded: false }, file] });
    assert.ok(press("ArrowRight"));
    assert.ok(press("ArrowRight"));
    tree.update({
      ...snapshot,
      rows: [folder, { ...file, parent: undefined, depth: 0 }],
    });
    assert.equal(document.activeElement, current());
    assert.equal(current().textContent, "File");
    tree.update(snapshot);
    files.hidden = true;
    tree.toggle("folder");
    assert.ok(!files.contains(document.activeElement));
    files.hidden = false;
    edit.focus();
    tree.toggle("folder");
    tree.update({ ...snapshot, rows: [folder] });
    assert.equal(document.activeElement, edit);
  } finally {
    tree.dispose();
    await cleanup();
  }
});

Deno.test("nested collection keeps hidden selection and recovers the nearest visible keyboard target", async () => {
  const { files, edit, commands, cleanup } = mount(1360, application, {
    files: document.createElement("div"),
  });
  const rows = [
    { id: "other", title: "Other", depth: 0 },
    { id: "workload", title: "Workload", depth: 0, expanded: true },
    {
      id: "recording",
      title: "Recording",
      depth: 1,
      parent: "workload",
      expanded: true,
    },
    {
      id: "path",
      title: "Path",
      depth: 2,
      parent: "recording",
      expanded: true,
    },
    { id: "call", title: "Call", depth: 3, parent: "path" },
  ];
  const snapshot = {
    id: "runs",
    label: "Runs",
    state: "Ready" as const,
    tree: true,
    rows,
    selectedIds: ["call"],
  };
  const tree = mountCollection(files, {
    snapshot,
    onInteract: ({ action, row }) => commands.push(`${action}:${row.id}`),
  });
  const current = () => files.querySelector<HTMLElement>('[tabindex="0"]')!;
  try {
    current().focus();
    assert.equal(current().textContent, "Call");
    tree.update({
      ...snapshot,
      rows: [...rows.slice(0, 2), { ...rows[2], expanded: false }],
    });
    assert.equal(document.activeElement, current());
    assert.equal(current().getAttribute("aria-level"), "2");
    assert.equal(current().getAttribute("aria-selected"), "false");
    assert.ok(press("Enter"));
    assert.deepEqual(commands, ["select:recording"]);
    tree.update(snapshot);
    assert.equal(document.activeElement, current());
    assert.equal(
      files.querySelector('[aria-selected="true"]')?.textContent,
      "Call",
    );
    assert.ok(press("ArrowRight") && press("ArrowRight"));
    assert.equal(document.activeElement?.textContent, "Call");
    tree.update({ ...snapshot, state: "Empty", rows: [], message: "No runs" });
    assert.equal(document.activeElement?.textContent, "No runs");
    tree.update(snapshot);
    assert.equal(document.activeElement?.textContent, "Call");
    edit.focus();
    tree.setSelection(["path"]);
    assert.equal(document.activeElement, edit);
    assert.equal(current().getAttribute("aria-level"), "3");
    current().focus();
    tree.setSelection(["other"]);
    assert.equal(document.activeElement, current());
    assert.equal(current().getAttribute("aria-level"), "3");
    tree.update({ ...snapshot, scope: "another", selectedIds: ["workload"] });
    assert.equal(document.activeElement, current());
    assert.equal(current().getAttribute("aria-level"), "1");
    assert.equal(current().getAttribute("aria-selected"), "true");
  } finally {
    tree.dispose();
    await cleanup();
  }
});

Deno.test("filtered collection exposes matches without losing nested disclosure state", async () => {
  const { files, commands, cleanup } = mount(1360, application, {
    files: document.createElement("div"),
  });
  const rows = [
    { id: "other", title: "Other", depth: 0 },
    { id: "root", title: "Root", depth: 0 },
    { id: "path", title: "Path", parent: "root", depth: 1 },
    { id: "leaf", title: "Match", parent: "path", depth: 2 },
  ];
  const snapshot = {
    id: "runs",
    label: "Runs",
    state: "Ready" as const,
    tree: true,
    rows,
    selectedIds: ["leaf"],
  };
  const tree = mountCollection(files, {
    snapshot,
    autoTree: true,
    onInteract: ({ action, row }) => commands.push(`${action}:${row.id}`),
  });
  const current = () => files.querySelector<HTMLElement>('[tabindex="0"]')!;
  try {
    assert.ok(tree.toggle("path"));
    assert.equal(current().getAttribute("aria-level"), "2");
    tree.update({ ...snapshot, filtering: true, rows: [rows[0]] });
    tree.update({ ...snapshot, filtering: true });
    assert.equal(current().textContent, "Match");
    current().focus();
    assert.ok(press("ArrowLeft"));
    assert.equal(current().getAttribute("aria-expanded"), "true");
    assert.ok(!tree.toggle("path"));
    current().querySelector<HTMLElement>(".workbench-collection-disclosure")!
      .click();
    assert.ok(press("ArrowLeft"));
    assert.equal(current().getAttribute("aria-level"), "1");
    assert.ok(press("ArrowRight"));
    tree.update(snapshot);
    assert.equal(current().getAttribute("aria-expanded"), "false");
    assert.equal(files.querySelector('[aria-level="3"]'), null);
    assert.deepEqual(commands, ["toggle:path"]);
    tree.update({ ...snapshot, scope: "fresh" });
    assert.equal(document.activeElement?.textContent, "Match");
  } finally {
    tree.dispose();
    await cleanup();
  }
});

Deno.test("rail theme toggle shares the manifest command, shortcut and checked state without selecting a view", async () => {
  const { root, app, modes, button, cleanup } = mount();
  try {
    const utility = ".workbench-activity-utilities button";
    const toggle = button(utility);
    const toolbar = button('[data-chrome-tool="appearance"]');
    const destination = button(
      '.workbench-activity-views [aria-current="true"]',
    );
    assert.equal(toggle.getAttribute("aria-label"), "Change colors");
    assert.equal(toggle.getAttribute("aria-keyshortcuts"), "Control+Alt+T");
    assert.equal(toggle.getAttribute("aria-haspopup"), null);
    const palette = toggle.querySelector<HTMLElement>(
      '[data-symbol="palette"]',
    );
    const initial = modes.at(-1);
    assert.equal(
      toggle.getAttribute("aria-pressed"),
      String(initial === "light"),
    );
    destination.focus();
    toggle.dispatchEvent(new MouseEvent("click", { bubbles: true, detail: 1 }));
    await Promise.resolve();
    assert.ok(
      palette?.style.getPropertyValue("--wb-symbol-mask"),
      "the palette has a mask without a canvas surface",
    );
    assert.equal(toggle.dataset.workbenchFocus, "pointer");
    assert.equal(modes.at(-1), initial === "light" ? "dark" : "light");
    assert.equal(
      toggle.getAttribute("aria-pressed"),
      String(modes.at(-1) === "light"),
    );
    assert.equal(
      toolbar.getAttribute("aria-pressed"),
      toggle.getAttribute("aria-pressed"),
    );
    assert.ok(
      document.activeElement === toggle &&
        destination.getAttribute("aria-current") === "true",
    );
    assert.ok(press("t", { ctrlKey: true, altKey: true }));
    assert.equal(modes.at(-1), initial);
    assert.equal(
      toggle.getAttribute("aria-pressed"),
      String(initial === "light"),
    );
    app.setCommandStates({
      appearance: { enabled: false, disabledReason: "Theme locked" },
    });
    assert.ok(toggle.disabled && toolbar.disabled);
    assert.equal(toggle.getAttribute("aria-description"), "Theme locked");
    toggle.click();
    assert.equal(modes.at(-1), initial);
    app.setCommandStates({ appearance: { visible: false } });
    assert.equal(root.querySelector(utility), null);
    app.setCommandStates({});
    assert.equal(
      button(utility).getAttribute("aria-pressed"),
      String(initial === "light"),
    );
  } finally {
    await cleanup();
  }
});

Deno.test("without a theme utility the rail opens Settings as a dialog", async () => {
  const { button, cleanup } = mount(1360, {
    ...application,
    layout: { ...application.layout, themeAction: undefined },
  });
  try {
    const settings = button(
      '.workbench-activity-utilities button[aria-label="Settings"]',
    );
    assert.equal(settings.getAttribute("aria-haspopup"), "dialog");
    assert.ok(settings.querySelector('[data-symbol="settings"]'));
    assert.equal(settings.getAttribute("aria-pressed"), null);
    settings.focus();
    settings.click();
    await Promise.resolve();
    assert.ok(document.querySelector('[role="dialog"] .wb-preferences'));
    press("Escape");
    await Promise.resolve();
    assert.equal(document.querySelector('[role="dialog"]'), null);
  } finally {
    await cleanup();
  }
});
