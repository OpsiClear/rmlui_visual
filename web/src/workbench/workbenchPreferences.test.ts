import { assert, assertEquals, assertThrows } from "https://deno.land/std@0.224.0/assert/mod.ts";
import { Window as BrowserWindow } from "npm:happy-dom@20.8.9";
import { bindCameraKeyboard, type CameraKeyboardCode } from "../modules/viewport/keyboardControlUtils.ts";
import { createWorkbenchPreferences, type WorkbenchPreferences } from "./workbenchPreferences.ts";
import type { SettingDefinition } from "./workbenchPreferencesData.ts";
import { createPreferenceSync, type SyncFile } from "./workbenchPreferencesSync.ts";
import { createWorkbenchStore } from "./workbenchStore.ts";
import { bindWorkbenchShortcuts, shortcutConflicts, shortcutIndex } from "./shortcutDispatcher.ts";
import { shortcutFromEvent } from "./shortcutKeys.ts";

const garden: SettingDefinition[] = [
  { id: "garden.depth", title: "Bed depth", section: "Beds", default: 30, minimum: 5, maximum: 90 },
  {
    id: "garden.grid", title: "Map grid", section: "Map", default: "dots",
    choices: [{ value: "dots", label: "Dots" }, { value: "lines", label: "Lines" }],
  },
  { id: "garden.labels", title: "Plant labels", section: "Map", default: true },
];

function workspaceStorage(saved = new Map<string, string>()) {
  const storage = {
    getItem: (key: string) => saved.get(key) ?? null,
    setItem: (key: string, value: string) => { saved.set(key, value); },
  };
  return (workspace: string) => {
    const preferences = createWorkbenchPreferences({ storage });
    preferences.setWorkspace(workspace);
    return preferences;
  };
}

Deno.test("values this version does not know survive loading, saving, merging and importing", () => {
  const key = "rmlui_visual.workbench-preferences.v1:garden";
  const saved = new Map([[key, JSON.stringify({
    profiles: [{
      name: "Default",
      user: { density: "compact", future: { a: 1 } },
      settings: { "garden.depth": 45, "garden.retired": "x" },
    }],
    workspace: { futureShared: true },
    workspaceSettings: { "garden.other": 1 },
  })]]);
  const read = () => JSON.parse(saved.get(key)!);
  const reopen = workspaceStorage(saved);
  const first = reopen("garden");
  first.setCatalog({ title: "Garden", settings: garden });
  assertEquals(first.setting("garden.depth"), 45);
  assertEquals(first.setting("garden.retired"), undefined);
  const second = reopen("garden");
  second.setCatalog({ title: "Garden", settings: garden });

  first.setSetting("garden.grid", "lines");
  first.set("textSize", 1.2);
  // This window has not seen the other one's changes yet.
  second.setSetting("garden.labels", false);
  assertEquals(second.setting("garden.grid"), "lines");
  second.setSetting("garden.grid", "dots", "workspace");
  assertEquals(read().profiles[0].settings, {
    "garden.depth": 45, "garden.retired": "x", "garden.grid": "lines", "garden.labels": false,
  });
  assertEquals(read().profiles[0].user, { density: "compact", future: { a: 1 }, textSize: 1.2 });
  assertEquals(read().workspace, { futureShared: true });
  assertEquals(read().workspaceSettings, { "garden.other": 1, "garden.grid": "dots" });

  // The same setting changed on both sides is a conflict.
  first.setSetting("garden.depth", 50);
  assert(!first.storageConflict());
  second.setSetting("garden.depth", 60);
  assert(second.storageConflict());
  second.resolveStorageConflict(false);
  assertEquals(read().profiles[0].settings["garden.depth"], 60);

  const exported = second.exportUserData();
  assert(!/garden|future/.test(exported));
  const data = JSON.parse(exported);
  data.profiles[0].user = { density: "default" };
  data.profiles.push({ ...data.profiles[0], name: "Guest" });
  second.importUserData(JSON.stringify(data));
  assertEquals(read().profiles[0].settings["garden.retired"], "x");
  assertEquals(read().profiles[0].user, { future: { a: 1 }, density: "default" });
  assertEquals(read().profiles[1].settings, {});
  // An application that declares the setting again finds its value.
  const later = reopen("garden");
  later.setCatalog({
    title: "Garden", settings: [{ id: "garden.retired", title: "Retired", section: "Map", default: "" }],
  });
  assertEquals(later.setting("garden.retired"), "x");
});

Deno.test("an invalid saved value falls back alone, is reported and stays until it is replaced", () => {
  const key = "rmlui_visual.workbench-preferences.v1:garden";
  const saved = new Map([[key, JSON.stringify({
    profiles: [{
      name: "Default",
      theme: "chartreuse",
      user: { density: "roomy", language: "tlh", textSize: 1.2, hiddenTools: "all" },
      settings: { "garden.depth": 900, "garden.grid": "lines", "garden.labels": "yes" },
    }],
    workspace: { zoom: "huge", pinnedRow: true },
  })]]);
  const preferences = workspaceStorage(saved)("garden");
  preferences.setCatalog({ title: "Garden", settings: garden });
  assertEquals(preferences.values().density, "default");
  assertEquals(preferences.values().language, "auto");
  assertEquals(preferences.values().textSize, 1.2);
  assertEquals(preferences.values().zoom, 1);
  assertEquals(preferences.values().pinnedRow, true);
  assertEquals(preferences.setting("garden.depth"), 30);
  assertEquals(preferences.setting("garden.grid"), "lines");
  assertEquals(preferences.setting("garden.labels"), true);
  assertEquals(preferences.rejectedSettings().toSorted(), [
    "appearance.density", "appearance.language", "appearance.scale", "appearance.theme",
    "garden.depth", "garden.labels", "workbench.hiddenTools",
  ]);
  const depth = preferences.settingState("garden.depth", "user")!;
  assert(depth.rejected && !depth.modified);
  preferences.setSetting("garden.depth", 45);
  assert(!preferences.rejectedSettings().includes("garden.depth"));
  const profile = JSON.parse(saved.get(key)!).profiles[0];
  assertEquals(profile.settings, { "garden.depth": 45, "garden.grid": "lines", "garden.labels": "yes" });
  assertEquals(profile.user.density, "roomy");
  assertEquals(profile.theme, "chartreuse");
});

Deno.test("a session value wins without being saved or modified, until the next saved choice", () => {
  const saved = new Map<string, string>();
  const preferences = workspaceStorage(saved)("garden");
  preferences.setCatalog({ title: "Garden", settings: garden });
  preferences.setSetting("garden.depth", 45);
  const before = saved.get([...saved.keys()][0]);
  for (const [id, value] of [["garden.depth", 60], ["appearance.density", "compact"], ["appearance.theme", "abyss"]]) {
    assert(preferences.setSetting(id as string, value, "session"));
    assertEquals(preferences.setting(id as string), value);
    assertEquals(preferences.settingState(id as string, "user")!.source, "session");
  }
  assertEquals(preferences.values().density, "compact");
  assert(!preferences.settingState("appearance.density", "user")!.modified);
  assert(!preferences.settingState("appearance.theme", "user")!.modified);
  assertEquals([...saved.values()], [before]);
  assertEquals(JSON.parse(preferences.exportUserData()).profiles[0].theme, undefined);
  // It outlives a change to something else, and a profile.
  preferences.set("pinnedRow", true);
  preferences.createProfile("Guest");
  assertEquals(preferences.setting("garden.depth"), 60);
  preferences.selectProfile("Default");
  preferences.resetSetting("garden.depth");
  assertEquals(preferences.setting("garden.depth"), 30);
  preferences.setSetting("appearance.density", "default");
  assertEquals(preferences.values().density, "default");
  preferences.setSetting("appearance.theme", "");
  assertEquals(preferences.setting("appearance.theme"), "");
});

Deno.test("settings by ID refuse what does not fit, and a return to the inherited value saves nothing", () => {
  const preferences = createWorkbenchPreferences();
  preferences.setCatalog({ title: "Garden", settings: garden });
  for (const [id, value] of [
    ["garden.depth", 4], ["garden.depth", "45"], ["garden.depth", NaN], ["garden.grid", "waves"], ["garden.labels", 1],
    ["garden.unknown", true], ["appearance.theme", "custom"], ["appearance.scale", 1.25], ["appearance.language", ""],
  ] as [string, string | number | boolean][]) {
    assert(!preferences.setSetting(id, value), `${id} ${value}`);
    assert(!preferences.setSetting(id, value, "session"), `${id} ${value}`);
  }
  assert(!preferences.setSetting("appearance.theme", "abyss", "workspace"));
  const state = (id: string) => preferences.settingState(id, "user")!;
  preferences.setSetting("garden.grid", "lines");
  assert(state("garden.grid").modified);
  preferences.setSetting("garden.grid", "dots");
  assert(!state("garden.grid").modified);
  assertEquals(state("garden.grid").source, "default");
  // An existing workspace value is the one in effect, so it is the one to change.
  preferences.setSetting("garden.depth", 45, "workspace");
  preferences.setSetting("garden.depth", 60);
  assertEquals(preferences.settingState("garden.depth", "workspace")!.value, 60);
  assertEquals(state("garden.depth").value, 30);
  assertEquals(state("garden.depth").source, "workspace");
  assert(preferences.hasWorkspaceValues());
  preferences.resetSetting("garden.depth", "workspace");
  assert(!preferences.hasWorkspaceValues());

  preferences.set("hiddenStatus", ["a", "b"]);
  const values = preferences.settingValues();
  assertEquals(values["workbench.hiddenStatus"], "a,b");
  assertEquals(values["workbench.hiddenTools"], "");
  assertEquals(values["appearance.theme"], "");
  assertEquals(values["garden.depth"], 30);
});

Deno.test("contributed shortcuts shadow built-in defaults without overwriting the user's keymap", () => {
  const preferences = createWorkbenchPreferences({ reservedShortcuts: new Set(["Ctrl+P", "Ctrl+B"]) });
  assertEquals(preferences.keys("local.quickOpen", "Ctrl+P"), []);
  assertEquals(preferences.keys("workbench.action.toggleSidebarVisibility"), []);
  assertEquals(preferences.keys("go.to", "Ctrl+P"), ["Ctrl+P", "Meta+P"]);
  preferences.setShortcut("local.quickOpen", "Ctrl+Shift+O");
  assertEquals(preferences.keys("local.quickOpen", "Ctrl+P"), ["Ctrl+Shift+O"]);
  preferences.resetShortcut("local.quickOpen");
  assertEquals(preferences.keys("local.quickOpen", "Ctrl+P"), []);
});

Deno.test("reset reveals inherited settings and profiles never replace Workspace choices", () => {
  const reopen = workspaceStorage();
  const a = reopen("a");
  a.set("density", "compact");
  a.set("pinnedRow", true);
  a.set("density", "default", "workspace");
  a.set("quickInput", "center", "workspace");
  a.setShortcut("host.save", "shift+ctrl+s");
  assertEquals(a.values().density, "default");
  assertEquals(a.inherited("density", "workspace"), "compact");
  assert(a.createProfile(" Review "));
  assert(!a.createProfile("Review"));
  assert(!a.createProfile("  "));
  assertEquals(a.values().pinnedRow, false);
  assertEquals(a.values().quickInput, "center");
  assertEquals(a.shortcut("host.save", "Ctrl+S"), "Ctrl+S");
  a.set("textSize", 1.2);
  a.setShortcut("host.save", null);
  const reload = reopen("a");
  assertEquals(reload.profile(), "Review");
  assertEquals(reload.shortcut("host.save", "Ctrl+S"), undefined);
  assertEquals(reload.values().textSize, 1.2);
  assert(reload.selectProfile("Default"));
  assertEquals(reload.values().density, "default");
  assertEquals(reload.shortcut("host.save"), "Ctrl+Shift+S");
  assertEquals(reload.values().pinnedRow, true);
  reload.reset("density", "workspace");
  assertEquals(reload.values().density, "compact");
  reload.setWorkspace("b");
  assertEquals(reload.values().density, "default");
  assertEquals(reload.shortcut("host.save", "Ctrl+S"), "Ctrl+S");
  reload.set("textSize", 1.3);
  reload.setWorkspace("a");
  assertEquals(reload.values().density, "compact");
  assertEquals(reload.values().textSize, 1);
  reload.reset("density");
  assertEquals(reopen("a").values().density, "default");
});

Deno.test("portable profiles round-trip the native fixture without exporting workspace state", () => {
  const fixture = Deno.readTextFileSync(new URL("../../../tests/parity/portable_preferences.json", import.meta.url));
  const reopen = workspaceStorage();
  const scope = "private-workspace?token=local";
  const preferences = reopen(scope);
  preferences.set("zoom", 0.8, "workspace");
  preferences.set("hiddenStatus", ["workspace-only"], "workspace");
  preferences.importUserData(fixture);
  const loaded = reopen(scope);
  assertEquals(loaded.profile(), "Review Δ");
  assertEquals(loaded.values().zoom, 0.8);
  assertEquals(loaded.values().hiddenStatus, ["workspace-only"]);
  assertEquals(loaded.values().hiddenTools, ["editor.toggle-grid"]);
  assertEquals(loaded.values().quickInput, "center");
  assertEquals(loaded.values().enablePreview, false);
  assertEquals(loaded.values().pinnedSizing, "compact");
  assertEquals(loaded.shortcut("edit.undo"), "Ctrl+Shift+F11");
  assertEquals(loaded.shortcut("edit.redo"), undefined);
  assertEquals(JSON.parse(loaded.exportUserData()), JSON.parse(fixture));
  assert(loaded.selectProfile("Default"));
  assert(loaded.values().enablePreview);
  assertEquals(loaded.values().quickInput, "top");
  assertEquals(loaded.shortcut("edit.redo"), "Ctrl+Shift+Z");
  assertEquals(loaded.values().zoom, 0.8);
});

Deno.test("portable imports reject partial, mixed-scope and incompatible snapshots atomically", () => {
  const reopen = workspaceStorage();
  const preferences = reopen("review");
  preferences.set("textSize", 1.2);
  preferences.setShortcut("edit.redo", null);
  const before = preferences.exportUserData();
  const data = JSON.parse(before);
  const profile = data.profiles[0];
  for (const invalid of [
    { ...data, version: 2 },
    { ...data, workspace: { zoom: 0.9 } },
    { ...data, token: "private" },
    { ...data, active: "Missing" },
    { ...data, profiles: [profile, profile] },
    { ...data, active: "Only", profiles: [{ ...profile, name: "Only" }] },
    ...[
      { name: "界".repeat(43) }, { theme: "unknown" }, { project: "a" },
      { user: { zoom: 1.25 } }, { user: { quickInput: "top" } },
      { user: { enablePreview: "false" } }, { user: { pinnedSizing: "wide" } },
      { user: { hiddenTools: ["a", "a"] } }, { user: { hiddenStatus: ["one\ntwo"] } },
      { bindings: { "edit.undo": "F6" } }, { bindings: { save: "Ctrl+NotAKey" } },
      { bindings: { "": null } }, { bindings: [] },
    ].map((change) => ({ ...data, profiles: [profile, { ...profile, name: "Bad", ...change }] })),
  ]) {
    assertThrows(() => preferences.importUserData(JSON.stringify(invalid)));
    assertEquals(preferences.exportUserData(), before);
  }
  assertThrows(() => preferences.importUserData(" ".repeat(1024 * 1024) + before), Error, "1 MiB");
  assertEquals(reopen("review").exportUserData(), before);
});

Deno.test("copying and renaming profiles keeps independent bindings and never deletes Default", () => {
  const preferences = workspaceStorage()("profiles");
  preferences.set("pinnedRow", true);
  preferences.setShortcut("file.open", "Alt+O");
  assert(!preferences.renameProfile("Changed"));
  assert(!preferences.deleteProfile("Default"));
  assert(preferences.createProfile("Training", true));
  assertEquals(preferences.shortcut("file.open"), "Alt+O");
  preferences.setShortcut("file.open", null);
  preferences.reset("pinnedRow");
  assert(preferences.renameProfile("Presentation"));
  assert(!preferences.deleteProfile("Training"));
  assert(!preferences.selectProfile("Training"));
  assertEquals(preferences.shortcut("file.open"), undefined);
  assert(preferences.deleteProfile("Presentation"));
  assertEquals(preferences.profile(), "Default");
  assertEquals(preferences.values().pinnedRow, true);
  assertEquals(preferences.shortcut("file.open"), "Alt+O");
});

Deno.test("other windows refresh by scope and stale edits merge or require explicit resolution", async () => {
  const browser = new BrowserWindow({ url: "https://workbench.test/" });
  const win = browser as unknown as Window & typeof globalThis;
  const storage = win.localStorage;
  const first = createWorkbenchPreferences({ storage });
  const second = createWorkbenchPreferences({ storage });
  const other = createWorkbenchPreferences({ storage });
  first.setWorkspace("shared");
  second.setWorkspace("shared");
  other.setWorkspace("other");
  let release = second.watchStorage(win);
  const releaseOther = other.watchStorage(win);
  try {
    first.set("density", "compact");
    assertEquals(second.values().density, "compact");
    assertEquals(other.values().density, "default");
    const key = storage.key(0)!;
    const notify = () => win.dispatchEvent(Object.assign(new win.Event("storage"), { key, storageArea: storage }));
    release();
    // Simulate another write before the asynchronous storage event arrives.
    first.setShortcut("edit.undo", "Alt+U");
    second.set("zoom", 1.3, "workspace");
    assertEquals(second.shortcut("edit.undo"), "Alt+U");
    assertEquals(second.values().zoom, 1.3);
    assertEquals(other.shortcut("edit.undo"), "Ctrl+Z");
    assertEquals(other.values().zoom, 1);
    first.set("textSize", 1.2);
    second.set("textSize", 1.1);
    release = second.watchStorage(win);
    notify();
    assert(second.storageConflict());
    assertEquals(second.values().textSize, 1.1);
    second.resolveStorageConflict(true);
    assertEquals(second.values().textSize, 1.2);
    assert(second.saved());
    release();
    first.set("dimInactive", true);
    notify();
    assert(!second.values().dimInactive);
  } finally {
    release();
    releaseOther();
    await browser.happyDOM.close();
  }
});

Deno.test("serialized drafts merge independent edits and discard a conflicting profile rename with its theme", async () => {
  const saved = new Map<string, string>();
  const storage = {
    getItem: (key: string) => saved.get(key) ?? null,
    setItem: (key: string, value: string) => { saved.set(key, value); },
  };
  let queue = Promise.resolve();
  const withLock = (_key: string, write: () => void) => queue = queue.then(write);
  const first = createWorkbenchPreferences({ storage, withLock });
  const second = createWorkbenchPreferences({ storage, withLock });
  first.setWorkspace("shared");
  first.createProfile("Review");
  first.setProfileAppearance("Review", { mode: "light", vscodeThemeJson: null });
  await first.flushStorage();
  second.setWorkspace("shared");
  first.set("pinnedRow", true);
  second.set("zoom", 1.2, "workspace");
  second.setShortcut("edit.undo", "Ctrl+U");
  await second.flushStorage();
  assert(second.values().pinnedRow);
  assertEquals(second.values().zoom, 1.2);
  assertEquals(second.shortcut("edit.undo"), "Ctrl+U");
  first.setProfileAppearance("Review", { mode: "dark", vscodeThemeJson: null });
  second.renameProfile("Local");
  await second.flushStorage();
  assert(second.storageConflict());
  assertEquals(second.profileAppearance("Local")?.mode, "light");
  second.resolveStorageConflict(true);
  assertEquals(second.profile(), "Review");
  assertEquals(second.profileAppearance("Review")?.mode, "dark");
  assertEquals(second.profileAppearance("Local"), undefined);
  assertEquals(second.shortcut("edit.undo"), "Ctrl+U");
  first.set("enablePreview", false);
  second.deleteProfile("Review");
  await second.flushStorage();
  assert(second.storageConflict());
  second.resolveStorageConflict(true);
  assertEquals(second.profileAppearance("Review")?.mode, "dark");
  assert(!second.values().enablePreview);
});

Deno.test("a change queued behind another tab's lock keeps the page until both tabs' edits are saved", async () => {
  const key = "rmlui_visual.workbench-preferences.v1:garden";
  const saved = new Map<string, string>();
  const storage = {
    getItem: (name: string) => saved.get(name) ?? null,
    setItem: (name: string, value: string) => { saved.set(name, value); },
  };
  const open = (options?: Parameters<typeof createWorkbenchPreferences>[0]) => {
    const preferences = createWorkbenchPreferences({ storage, ...options });
    preferences.setWorkspace("garden");
    return preferences;
  };
  open().set("density", "compact");

  // The other tab is its own process. It holds the lock, has read the storage and has yet to write its edit.
  const { promise: paused, resolve: resume } = Promise.withResolvers<void>();
  const theirs = JSON.parse(saved.get(key)!);
  let lock = paused.then(() => {
    theirs.profiles[0].user.pinnedRow = true;
    saved.set(key, JSON.stringify(theirs));
  });
  const preferences = open({ withLock: (_key, write) => lock = lock.then(write) });
  const page = new EventTarget();
  const release = preferences.watchStorage(page as Window & typeof globalThis);
  const leave = () => page.dispatchEvent(new Event("beforeunload", { cancelable: true }));
  try {
    assert(leave());
    const before = saved.get(key);
    preferences.set("zoom", 1.2);
    const left = leave();
    const written = saved.get(key);
    resume();
    await lock;
    const { density, pinnedRow, zoom } = open().values();
    assertEquals({ density, pinnedRow, zoom }, { density: "compact", pinnedRow: true, zoom: 1.2 });
    assertEquals(written, before);
    assert(!left);
    assert(leave());
  } finally {
    release();
  }
});

Deno.test("several resets are one save, and so is their undo, also behind another tab's lock", async () => {
  const key = "rmlui_visual.workbench-preferences.v1:garden";
  const saved = new Map<string, string>();
  let writes = 0;
  const storage = {
    getItem: (name: string) => saved.get(name) ?? null,
    setItem(name: string, value: string) {
      ++writes;
      saved.set(name, value);
    },
  };
  const open = (options?: Parameters<typeof createWorkbenchPreferences>[0]) => {
    const preferences = createWorkbenchPreferences({ storage, ...options });
    preferences.setCatalog({ title: "Garden", settings: garden });
    preferences.setWorkspace("garden");
    return preferences;
  };
  const ids = ["appearance.theme", "appearance.scale", "workbench.hiddenTools", "garden.depth", "garden.labels"];
  const values = (preferences: WorkbenchPreferences) => ids.map(preferences.setting);
  const chosen = ["nord", 1.2, "draw,erase", 45, false], defaults = ["", 1, "", 30, true];
  const first = open();
  first.saveOnce(() => {
    for (const [index, id] of ids.entries()) {
      assert(first.setSetting(id, id === "workbench.hiddenTools" ? ["draw", "erase"] : chosen[index]));
    }
  });
  assertEquals(writes, 1);
  first.setSetting("garden.depth", 60, "session");
  const undo = first.resetSettings(ids);
  assertEquals(writes, 2);
  assertEquals(values(first), defaults);
  assertEquals(values(open()), defaults);
  undo();
  assertEquals(writes, 3);
  assertEquals(values(open()), chosen);
  assertEquals(first.setting("garden.depth"), 60);
  first.setSetting("garden.depth", 50, "workspace");
  const undoShared = first.resetSettings(["garden.depth"], "workspace");
  assert(!first.hasWorkspaceValues());
  assertEquals(first.setting("garden.depth"), 45);
  undoShared();
  assertEquals(open().setting("garden.depth"), 50);
  first.resetSetting("garden.depth", "workspace");
  // An imported theme has no ID that a reset could note.
  const second = open();
  const imported = { mode: null, vscodeThemeJson: '{"colors":{"foreground":"#123456"}}' };
  second.setProfileAppearance("Default", imported);
  const undoImported = second.resetSettings(["appearance.theme"]);
  assertEquals(open().profileAppearance("Default")!.vscodeThemeJson, null);
  undoImported();
  assertEquals(open().profileAppearance("Default"), imported);
  second.setSetting("appearance.theme", "nord");

  for (const undone of [true, false]) {
    // The other tab holds the lock, has read the storage and has yet to write its own edit.
    const { promise: paused, resolve: resume } = Promise.withResolvers<void>();
    const theirs = JSON.parse(saved.get(key)!);
    let lock = paused.then(() => {
      theirs.profiles[0].user.pinnedRow = undone;
      saved.set(key, JSON.stringify(theirs));
    });
    const waiting = open({ withLock: (_key, write) => lock = lock.then(write) });
    writes = 0;
    const takeBack = waiting.resetSettings(ids);
    if (undone) takeBack();
    assertEquals(writes, 0);
    resume();
    await lock;
    assertEquals(writes, 1);
    const reopened = open();
    assertEquals(reopened.values().pinnedRow, undone);
    assertEquals(values(reopened), undone ? chosen : defaults);
  }
});

Deno.test("damaged preferences are reported and left alone until the next change replaces them", () => {
  const key = "rmlui_visual.workbench-preferences.v1:garden";
  for (const damaged of ['{"profiles":[{"name":"Default","us', "null", "[1]"]) {
    const saved = new Map([[key, damaged]]);
    const reopen = workspaceStorage(saved);
    const preferences = reopen("garden");
    preferences.setCatalog({ title: "Garden", settings: garden });
    assertEquals(preferences.storageProblem(), "damaged");
    assertEquals(preferences.setting("garden.depth"), 30);
    assertEquals(saved.get(key), damaged);
    // A window that still has the settings keeps them and saves them all with its next change.
    preferences.setSetting("garden.depth", 45);
    assertEquals(preferences.storageProblem(), undefined);
    saved.set(key, damaged);
    preferences.set("zoom", 1.2);
    assertEquals(preferences.storageProblem(), undefined);
    const reopened = reopen("garden");
    reopened.setCatalog({ title: "Garden", settings: garden });
    assertEquals(reopened.storageProblem(), undefined);
    assertEquals([reopened.setting("garden.depth"), reopened.values().zoom], [45, 1.2]);
  }
});

Deno.test("a change that the browser refuses to save does not hold the page", () => {
  const preferences = createWorkbenchPreferences({
    storage: { getItem: () => null, setItem() { throw new DOMException("Full", "QuotaExceededError"); } },
  });
  preferences.setWorkspace("garden");
  const page = new EventTarget();
  const release = preferences.watchStorage(page as Window & typeof globalThis);
  try {
    preferences.set("zoom", 1.2);
    assertEquals(preferences.storageProblem(), "full");
    assert(page.dispatchEvent(new Event("beforeunload", { cancelable: true })));
  } finally {
    release();
  }
});

Deno.test("a rejected browser lock keeps the draft private and retryable across workspace switches", async () => {
  const saved = new Map<string, string>();
  const storage = {
    getItem: (key: string) => saved.get(key) ?? null,
    setItem: (key: string, value: string) => { saved.set(key, value); },
  };
  let blocked = true;
  const local = createWorkbenchPreferences({
    storage,
    withLock: (_key, write) => blocked ? Promise.reject(new Error("denied")) : Promise.resolve().then(write),
  });
  local.setWorkspace("one");
  local.set("zoom", 1.3);
  await local.flushStorage();
  assert(!local.saved());
  assert(!local.saving());
  assertEquals(saved.size, 0);
  local.setWorkspace("two");
  assertEquals(local.values().zoom, 1);
  local.setWorkspace("one");
  assertEquals(local.values().zoom, 1.3);
  blocked = false;
  local.set("dimInactive", true);
  await local.flushStorage();
  const reopened = createWorkbenchPreferences({ storage });
  reopened.setWorkspace("one");
  assertEquals(reopened.values().zoom, 1.3);
  assert(reopened.values().dimInactive);
});

Deno.test("file sync transfers in both directions and never overwrites a diverged or invalid file", async () => {
  const first = workspaceStorage()("device one");
  const second = workspaceStorage()("device two");
  first.set("zoom", 1.3, "workspace");
  second.set("zoom", 0.9, "workspace");
  let content = new Blob();
  const file: SyncFile = {
    name: "profiles.json",
    getFile: () => Promise.resolve(content),
    createWritable() {
      let staged: Blob | undefined;
      return Promise.resolve({
        write(json) { staged = new Blob([json]); return Promise.resolve(); },
        close() { content = staged!; return Promise.resolve(); },
        abort() { staged = undefined; return Promise.resolve(); },
      });
    },
  };
  const local = createPreferenceSync(first);
  const remote = createPreferenceSync(second);
  first.set("dimInactive", true);
  content = new Blob([second.exportUserData()]);
  const original = await content.text();
  await local.connect(file);
  assert(local.review());
  local.disconnect();
  assertEquals(await content.text(), original);
  assert(first.values().dimInactive);
  first.reset("dimInactive");
  content = new Blob();
  await local.connect(file);
  assert(local.review());
  assertEquals(content.size, 0);
  await local.synchronize("local");
  await remote.connect(file);
  first.setShortcut("edit.undo", "Alt+U");
  await local.synchronize();
  await remote.synchronize();
  assertEquals(second.shortcut("edit.undo"), "Alt+U");
  second.set("pinnedRow", true);
  await remote.synchronize();
  await local.synchronize();
  assert(first.values().pinnedRow);
  assertEquals(first.values().zoom, 1.3);
  assertEquals(second.values().zoom, 0.9);
  first.set("textSize", 1.2);
  second.set("textSize", 1.1);
  await local.synchronize();
  const prior = await content.text();
  await remote.synchronize();
  assert(remote.review());
  assertEquals(await content.text(), prior);
  assertEquals(second.values().textSize, 1.1);
  first.set("density", "compact");
  await local.synchronize();
  await remote.synchronize("local");
  assert(remote.review());
  assertEquals(await content.text(), first.exportUserData());
  await remote.synchronize("file");
  assertEquals(second.values().textSize, 1.2);
  assertEquals(second.values().density, "compact");
  content = new Blob(["unrelated content"]);
  second.set("zoom", 1.1);
  await remote.synchronize();
  assert(remote.error());
  assertEquals(await content.text(), "unrelated content");
  assertEquals(second.inherited("zoom", "workspace"), 1.1);
  local.disconnect();
  remote.disconnect();
});

Deno.test("zoom commands round-trip at both bounds and target the effective scope", () => {
  const reopen = workspaceStorage();
  const prefs = reopen("zoom");
  prefs.set("zoom", 1.4);
  prefs.set("textSize", 1.2);
  for (const expected of [1.5, 1.75, 2, 2]) {
    prefs.stepZoom(1);
    assertEquals(prefs.values().zoom, expected);
  }
  assertEquals(reopen("zoom").values().zoom, 2);
  prefs.set("zoom", 0.9, "workspace");
  prefs.stepZoom(-1);
  prefs.stepZoom(-1);
  const reload = reopen("zoom");
  assertEquals(reload.values().zoom, 0.8);
  reload.stepZoom(0);
  assertEquals(reopen("zoom").values().zoom, 1);
  reload.reset("zoom", "workspace");
  assertEquals(reload.values().zoom, 2);
  reload.stepZoom(-1);
  assertEquals(reopen("zoom").values().zoom, 1.75);
  assertEquals(reload.values().textSize, 1.2);
});

Deno.test("unsupported appearance overrides cannot replace profile values or interfere with command IDs", () => {
  const reopen = workspaceStorage();
  const prefs = reopen("mixed");
  prefs.set("zoom", 1.2);
  prefs.set("textSize", 1.1);
  prefs.set("reducedMotion", true);
  prefs.set("zoom", 1.25, "workspace");
  prefs.set("textSize", 1.4, "workspace");
  prefs.set("reducedMotion", "off" as never, "workspace");
  prefs.set("appearance.scale" as never, "90%" as never, "workspace");
  assert(prefs.setShortcut("appearance.scale", "Ctrl+Shift+F11"));
  assertEquals(prefs.scoped("workspace"), {});
  const loaded = reopen("mixed");
  assertEquals(loaded.values().zoom, 1.2);
  assertEquals(loaded.values().textSize, 1.1);
  assert(loaded.values().reducedMotion);
  assertEquals(loaded.shortcut("appearance.scale"), "Ctrl+Shift+F11");
});

Deno.test("reopening ignores invalid settings and reserved accelerators without losing valid entries", () => {
  const prefs = createWorkbenchPreferences({
    storage: {
      getItem: () => JSON.stringify({
        active: "A", profiles: [{ name: "A", user: { zoom: 2.25, pinnedRow: true },
          bindings: { command: "F6", other: "Ctrl+L", removed: null } }],
        workspace: { textSize: "large", hiddenStatus: [42], signals: "false" },
      }),
      setItem: () => { throw new Error("quota exceeded"); },
    },
  });
  prefs.setWorkspace("broken");
  assertEquals(prefs.values().zoom, 1);
  assertEquals(prefs.values().textSize, 1);
  assertEquals(prefs.values().signals, false);
  assertEquals(prefs.values().hiddenStatus, []);
  assertEquals(prefs.values().pinnedRow, true);
  assertEquals(prefs.shortcut("command", "Ctrl+K"), "Ctrl+K");
  assertEquals(prefs.shortcut("removed", "Ctrl+K"), undefined);
  assert(!prefs.setShortcut("other", "Escape"));
  assertEquals(prefs.shortcut("other"), "Ctrl+L");
  prefs.set("density", "compact");
  assertEquals(prefs.values().density, "compact");
  assert(!prefs.saved());
});

Deno.test("overlapping commands conflict even when hidden, opposite contexts can share an accelerator", () => {
  const store = createWorkbenchStore();
  const actions = [
    ["one", "mode == 'edit'", "!locked"],
    ["two", "mode == 'edit'", "locked"],
    ["three", "mode == 'edit' || mode == 'inspect'", "!locked"],
    ["four", "mode == 'view'", ""],
  ];
  for (const [id, when, enablement] of actions) {
    store.addAction({ id, title: id, when, enablement, shortcut: "Ctrl+Shift+F11", placements: [] });
  }
  const index = shortcutIndex(store, true);
  const command = index.commands.find((item) => item.id === "one")!;
  const conflicts = (key: string) => shortcutConflicts(shortcutIndex(store, true), command, [key])
    .map((item) => item.id);
  assertEquals(conflicts("Ctrl+Shift+F11"), ["three"]);
  assertEquals(conflicts("F1"), ["workbench.action.showCommands"]);
  assertEquals(conflicts("Backspace"), ["object.delete"]);
  store.preferences.setShortcut("object.delete", null);
  assertEquals(conflicts("Backspace"), []);
  store.preferences.setShortcut("three", "Alt+F11");
  assertEquals(conflicts("Ctrl+Shift+F11"), []);
  for (const [id, arrow] of [["timeline.previous_frame", "Left"], ["timeline.next_frame", "Right"]]) {
    store.addAction({ id, title: id, shortcut: arrow, placements: [] });
    const alias = `Shift+Arrow${arrow}`;
    assertEquals(conflicts(alias), [id]);
    assertEquals(shortcutConflicts(shortcutIndex(store, false), command, [alias]), []);
    store.preferences.setShortcut(id, "Ctrl+F9");
    assertEquals(conflicts(alias), []);
    store.preferences.resetShortcut(id);
    assertEquals(conflicts(alias), [id]);
    store.preferences.setShortcut(id, null);
    assertEquals(conflicts(alias), []);
  }
});

Deno.test("focused 3D viewport gets vertical orbit before default, but not explicit, keyframe shortcuts", async () => {
  const browser = new BrowserWindow();
  const win = browser as unknown as Window & typeof globalThis;
  const doc = win.document;
  const surface = doc.createElement("div");
  surface.className = "rvis-viewport3d";
  surface.tabIndex = 0;
  doc.body.append(surface);
  const store = createWorkbenchStore();
  const pressed = new Set<CameraKeyboardCode>();
  const invoked: string[] = [];
  const counts: number[] = [];
  const releaseCamera = bindCameraKeyboard(surface, pressed, (count) => counts.push(count));
  const releaseWorkbench = bindWorkbenchShortcuts(store, doc, () => true);
  function press(target: HTMLElement, code: CameraKeyboardCode) {
    target.dispatchEvent(new win.KeyboardEvent("keydown", {
      key: code, code, bubbles: true, cancelable: true,
    }));
  }
  try {
    for (const [id, arrow] of [["timeline.next_key", "Up"], ["timeline.previous_key", "Down"]] as const) {
      const code = `Arrow${arrow}` as const;
      store.addAction({ id, title: id, shortcut: arrow, placements: [] }, () => invoked.push(id));
      surface.focus();
      press(surface, code);
      assertEquals([...pressed], [code]);
      assertEquals(invoked, []);
      surface.blur();
      press(doc.body, code);
      assertEquals(invoked, [id]);
      store.preferences.setShortcut(id, code);
      surface.focus();
      press(surface, code);
      assertEquals([...pressed], []);
      assertEquals(invoked, [id, id]);
      invoked.length = 0;
    }
    assertEquals(counts, [1, 0, 1, 0]);
  } finally {
    releaseWorkbench();
    releaseCamera();
    await browser.happyDOM.close();
  }
});

Deno.test("recorded shortcuts dispatch once through visibility, modal and editing guards", async () => {
  const browser = new BrowserWindow();
  const win = browser as unknown as Window & typeof globalThis;
  const doc = win.document;
  const store = createWorkbenchStore();
  const ran: string[] = [];
  const id = "host.save";
  store.addAction({ id, title: "Save", shortcut: "Ctrl+S", when: "ready", enablement: "!locked",
    placements: [{ surface: "menu", group: 1, order: 0 }] }, () => ran.push(id));
  const recorded = new win.KeyboardEvent("keydown", { key: "K", altKey: true, shiftKey: true });
  assert(store.preferences.setShortcut(id, shortcutFromEvent(recorded)!));
  const unbind = bindWorkbenchShortcuts(store, doc, () => false);
  function press(key: string, options: KeyboardEventInit) {
    const event = new win.KeyboardEvent("keydown", { key, bubbles: true, cancelable: true, ...options });
    win.document.activeElement!.dispatchEvent(event);
    return event.defaultPrevented;
  }
  const invoke = () => press("k", { altKey: true, shiftKey: true });
  try {
    assert(!invoke());
    store.setContextKeys({ ready: true, locked: true });
    assert(!invoke());
    store.setContextKey("locked", false);
    assertEquals(store.actionsAt("menu")[0].definition.shortcut, "Alt+Shift+K");
    assert(!press("s", { ctrlKey: true }));
    assert(invoke());
    const input = doc.createElement("input");
    doc.body.append(input);
    input.focus();
    assert(!invoke());
    input.blur();
    store.invokeAction("workbench.action.showCommands");
    assertEquals(store.quickPick()?.prompt.items.find((item) => item.id === id)?.shortcut, "Alt+Shift+K");
    assert(!invoke());
    store.dismissQuickPick();
    store.preferences.setShortcut(id, null);
    assert(!invoke());
    assert(!press("s", { ctrlKey: true }));
    store.preferences.resetShortcut(id);
    assert(press("s", { ctrlKey: true }));
    assertEquals(ran, [id, id]);
  } finally {
    unbind();
    await browser.happyDOM.close();
  }
});
