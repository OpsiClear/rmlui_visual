import { strict as assert } from "node:assert";
import { language } from "./visual.ts";
import { type WorkbenchManifest } from "./controller.ts";
import { application, mount, press, settle } from "./applicationChecksHarness.ts";

const settingsApplication = {
  ...application,
  ui: {
    ...application.ui,
    title: "Sketches",
    contributions: {
      ...application.ui.contributions,
      actions: [...application.ui.contributions.actions, { id: "settings.open", title: "Sketch Settings" }],
      settings: [
        {
          id: "sketch.grid", title: "Canvas grid", section: "Drawing", default: "dots",
          choices: [{ value: "dots", label: "Dots" }, { value: "lines", label: "Lines" }],
        },
        { id: "sketch.depth", title: "Link depth", section: "Drawing", default: 2, minimum: 1, maximum: 5 },
      ],
    },
  },
  layout: { ...application.layout, settingsAction: "settings.open" },
} satisfies WorkbenchManifest;
const settingsPanel = () => document.querySelector('[role="dialog"] .wb-preferences');
const settingRow = (id: string) => document.querySelector(`.wb-setting[data-setting="${id}"]`)!;
const modified = (id: string) => settingRow(id).classList.contains("wb-setting-modified");

function choose(id: string, value: string) {
  const select = settingRow(id).querySelector("select")!;
  select.value = value;
  select.dispatchEvent(new Event("change", { bubbles: true }));
}

function savedText(workspace: string) {
  const keys = Array.from({ length: localStorage.length }, (_, index) => localStorage.key(index)!);
  return keys.filter((key) => key.includes(workspace)).map((key) => localStorage.getItem(key)).join("\n");
}

function forget(workspace: string) {
  const keys = Array.from({ length: localStorage.length }, (_, index) => localStorage.key(index)!);
  for (const key of keys) if (key.includes(workspace)) localStorage.removeItem(key);
}

Deno.test("a host's settings command owns the rail gear and shortcut, and closing returns focus", async () => {
  const { root, app, modes, button, cleanup } = mount(1360, settingsApplication);
  const { controller } = app;
  try {
    const utilities = root.querySelectorAll<HTMLButtonElement>(".workbench-activity-utilities button");
    assert.deepEqual([...utilities].map((item) => item.getAttribute("aria-label")), ["Settings"]);
    assert.equal(controller.store.describeAction("local.settings"), undefined, "only one command opens Settings");
    const [gear] = utilities;
    assert.equal(gear.getAttribute("aria-keyshortcuts"), "Control+,");
    gear.focus();
    gear.click();
    await settle();
    assert.ok(settingsPanel()?.contains(document.activeElement));
    press("Escape");
    await settle();
    assert.equal(settingsPanel(), null);
    assert.ok(document.activeElement === gear);
    assert.ok(press(",", { ctrlKey: true }));
    assert.ok(settingsPanel());
    press("Escape");
    await settle();
    assert.ok(controller.dispatch("settings.open"));
    assert.ok(settingsPanel());
    press("Escape");
    await settle();

    const initial = modes.at(-1);
    button('[data-chrome-tool="appearance"]').click();
    assert.notEqual(modes.at(-1), initial, "the theme command still works outside the rail");
  } finally {
    await cleanup();
  }
});

Deno.test("openSettings goes to a section or page, and refuses an unknown title or a session dialog", async () => {
  const { app, cleanup } = mount(1360, settingsApplication);
  const { store } = app.controller;
  const current = () => document.querySelector('.wb-settings-entry[aria-current="true"]')?.textContent;
  try {
    assert.ok(!app.openSettings("Missing"));
    assert.equal(settingsPanel(), null);
    assert.ok(app.openSettings("Drawing"));
    await settle();
    assert.equal(current(), "Drawing");
    assert.ok(app.openSettings("Accessibility"));
    assert.equal(current(), "Accessibility");
    assert.ok(app.openSettings("Keyboard Shortcuts"));
    assert.equal(current(), "Keyboard Shortcuts");
    store.setDialog({
      id: "confirm", kind: "confirm", title: "Confirm", message: "Sure?", promptValue: "", placeholder: "",
      filters: "", defaultPath: "", fileMode: "openFile", actions: [], revision: 1, open: true,
    });
    await settle();
    assert.equal(settingsPanel(), null, "a session dialog takes over");
    assert.ok(!app.openSettings());
    assert.ok(!app.controller.dispatch("settings.open"));
    assert.equal(settingsPanel(), null);
    store.setDialog(null);
    assert.ok(app.openSettings());
  } finally {
    await cleanup();
  }
});

Deno.test("setSetting and the panel share one value, and a session value is neither saved nor modified", async () => {
  const workspace = "settings-values-check";
  const { app, cleanup } = mount(1360, settingsApplication, { workspace });
  try {
    assert.ok(app.openSettings());
    assert.ok(app.setSetting("sketch.grid", "lines"));
    assert.equal(settingRow("sketch.grid").querySelector("select")!.value, "lines");
    assert.ok(modified("sketch.grid"));
    choose("sketch.grid", "dots");
    assert.equal(app.setting("sketch.grid"), "dots");
    assert.ok(!modified("sketch.grid"));

    for (const [id, value] of [["sketch.grid", "stripes"], ["sketch.depth", 9], ["sketch.depth", "3"], ["missing", 1]] as const) {
      assert.ok(!app.setSetting(id, value), `${id} = ${value}`);
    }
    assert.equal(app.setting("sketch.grid"), "dots");
    assert.equal(app.setting("sketch.depth"), 2);

    assert.ok(app.setSetting("sketch.grid", "lines"));
    assert.ok(app.setSetting("sketch.depth", 4, { session: true }));
    await settle();
    assert.equal(app.setting("sketch.depth"), 4);
    assert.equal(settingRow("sketch.depth").querySelector("input")!.value, "4");
    assert.ok(!modified("sketch.depth"));
    assert.match(savedText(workspace), /sketch\.grid/);
    assert.doesNotMatch(savedText(workspace), /sketch\.depth/);
  } finally {
    await cleanup();
    forget(workspace);
  }
});

Deno.test("onSettingsChange starts from the saved values and reports each change once, with matching context keys", async () => {
  const workspace = "settings-change-check";
  const first = mount(1360, settingsApplication, { workspace });
  try {
    assert.ok(first.app.setSetting("sketch.grid", "lines"));
    await settle();
  } finally {
    await first.cleanup();
  }
  const reported: unknown[] = [];
  const { app, cleanup } = mount(1360, settingsApplication, {
    workspace,
    onSettingsChange: (values) => reported.push([values["sketch.grid"], values["sketch.depth"]]),
  });
  const keys = () => app.controller.store.contextKeys();
  try {
    assert.deepEqual(reported, [["lines", 2]]);
    assert.equal(keys()["config.sketch.grid"], "lines");
    assert.equal(keys().settingsOpen, false);
    assert.ok(app.openSettings());
    assert.equal(keys().settingsOpen, true);
    choose("sketch.grid", "dots");
    assert.ok(app.setSetting("sketch.grid", "dots"));
    assert.ok(app.setSetting("sketch.depth", 3, { session: true }));
    assert.deepEqual(reported, [["lines", 2], ["dots", 2], ["dots", 3]]);
    assert.equal(keys()["config.sketch.grid"], "dots");
    assert.equal(keys()["config.sketch.depth"], 3);
  } finally {
    await cleanup();
    forget(workspace);
  }
});

Deno.test("changes made in the Settings panel reach the stories that declare them", async () => {
  const actions = settingsApplication.ui.contributions.actions.map(({ id }) => id);
  const text = { role: "artist", want: "set up the canvas", benefit: "it suits my drawing" };
  const rest = { id: "rest", ...text, steps: [{ actions, result: "The host reacts", changes: ["host.revision"] }] };
  const changes = ["config.sketch.grid"];
  const declared = {
    interactions: [
      { id: "settings.change", title: "Change a setting" }, { id: "settings.reset", title: "Reset a setting" },
    ],
    stories: [{
      id: "grid", ...text,
      steps: [
        { actions: ["settings.change"], result: "The grid shows lines", expect: "config.sketch.grid == 'lines'", changes },
        { actions: ["settings.reset"], result: "The grid shows dots", expect: "config.sketch.grid == 'dots'", changes },
      ],
    }, rest],
  };
  for (const stories of [declared, { stories: [rest] }]) {
    const { app, cleanup } = mount(1360, settingsApplication, { stories });
    const recorder = app.controller.stories!;
    if (stories === declared) recorder.follow("grid");
    try {
      assert.ok(app.openSettings());
      choose("sketch.grid", "lines");
      assert.equal(app.setting("sketch.grid"), "lines");
      settingRow("sketch.grid").querySelector<HTMLButtonElement>(".wb-setting-reset")!.click();
      assert.equal(app.setting("sketch.grid"), "dots");
      assert.ok(app.setSetting("sketch.grid", "lines"));
      assert.deepEqual(
        recorder.records().map(({ action, trigger }) => [action, trigger]),
        stories === declared ? [["settings.change", "click"], ["settings.reset", "click"]] : [],
      );
      if (stories === declared) assert.equal(recorder.progress()[0].state, "completed");
    } finally {
      await cleanup();
    }
  }
});

Deno.test("a language switch updates an open workbench with the host's texts, and dispose restores the page", async () => {
  const page = document.documentElement;
  const before = page.getAttribute("lang");
  page.setAttribute("lang", "en-GB");
  // Host tables outlive a workbench, so this uses a language that no other check selects.
  const messages = {
    languages: ["nl"],
    messages: {
      Settings: ["Voorkeuren"], "Canvas grid": ["Raster"], Lines: ["Lijnen"], Project: ["Projectmap"],
      View: ["Weergave"], Preview: ["Voorbeeld"],
    },
  };
  const { root, app, cleanup } = mount(1360, settingsApplication, { messages });
  const rail = () => root.querySelector('.workbench-activity-item[data-container-id="project"]')!.getAttribute("aria-label");
  const shown = () => [
    rail(),
    root.querySelector(".workbench-menubar-titles button")!.textContent,
    root.querySelector('[data-chrome-tool="preview"]')!.getAttribute("aria-label"),
    settingsPanel()!.querySelector(".wb-settings-title")!.textContent,
    settingRow("sketch.grid").querySelector(".wb-setting-title")!.textContent,
    settingRow("sketch.grid").querySelectorAll("option")[1].textContent,
  ];
  const english = ["Project", "View", "Preview", "Settings", "Canvas grid", "Lines"];
  try {
    assert.ok(app.openSettings());
    assert.deepEqual(shown(), english);
    choose("appearance.language", "nl");
    assert.deepEqual(shown(), ["Projectmap", "Weergave", "Voorbeeld", "Voorkeuren", "Raster", "Lijnen"]);
    assert.deepEqual([page.lang, root.lang], ["nl", "nl"]);
    choose("appearance.language", "en");
    assert.deepEqual(shown(), english);
    assert.deepEqual([page.lang, root.lang], ["en", "en"]);
    assert.ok(app.setSetting("appearance.language", "nl"));
    assert.equal(rail(), "Projectmap");
  } finally {
    await cleanup();
  }
  try {
    assert.equal(language(), "en");
    assert.equal(page.getAttribute("lang"), "en-GB");
    assert.equal(root.getAttribute("lang"), null);
  } finally {
    if (before === null) page.removeAttribute("lang");
    else page.setAttribute("lang", before);
  }
});

Deno.test("the light/dark command saves a theme, and going back leaves the setting unmodified", async () => {
  const { app, modes, cleanup } = mount(1360, settingsApplication);
  try {
    assert.equal(app.setting("appearance.theme"), "");
    assert.equal(modes.at(-1), "dark");
    assert.ok(app.controller.dispatch("appearance"));
    assert.equal(app.setting("appearance.theme"), "paper");
    assert.equal(modes.at(-1), "light");
    assert.ok(app.controller.dispatch("appearance"));
    assert.equal(app.setting("appearance.theme"), "");
    assert.equal(modes.at(-1), "dark");
    assert.ok(app.openSettings());
    assert.ok(!modified("appearance.theme"));
  } finally {
    await cleanup();
  }
});

Deno.test("the light/dark command goes back to the last theme of the other mode, also after a reload", async () => {
  const workspace = "theme-switch-check";
  /** Open the page, choose a theme and switch once. */
  async function visit(chosen?: string) {
    const { app, cleanup } = mount(1360, settingsApplication, { workspace });
    try {
      if (chosen) assert.ok(app.setSetting("appearance.theme", chosen));
      assert.ok(app.controller.dispatch("appearance"));
      await settle();
      return app.setting("appearance.theme");
    } finally {
      await cleanup();
    }
  }
  try {
    assert.equal(await visit("nord"), "paper");
    assert.equal(await visit(), "nord");
    // Now the last theme is a light one, which is no way back from another light theme.
    assert.equal(await visit("quiet-light"), "");
    assert.equal(await visit(), "quiet-light");
  } finally {
    forget(workspace);
  }
});

Deno.test("automatic reveals respect the embedding width and cannot cover an active editor", async () => {
  const { app, info, edit, cleanup } = mount(280);
  try {
    edit.focus();
    assert.ok(!app.reveal("info", { allowDrawer: false }));
    assert.ok(!info.isConnected && document.activeElement === edit);
    assert.ok(app.reveal("info", { focus: true }));
    assert.ok(info.closest(".app-side-drawer"));
  } finally {
    await cleanup();
  }
});
