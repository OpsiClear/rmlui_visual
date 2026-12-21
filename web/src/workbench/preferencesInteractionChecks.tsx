import { strict as assert } from "node:assert";
import type { Window as TestWindow } from "npm:happy-dom@20.8.9";
import { render } from "solid-js/web";
import { ThemeProvider, useTheme } from "../theme/ThemeProvider.tsx";
import type { ThemeContextValue } from "../theme/types.ts";
import { dark2026, highContrastDark, light2026 } from "../theme/themes/vscode/index.ts";
import { createWorkbenchStore } from "./workbenchStore.ts";
import { WorkbenchSettings } from "./WorkbenchSettings.tsx";

Deno.test("settings dialog records shortcuts, restores overrides and switches profile themes after reload", async () => {
  const host = document.createElement("div");
  document.body.append(host);
  const prior = Object.getOwnPropertyDescriptor(globalThis, "localStorage");
  const view = document.defaultView!;
  const storage = view.localStorage;
  const initial = new Set(Array.from({ length: storage.length }, (_, i) => storage.key(i)));
  Object.defineProperty(globalThis, "localStorage", { configurable: true, value: storage });
  const settle = () => (view as unknown as TestWindow).happyDOM.waitUntilComplete();
  const scope = "preferences-interaction-check";
  let count = 0;
  let appearance!: ThemeContextValue;
  function mount() {
    const store = createWorkbenchStore();
    store.addAction({ id: "draw", title: "Draw", shortcut: "Ctrl+D", placements: [] }, () => count++);
    function Settings() {
      appearance = useTheme();
      return <WorkbenchSettings store={store} />;
    }
    const dispose = render(() => (
      <ThemeProvider appearanceStorageScope={scope}>
        <Settings />
      </ThemeProvider>
    ), host);
    return { store, dispose };
  }
  function button(text: string) {
    const buttons = document.querySelectorAll<HTMLButtonElement>(".wb-preferences button");
    const item = [...buttons].find((button) => button.textContent === text);
    assert.ok(item && !item.disabled, `Expected enabled ${text} button`);
    item.click();
  }
  function change(select: HTMLSelectElement, value: string) {
    select.value = value;
    select.dispatchEvent(new Event("change", { bubbles: true }));
  }
  function selectTheme(select: HTMLSelectElement, name: string) {
    change(select, [...select.options].find((option) => option.textContent === name)!.value);
  }
  const userTheme = () => document.querySelector<HTMLSelectElement>('select[aria-label="Color Theme"]');
  const profileTheme = () => document.querySelectorAll<HTMLSelectElement>(".wb-profiles select")[1];
  const searchInput = () => document.querySelector<HTMLInputElement>('.wb-preferences [type="search"]')!;
  const scopeInput = (value: string) =>
    document.querySelector<HTMLInputElement>(`.wb-preferences [aria-label="Settings scope"] input[value="${value}"]`);
  function search(value: string) {
    const input = searchInput();
    input.value = value;
    input.dispatchEvent(new Event("input", { bubbles: true }));
  }
  function press(key: string, options: KeyboardEventInit = {}) {
    const event = new KeyboardEvent("keydown", { key, bubbles: true, cancelable: true, ...options });
    document.activeElement!.dispatchEvent(event);
    return event.defaultPrevented;
  }
  let app = mount();
  try {
    assert.ok(press(",", { ctrlKey: true }));
    await settle();
    assert.equal(document.activeElement?.getAttribute("aria-label"), "Search settings");
    search("theme");
    assert.ok(userTheme());
    assert.doesNotMatch(document.querySelector(".wb-preferences")!.textContent!, /No matching settings/);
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
    appearance.setServerDefaultVSCodeTheme(hostTheme);
    assert.equal(appearance.resolveThemeColor("editor.background"), "#102030ff");
    selectTheme(userTheme()!, "Dark+");
    assert.equal(appearance.resolveThemeColor("editor.background"), "#123456ff");
    selectTheme(userTheme()!, "Dark (Visual Studio)");
    assert.equal(appearance.resolveThemeColor("editor.background"), "#234567ff");
    assert.equal(JSON.parse(app.store.preferences.exportUserData()).profiles[0].theme, "visual-studio-dark");
    selectTheme(userTheme()!, dark2026.name);
    assert.equal(appearance.resolveThemeColor("editor.background"), "#112233ff");
    selectTheme(userTheme()!, light2026.name);
    assert.equal(document.documentElement.dataset.theme, "light");
    assert.equal(appearance.resolveThemeColor("editor.background"), "#ddeeffff");
    assert.equal(document.documentElement.style.getPropertyValue("--vscode-toolbar-activeBackground"), "#456789ff");
    assert.deepEqual(JSON.parse(appearance.retainedAppearance().vscodeThemeJson!).colors, light2026.colors);
    appearance.setColorCustomizations({ "editor.background": "#abcdef" });
    assert.equal(appearance.resolveThemeColor("editor.background"), "#abcdefff");
    appearance.setColorCustomizations({});
    appearance.setServerLiveTheme(hostTheme);
    assert.equal(appearance.resolveThemeColor("editor.background"), "#102030ff");
    const variant = JSON.stringify({
      ...light2026, colors: { ...light2026.colors, "editor.background": "#fedcba" },
    });
    assert.ok(appearance.loadVSCodeTheme(variant));
    assert.equal(appearance.resolveThemeColor("editor.background"), "#fedcbaff");
    assert.equal(userTheme()!.selectedOptions[0].textContent, "Custom theme");
    assert.equal(JSON.parse(app.store.preferences.exportUserData()).profiles[0].theme, undefined);
    selectTheme(userTheme()!, light2026.name);
    assert.equal(appearance.resolveThemeColor("editor.background"), "#ddeeffff");
    const hint = userTheme()!.closest(".wb-preference-row")!.querySelector(".rvis-setting-hint")!;
    assert.equal(hint.textContent, `Effective: ${light2026.name} · Profile: Default`);
    scopeInput("workspace")!.click();
    assert.equal(searchInput().value, "theme");
    assert.equal(userTheme(), null);
    assert.match(document.querySelector(".wb-preferences")!.textContent!, /No matching settings/);
    button("Profiles");
    assert.equal(scopeInput("workspace"), null);
    assert.equal(profileTheme().selectedOptions[0].textContent, light2026.name);
    appearance.setServerLiveTheme(JSON.stringify(highContrastDark));
    assert.equal(appearance.themeName(), highContrastDark.name);
    assert.equal(profileTheme().selectedOptions[0].textContent, light2026.name);
    assert.equal(JSON.parse(app.store.preferences.exportUserData()).profiles[0].theme, "light-2026");
    button("Settings");
    assert.ok(scopeInput("workspace")!.checked);
    assert.equal(searchInput().value, "");
    assert.equal(userTheme(), null);
    scopeInput("user")!.click();
    search("theme");
    button("Reset");
    assert.equal(JSON.parse(app.store.preferences.exportUserData()).profiles[0].theme, undefined);
    appearance.setServerDefaultVSCodeTheme(null);
    assert.equal(userTheme()!.value, "");
    assert.equal(document.documentElement.dataset.theme, "dark");
    search("font size");
    assert.ok(document.querySelector('select[aria-label="UI text size"]'));
    search("appearance.textSize");
    assert.ok(document.querySelector('select[aria-label="UI text size"]'));
    search("accessibility.reducedMotion");
    assert.ok(document.querySelector('select[aria-label="Reduce motion"]'));
    search("preview editor");
    const preview = () => document.querySelector<HTMLSelectElement>('select[aria-label="Enable preview tabs"]');
    change(preview()!, "false");
    search("@modified @category:editor");
    assert.ok(preview());
    scopeInput("workspace")!.click();
    assert.equal(preview(), null);
    assert.equal(searchInput().value, "@modified @category:editor");
    scopeInput("user")!.click();
    button("Reset");
    assert.equal(preview(), null);
    assert.equal(document.activeElement, searchInput());
    assert.equal(app.store.preferences.values().enablePreview, true);
    search("@id:workbench.editor.pinnedTabSizing");
    change(document.querySelector<HTMLSelectElement>('select[aria-label="Pinned tab sizing"]')!, "shrink");
    search("pinned separate row");
    change(document.querySelector<HTMLSelectElement>('select[aria-label="Separate row for pinned tabs"]')!, "true");
    search("palette position");
    change(document.querySelector<HTMLSelectElement>('select[aria-label="Quick Input position"]')!, "center");
    assert.equal(app.store.preferences.values().pinnedSizing, "shrink");
    assert.equal(app.store.preferences.values().pinnedRow, true);
    assert.equal(app.store.preferences.values().quickInput, "center");
    search("density");
    const density = () => document.querySelector<HTMLSelectElement>('select[aria-label="Workbench density"]')!;
    change(density(), "compact");
    const category = document.querySelector<HTMLSelectElement>('select[aria-label="Settings category"]')!;
    change(category, "Appearance");
    button("Modified only");
    scopeInput("workspace")!.click();
    assert.equal(searchInput().value, "density");
    assert.equal(category.value, "Appearance");
    assert.equal(density(), null);
    button("Modified only");
    assert.equal(density().value, "");
    assert.ok(document.querySelector<HTMLButtonElement>('button[aria-label="Reset Workbench density"]')!.disabled);
    change(density(), "default");
    const displayed = () => density().closest(".wb-preference-row")!.textContent!;
    assert.match(displayed(), /Effective: Default · Workspace/);
    button("Reset");
    assert.match(displayed(), /Effective: Compact · User/);
    change(density(), "default");
    const selectedPage = () => document.querySelector<HTMLButtonElement>('.wb-preferences [role="tab"][aria-selected="true"]')!;
    selectedPage().focus();
    press("d", { ctrlKey: true });
    assert.equal(count, 0);
    assert.ok(!press("ArrowRight", { altKey: true }));
    assert.ok(!press("ArrowRight", { isComposing: true }));
    assert.equal(searchInput().value, "density");
    assert.ok(press("ArrowRight"));
    assert.equal(document.activeElement, selectedPage());
    assert.equal(selectedPage().textContent, "Keyboard Shortcuts");
    const panel = document.getElementById(selectedPage().getAttribute("aria-controls")!)!;
    assert.equal(panel.getAttribute("aria-labelledby"), selectedPage().id);
    assert.ok(!panel.hidden && panel.contains(searchInput()));
    assert.equal(scopeInput("user"), null);
    assert.equal(searchInput().value, "");
    search("draw");
    button("Keyboard Shortcuts");
    assert.equal(searchInput().value, "draw");
    selectedPage().focus();
    assert.ok(press("End"));
    assert.equal(selectedPage().textContent, "Settings Sync");
    assert.ok(press("ArrowRight"));
    assert.equal(selectedPage().textContent, "Settings");
    assert.ok(scopeInput("workspace")!.checked);
    assert.equal(density().value, "default");
    assert.equal(searchInput().value, "");
    assert.equal(count, 0);
    assert.equal(app.store.describeAction("draw")!.definition.shortcut, "Ctrl+D");
    button("Keyboard Shortcuts");
    search("draw");
    button("Edit");
    await Promise.resolve();
    assert.ok(document.activeElement?.hasAttribute("data-shortcut-recorder"));
    assert.ok(press("F1"));
    assert.match(document.querySelector('.wb-key-recorder [role="alert"]')!.textContent!, /Command Palette/);
    assert.equal(app.store.quickPick(), null);
    assert.ok(press("Escape"));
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
    assert.equal(document.querySelector('[data-command="draw"]'), null);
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
    button("Settings");
    scopeInput("user")!.click();
    assert.equal(userTheme()!.selectedOptions[0].textContent, highContrastDark.name);
    app.store.preferences.setShortcut("draw", "Ctrl+Alt+X");
    const exported = app.store.preferences.exportUserData();
    const profiles = JSON.parse(exported).profiles;
    assert.equal(profiles[0].theme, "light-2026");
    assert.equal(profiles[1].theme, "high-contrast-dark");
    change(userTheme()!, "");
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
    app.dispose();
    await settle();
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
    app.dispose();
    host.remove();
    await settle();
    for (let i = storage.length - 1; i >= 0; --i) {
      const key = storage.key(i)!;
      if (!initial.has(key)) storage.removeItem(key);
    }
    if (prior) Object.defineProperty(globalThis, "localStorage", prior);
    else Reflect.deleteProperty(globalThis, "localStorage");
  }
});
