import { strict as assert } from "node:assert";
import { selectPseudoLocale } from "../workbench/locale.ts";
import { createStoryGuide, VSCODE_BUILTIN_THEMES } from "./visual.ts";
import { application, mount, press, settle } from "./applicationChecksHarness.ts";

Deno.test("a grouped picker heads its categories until something is typed, and can ask for words as typed", async () => {
  const { app, cleanup } = mount();
  const { store } = app.controller;
  const headings = () => [...document.querySelectorAll(".workbench-quick-pick-separator")].map((item) => item.textContent);
  const rows = () => [...document.querySelectorAll('.workbench-quick-pick [role="option"]')];
  const labels = () => rows().map((row) => row.querySelector(".workbench-quick-pick-label")!.textContent);
  const prompt = {
    placeholder: "Choose a goal", empty: "No goals", onAccept() {},
    items: [
      { id: "compare", title: "Compare two reports", category: "Reports" },
      { id: "send", title: "Send a report", category: "Reports" },
      { id: "hide", title: "Hide the panel", category: "Window" },
    ],
  };
  try {
    app.showQuickPick({ ...prompt, grouped: true, presentation: "Picker" });
    assert.deepEqual(headings(), ["Reports", "Window"]);
    assert.deepEqual(labels(), ["Compare two reports", "Send a report", "Hide the panel"]);
    assert.deepEqual(rows().map((row) => row.getAttribute("aria-description")), ["Reports", "Reports", "Window"]);
    store.setQuickPickQuery("report");
    assert.deepEqual(headings(), []);
    assert.deepEqual(labels(), ["Reports · Compare two reports", "Reports · Send a report"]);
    assert.ok(rows().every((row) => !row.hasAttribute("aria-description")));
    store.setQuickPickQuery("hdpnl");
    assert.deepEqual(labels(), []);
    store.setQuickPickQuery(" ");
    assert.deepEqual(headings(), ["Reports", "Window"]);

    app.showQuickPick(prompt);
    assert.deepEqual(headings(), ["Window"], "an ordinary picker separates its categories");
    assert.equal(labels()[0], "Reports · Compare two reports");
    store.setQuickPickQuery("hdpnl");
    assert.deepEqual(labels(), ["Window · Hide the panel"]);
  } finally {
    await cleanup();
  }
});

Deno.test("confirm answers for its button, Cancel, Escape and a takeover, and returns the focus", async () => {
  const { app, edit, cleanup } = mount();
  const { store } = app.controller;
  const ask = (destructive: boolean) =>
    app.confirm({ title: "Remove notes", message: "All notes will be lost.", action: "Remove All", destructive });
  const click = (label: string) =>
    [...document.querySelectorAll<HTMLButtonElement>('[role="dialog"] button')]
      .find((item) => item.textContent === label)!.click();
  let answer = Promise.resolve(true);
  try {
    edit.focus();
    answer = ask(true);
    await settle();
    assert.equal(document.querySelector('[role="dialog"] .rvis-dialog-title')!.textContent, "Remove notes");
    assert.equal(document.activeElement!.textContent, "Cancel", "a destructive action needs a deliberate choice");
    store.quickOpen();
    assert.equal(store.quickPick(), null);
    press("Escape");
    assert.equal(await answer, false);
    await settle();
    assert.ok(!document.querySelector('[role="dialog"]'));
    assert.ok(document.activeElement === edit);

    answer = ask(false);
    await settle();
    assert.equal(document.activeElement!.textContent, "Remove All");
    press("Enter");
    assert.equal(await answer, true);
    await settle();
    assert.ok(document.activeElement === edit);

    for (const [label, expected] of [["Cancel", false], ["Remove All", true]] as const) {
      answer = ask(true);
      await settle();
      click(label);
      assert.equal(await answer, expected, label);
      await settle();
      assert.ok(document.activeElement === edit);
    }

    const replaced = ask(false);
    answer = ask(false);
    assert.equal(await replaced, false);
    store.setDialog(null);
    assert.equal(await answer, false);
    answer = ask(false);
  } finally {
    await cleanup();
  }
  assert.equal(await answer, false, "nobody can answer once the workbench is gone");
});

Deno.test("announce puts a text into the polite live region, also when it repeats", async () => {
  const { app, root, cleanup } = mount();
  try {
    const region = root.querySelector('.workbench-activity-announcement[role="status"][aria-live="polite"]')!;
    app.announce("Done: Pick a row");
    assert.equal(region.textContent, "Done: Pick a row");
    const said = region.firstElementChild;
    app.announce("Done: Pick a row");
    assert.equal(region.textContent, "Done: Pick a row");
    assert.notEqual(region.firstElementChild, said, "a new node is read again");
  } finally {
    await cleanup();
  }
});

Deno.test("a Help menu keeps the workbench's own help below the host's items", async () => {
  const { ui } = application;
  const { app, root, cleanup } = mount(1360, {
    ...application,
    ui: {
      ...ui,
      workbench: {
        titleBar: {
          ...ui.workbench.titleBar,
          menus: [...ui.workbench.titleBar.menus, { id: "help", title: "Help", surface: "menubar.help" }],
        },
      },
      contributions: {
        ...ui.contributions,
        actions: [
          ...ui.contributions.actions,
          { id: "guide", title: "User Guide", placements: [{ surface: "menubar.help", group: 4 }] },
        ],
      },
    },
  });
  try {
    const help = [...root.querySelectorAll<HTMLButtonElement>(".workbench-menubar-titles button")]
      .find((item) => item.textContent === "Help")!;
    help.click();
    const items = [...document.querySelectorAll<HTMLButtonElement>('[role="menu"] button')];
    assert.deepEqual(items.map((item) => item.getAttribute("aria-label")), [
      "User Guide", "Command Palette", "Accessibility Help",
    ]);
    items[1].click();
    assert.equal(app.controller.store.quickPick()?.prefix, ">");
  } finally {
    await cleanup();
  }
});

Deno.test("a story guide asks for a redraw only when its rows change, whatever changed them", async () => {
  const actions = application.ui.contributions.actions.map(({ id }) => id).filter((id) => id !== "preview");
  const text = { role: "reader", want: "look at a file", benefit: "I know what is in it" };
  const { app, cleanup } = mount(1360, application, {
    stories: {
      interactions: [{ id: "row.pick", title: "Pick a row" }],
      stories: [
        {
          id: "look", ...text, given: "Open a folder", when: "files > 0",
          steps: [
            { actions: ["row.pick"], result: "The row is marked", changes: ["row"] },
            { actions: ["preview"], result: "The file is shown", changes: ["shown"] },
          ],
        },
        { id: "rest", ...text, steps: [{ actions, result: "The host reacts", changes: ["host.revision"] }] },
      ],
    },
  });
  const { store, stories } = app.controller;
  assert.ok(stories);
  let redraws = 0;
  const guide = createStoryGuide({
    stories, store, colors: () => ({ done: "green", action: "blue" }), announce: app.announce, onChange: () => redraws++,
  });
  function redrawn() {
    const changed = redraws > 0;
    redraws = 0;
    return changed;
  }
  const ids = () => guide.rows().map(({ id }) => id);
  try {
    assert.ok(!redrawn());
    guide.open("look");
    assert.ok(redrawn());
    assert.ok(ids().includes("story:given"));
    store.setContextKey("files", 1);
    assert.ok(redrawn(), "the story can start now");
    assert.ok(!ids().includes("story:given"));
    store.setContextKey("host.revision", 1);
    assert.ok(!redrawn());
    guide.select("story:step:1");
    assert.ok(redrawn());
    assert.ok(ids().includes("story:run"));
    app.setCommandStates({ preview: { enabled: false, disabledReason: "Select a file first" } });
    assert.ok(redrawn());
    assert.ok(!ids().includes("story:run"));
    stories.perform("row.pick", "click", () => store.setContextKey("row", "a"));
    assert.ok(redrawn());
    assert.equal(document.querySelector(".workbench-activity-announcement")!.textContent,
      "Done: Pick a row. Next: Preview");
    selectPseudoLocale((source) => `⟦${source}⟧`);
    assert.ok(redrawn());
    guide.dispose();
    selectPseudoLocale();
    guide.close();
    assert.ok(!redrawn());
  } finally {
    selectPseudoLocale();
    guide.dispose();
    await cleanup();
  }
});

Deno.test("embedded color theme picker checks the active preset and notifies same-mode changes", async () => {
  const { app, button, modes, themeNames, cleanup } = mount(1360, {
    ...application,
    ui: {
      ...application.ui as object,
      theme: {
        builtin: "Dark2026",
        inlineColors: { "editor.background": "#123456" },
        colorCustomizations: { focusBorder: "#369" },
      },
    },
  });
  const { store } = app.controller;
  const toggle = button('[data-chrome-tool="appearance"]');
  const palette = button(".workbench-command-palette");
  try {
    assert.equal(themeNames.at(-1), "Dark 2026");
    palette.focus();
    palette.click();
    store.setQuickPickQuery("Color Theme");
    assert.ok(press("Enter"));
    assert.deepEqual(
      store.quickPick()?.prompt.items.map((item) => item.title),
      Object.values(VSCODE_BUILTIN_THEMES).map((data) => data.label),
    );
    const checked = document.querySelector('.workbench-quick-pick-row[aria-checked="true"] .workbench-quick-pick-label');
    assert.equal(checked?.textContent, "Dark 2026");
    assert.ok(press("Escape"));
    assert.equal(document.activeElement, palette);
    assert.ok(app.controller.dispatch("colors"));
    store.setQuickPickQuery("Abyss");
    assert.ok(press("Enter"));
    assert.equal(themeNames.at(-1), "Abyss");
    assert.equal(modes.at(-1), "dark");
    assert.equal(document.documentElement.style.getPropertyValue("--vscode-editor-background"), "#000c18ff");
    assert.equal(document.documentElement.style.getPropertyValue("--vscode-focusBorder"), "#336699ff");
    assert.equal(toggle.getAttribute("aria-pressed"), "false");
    assert.equal(app.setBuiltinColorTheme("dracula"), false);
    assert.equal(themeNames.at(-1), "Abyss");
    assert.ok(app.setBuiltinColorTheme("visual-studio-dark"));
    assert.equal(themeNames.at(-1), "Dark (Visual Studio)");
    app.showColorThemePicker();
    const pick = store.quickPick()!;
    assert.equal(pick.prompt.items[pick.selectedIndex!].id, "visual-studio-dark");
    assert.deepEqual(pick.prompt.items.filter((item) => item.checked).map((item) => item.id), ["visual-studio-dark"]);
    assert.ok(press("Escape"));
    assert.ok(app.setBuiltinColorTheme("high-contrast-light"));
    assert.equal(document.documentElement.dataset.vscodeThemeKind, "vscode-high-contrast-light");
    assert.equal(toggle.getAttribute("aria-pressed"), "true");
    toggle.click();
    assert.equal(themeNames.at(-1), "Dark 2026");
    assert.equal(toggle.getAttribute("aria-pressed"), "false");
  } finally {
    await cleanup();
  }
});

Deno.test("contributed shortcuts follow button focus, defer to typing and share runtime command state", async () => {
  const { app, commands, modes, files, edit, button, cleanup } = mount();
  try {
    files.focus();
    assert.ok(press("g"));
    assert.ok(press("p", { ctrlKey: true }));
    button(".workbench-quick-open").click();
    assert.ok(app.reveal("edit", { focus: true }));
    assert.equal(document.activeElement, edit);
    assert.ok(!press("g"));
    assert.ok(!press("Escape"));
    assert.deepEqual(commands, ["preview", "find", "find"]);
    app.setCommandStates({
      preview: { enabled: false, disabledReason: "No selection" },
    });
    assert.ok(button('[data-chrome-tool="preview"]').disabled);
    assert.ok(button("button.workbench-status-item").disabled);
    files.focus();
    assert.ok(!press("g"));
    app.setCommandStates({});
    button("button.workbench-status-item").click();
    assert.deepEqual(commands, ["preview", "find", "find", "preview"]);
    const initial = modes.at(-1);
    const theme = button('[data-chrome-tool="appearance"]');
    theme.click();
    assert.equal(modes.at(-1), initial === "light" ? "dark" : "light");
    assert.equal(
      theme.getAttribute("aria-pressed"),
      String(modes.at(-1) === "light"),
    );
    button(".workbench-command-palette").click();
    assert.ok(document.querySelector(".workbench-quick-pick-row"));
    assert.ok(press("Escape"));
    assert.equal(document.querySelector(".workbench-quick-pick-row"), null);
    assert.ok(!commands.includes("clear"));
  } finally {
    await cleanup();
  }
});
