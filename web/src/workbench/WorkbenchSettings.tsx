import { batch, createEffect, createMemo, createSignal, createUniqueId, For, on, onCleanup, Show } from "solid-js";
import {
    type AppearancePreferences,
    presetFor,
    type ThemeContextValue, useTheme,
    vscodeThemePresets
} from "../theme/index.ts";
import { appearanceSettings } from "../theme/generated/appearanceContract.ts";
import { nextTab, tabId } from "./components/tabNavigation.ts";
import { onEditorDocument } from "./editorDocuments.ts";
import { bindWorkbenchShortcuts, type ButtonShortcut } from "./shortcutDispatcher.ts";
import { ShortcutEditor } from "./ShortcutEditor.tsx";
import WorkbenchDialog from "./ui/WorkbenchDialog.tsx";
import { UserDataSettings, usePreferenceSync } from "./UserDataSettings.tsx";
import type { ProfileTheme } from "./workbenchPreferencesData.ts";
import {
    defaultProfile,
    type PreferenceScope,
    settings,
    type WorkbenchPreferences,
} from "./workbenchPreferences.ts";
import type { WorkbenchStore } from "./workbenchStore.ts";
import "./workbenchSettings.css";

const pages = {
  settings: "Settings",
  shortcuts: "Keyboard Shortcuts",
  profiles: "Profiles",
  sync: "Settings Sync",
};
type Page = keyof typeof pages;
const pageKeys = Object.keys(pages) as Page[];
const scopes = [
  { value: "user", label: "User" },
  { value: "workspace", label: "Workspace" },
] as const;
const visibility = {
  hiddenTools: { title: "Hidden toolbar actions", id: "workbench.hiddenTools", category: "Layout" },
  hiddenStatus: { title: "Hidden status items", id: "workbench.hiddenStatus", category: "Layout" },
} as const;
const catalog = { theme: appearanceSettings.theme, ...settings, ...visibility };
type Row = keyof typeof catalog;
const keys = Object.keys(catalog) as Row[];
const categories = [...new Set(keys.map((key) => catalog[key].category))];
const settingKeys = categories.flatMap((category) => keys.filter((key) => catalog[key].category === category));
const { title: themeTitle, followHost } = appearanceSettings.theme;
const presets = appearanceSettings.theme.presets.map((key) => vscodeThemePresets[key]);
const searchText = new Map(settingKeys.map((key) => {
  const item = catalog[key];
  const values = key === "theme" ? `Profile ${followHost} ${presets.map((theme) => theme.name).join(" ")}`
    : "choices" in item ? item.choices.map(display).join(" ") : "restore visibility";
  const keywords = "keywords" in item ? item.keywords : "";
  return [key, `${key} ${item.category} ${item.id} ${item.title} ${keywords} ${values}`.toLowerCase()];
}));

function bindThemes(preferences: WorkbenchPreferences, theme: ThemeContextValue) {
  const resolved = new Map<ProfileTheme, AppearancePreferences>();
  const release = preferences.bindProfileThemes({
    read: (name) => theme.readProfileAppearance(name === defaultProfile ? undefined : name),
    preset: presetFor,
    resolve(id) {
      let value = resolved.get(id);
      if (!value) {
        value = { mode: null, vscodeThemeJson: JSON.stringify(vscodeThemePresets[id]) };
        resolved.set(id, value);
      }
      return value;
    },
  });
  const detach = theme.bindProfileAppearance({
    read: (name) => preferences.profileAppearance(name ?? defaultProfile),
    write: (name, value) => preferences.setProfileAppearance(name ?? defaultProfile, value),
  });
  return () => {
    detach();
    release();
  };
}

function display(value: string | number | boolean) {
  if (typeof value === "number") return `${Math.round(value * 100)}%`;
  if (typeof value === "boolean") return value ? "On" : "Off";
  return value[0].toUpperCase() + value.slice(1);
}

function focusAfterReset(select: HTMLSelectElement) {
  if (select.isConnected) select.focus();
  else select.ownerDocument.querySelector<HTMLInputElement>('.wb-preferences [type="search"]')?.focus();
}

function ThemeSelector(props: { profile?: string }) {
  const theme = useTheme();
  const selected = createMemo(() => {
    const preset = presetFor(theme.retainedAppearance());
    return preset === "custom" ? "-1" : preset ? String(appearanceSettings.theme.presets.indexOf(preset)) : "";
  });
  let select!: HTMLSelectElement;
  const picker = (
    <select
      ref={select}
      class="rvis-input-base"
      aria-label={props.profile === undefined ? undefined : themeTitle}
      onChange={(event) => {
        const value = event.currentTarget.value;
        if (!value) theme.resetAppearanceOverrides();
        else theme.loadVSCodeTheme(JSON.stringify(presets[Number(value)]));
      }}
    >
      <option value="">{followHost}</option>
      <Show when={selected() === "-1"}><option value="-1" disabled>Custom theme</option></Show>
      <For each={presets}>
        {(preset, index) => <option value={String(index())}>{preset.name}</option>}
      </For>
    </select>
  );
  // Apply the active profile after the options mount, including on a page switch.
  createEffect(() => { select.value = selected(); });
  if (props.profile === undefined) {
    return <label><strong>Profile color theme</strong>{picker}</label>;
  }
  return (
    <div class="wb-preference-row wb-setting-row" classList={{ "wb-setting-modified": !!selected() }}>
      <div class="wb-preference-info">
        <strong>{themeTitle}</strong>
        <div class="rvis-setting-hint" aria-live="polite">
          Effective: {theme.themeName()} · Profile: {props.profile}
        </div>
        <div class="rvis-setting-hint">{appearanceSettings.theme.id}</div>
        <Show when={selected() && !theme.appearanceStatus().usesLocalModeOverride &&
          !theme.appearanceStatus().usesLocalThemeOverride}>
          <div class="rvis-setting-hint">The live host theme is active. Your profile selection is retained.</div>
        </Show>
      </div>
      <div class="wb-setting-value">
        {picker}
        <button
          type="button"
          class="wb-setting-reset"
          disabled={!selected()}
          aria-label={`Reset ${themeTitle}`}
          title={followHost}
          onClick={() => {
            theme.resetAppearanceOverrides();
            focusAfterReset(select);
          }}
        >Reset</button>
      </div>
    </div>
  );
}

function VisibilityRow(props: {
  preferences: WorkbenchPreferences;
  scope: PreferenceScope;
  id: keyof typeof visibility;
}) {
  const { preferences, id } = props;
  const { title } = visibility[id];
  const hidden = () => preferences.scoped(props.scope)[id] ?? preferences.inherited(id, props.scope);
  return (
    <div class="wb-preference-row wb-setting-row" classList={{ "wb-setting-modified": preferences.has(id, props.scope) }}>
      <div class="wb-preference-info">
        <strong>{title}</strong>
        <div class="rvis-setting-hint" aria-live="polite">
          Hidden here: {hidden().length} · Effective: {preferences.values()[id].length}
        </div>
        <div class="rvis-setting-hint">{visibility[id].id}</div>
        <For each={hidden()}>
          {(item) => (
            <div class="wb-preference-controls">
              <span>{item}</span>
              <button type="button" class="rvis-button-base rvis-button-secondary" aria-label={`Show ${item}`}
                onClick={(event) => {
                  const row = event.currentTarget.closest(".wb-preference-row");
                  preferences.set(id, hidden().filter((entry) => entry !== item), props.scope);
                  const remaining = row?.querySelector<HTMLButtonElement>("button:not(:disabled)");
                  (remaining ?? row?.ownerDocument.querySelector<HTMLInputElement>('.wb-preferences [type="search"]'))?.focus();
                }}>
                Show
              </button>
            </div>
          )}
        </For>
      </div>
      <div class="wb-setting-value">
        <button type="button" class="wb-setting-reset" aria-label={`Reset ${title}`}
          disabled={!preferences.has(id, props.scope)} onClick={(event) => {
            const doc = event.currentTarget.ownerDocument;
            preferences.reset(id, props.scope);
            doc.querySelector<HTMLInputElement>('.wb-preferences [type="search"]')?.focus();
          }}>
          Reset
        </button>
      </div>
    </div>
  );
}

function SettingsList(props: {
  preferences: WorkbenchPreferences;
  scope: PreferenceScope;
  query: string;
  clear: () => void;
}) {
  const preferences = props.preferences;
  const theme = useTheme();
  const [category, setCategory] = createSignal("");
  const [modified, setModified] = createSignal(false);
  function overridden(key: Row) {
    if (key !== "theme") return preferences.has(key, props.scope);
    return theme.appearanceStatus().hasUserVSCodeTheme || theme.appearanceStatus().hasExplicitModePreference;
  }
  const rows = createMemo(() => {
    const terms = props.query.trim().toLowerCase().split(/\s+/);
    return settingKeys.filter((key) => {
      if ((key === "theme" && props.scope !== "user") || (modified() && !overridden(key))) return false;
      const item = catalog[key];
      if (category() && category() !== item.category) return false;
      return terms.every((term) => {
        if (term === "@modified") return overridden(key);
        if (term.startsWith("@id:")) return item.id.toLowerCase() === term.slice(4);
        if (term.startsWith("@category:")) return item.category.toLowerCase() === term.slice(10);
        return searchText.get(key)!.includes(term);
      });
    });
  });
  return (
    <>
      <div class="wb-preference-controls wb-setting-filters">
        <select class="rvis-input-base" aria-label="Settings category" value={category()}
          onChange={(event) => setCategory(event.currentTarget.value)}>
          <option value="">All categories</option>
          <For each={categories}>{(item) => <option value={item}>{item}</option>}</For>
        </select>
        <button type="button" aria-pressed={modified()} class="rvis-button-base"
          classList={{ "rvis-button-secondary": !modified() }}
          onClick={() => setModified((value) => !value)}>Modified only</button>
        <button type="button" class="rvis-button-base rvis-button-secondary"
          disabled={!modified() && !category() && !props.query} onClick={() => {
            setModified(false);
            setCategory("");
            props.clear();
          }}>Clear Filters</button>
        <span role="status" class="rvis-setting-hint">{rows().length} settings</span>
      </div>
      <For each={rows()} fallback={<div role="status">No matching settings</div>}>
      {(key, index) => {
        const heading = (
          <Show when={!index() || catalog[rows()[index() - 1]]?.category !== catalog[key].category}>
            <h3 class="wb-setting-category">{catalog[key].category}</h3>
          </Show>
        );
        if (key === "theme") return <>{heading}<ThemeSelector profile={preferences.profile()} /></>;
        if (key === "hiddenTools" || key === "hiddenStatus") {
          return <>{heading}<VisibilityRow preferences={preferences} scope={props.scope} id={key} /></>;
        }
        const { title, choices, id } = settings[key];
        const source = () => preferences.has(key, "workspace") ? "Workspace"
          : preferences.has(key, "user") ? "User" : "Default";
        const inherited = () => preferences.inherited(key, props.scope);
        const local = () => preferences.scoped(props.scope)[key];
        let select!: HTMLSelectElement;
        return (
          <>
          {heading}
          <div class="wb-preference-row wb-setting-row" classList={{ "wb-setting-modified": local() !== undefined }}>
            <div class="wb-preference-info">
              <strong>{title}</strong>
              <div class="rvis-setting-hint" aria-live="polite">
                Effective: {display(preferences.values()[key])} · {source()}
                <Show when={props.scope === "user" && source() === "Workspace"}>
                  {" · Overrides the User choice"}
                </Show>
              </div>
              <div class="rvis-setting-hint">{id}</div>
            </div>
            <div class="wb-setting-value">
              <select
                ref={select}
                class="rvis-input-base"
                aria-label={title}
                onChange={(event) => {
                  const index = event.currentTarget.selectedIndex - 1;
                  if (index < 0) preferences.reset(key, props.scope);
                  else preferences.set(key, choices[index], props.scope);
                }}
              >
                <option value="" selected={local() === undefined}>
                  Inherit ({display(inherited())})
                </option>
                <For each={choices as readonly (string | number | boolean)[]}>
                  {(choice) => (
                    <option value={String(choice)} selected={local() === choice}>
                      {display(choice)}
                    </option>
                  )}
                </For>
              </select>
              <button
                type="button"
                class="wb-setting-reset"
                disabled={local() === undefined}
                aria-label={`Reset ${title}`}
                title={`Inherit ${display(inherited())}`}
                onClick={() => {
                  preferences.reset(key, props.scope);
                  focusAfterReset(select);
                }}
              >Reset</button>
            </div>
          </div>
          </>
        );
      }}
      </For>
    </>
  );
}

function Profiles(props: { preferences: WorkbenchPreferences }) {
  const theme = useTheme();
  const preferences = props.preferences;
  const [error, setError] = createSignal("");
  const [deleting, setDeleting] = createSignal<string>();
  let name!: HTMLInputElement;
  let picker!: HTMLSelectElement;
  createEffect(on(preferences.profile, () => {
    setDeleting(undefined);
    setError("");
  }));
  function save(kind: "create" | "copy" | "rename") {
    const changed = kind === "rename" ? preferences.renameProfile(name.value)
      : preferences.createProfile(name.value, kind === "copy");
    if (changed) {
      name.value = "";
      setError("");
      picker.focus();
    } else {
      setError("Enter a unique profile name of 1–128 UTF-8 bytes with no control characters.");
      name.focus();
    }
  }
  return (
    <div class="wb-profiles">
      <label>
        <strong>Active profile</strong>
        <select
          ref={picker}
          class="rvis-input-base"
          onChange={(event) => preferences.selectProfile(event.currentTarget.value)}
        >
          <For each={preferences.profiles()}>
            {(profile) => <option value={profile} selected={preferences.profile() === profile}>{profile}</option>}
          </For>
        </select>
      </label>
      <div class="rvis-setting-hint">
        Switching profiles changes the theme, User settings and shortcuts. Workspace settings stay in effect.
      </div>
      <ThemeSelector />
      <form
        class="wb-preference-controls"
        onSubmit={(event) => {
          event.preventDefault();
          save("create");
        }}
      >
        <input
          ref={name}
          type="text"
          class="rvis-input-base"
          aria-label="New profile name"
          placeholder="New profile name"
          onInput={() => setError("")}
        />
        <button type="submit" class="rvis-button-base">Create Profile</button>
      </form>
      <div class="wb-preference-controls">
        <button type="button" class="rvis-button-base rvis-button-secondary"
          onClick={() => save("copy")}>Copy Current Profile</button>
        <button type="button" class="rvis-button-base rvis-button-secondary"
          disabled={preferences.profile() === defaultProfile} onClick={() => save("rename")}>Rename Profile</button>
        <button type="button" class="rvis-button-base rvis-button-secondary"
          disabled={preferences.profile() === defaultProfile} onClick={() => setDeleting(preferences.profile())}>
          Delete Profile
        </button>
      </div>
      <Show when={deleting()}>
        {(target) => (
          <div class="wb-preference-controls" role="group" aria-label="Confirm profile deletion">
            <span>Delete “{target()}” and its settings, theme and shortcuts?</span>
            <button type="button" class="rvis-button-base" onClick={() => {
              if (preferences.deleteProfile(target())) picker.focus();
            }}>Confirm Delete</button>
            <button type="button" class="rvis-button-base rvis-button-secondary" onClick={() => {
              setDeleting(undefined);
              picker.focus();
            }}>Cancel</button>
          </div>
        )}
      </Show>
      <Show when={error()}><div role="alert">{error()}</div></Show>
      <div role="status">Active: {preferences.profile()} · {theme.themeName()}</div>
    </div>
  );
}

export function WorkbenchSettings(props: {
  store: WorkbenchStore;
  live?: boolean;
  buttonShortcut?: ButtonShortcut;
}) {
  const store = props.store;
  const preferences = store.preferences;
  const theme = useTheme();
  const id = createUniqueId();
  const [page, setPage] = createSignal<Page>();
  const [scope, setScope] = createSignal<PreferenceScope>("user");
  const [query, setQuery] = createSignal("");
  const sync = usePreferenceSync(preferences);
  let body!: HTMLDivElement;
  const open = (next: Page) => {
    if (next === page()) return;
    if (page()) body.querySelector(".rvis-dialog-body")!.scrollTop = 0;
    batch(() => {
      if (!page()) setScope("user");
      setQuery("");
      setPage(next);
    });
  };
  onCleanup(preferences.watchStorage(document.defaultView!));
  onCleanup(bindThemes(preferences, theme));
  createEffect(on(theme.appearanceStorageScope, (scope, prior) => {
    if (scope || prior) preferences.setWorkspace(scope ?? "");
  }));
  createEffect(on(preferences.profile, (name) => {
    theme.setAppearanceProfile(name === defaultProfile ? undefined : name);
  }));
  createEffect(() => {
    if (store.dialog()?.open) setPage(undefined);
  });
  onCleanup(onEditorDocument(store, (doc) =>
    bindWorkbenchShortcuts(store, doc, () => !!props.live, props.buttonShortcut)
  ));
  const commands = [
    ["local.settings", "Open Settings", "settings", "Ctrl+,"],
    ["local.shortcuts", "Open Keyboard Shortcuts", "shortcuts"],
    ["local.profiles", "Switch Profile", "profiles"],
    ["local.settingsSync", "Settings Sync: Import and Export User Data", "sync"],
  ] as const;
  for (const [order, [id, title, target, shortcut]] of commands.entries()) {
    onCleanup(store.registerLocalAction({
      id, title, shortcut, category: "Preferences",
      placements: [{ surface: "menubar.view", group: 10, order }],
    }, () => open(target), () => ({ enabled: !store.dialog()?.open })));
  }

  function content(key: Page) {
    if (key === "sync") return <UserDataSettings preferences={preferences} sync={sync} />;
    if (key === "profiles") return <Profiles preferences={preferences} />;
    const shortcuts = key === "shortcuts";
    return (
      <>
        <div class="wb-preference-controls wb-setting-search">
          <Show when={!shortcuts}>
            <div class="wb-preference-controls">
              <span class="rvis-setting-hint">Scope</span>
              <fieldset class="rvis-theme-choices" aria-label="Settings scope">
                <For each={scopes}>
                  {(choice) => (
                    <label>
                      <input
                        type="radio"
                        name={id}
                        value={choice.value}
                        checked={scope() === choice.value}
                        onChange={() => setScope(choice.value)}
                      />
                      <span>{choice.label}</span>
                    </label>
                  )}
                </For>
              </fieldset>
            </div>
          </Show>
          <input
            type="search"
            class="rvis-input-base"
            aria-label={shortcuts ? "Search shortcuts" : "Search settings"}
            placeholder={shortcuts ? "Search commands or keys" : "Search settings, @modified, @id:…"}
            value={query()}
            onInput={(event) => setQuery(event.currentTarget.value)}
          />
        </div>
        {shortcuts
          ? <ShortcutEditor store={store} live={!!props.live} query={query()} />
          : <SettingsList preferences={preferences} scope={scope()} query={query()} clear={() => setQuery("")} />}
      </>
    );
  }

  return (
    <Show when={page()}>
      <WorkbenchDialog
        open
        size="lg"
        onOpenChange={(value) => {
          if (!value) setPage(undefined);
        }}
        onOpenAutoFocus={(event) => {
          const first = body.querySelector<HTMLElement>("input[type=search], select, .wb-user-data button");
          if (first) {
            event.preventDefault();
            first.focus();
          }
        }}
      >
        <WorkbenchDialog.Header>
          <WorkbenchDialog.Title>Preferences · {preferences.profile()}</WorkbenchDialog.Title>
          <WorkbenchDialog.CloseButton />
        </WorkbenchDialog.Header>
        <div ref={body} class="wb-preferences">
          <div class="wb-preference-pages" role="tablist" aria-label="Preferences">
            <For each={pageKeys}>
              {(key) => (
                <button
                  type="button"
                  class="workbench-panel-tab"
                  id={tabId(id, key)}
                  role="tab"
                  aria-controls={`${tabId(id, key)}-body`}
                  aria-selected={page() === key}
                  tabIndex={page() === key ? 0 : -1}
                  onClick={() => open(key)}
                  onKeyDown={(event) => {
                    const next = nextTab(event, pageKeys, key);
                    if (next) {
                      open(next);
                      body.ownerDocument.getElementById(tabId(id, next))?.focus();
                    }
                  }}
                >{pages[key]}</button>
              )}
            </For>
          </div>
          <WorkbenchDialog.Body>
            <Show when={preferences.storageConflict()} fallback={
              <Show when={!preferences.saving() && (!preferences.saved() || !theme.appearanceSaved())}>
                <div role="alert">Could not save browser preferences. Export a copy before reloading.</div>
              </Show>
            }>
              <div role="alert">Another window changed these preferences. Choose which version to keep.</div>
              <div class="wb-preference-controls">
                <button type="button" class="rvis-button-base"
                  onClick={() => preferences.resolveStorageConflict(true)}>Load Saved Version</button>
                <button type="button" class="rvis-button-base rvis-button-secondary"
                  onClick={() => preferences.resolveStorageConflict(false)}>Keep This Window</button>
              </div>
            </Show>
            <Show when={page() !== "sync" && sync.file() && (sync.review() || sync.error())}>
              <div role="alert">Settings Sync is paused. Open Settings Sync to review.</div>
            </Show>
            <For each={pageKeys}>
              {(key) => (
                <div
                  role="tabpanel"
                  id={`${tabId(id, key)}-body`}
                  aria-labelledby={tabId(id, key)}
                  hidden={page() !== key}
                >
                  <Show when={page() === key}>{content(key)}</Show>
                </div>
              )}
            </For>
          </WorkbenchDialog.Body>
        </div>
      </WorkbenchDialog>
    </Show>
  );
}
