import { strict as assert } from "node:assert";
import { vscodeThemePresets } from "../theme/index.ts";
import { locales, selectPseudoLocale } from "../workbench/locale.ts";
import { defaultProfile } from "../workbench/workbenchPreferences.ts";
import { VSCODE_BUILTIN_THEMES } from "./visual.ts";
import { mountCollection } from "./collection.tsx";
import { application, mount, press } from "./applicationChecksHarness.ts";

const hostText = [
  "Selected file", "Draft.txt", "Results.csv",
  ...Object.values(VSCODE_BUILTIN_THEMES).map(({ label }) => label),
  ...Object.values(vscodeThemePresets).map(({ name }) => name),
  ...locales.flatMap(({ name, english }) => [name, english]),
].sort((a, b) => b.length - a.length);
// Command and setting IDs, such as appearance.scale.
const identifier = /(?<![\p{L}.])[a-z]\w*(?:\.\w+)+/gu;
const spokenAttributes = [
  "aria-label", "aria-description", "aria-valuetext", "aria-roledescription", "title", "placeholder", "alt",
  "data-workbench-hover",
];
const shortcutText = /\(\S\)|(?:(?:Ctrl|Alt|Shift|Meta) ?\+ ?)*(?:Arrow(?:Left|Right|Up|Down)|F\d+|Escape|Esc|Enter|Delete|Backspace|Space|(?<=\+ ?)\S)(?!\p{L})/gu;

/** The part of a text that did not come from t(), apart from data, shortcuts and punctuation. */
function untranslated(text: string) {
  let rest = text;
  for (let previous = ""; previous !== rest;) {
    previous = rest;
    rest = rest.replace(/⟦[^⟦⟧]*⟧/g, " ");
  }
  if (rest.trim() === defaultProfile) return "";
  for (const data of hostText) rest = rest.replaceAll(data, " ");
  return /\p{L}/u.test(rest.replace(identifier, " ").replace(shortcutText, " ")) ? rest.trim() : "";
}

function bypassedText() {
  const found = new Set<string>();
  for (const element of document.body.querySelectorAll("*")) {
    if (element.closest("[hidden], [data-closed], script, style, kbd, .workbench-symbol")) continue;
    for (const name of spokenAttributes) {
      const value = element.getAttribute(name);
      if (value && untranslated(value)) found.add(`${name}: ${value}`);
    }
    // Highlighted matches split one label between several elements.
    const label = element.closest(".workbench-quick-pick-label");
    const nodes = label ? element === label ? [element] : [] : element.childNodes;
    for (const node of nodes) {
      if ((label || node.nodeType === Node.TEXT_NODE) && untranslated(node.textContent!)) {
        found.add(node.textContent!.trim());
      }
    }
    if (element instanceof HTMLTextAreaElement && element.readOnly && untranslated(element.value)) {
      found.add(element.value);
    }
  }
  return [...found];
}

Deno.test("every label, tooltip and accessible name of a workbench passes through t()", async () => {
  const collection = document.createElement("div");
  const { app, button, cleanup } = mount(1360, {
    ...application,
    layout: { ...application.layout, toolHelp: { preview: "Open the selected file beside the list" } },
  }, { extraViews: { draft: document.createElement("div"), results: collection } });
  const rows = mountCollection(collection, {
    snapshot: { id: "results", label: "Results.csv", state: "Loading", rows: [] },
  });
  const { store } = app.controller;
  const failures: Record<string, string[]> = {};
  async function sweep(surface: string, close?: () => void) {
    await Promise.resolve();
    const found = bypassedText();
    if (found.length) failures[surface] = found;
    close?.();
    await Promise.resolve();
  }
  function contextMenu(selector: string) {
    button(selector).dispatchEvent(new MouseEvent("contextmenu", { bubbles: true, cancelable: true }));
  }
  const dismissMenu = () => assert.ok(press("Escape"));
  const dismissPicker = () => store.dismissQuickPick();
  selectPseudoLocale((source) => `⟦${source.replace(/^[a-z-]+\|/, "")}⟧`);
  try {
    await sweep("shell");
    app.setBadge("project", "3", true);
    app.setCommandStates({ preview: { enabled: false, disabledReason: "Select a file first" } });
    await sweep("disabled commands");
    app.setCommandStates({});

    button(".workbench-menubar-titles button").click();
    await sweep("View menu", dismissMenu);
    for (const selector of [
      ".app-left-panel-area .workbench-sidebar-layout", ".app-right-panel-area .workbench-sidebar-layout",
      ".rvis-application-toolbar button[aria-haspopup]",
    ]) {
      button(selector).click();
      await sweep(selector, dismissMenu);
    }
    contextMenu(".workbench-status-bar button");
    await sweep("status bar menu", dismissMenu);

    store.openEditorTab({ id: "draft", title: "Draft.txt", kind: "log", dirty: true, pinned: true });
    store.openEditorTab({ id: "results", title: "Results.csv", kind: "log", preview: true });
    await sweep("editor tabs");
    contextMenu('[data-tab-id="results"]');
    await sweep("editor tab menu", dismissMenu);
    store.splitEditorGroup("horizontal");
    store.toggleEditorGroupLock(store.activeEditorGroupId());
    await sweep("split and locked groups");
    contextMenu('.workbench-editor-group:not(.active) [data-tab-id="results"]');
    await sweep("tab menu with groups", dismissMenu);
    button(".workbench-editor-group.active .workbench-editor-actions button[aria-haspopup]").click();
    await sweep("editor group menu", dismissMenu);
    store.openQuickAccess();
    await sweep("open editors", dismissPicker);
    store.invokeAction("local.editor.close", {
      scope: "local.editor", view: store.editorLeaves()[0].id, item: "draft",
    });
    await sweep("discard changes", dismissPicker);

    store.openQuickAccess(">");
    await sweep("Command Palette");
    store.setQuickPickQuery("toggle");
    await sweep("Command Palette search", dismissPicker);
    store.openQuickAccess("?");
    await sweep("Quick Open help", dismissPicker);
    store.openQuickAccess("@");
    await sweep("unavailable search", dismissPicker);
    for (const id of ["local.openView", "local.editor.pinnedSizing", "colors"]) {
      assert.ok(store.invokeAction(id), id);
      await sweep(id, dismissPicker);
    }

    for (const id of [
      "local.layout.customize", "local.accessibilityHelp", "local.accessibleView",
      "local.settings", "local.shortcuts", "local.profiles", "local.settingsSync",
    ]) {
      button(".workbench-command-palette").focus();
      assert.ok(store.invokeAction(id), id);
      const dialog = () => document.querySelector('[role="dialog"]:not([data-closed])');
      await sweep(id, () => dialog()!.querySelector<HTMLButtonElement>(".rvis-dialog-close-button")!.click());
      assert.equal(dialog(), null, `${id} closes`);
    }

    rows.update({ id: "results", label: "Results.csv", state: "Error", rows: [] });
    await sweep("collection error");
    rows.update({ id: "results", label: "Results.csv", state: "Ready", rows: [{
      id: "a", title: "Results.csv", depth: 0, progress: { completed: 1, total: 2 },
    }] });
    await sweep("collection rows");
    assert.deepEqual(failures, {});
  } finally {
    selectPseudoLocale();
    rows.dispose();
    await cleanup();
  }
});

Deno.test("names that belong to the host are never translated, even when they are interface words", async () => {
  const { root, app, cleanup } = mount(1360, application, { extraViews: { note: document.createElement("div") } });
  const { store } = app.controller;
  const label = (id: string) => root.querySelector(`[data-tab-id="${id}"] [role="tab"]`)?.getAttribute("aria-label");
  selectPseudoLocale((source) => `⟦${source}⟧`);
  try {
    store.openEditorTab({ id: "note", title: "Panel", kind: "log" });
    assert.equal(label("edit"), "⟦Document⟧");
    assert.equal(label("note"), "Panel");
    app.setViewTitle("edit", "Details");
    assert.equal(label("edit"), "Details");
    assert.equal(store.viewTitle("edit"), "Details");
  } finally {
    selectPseudoLocale();
    await cleanup();
  }
});

Deno.test("an open palette follows the language and finds commands by either title", async () => {
  const { app, cleanup } = mount();
  const { store } = app.controller;
  const german = { "Toggle Status Bar": "Statusleiste umschalten", View: "Ansicht" } as Record<string, string>;
  const first = () => store.quickPick()!.results[0]?.item.title;
  try {
    store.openQuickAccess(">");
    store.setQuickPickQuery("toggle status bar");
    assert.equal(first(), "Toggle Status Bar");
    selectPseudoLocale((source) => german[source] ?? source);
    await Promise.resolve();
    assert.equal(first(), "Statusleiste umschalten", "the English title still matches");
    store.setQuickPickQuery("statusleiste");
    assert.equal(first(), "Statusleiste umschalten");
    selectPseudoLocale();
    await Promise.resolve();
    assert.equal(store.quickPick()!.results.length, 0);
  } finally {
    selectPseudoLocale();
    await cleanup();
  }
});
