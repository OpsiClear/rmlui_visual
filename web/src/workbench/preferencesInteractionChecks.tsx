import { strict as assert } from "node:assert";
import type { Window as TestWindow } from "npm:happy-dom@20.8.9";
import { createSignal } from "solid-js";
import { render } from "solid-js/web";
import { ThemeProvider, useTheme } from "../theme/ThemeProvider.tsx";
import type { ThemeContextValue } from "../theme/types.ts";
import { dark2026, highContrastDark, light2026 } from "../theme/themes/vscode/index.ts";
import { addMessages, language, loadLanguage, selectLanguage } from "./locale.ts";
import type { SettingDefinition } from "./workbenchPreferencesData.ts";
import { createWorkbenchStore } from "./workbenchStore.ts";
import { WorkbenchSettings } from "./WorkbenchSettings.tsx";

const garden: SettingDefinition[] = [
  {
    id: "garden.map.grid", title: "Map grid", description: "Pattern behind every garden map.", section: "Map",
    default: "dots", choices: [{ value: "dots", label: "Dots" }, { value: "lines", label: "Lines" }],
    keywords: "background",
  },
  { id: "garden.map.labels", title: "Plant labels", section: "Map", default: true },
  { id: "garden.beds.depth", title: "Bed depth", section: "Beds", default: 30, minimum: 5, maximum: 90, unit: "cm" },
  { id: "garden.contact", title: "Contact", section: "Beds", default: "" },
];

type Options = Omit<Parameters<typeof WorkbenchSettings>[0], "store" | "opener"> & { scope?: string };

/** Mount only the panel, over a page that has an opener and listens for every key. */
function mountSettings({ scope, ...options }: Options = {}) {
  const view = document.defaultView!;
  const host = document.createElement("div");
  const opener = document.createElement("button");
  document.body.append(opener, host);
  opener.focus();
  const store = createWorkbenchStore();
  store.preferences.setCatalog({ title: "Garden planner", settings: garden });
  const keys: string[] = [];
  const heard = (event: Event) => { keys.push(`${event.type} ${(event as KeyboardEvent).key}`); };
  for (const name of ["keydown", "keypress", "keyup"]) document.addEventListener(name, heard);
  let theme!: ThemeContextValue;
  let open!: (section?: string) => boolean;
  function Settings() {
    theme = useTheme();
    return <WorkbenchSettings {...options} store={store} opener={(run) => { open = run; }} />;
  }
  const dispose = render(() => (
    <ThemeProvider appearanceStorageScope={scope} persistAppearance={!!scope}><Settings /></ThemeProvider>
  ), host);
  const settle = () => (view as unknown as TestWindow).happyDOM.waitUntilComplete();
  return {
    store, theme, open, opener, keys, settle,
    async dispose() {
      for (const name of ["keydown", "keypress", "keyup"]) document.removeEventListener(name, heard);
      dispose();
      host.remove();
      opener.remove();
      await settle();
    },
  };
}

const panel = () => document.querySelector<HTMLElement>(".wb-preferences");
const searchInput = () => document.querySelector<HTMLInputElement>('.wb-preferences [type="search"]')!;
const row = (id: string) => document.querySelector<HTMLElement>(`.wb-setting[data-setting="${id}"]`);
const select = (id: string) => row(id)!.querySelector<HTMLSelectElement>(".wb-setting-control select")!;
const input = (id: string) => row(id)!.querySelector<HTMLInputElement>(".wb-setting-control input")!;
const reset = (id: string) => row(id)!.querySelector<HTMLButtonElement>(".wb-setting-reset");
const rows = () => [...document.querySelectorAll<HTMLElement>(".wb-setting")].map((item) => item.dataset.setting);
const entries = () => [...document.querySelectorAll<HTMLButtonElement>(".wb-settings-entry")];
const current = () => document.querySelector<HTMLElement>('.wb-settings-entry[aria-current="true"]')?.textContent;
const entry = (title: string) => entries().find((item) => item.textContent === title)!;
const count = () => document.querySelector('.wb-settings-count [role="status"]')!.textContent;
const resetAll = () => document.querySelector<HTMLButtonElement>(".wb-settings-count button");
const modifiedFilter = () => document.querySelector<HTMLButtonElement>('[aria-label="Show Modified Settings"]')!;
const footer = () => document.querySelector(".wb-settings-status")!.textContent!;
// Comparing elements with assert.equal prints both trees on failure, which takes minutes.
const focused = (element: Element) => document.activeElement === element;

function button(text: string) {
  const item = [...document.querySelectorAll<HTMLButtonElement>(".wb-preferences button")]
    .find((button) => button.textContent === text);
  assert.ok(item && !item.disabled, `Expected enabled ${text} button`);
  item.click();
}
function change(control: HTMLSelectElement | HTMLInputElement, value: string) {
  control.value = value;
  if (control instanceof HTMLInputElement) control.dispatchEvent(new Event("input", { bubbles: true }));
  control.dispatchEvent(new Event("change", { bubbles: true }));
}
function search(value: string) {
  searchInput().value = value;
  searchInput().dispatchEvent(new Event("input", { bubbles: true }));
}
function press(key: string, options: KeyboardEventInit = {}) {
  const event = new KeyboardEvent("keydown", { key, bubbles: true, cancelable: true, ...options });
  document.activeElement!.dispatchEvent(event);
  return event.defaultPrevented;
}
const scopeInput = (value: string) =>
  document.querySelector<HTMLInputElement>(`.wb-preferences [aria-label="Settings scope"] input[value="${value}"]`);

/** A page's storage for the length of one check. */
async function withStorage(run: (storage: Storage) => Promise<void>) {
  const storage = document.defaultView!.localStorage;
  const prior = Object.getOwnPropertyDescriptor(globalThis, "localStorage");
  const initial = new Set(Array.from({ length: storage.length }, (_, i) => storage.key(i)));
  Object.defineProperty(globalThis, "localStorage", { configurable: true, value: storage });
  try {
    await run(storage);
  } finally {
    for (let i = storage.length - 1; i >= 0; --i) {
      const key = storage.key(i)!;
      if (!initial.has(key)) storage.removeItem(key);
    }
    if (prior) Object.defineProperty(globalThis, "localStorage", prior);
    else Reflect.deleteProperty(globalThis, "localStorage");
  }
}

Deno.test("Settings lists the framework's sections before the application's, and search filters both in place", async () => {
  const app = mountSettings();
  try {
    assert.ok(press(",", { ctrlKey: true }));
    await app.settle();
    assert.ok(focused(searchInput()));
    assert.deepEqual(entries().map((item) => item.textContent), [
      "General", "Appearance", "Accessibility", "Layout", "Editor", "Map", "Beds",
      "Keyboard Shortcuts", "Profiles", "Settings Sync",
    ]);
    assert.deepEqual(rows().slice(0, 2), ["appearance.language", "appearance.theme"]);
    assert.deepEqual(rows().slice(-4), garden.map(({ id }) => id));
    assert.equal(rows().includes("notifications.doNotDisturb"), false);
    const headings = [...document.querySelectorAll(".wb-settings-section")]
      .map((section) => section.getAttribute("aria-labelledby")!.split(" ")
        .map((id) => document.getElementById(id)!.textContent).join(" "));
    assert.deepEqual(headings.slice(-2), ["Garden planner Map", "Garden planner Beds"]);

    const found = (text: string) => {
      search(text);
      return rows();
    };
    assert.deepEqual(found("map grid"), ["garden.map.grid"]);
    assert.deepEqual(found("behind background LINES"), ["garden.map.grid"]);
    assert.match(panel()!.textContent!, /1 setting found/);
    assert.deepEqual(found("@id:garden.contact"), ["garden.contact"]);
    assert.deepEqual(found("beds"), ["garden.beds.depth", "garden.contact"]);
    assert.match(panel()!.textContent!, /2 settings found/);
    assert.deepEqual(entries().map((item) => item.textContent).slice(0, 2), ["Beds", "Keyboard Shortcuts"]);
    assert.deepEqual(found("german"), ["appearance.language"]);
    assert.deepEqual(found("font size"), ["appearance.textSize"]);
    assert.deepEqual(found("@modified"), []);
    assert.match(panel()!.textContent!, /No matching settings/);
    assert.equal(entries().filter((item) => item.tabIndex === 0).length, 1);
    button("Clear Search");
    assert.equal(searchInput().value, "");
    assert.ok(focused(searchInput()));
    assert.ok(rows().length > garden.length);
  } finally {
    await app.dispose();
  }
});

Deno.test("each setting type saves at once, keeps input that does not fit, and is modified only by a different value", async () => {
  const changes: Record<string, unknown>[] = [];
  const app = mountSettings({ onChange: (values) => changes.push(values) });
  const value = app.store.preferences.setting;
  try {
    assert.equal(changes.length, 1);
    assert.equal(changes[0]["garden.map.grid"], "dots");
    assert.equal(changes[0]["appearance.theme"], "");
    app.open("Map");
    assert.equal(current(), "Map");
    assert.ok(!document.querySelector(".wb-setting-modified, .wb-setting-reset"));

    change(select("garden.map.grid"), "lines");
    assert.equal(value("garden.map.grid"), "lines");
    assert.equal(app.store.contextKeys()["config.garden.map.grid"], "lines");
    assert.equal(changes.at(-1)!["garden.map.grid"], "lines");
    assert.match(row("garden.map.grid")!.textContent!, /Modified/);
    const labels = input("garden.map.labels");
    labels.click();
    assert.equal(value("garden.map.labels"), false);
    assert.equal(document.querySelector<HTMLLabelElement>(`label[for="${labels.id}"]`)!.textContent, "Plant labels");
    // The default chosen by hand is not an override.
    change(select("garden.map.grid"), "dots");
    assert.ok(!row("garden.map.grid")!.classList.contains("wb-setting-modified"));

    const depth = input("garden.beds.depth");
    const described = () => depth.getAttribute("aria-describedby")!.split(" ")
      .map((id) => document.getElementById(id)!.textContent).join(" ");
    assert.equal(described(), "cm");
    for (const text of ["900", "", "4"]) {
      change(depth, text);
      assert.equal(depth.value, text);
      assert.equal(depth.getAttribute("aria-invalid"), "true");
      assert.match(described(), /Enter a number from 5 to 90\./);
      assert.equal(value("garden.beds.depth"), 30);
    }
    // Another setting must not clear the draft.
    app.store.preferences.setSetting("garden.contact", "Ada");
    assert.equal(input("garden.contact").value, "Ada");
    assert.equal(depth.value, "4");
    change(depth, "45");
    assert.equal(depth.getAttribute("aria-invalid"), "false");
    assert.equal(value("garden.beds.depth"), 45);
    change(input("garden.contact"), "é".repeat(600));
    assert.match(row("garden.contact")!.querySelector('[role="alert"]')!.textContent!, /1024 bytes/);
    assert.equal(value("garden.contact"), "Ada");

    // A value from outside, a valid draft on close, and Reset all reach the same store.
    app.store.preferences.setSetting("garden.beds.depth", 60);
    assert.equal(depth.value, "60");
    depth.value = "75";
    depth.dispatchEvent(new Event("input", { bubbles: true }));
    assert.equal(value("garden.beds.depth"), 60);
    press("Escape");
    assert.ok(!panel());
    assert.equal(value("garden.beds.depth"), 75);
    app.open();
    reset("garden.beds.depth")!.click();
    assert.equal(value("garden.beds.depth"), 30);
    assert.ok(focused(input("garden.beds.depth")));
    search("@modified @id:garden.map.labels");
    reset("garden.map.labels")!.click();
    assert.ok(focused(input("garden.map.labels")));
  } finally {
    await app.dispose();
  }
});

Deno.test("a row that the search found stays while its value passes the default, until the query changes", async () => {
  const app = mountSettings();
  const { preferences } = app.store;
  try {
    preferences.setSetting("appearance.scale", 1.1);
    app.open();
    search("@modified");
    const scale = select("appearance.scale");
    scale.focus();
    for (const value of ["1", "0.9", "1"]) {
      change(scale, value);
      assert.equal(preferences.setting("appearance.scale"), Number(value));
      assert.ok(scale.isConnected && focused(scale));
      assert.equal(row("appearance.scale")!.classList.contains("wb-setting-modified"), value !== "1");
      assert.equal(count(), "1 setting found");
    }
    // A change from elsewhere joins the result. A new query starts over.
    preferences.setSetting("garden.contact", "Ada");
    assert.deepEqual(rows(), ["appearance.scale", "garden.contact"]);
    search("@modified ");
    assert.deepEqual(rows(), ["garden.contact"]);
    // Changing the language translates the words that found its row.
    search("translation");
    change(select("appearance.language"), "de");
    search("sprache");
    change(select("appearance.language"), "en");
    assert.deepEqual(rows(), ["appearance.language"]);
  } finally {
    await app.dispose();
  }
});

Deno.test("the filter shows changed settings, and Reset All with its Undo saves once", () =>
  withStorage(async (storage) => {
    const app = mountSettings({ scope: "reset-all-check" });
    const { preferences } = app.store;
    const ids = ["appearance.theme", "appearance.scale", "garden.map.grid", "garden.contact"];
    const chosen = ["nord", 1.2, "lines", "Ada"], defaults = ["", 1, "dots", ""];
    const values = () => ids.map(preferences.setting);
    const { setItem } = storage;
    let writes = 0;
    try {
      for (const [index, id] of ids.entries()) preferences.setSetting(id, chosen[index]);
      Object.defineProperty(storage, "setItem", {
        configurable: true,
        value(key: string, value: string) {
          ++writes;
          setItem.call(storage, key, value);
        },
      });
      app.open();
      assert.equal(resetAll(), null);
      search("map");
      modifiedFilter().focus();
      modifiedFilter().click();
      assert.equal(searchInput().value, "@modified map");
      assert.deepEqual(rows(), ["garden.map.grid"]);
      assert.equal(modifiedFilter().getAttribute("aria-pressed"), "true");
      assert.ok(focused(modifiedFilter()));
      // Only what the search shows.
      resetAll()!.click();
      assert.deepEqual(values(), chosen.with(2, "dots"));
      resetAll()!.click();
      assert.deepEqual(values(), chosen);
      modifiedFilter().click();
      assert.equal(searchInput().value, "map");
      assert.equal(resetAll(), null);

      search("@modified");
      assert.equal(count(), "4 settings found");
      const all = resetAll()!;
      assert.equal(all.textContent, "Reset All");
      all.focus();
      writes = 0;
      all.click();
      assert.equal(writes, 1);
      assert.deepEqual(values(), defaults);
      assert.deepEqual(rows(), ids);
      assert.equal(all.textContent, "Undo");
      assert.equal(all.getAttribute("aria-label"), "Undo: Reset All");
      assert.ok(focused(all));
      all.dispatchEvent(new MouseEvent("click", { bubbles: true, detail: 2 }));
      assert.deepEqual(values(), defaults, "a double click keeps the reset");
      all.click();
      assert.equal(writes, 2);
      assert.deepEqual(values(), chosen);
      assert.equal(all.textContent, "Reset All");
      assert.equal(all.getAttribute("aria-label"), null);

      all.click();
      change(select("garden.map.grid"), "lines");
      assert.equal(resetAll()!.textContent, "Reset All", "another change ends the offer");
      resetAll()!.click();
      search("@modified ");
      assert.equal(count(), "No matching settings");
      assert.equal(resetAll(), null, "a new query ends the offer");
      // Pages without settings lead back to them.
      button("Profiles");
      modifiedFilter().click();
      assert.equal(searchInput().value, "@modified");
      button("Keyboard Shortcuts");
      assert.equal(document.querySelector(".wb-settings-filter"), null);
    } finally {
      Object.defineProperty(storage, "setItem", { configurable: true, value: setItem });
      await app.dispose();
    }
  }));

Deno.test("Undo stays while another window saves a shortcut, and ends when that window changes a setting", () =>
  withStorage(async (storage) => {
    const view = document.defaultView!;
    const scope = "undo-check";
    const key = `rmlui_visual.workbench-preferences.v1:${scope}`;
    const app = mountSettings({ scope });
    const { preferences } = app.store;
    function saveElsewhere(change: Record<string, unknown>) {
      const theirs = JSON.parse(storage.getItem(key)!);
      Object.assign(theirs.profiles[0], change);
      storage.setItem(key, JSON.stringify(theirs));
      view.dispatchEvent(new view.StorageEvent("storage", { key, storageArea: storage }));
    }
    try {
      preferences.setSetting("workbench.hiddenTools", ["draw"]);
      preferences.setSetting("appearance.scale", 1.2);
      app.open();
      search("@modified size");
      resetAll()!.click();
      saveElsewhere({ bindings: { "workbench.action.quickOpen": "Alt+P" } });
      assert.equal(preferences.shortcut("workbench.action.quickOpen"), "Alt+P");
      assert.equal(resetAll()?.textContent, "Undo");
      resetAll()!.click();
      assert.equal(preferences.setting("appearance.scale"), 1.2);
      assert.equal(preferences.shortcut("workbench.action.quickOpen"), "Alt+P");
      resetAll()!.click();
      saveElsewhere({ user: { hiddenTools: ["erase"] } });
      assert.equal(resetAll(), null);
    } finally {
      await app.dispose();
    }
  }));

Deno.test("everyday words find a setting, in English and in the language on screen", async () => {
  const app = mountSettings({ notifications: true });
  try {
    app.open();
    for (const [language, words] of Object.entries({
      en: {
        bigger: "appearance.scale", larger: "appearance.textSize", sidebar: "workbench.compactRail",
        "make text bigger": "appearance.textSize", "make everything bigger": "appearance.scale",
        darkmode: "appearance.theme", "night mode": "appearance.theme", footer: "workbench.statusBarVisible",
        "screen reader": "accessibility.signals", epilepsy: "accessibility.reducedMotion", german: "appearance.language",
        // Whoever cannot read the interface searches in another language.
        Sprache: "appearance.language", 语言: "appearance.language",
      },
      de: {
        dunkel: "appearance.theme", Kontrast: "appearance.theme", Schriftgröße: "appearance.textSize",
        größer: "appearance.scale", "Schrift größer machen": "appearance.textSize",
        Seitenleiste: "workbench.compactRail", Spanisch: "appearance.language", darkmode: "appearance.theme",
      },
      ja: { ダーク: "appearance.theme", 大きく: "appearance.scale", ドイツ語: "appearance.language" },
      "zh-CN": { 深色: "appearance.theme", 字号: "appearance.textSize" },
      "zh-TW": { 深色: "appearance.theme" },
    })) {
      app.store.preferences.setSetting("appearance.language", language);
      await loadLanguage(language);
      for (const [word, id] of Object.entries(words)) {
        search(word);
        assert.ok(rows().includes(id), `${language}: ${word} finds ${rows().join(", ") || "nothing"}`);
      }
    }
  } finally {
    await app.dispose();
  }
});

Deno.test("a session value shows in the panel without being saved or marked modified", async () => {
  const app = mountSettings();
  const { preferences } = app.store;
  try {
    preferences.setSetting("garden.map.grid", "lines", "session");
    preferences.setSetting("appearance.theme", "light-2026", "session");
    assert.equal(app.theme.mode(), "light");
    app.open("Map");
    for (const id of ["garden.map.grid", "appearance.theme"]) {
      assert.match(row(id)!.textContent!, /Set for this session only\./);
      assert.ok(!row(id)!.classList.contains("wb-setting-modified"));
    }
    assert.equal(select("garden.map.grid").value, "lines");
    assert.equal(select("appearance.theme").value, "light-2026");
    assert.equal(JSON.parse(preferences.exportUserData()).profiles[0].theme, undefined);
    // A choice in the panel replaces it.
    change(select("appearance.theme"), "dark-plus");
    assert.equal(app.theme.mode(), "dark");
    assert.ok(row("appearance.theme")!.classList.contains("wb-setting-modified"));
    reset("appearance.theme")!.click();
    assert.equal(select("appearance.theme").value, "");
    assert.equal(preferences.setting("appearance.theme"), "");
  } finally {
    await app.dispose();
  }
});

Deno.test("no key reaches the page behind Settings, and focus returns to the opener", async () => {
  const app = mountSettings();
  let drawn = 0;
  app.store.addAction({ id: "draw", title: "Draw", shortcut: "Ctrl+D", placements: [] }, () => drawn++);
  const strike = (key: string, options: KeyboardEventInit = {}) => {
    const target = document.activeElement!;
    for (const name of ["keydown", "keypress", "keyup"]) {
      target.dispatchEvent(new KeyboardEvent(name, { key, bubbles: true, cancelable: true, ...options }));
    }
  };
  try {
    strike("d", { ctrlKey: true });
    assert.equal(drawn, 1);
    assert.equal(app.store.contextKeys().settingsOpen, false);
    // Like the rail's tooltip, which closes on blur and changes state afterwards.
    const [tooltip, setTooltip] = createSignal(true);
    app.opener.addEventListener("blur", () => { tooltip(); }, { once: true });
    app.open();
    setTooltip(false);
    await app.settle();
    assert.ok(focused(searchInput()));
    assert.equal(app.store.contextKeys().settingsOpen, true);
    app.keys.length = 0;
    for (const control of [searchInput(), select("appearance.theme"), entries()[0]]) {
      control.focus();
      strike("d", { ctrlKey: true });
      strike(",", { ctrlKey: true });
      strike("x");
    }
    // A control that goes away leaves focus on the page.
    app.store.preferences.setSetting("garden.beds.depth", 45);
    reset("garden.beds.depth")!.focus();
    app.store.preferences.resetSetting("garden.beds.depth");
    assert.ok(focused(document.body));
    strike("d", { ctrlKey: true });
    assert.ok(focused(searchInput()));
    // Chromium blurs the control first. The focus trap must not bring it back.
    select("appearance.density").focus();
    select("appearance.density").blur();
    assert.ok(focused(searchInput()));
    assert.deepEqual(app.keys, []);
    assert.equal(drawn, 1);

    search("grid");
    assert.ok(!press("Escape", { isComposing: true }));
    press("Escape");
    assert.equal(searchInput().value, "");
    assert.ok(panel());
    press("Escape", { repeat: true });
    assert.ok(panel());
    press("Escape");
    await app.settle();
    assert.ok(!panel());
    assert.ok(focused(app.opener));
    assert.equal(app.store.contextKeys().settingsOpen, false);
    strike("d", { ctrlKey: true });
    assert.equal(drawn, 2);
    // A dialog of the session wins.
    app.open();
    app.store.setDialog({
      id: "confirm", kind: "confirm", title: "Confirm", message: "Sure?", promptValue: "", placeholder: "",
      filters: "", defaultPath: "", fileMode: "openFile", actions: [], revision: 1, open: true,
    });
    assert.ok(!panel());
    assert.equal(app.open(), false);
  } finally {
    await app.dispose();
  }
});

Deno.test("the section list moves with the arrow keys, and pages follow the sections", async () => {
  const app = mountSettings();
  try {
    app.open("Beds");
    assert.equal(current(), "Beds");
    const tabStop = () => entries().filter((item) => item.tabIndex === 0);
    assert.deepEqual(tabStop().map((item) => item.textContent), ["Beds"]);
    tabStop()[0].focus();
    assert.ok(!press("ArrowDown", { altKey: true }));
    assert.ok(press("ArrowUp"));
    assert.equal(document.activeElement!.textContent, "Map");
    assert.equal(current(), "Map");
    press("ArrowDown");
    press("ArrowDown");
    assert.equal(current(), "Keyboard Shortcuts");
    assert.equal(document.activeElement!.textContent, "Keyboard Shortcuts");
    assert.ok(!row("appearance.theme"));
    press("End");
    assert.equal(current(), "Settings Sync");
    assert.ok(press("ArrowDown"));
    assert.equal(current(), "Settings Sync");
    press("Home");
    assert.equal(current(), "General");
    assert.ok(row("appearance.theme"));
    // A search on a page without its own list is a search for a setting.
    button("Profiles");
    search("grid");
    assert.deepEqual(rows(), ["garden.map.grid"]);
    assert.equal(app.open("Settings Sync"), true);
    assert.equal(current(), "Settings Sync");
    assert.equal(app.open("Nowhere"), false);
    assert.equal(current(), "Settings Sync");
  } finally {
    await app.dispose();
  }
});

Deno.test("Tab and Enter go from a section's entry to its first setting, and Shift+Tab goes back", async () => {
  const app = mountSettings();
  try {
    app.open("Beds");
    const beds = entry("Beds");
    for (const key of ["Tab", "Enter"]) {
      beds.focus();
      assert.ok(press(key));
      assert.ok(focused(input("garden.beds.depth")), key);
      assert.ok(press("Tab", { shiftKey: true }));
      assert.ok(focused(beds), `Shift+Tab after ${key}`);
    }
    beds.click();
    assert.ok(focused(beds));
    // Reset comes before the control. Enter must not land on it, and a held Enter must not press anything.
    app.store.preferences.setSetting("garden.beds.depth", 45);
    press("Enter");
    assert.ok(focused(input("garden.beds.depth")));
    assert.ok(press("Enter", { repeat: true }));
    assert.ok(!press("Tab", { shiftKey: true }));
    reset("garden.beds.depth")!.focus();
    assert.ok(press("Tab", { shiftKey: true }));
    assert.ok(focused(beds));
    // A narrow window has a menu instead of the list.
    const menu = document.querySelector<HTMLSelectElement>(".wb-settings-jump")!;
    menu.focus();
    change(menu, [...menu.options].find((option) => option.textContent === "Map")!.value);
    assert.ok(press("Tab"));
    assert.ok(focused(select("garden.map.grid")));
    // A page is a single part, which Tab reaches in the usual order.
    entry("Profiles").focus();
    assert.ok(!press("Tab"));
    assert.ok(press("Enter"));
    assert.equal(current(), "Profiles");
    assert.ok(focused(document.querySelector(".wb-profiles select")!));
    // On a page, the entry of a section goes to that section.
    entry("Layout").focus();
    assert.ok(press("Enter"));
    assert.ok(focused(input("workbench.compactRail")));
  } finally {
    await app.dispose();
  }
});

Deno.test("a workspace value brings the scope choice, and each scope shows its own value", async () => {
  const app = mountSettings();
  const { preferences } = app.store;
  try {
    app.open();
    assert.ok(!scopeInput("workspace"));
    preferences.set("density", "compact", "workspace");
    assert.ok(scopeInput("user")!.checked);
    assert.equal(select("appearance.density").value, "default");
    assert.match(row("appearance.density")!.textContent!, /This workspace uses Compact instead\./);
    change(select("appearance.density"), "compact");
    scopeInput("workspace")!.click();
    assert.ok(!row("appearance.theme"));
    assert.equal(select("appearance.density").value, "compact");
    assert.ok(!row("appearance.density")!.classList.contains("wb-setting-modified"));
    change(select("appearance.density"), "default");
    assert.equal(preferences.values().density, "default");
    reset("appearance.density")!.click();
    assert.equal(preferences.values().density, "compact");
    // The last workspace value is gone, but the choice stays until the panel closes.
    assert.ok(scopeInput("workspace")!.checked);
    preferences.setSetting("garden.beds.depth", 45, "workspace");
    assert.equal(input("garden.beds.depth").value, "45");
    scopeInput("user")!.click();
    assert.equal(input("garden.beds.depth").value, "30");
  } finally {
    await app.dispose();
  }
});

Deno.test("hidden items can be shown again from Settings", async () => {
  const app = mountSettings();
  const { store } = app;
  try {
    store.addAction({ id: "draw", title: "$(edit) Draw", placements: [] });
    store.preferences.set("hiddenTools", ["editor:draw", "gone.tool", "last.tool"]);
    app.open("Layout");
    const list = () => row("workbench.hiddenTools")!;
    const show = (name: string) => list().querySelector<HTMLButtonElement>(`button[aria-label="Show ${name}"]`)!.click();
    const next = () => document.activeElement!.getAttribute("aria-label");
    assert.deepEqual([...list().querySelectorAll("li > span")].map((item) => item.textContent), [
      "Draw", "gone.tool", "last.tool",
    ]);
    show("gone.tool");
    assert.deepEqual(store.preferences.values().hiddenTools, ["editor:draw", "last.tool"]);
    assert.equal(next(), "Show last.tool");
    show("last.tool");
    assert.equal(next(), "Show Draw");
    show("Draw");
    assert.ok(!list().classList.contains("wb-setting-modified"));
    assert.match(list().textContent!, /None/);
    assert.ok(focused(searchInput()));
  } finally {
    await app.dispose();
  }
});

Deno.test("switching the language updates an open panel and lang, and leaving restores both", async () => {
  addMessages({
    languages: ["de"],
    messages: {
      "Settings": ["Einstellungen"], "Map grid": ["Kartenraster"], "Color theme": ["Farbdesign"],
      "Search settings": ["Einstellungen durchsuchen"], "Now using {language}.": ["Aktuell: {language}."],
      "Open Settings": ["Einstellungen öffnen"],
    },
  });
  const root = document.documentElement;
  const before = root.getAttribute("lang");
  root.setAttribute("lang", "fr");
  const host = document.createElement("div");
  const app = mountSettings({ host });
  try {
    app.open();
    const theme = row("appearance.theme")!;
    const title = () => row("appearance.theme")!.querySelector("label")!.textContent;
    const picker = select("appearance.language");
    picker.focus();
    assert.equal(picker.selectedOptions[0].textContent, "Automatic (system)");
    assert.match(row("appearance.language")!.textContent!, /Now using English\./);
    change(picker, "de");
    assert.equal(language(), "de");
    assert.equal(root.getAttribute("lang"), "de");
    assert.equal(host.getAttribute("lang"), "de");
    assert.equal(title(), "Farbdesign");
    assert.equal(searchInput().getAttribute("aria-label"), "Einstellungen durchsuchen");
    assert.equal(document.querySelector(".rvis-dialog-title")!.textContent, "Einstellungen");
    // The rows stay in place, so the control keeps its focus.
    assert.ok(focused(picker));
    assert.ok(theme.isConnected);
    // Both languages find a setting, and names stay as they are.
    for (const text of ["kartenraster", "map grid"]) {
      search(text);
      assert.deepEqual(rows(), ["garden.map.grid"]);
    }
    search("");
    assert.ok([...select("appearance.language").options].some((option) => option.textContent === "日本語"));
    assert.ok([...select("appearance.theme").options].some((option) => option.textContent === "Dark Modern"));
    // A command keeps its English title, which menus translate when they show it.
    assert.equal(app.store.describeAction("local.settings")!.definition.title, "Open Settings");
    app.store.preferences.setSetting("appearance.language", "en", "session");
    assert.equal(title(), "Color theme");
    assert.equal(root.getAttribute("lang"), "en");
    app.store.preferences.setSetting("appearance.language", "de");
    assert.equal(language(), "de");
  } finally {
    await app.dispose();
    assert.equal(language(), "en");
    assert.equal(root.getAttribute("lang"), "fr");
    assert.equal(host.getAttribute("lang"), null);
    if (before === null) root.removeAttribute("lang");
    else root.setAttribute("lang", before);
    selectLanguage("en");
  }
});

Deno.test("the footer says why changes are not saved, and saved values that do not fit are reported", () =>
  withStorage(async (storage) => {
    const scope = "settings-footer-check";
    const key = `rmlui_visual.workbench-preferences.v1:${scope}`;
    storage.setItem(key, JSON.stringify({
      profiles: [{ name: "Default", user: { density: "roomy" }, settings: { "garden.beds.depth": 900, "garden.contact": "Ada" } }],
    }));
    const warn = console.warn;
    const warnings: string[] = [];
    console.warn = (text: string) => { warnings.push(text); };
    const app = mountSettings({ scope });
    try {
      app.open();
      assert.deepEqual(warnings, ["Ignored saved settings that are not valid: appearance.density, garden.beds.depth"]);
      assert.equal(input("garden.contact").value, "Ada");
      assert.equal(input("garden.beds.depth").value, "30");
      assert.match(row("garden.beds.depth")!.textContent!, /The saved value is not valid, so it is ignored\./);
      assert.match(footer(), /^Saved in this browser · Profile: Default$/);
      const { setItem } = storage;
      Object.defineProperty(storage, "setItem", {
        configurable: true,
        value() { throw new DOMException("Full", "QuotaExceededError"); },
      });
      change(input("garden.beds.depth"), "45");
      await app.store.preferences.flushStorage();
      assert.match(footer(), /browser storage is full/);
      assert.equal(app.store.preferences.setting("garden.beds.depth"), 45);
      Object.defineProperty(storage, "setItem", { configurable: true, value: setItem });
      change(input("garden.beds.depth"), "50");
      await app.store.preferences.flushStorage();
      assert.match(footer(), /^Saved in this browser/);
      assert.equal(JSON.parse(storage.getItem(key)!).profiles[0].settings["garden.beds.depth"], 50);
      storage.setItem(key, JSON.stringify({
        profiles: [{ name: "Default", user: {}, settings: { "garden.beds.depth": 10 } }],
      }));
      change(input("garden.beds.depth"), "60");
      await app.store.preferences.flushStorage();
      assert.match(footer(), /Another window changed these preferences/);
      button("Load Saved Version");
      assert.equal(input("garden.beds.depth").value, "10");
    } finally {
      console.warn = warn;
      await app.dispose();
    }
  }));

Deno.test("damaged saved settings are reported, and the next change saves again", () =>
  withStorage(async (storage) => {
    const scope = "damaged-settings-check";
    const key = `rmlui_visual.workbench-preferences.v1:${scope}`;
    storage.setItem(key, '{"profiles":[{"name":"Default"');
    const app = mountSettings({ scope });
    try {
      app.open();
      assert.match(footer(), /could not be read, so the defaults apply/);
      assert.equal(select("garden.map.grid").value, "dots");
      change(select("garden.map.grid"), "lines");
      assert.match(footer(), /^Saved in this browser/);
      assert.equal(JSON.parse(storage.getItem(key)!).profiles[0].settings["garden.map.grid"], "lines");
    } finally {
      await app.dispose();
    }
  }));

Deno.test("a host can leave out the pages after the settings, with their commands and the profile note", () =>
  withStorage(async () => {
    const app = mountSettings({ scope: "no-pages-check", pages: [] });
    try {
      for (const id of ["local.shortcuts", "local.profiles", "local.settingsSync"]) {
        assert.equal(app.store.describeAction(id), undefined);
      }
      assert.equal(app.open("Profiles"), false);
      assert.ok(app.open());
      assert.equal(entries().at(-1)!.textContent, "Beds");
      assert.equal(document.querySelector(".wb-settings-pages"), null);
      assert.equal(document.querySelector(".wb-settings-status"), null);
      search("nothing matches this");
      assert.deepEqual(entries(), []);
      button("Clear Search");
      assert.ok(rows().length > garden.length);
    } finally {
      await app.dispose();
    }
  }));

Deno.test("the host's own command opens Settings instead of the built-in one", async () => {
  const app = mountSettings({ action: "garden.settings" });
  try {
    app.store.addAction({ id: "garden.settings", title: "Settings", shortcut: "Ctrl+,", placements: [] });
    assert.equal(app.store.describeAction("local.settings"), undefined);
    assert.ok(app.store.describeAction("local.shortcuts"));
    assert.ok(press(",", { ctrlKey: true }));
    assert.ok(panel());
    press("Escape");
    // From the palette, which closes as the panel opens.
    app.store.showQuickPick({
      placeholder: "", empty: "", presentation: "Search", items: [{ id: "local.profiles", title: "Switch Profile" }],
      onAccept: (id) => { app.store.invokeAction(id); },
    });
    assert.ok(app.store.acceptQuickPick());
    assert.equal(current(), "Profiles");
  } finally {
    await app.dispose();
  }
});

Deno.test("settings dialog records shortcuts, restores overrides and switches profile themes after reload", () =>
  withStorage(async () => {
    const scope = "preferences-interaction-check";
    let count = 0;
    function mount() {
      const app = mountSettings({ scope, workspaceSettings: true, notifications: true });
      app.store.addAction({ id: "draw", title: "Draw", shortcut: "Ctrl+D", placements: [] }, () => count++);
      return app;
    }
    function selectTheme(control: HTMLSelectElement, name: string) {
      change(control, [...control.options].find((option) => option.textContent === name)!.value);
    }
    const userTheme = () => select("appearance.theme");
    const profileTheme = () => document.querySelectorAll<HTMLSelectElement>(".wb-profiles select")[1];
    let app = mount();
    const { settle } = app;
    try {
      app.open();
      assert.ok(row("notifications.doNotDisturb"));
      const hostTheme = JSON.stringify({
        name: "Host",
        type: "dark",
        colors: { "editor.background": "#102030" },
        presetColors: {
          "dark-2026": { "editor.background": "#112233" },
          "light-2026": { "editor.background": "#ddeeff", "toolbar.activeBackground": "#456789" },
          "dark-plus": { "editor.background": "#123456" },
          "visual-studio-dark": { "editor.background": "#234567" },
        },
      });
      const { theme } = app;
      theme.setServerDefaultVSCodeTheme(hostTheme);
      assert.equal(userTheme().selectedOptions[0].textContent, "Default (Host)");
      assert.equal(theme.resolveThemeColor("editor.background"), "#102030ff");
      selectTheme(userTheme(), "Dark+");
      assert.equal(theme.resolveThemeColor("editor.background"), "#123456ff");
      selectTheme(userTheme(), "Dark (Visual Studio)");
      assert.equal(theme.resolveThemeColor("editor.background"), "#234567ff");
      assert.equal(JSON.parse(app.store.preferences.exportUserData()).profiles[0].theme, "visual-studio-dark");
      selectTheme(userTheme(), dark2026.name);
      assert.equal(theme.resolveThemeColor("editor.background"), "#112233ff");
      selectTheme(userTheme(), light2026.name);
      assert.equal(document.documentElement.dataset.theme, "light");
      assert.equal(theme.resolveThemeColor("editor.background"), "#ddeeffff");
      assert.equal(document.documentElement.style.getPropertyValue("--vscode-toolbar-activeBackground"), "#456789ff");
      assert.deepEqual(JSON.parse(theme.retainedAppearance().vscodeThemeJson!).colors, light2026.colors);
      theme.setColorCustomizations({ "editor.background": "#abcdef" });
      assert.equal(theme.resolveThemeColor("editor.background"), "#abcdefff");
      theme.setColorCustomizations({});
      theme.setServerLiveTheme(hostTheme);
      assert.equal(theme.resolveThemeColor("editor.background"), "#102030ff");
      assert.match(row("appearance.theme")!.textContent!, /The connected host's theme is showing\./);
      const variant = JSON.stringify({
        ...light2026, colors: { ...light2026.colors, "editor.background": "#fedcba" },
      });
      assert.ok(theme.loadVSCodeTheme(variant));
      assert.equal(theme.resolveThemeColor("editor.background"), "#fedcbaff");
      assert.equal(userTheme().selectedOptions[0].textContent, "Custom theme");
      assert.equal(JSON.parse(app.store.preferences.exportUserData()).profiles[0].theme, undefined);
      selectTheme(userTheme(), light2026.name);
      assert.equal(theme.resolveThemeColor("editor.background"), "#ddeeffff");
      button("Profiles");
      assert.ok(!scopeInput("workspace"));
      assert.equal(profileTheme().selectedOptions[0].textContent, light2026.name);
      theme.setServerLiveTheme(JSON.stringify(highContrastDark));
      assert.equal(theme.themeName(), highContrastDark.name);
      assert.equal(profileTheme().selectedOptions[0].textContent, light2026.name);
      assert.equal(JSON.parse(app.store.preferences.exportUserData()).profiles[0].theme, "light-2026");
      app.open();
      reset("appearance.theme")!.click();
      assert.equal(JSON.parse(app.store.preferences.exportUserData()).profiles[0].theme, undefined);
      theme.setServerDefaultVSCodeTheme(null);
      assert.equal(userTheme().value, "");
      assert.equal(document.documentElement.dataset.theme, "dark");
      change(select("appearance.density"), "compact");
      scopeInput("workspace")!.click();
      change(select("appearance.density"), "default");
      app.store.preferences.set("density", "default", "workspace");

      button("Keyboard Shortcuts");
      assert.ok(!scopeInput("user"));
      searchInput().focus();
      press("d", { ctrlKey: true });
      assert.equal(count, 0);
      search("draw");
      button("Edit");
      await Promise.resolve();
      assert.ok(document.activeElement?.hasAttribute("data-shortcut-recorder"));
      assert.ok(press("F1"));
      assert.match(document.querySelector('.wb-key-recorder [role="alert"]')!.textContent!, /Command Palette/);
      assert.equal(app.store.quickPick(), null);
      assert.ok(press("Escape"));
      assert.ok(panel());
      assert.equal(app.store.describeAction("draw")!.definition.shortcut, "Ctrl+D");
      assert.equal(document.activeElement?.getAttribute("aria-label"), "Edit shortcut for Draw");
      button("Edit");
      await Promise.resolve();
      assert.ok(press("k", { altKey: true, shiftKey: true }));
      app.store.setRemoteActionStatuses({ draw: { enabled: true } });
      assert.ok(press("Enter"));
      assert.equal(app.store.describeAction("draw")!.definition.shortcut, "Alt+Shift+K");
      button("Remove");
      assert.equal(app.store.describeAction("draw")!.definition.shortcut, undefined);
      button("Reset");
      assert.equal(app.store.describeAction("draw")!.definition.shortcut, "Ctrl+D");
      button("Edit");
      await Promise.resolve();
      press("k", { altKey: true, shiftKey: true });
      button("Save");
      search("@modified @command:draw");
      assert.ok(document.querySelector('[data-command="draw"]'));
      search("@source:default @command:draw");
      assert.ok(!document.querySelector('[data-command="draw"]'));
      const legacyId = "Publish report (F6)";
      app.store.addAction({
        id: legacyId, title: "Publish report", category: "Reports", shortcut: "Ctrl+Alt+E", placements: [],
      });
      search(legacyId);
      const report = document.querySelector(`[data-command="${legacyId}"]`)!;
      assert.equal(report.querySelector("strong")!.textContent, "Reports: Publish report");
      assert.ok(report.querySelector('button[aria-label="Edit shortcut for Reports: Publish report"]'));
      assert.equal(report.querySelector("kbd")!.textContent, "Ctrl+Alt+E");
      assert.doesNotMatch(report.textContent!, /F6/);
      button("Command IDs");
      assert.equal(report.querySelector("code")!.textContent, legacyId);
      search("@keybinding:F6");
      assert.ok(!report.isConnected);

      button("Profiles");
      const profile = () => document.querySelectorAll<HTMLSelectElement>(".wb-profiles select")[0];
      selectTheme(profileTheme(), light2026.name);
      assert.equal(document.documentElement.dataset.theme, "light");
      const name = document.querySelector<HTMLInputElement>(".wb-profiles input")!;
      name.value = "Presentation";
      button("Create Profile");
      assert.equal(app.store.preferences.profile(), "Presentation");
      assert.equal(document.documentElement.dataset.theme, "dark");
      assert.equal(app.store.describeAction("draw")!.definition.shortcut, "Ctrl+D");
      change(profile(), "Default");
      assert.equal(document.documentElement.dataset.theme, "light");
      assert.equal(app.store.preferences.values().density, "default");
      assert.equal(app.store.preferences.inherited("density", "workspace"), "compact");
      change(profile(), "Presentation");
      selectTheme(profileTheme(), highContrastDark.name);
      app.open();
      scopeInput("user")!.click();
      assert.equal(userTheme().selectedOptions[0].textContent, highContrastDark.name);
      app.store.preferences.setShortcut("draw", "Ctrl+Alt+X");
      const exported = app.store.preferences.exportUserData();
      const profiles = JSON.parse(exported).profiles;
      assert.equal(profiles[0].theme, "light-2026");
      assert.equal(profiles[1].theme, "high-contrast-dark");
      change(userTheme(), "");
      app.store.preferences.setShortcut("draw", null);
      button("Settings Sync");
      const file = document.querySelector<HTMLInputElement>('.wb-preferences input[type="file"]')!;
      Object.defineProperty(file, "files", { writable: true, value: [new File([exported], "profiles.json")] });
      file.dispatchEvent(new Event("change", { bubbles: true }));
      await settle();
      assert.equal(app.store.describeAction("draw")!.definition.shortcut, undefined);
      button("Replace Local Profiles");
      await settle();
      assert.equal(document.documentElement.dataset.vscodeThemeKind, "vscode-high-contrast");
      assert.equal(app.store.describeAction("draw")!.definition.shortcut, "Ctrl+Alt+X");
      assert.equal(app.store.preferences.scoped("workspace").density, "default");
      await app.store.preferences.flushStorage();
      await app.dispose();
      app = mount();
      await settle();
      assert.equal(app.store.preferences.profile(), "Presentation");
      assert.equal(document.documentElement.dataset.vscodeThemeKind, "vscode-high-contrast");
      assert.equal(app.store.preferences.values().density, "default");
      assert.ok(!press("d", { ctrlKey: true }));
      assert.ok(press("x", { ctrlKey: true, altKey: true }));
      assert.ok(app.store.preferences.selectProfile("Default"));
      assert.equal(document.documentElement.dataset.theme, "light");
      assert.ok(press("k", { altKey: true, shiftKey: true }));
      assert.equal(count, 2);
      assert.ok(app.store.preferences.selectProfile("Presentation"));
      assert.ok(!press("k", { altKey: true, shiftKey: true }));
    } finally {
      await app.dispose();
    }
  }));
