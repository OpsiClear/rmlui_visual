import {
  batch,
  createEffect,
  createMemo,
  createRenderEffect,
  createSignal,
  createUniqueId,
  For,
  Match,
  on,
  onCleanup,
  onMount,
  Show,
  Switch,
} from "solid-js";
import { WorkbenchIcon } from "../icons/WorkbenchIcon.tsx";
import { appearanceForPreset, presetFor, type ThemeContextValue, useTheme } from "../theme/index.ts";
import { isPlainKeyboardShortcut } from "../utils/keyboardEventUtils.ts";
import { onEditorDocument } from "./editorDocuments.ts";
import { language, message, selectLanguage, t } from "./locale.ts";
import {
  type SettingRow,
  settingSearchText,
  type SettingSection,
  settingSections,
  SettingsList,
  type SettingsPanel,
  ThemeSelect,
} from "./SettingsRows.tsx";
import { bindWorkbenchShortcuts, type WidgetShortcut } from "./shortcutDispatcher.ts";
import { ShortcutEditor } from "./ShortcutEditor.tsx";
import WorkbenchDialog from "./ui/WorkbenchDialog.tsx";
import { UserDataSettings, usePreferenceSync } from "./UserDataSettings.tsx";
import {
  defaultProfile, type PreferenceScope, sameValue, themeSetting, type WorkbenchPreferences,
} from "./workbenchPreferences.ts";
import type { SettingValue } from "./workbenchPreferencesData.ts";
import type { PreferenceSync } from "./workbenchPreferencesSync.ts";
import type { WorkbenchStore } from "./workbenchStore.ts";
import "./workbenchSettings.css";

type SettingValues = Readonly<Record<string, SettingValue>>;

const pages = {
  shortcuts: message("Keyboard Shortcuts"),
  profiles: message("Profiles"),
  sync: message("Settings Sync"),
};
/** Pages that follow the settings: editing shortcuts, named profiles, and moving user data through a file. */
export type SettingsPage = keyof typeof pages;
type Page = "settings" | SettingsPage;
const allPages = Object.keys(pages) as SettingsPage[];
const scopes = [
  { value: "user", label: message("User") },
  { value: "workspace", label: message("Workspace") },
] as const;
const modifiedFilter = "@modified";
const controls = ":is(input, select, button):not([hidden], :disabled)";

function bindThemes(preferences: WorkbenchPreferences, theme: ThemeContextValue) {
  const release = preferences.bindProfileThemes({
    read: (name) => theme.readProfileAppearance(name === defaultProfile ? undefined : name),
    preset: presetFor,
    resolve: appearanceForPreset,
  });
  const detach = theme.bindProfileAppearance({
    read: (name) => preferences.profileAppearance(name ?? defaultProfile),
    write: (name, value) => preferences.setProfileAppearance(name ?? defaultProfile, value),
    session: preferences.sessionAppearance,
  });
  return () => {
    detach();
    release();
  };
}

/** Show the chosen language on the page and on the host's own element. Floating windows mirror the page. */
function useLanguage(preferences: WorkbenchPreferences, host?: HTMLElement) {
  const view = document.defaultView!;
  const elements = host ? [document.documentElement, host] : [document.documentElement];
  const before = elements.map((element) => element.getAttribute("lang"));
  const previous = language();
  const setting = createMemo(() => preferences.values().language);
  createRenderEffect(on(setting, (value) => { selectLanguage(value); }));
  createRenderEffect(() => {
    for (const element of elements) element.setAttribute("lang", language());
  });
  const changed = () => { if (setting() === "auto") selectLanguage("auto"); };
  view.addEventListener("languagechange", changed);
  onCleanup(() => {
    view.removeEventListener("languagechange", changed);
    selectLanguage(previous);
    for (const [index, element] of elements.entries()) {
      const value = before[index];
      if (value === null) element.removeAttribute("lang");
      else element.setAttribute("lang", value);
    }
  });
}

function Profiles(props: { preferences: WorkbenchPreferences }) {
  const theme = useTheme();
  const preferences = props.preferences;
  const themeId = createUniqueId();
  const [invalid, setInvalid] = createSignal(false);
  const [deleting, setDeleting] = createSignal<string>();
  let name!: HTMLInputElement;
  let picker!: HTMLSelectElement;
  createEffect(on(preferences.profile, () => {
    setDeleting(undefined);
    setInvalid(false);
  }));
  function save(kind: "create" | "copy" | "rename") {
    const changed = kind === "rename" ? preferences.renameProfile(name.value)
      : preferences.createProfile(name.value, kind === "copy");
    if (changed) {
      name.value = "";
      setInvalid(false);
      picker.focus();
    } else {
      setInvalid(true);
      name.focus();
    }
  }
  return (
    <div class="wb-profiles">
      <label>
        <strong>{t("Active profile")}</strong>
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
        {t("Switching profiles changes the theme, User settings and shortcuts. Workspace settings stay in effect.")}
      </div>
      <label for={themeId}>
        <strong>{t("Profile color theme")}</strong>
        <ThemeSelect
          id={themeId}
          selected={preferences.settingState(themeSetting, "user")!.value as string}
          choose={(preset) => preferences.setSetting(themeSetting, preset)}
        />
      </label>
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
          aria-label={t("New profile name")}
          placeholder={t("New profile name")}
          onInput={() => setInvalid(false)}
        />
        <button type="submit" class="rvis-button-base">{t("Create Profile")}</button>
      </form>
      <div class="wb-preference-controls">
        <button type="button" class="rvis-button-base rvis-button-secondary"
          onClick={() => save("copy")}>{t("Copy Current Profile")}</button>
        <button type="button" class="rvis-button-base rvis-button-secondary"
          disabled={preferences.profile() === defaultProfile} onClick={() => save("rename")}>{t("Rename Profile")}</button>
        <button type="button" class="rvis-button-base rvis-button-secondary"
          disabled={preferences.profile() === defaultProfile} onClick={() => setDeleting(preferences.profile())}>
          {t("Delete Profile")}
        </button>
      </div>
      <Show when={deleting()}>
        {(target) => (
          <div class="wb-preference-controls" role="group" aria-label={t("Confirm profile deletion")}>
            <span>{t("Delete “{name}” and its settings, theme and shortcuts?", { name: target() })}</span>
            <button type="button" class="rvis-button-base" onClick={() => {
              if (preferences.deleteProfile(target())) picker.focus();
            }}>{t("Confirm Delete")}</button>
            <button type="button" class="rvis-button-base rvis-button-secondary" onClick={() => {
              setDeleting(undefined);
              picker.focus();
            }}>{t("Cancel")}</button>
          </div>
        )}
      </Show>
      <Show when={invalid()}>
        <div role="alert">
          {t("Enter a unique profile name of 1–128 UTF-8 bytes with no control characters.")}
        </div>
      </Show>
      <div role="status">
        {t("Active: {profile} · {theme}", { profile: preferences.profile(), theme: theme.themeName() })}
      </div>
    </div>
  );
}

function Status(props: { preferences: WorkbenchPreferences; sync: PreferenceSync; page: Page; profiles: boolean }) {
  const { preferences, sync } = props;
  const theme = useTheme();
  const problem = createMemo(() => {
    const reason = preferences.storageProblem();
    if (reason === "conflict") {
      return t("Another window changed these preferences. Choose which version to keep.");
    }
    if (reason === "damaged") {
      return t("The saved settings could not be read, so the defaults apply. Your next change replaces them.");
    }
    if (reason === "full") {
      return t("Changes are not saved because browser storage is full. They apply until you close this page.");
    }
    if (reason || !theme.appearanceSaved()) {
      return t("Changes are not saved because this browser blocks storage. They apply until you close this page.");
    }
    if (props.page !== "sync" && sync.file() && (sync.review() || sync.error())) {
      return t("Settings Sync is paused. Open Settings Sync to review.");
    }
  });
  const note = createMemo(() => {
    if (!preferences.workspaceScope()) return t("Changes apply until you close this page.");
    if (props.profiles) return t("Saved in this browser · Profile: {name}", { name: preferences.profile() });
  });
  return (
    <Show when={problem() || note()}>
      <div class="wb-settings-status">
        <Show when={problem()} fallback={<div role="status">{note()}</div>}>
          {(text) => <div role="alert">{text()}</div>}
        </Show>
        <Show when={preferences.storageConflict()}>
          <div class="wb-preference-controls">
            <button type="button" class="rvis-button-base"
              onClick={() => preferences.resolveStorageConflict(true)}>{t("Load Saved Version")}</button>
            <button type="button" class="rvis-button-base rvis-button-secondary"
              onClick={() => preferences.resolveStorageConflict(false)}>{t("Keep This Window")}</button>
          </div>
        </Show>
      </div>
    </Show>
  );
}

interface Destination {
  page: Page;
  section?: string;
}

/** The open panel. Its close button comes last in the focus order, although it is shown at the top. */
function Panel(props: {
  store: WorkbenchStore;
  live: boolean;
  sync: PreferenceSync;
  sections: readonly SettingSection[];
  /** Where to go. A new object goes there again. */
  destination: Destination;
  go: (destination: Destination) => void;
  pages: readonly SettingsPage[];
  workspaceSettings: boolean;
  perform: SettingsPanel["perform"];
  close: () => void;
}) {
  const { store } = props;
  const { preferences } = store;
  const id = createUniqueId();
  const page = () => props.destination.page;
  const [query, setQuery] = createSignal("");
  const [current, setCurrent] = createSignal("");
  const [chosenScope, setScope] = createSignal<PreferenceScope>("user");
  // Removing the last workspace value must not take the choice away while it is in use.
  const offersScope = createMemo<boolean>((shown) =>
    shown || props.workspaceSettings || preferences.hasWorkspaceValues(), false);
  const scope = () => offersScope() ? chosenScope() : "user";
  let layout!: HTMLDivElement;
  let search!: HTMLInputElement;
  let content!: HTMLDivElement;

  const texts = createMemo(() => new Map(
    props.sections.flatMap(({ rows }) => rows).map((row) => [row, settingSearchText(row)]),
  ));
  const terms = createMemo(() => page() === "settings" ? query().toLowerCase().split(/\s+/).filter(Boolean) : []);
  // A row found once stays until the query or the scope changes, so adjusting its value cannot take it away.
  const found = createMemo(on([terms, scope], ([wanted, from]) => createMemo<ReadonlySet<SettingRow>>((kept) => {
    const rows = [...texts()].filter(([row, text]) => {
      const state = preferences.settingState(row.id, from);
      return state && (kept.has(row) || wanted.every((term) => term === modifiedFilter ? state.modified
        : term.startsWith("@id:") ? row.id.toLowerCase() === term.slice(4) : text.includes(term)));
    });
    return new Set(rows.map(([row]) => row));
  }, new Set<SettingRow>())));
  const visible = () => found()();
  const onlyModified = () => terms().includes(modifiedFilter);
  const modified = createMemo(() => onlyModified()
    ? [...visible()].map(({ id }) => id).filter((id) => preferences.settingState(id, scope())!.modified) : []);
  // A new array after each change of the page, the query, the scope, the profile or a value. Reset All can be undone
  // until then.
  const situation = createMemo<readonly unknown[]>(() => [
    page(), query(), scope(), preferences.profile(),
    ...[...texts().keys()].map(({ id }) => preferences.settingState(id, scope())?.value),
  ], [], { equals: (a, b) => a.length === b.length && a.every((value, index) => sameValue(value, b[index])) });
  const [resetDone, setResetDone] = createSignal<{ situation: readonly unknown[]; restore: () => void }>();
  const undo = () => resetDone()?.situation === situation() ? resetDone()!.restore : undefined;
  function resetAll() {
    // At once, or the button would disappear with the last modified setting and come back without the focus.
    props.perform("settings.reset", () => batch(() => {
      const restore = preferences.resetSettings(modified(), scope());
      setResetDone({ situation: situation(), restore });
    }));
  }
  const shown = createMemo(() => props.sections.filter(({ rows }) => rows.some((row) => visible().has(row))), [], {
    equals: (a, b) => a.length === b.length && a.every((section, index) => section === b[index]),
  });
  const application = () => t(preferences.catalog().title || message("Application"));
  // A search can hide the section in view, or all of them.
  const marked = createMemo(() => {
    if (page() !== "settings") return page();
    return shown().some(({ key }) => key === current()) ? current() : shown()[0]?.key;
  });
  const entries = createMemo(() => [
    ...shown().map(({ key, title }) => ({ key, title })), ...props.pages.map((key) => ({ key, title: pages[key] })),
  ]);

  // A jump to a short section near the end cannot bring it to the top. It stays marked until the list moves.
  let jump: number | undefined;
  function reveal(key: string) {
    const target = [...content.children].find((element) => (element as HTMLElement).dataset.section === key);
    if (!target) return;
    content.scrollTop += target.getBoundingClientRect().top - content.getBoundingClientRect().top;
    jump = content.scrollTop;
    setCurrent(key);
  }
  function followScroll() {
    if (page() !== "settings" || content.scrollTop === jump) return;
    jump = undefined;
    const sections = [...content.children].filter((element) => (element as HTMLElement).dataset.section);
    const { top } = content.getBoundingClientRect();
    const atEnd = content.scrollTop + content.clientHeight >= content.scrollHeight - 1;
    const passed = atEnd ? sections : sections.filter((element) => element.getBoundingClientRect().top <= top + 1);
    const last = (passed.at(-1) ?? sections[0]) as HTMLElement | undefined;
    if (last) setCurrent(last.dataset.section!);
  }
  createEffect(on(() => props.destination, ({ page, section }) => {
    setQuery("");
    if (page === "settings" && section) reveal(section);
    else content.scrollTop = 0;
  }));

  function choose(key: string) {
    if (Object.hasOwn(pages, key)) props.go({ page: key as Page });
    else if (page() !== "settings") props.go({ page: "settings", section: key });
    else reveal(key);
  }
  function navigate(event: KeyboardEvent & { currentTarget: HTMLElement }) {
    if (!isPlainKeyboardShortcut(event) || !["ArrowDown", "ArrowUp", "Home", "End"].includes(event.key)) return;
    event.preventDefault();
    const buttons = [...event.currentTarget.querySelectorAll("button")];
    const index = buttons.indexOf(event.target as HTMLButtonElement);
    const next = event.key === "Home" ? buttons[0] : event.key === "End" ? buttons.at(-1)
      : buttons[index + (event.key === "ArrowDown" ? 1 : -1)];
    next?.focus();
    next?.click();
  }
  let entered: { section: Element; from: HTMLElement } | undefined;
  /** Tab and Enter go from a section's entry, or from the menu of sections, to its first setting. */
  function enter(event: KeyboardEvent & { currentTarget: HTMLElement }, key: string) {
    if (!isPlainKeyboardShortcut(event) || (event.key !== "Tab" && event.key !== "Enter")) return;
    const settingsPage = Object.hasOwn(pages, key);
    // A page is alone in the content, so Tab reaches it in the usual order.
    if (event.key === "Tab" && settingsPage) return;
    choose(key);
    const section = settingsPage ? content
      : [...content.children].find((element) => (element as HTMLElement).dataset.section === key);
    const first = section?.querySelector<HTMLElement>(`${controls}:not(.wb-setting-reset)`);
    if (!section || !first) return;
    event.preventDefault();
    first.focus();
    entered = { section, from: event.currentTarget };
  }
  /** Shift+Tab goes back the same way. */
  function leave(event: KeyboardEvent) {
    if (event.key !== "Tab" || !event.shiftKey || !isPlainKeyboardShortcut(event, true) || !entered?.from.isConnected ||
      event.target !== entered.section.querySelector(controls)) return;
    event.preventDefault();
    entered.from.focus();
  }
  function find(text: string) {
    // Profiles and Settings Sync have nothing to filter. A search there is for a setting.
    if (page() === "profiles" || page() === "sync") props.go({ page: "settings" });
    setQuery(text);
    content.scrollTop = 0;
  }
  function toggleModified() {
    const words = query().split(/\s+/).filter((word) => word && word.toLowerCase() !== modifiedFilter);
    find((onlyModified() ? words : [modifiedFilter, ...words]).join(" "));
  }
  function clear() {
    setQuery("");
    search.focus();
  }

  onMount(() => {
    const overlay = layout.closest<HTMLElement>(".rvis-dialog-overlay")!;
    const view = overlay.ownerDocument.defaultView!;
    const listeners = new view.AbortController();
    const { signal } = listeners;
    onCleanup(() => listeners.abort());
    function escape(event: KeyboardEvent) {
      if (event.key !== "Escape" || event.defaultPrevented || event.isComposing || event.repeat) return;
      event.preventDefault();
      if (query()) clear();
      else props.close();
    }
    // Chromium blurs a focused control while removing it. The dialog's focus trap would focus that control again,
    // after which keys go nowhere and Tab leaves the dialog.
    overlay.addEventListener("focusout", (event) => {
      const { activeElement, body } = overlay.ownerDocument;
      if (event.relatedTarget || activeElement !== body) return;
      event.stopPropagation();
      search.focus();
    }, { signal });
    for (const name of ["keydown", "keypress", "keyup"] as const) {
      // The panel handles its keys itself, so none of them needs to reach a listener of the application.
      overlay.addEventListener(name, (event) => {
        if (name === "keydown") escape(event);
        // Enter can move the focus or turn Reset All into Undo. Holding it must not press what comes next.
        if (event.key === "Enter" && event.repeat) event.preventDefault();
        event.stopPropagation();
      }, { signal });
      // Other browsers just drop the focus. The page's keys are still for this panel.
      view.addEventListener(name, (event) => {
        const { body, documentElement } = overlay.ownerDocument;
        if (event.target !== body && event.target !== documentElement) return;
        event.stopPropagation();
        if (name !== "keydown") return;
        escape(event);
        if (overlay.isConnected) search.focus();
      }, { capture: true, signal });
    }
  });

  const panel: SettingsPanel = { store, scope, perform: props.perform, focusSearch: () => search.focus() };
  const entry = (key: string, title: string) => (
    <button
      type="button"
      class="wb-settings-entry"
      aria-current={marked() === key ? "true" : undefined}
      tabIndex={(marked() ?? props.pages[0]) === key ? 0 : -1}
      onClick={() => choose(key)}
      on:keydown={(event) => enter(event, key)}
    >{t(title)}</button>
  );
  return (
    <div class="wb-preferences">
      <div ref={layout} class="wb-settings">
        <div class="wb-settings-title"><WorkbenchDialog.Title>{t("Settings")}</WorkbenchDialog.Title></div>
        <div class="wb-settings-search">
          <WorkbenchIcon name="search" size="search" />
          <input
            ref={search}
            type="search"
            class="rvis-input-base"
            aria-label={page() === "shortcuts" ? t("Search shortcuts") : t("Search settings")}
            placeholder={page() === "shortcuts" ? t("Search commands or keys") : t("Search settings")}
            value={query()}
            onInput={(event) => find(event.currentTarget.value)}
          />
          <Show when={page() !== "shortcuts"}>
            <button
              type="button"
              class="workbench-icon-button wb-settings-filter"
              aria-label={t("Show Modified Settings")}
              aria-pressed={onlyModified()}
              title={t("Show Modified Settings")}
              onClick={toggleModified}
            ><WorkbenchIcon name="filter_list" /></button>
          </Show>
          <Show when={offersScope() && page() === "settings"}>
            <fieldset class="rvis-theme-choices" aria-label={t("Settings scope")}>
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
                    <span>{t(choice.label)}</span>
                  </label>
                )}
              </For>
            </fieldset>
          </Show>
        </div>
        <div class="wb-settings-count">
          <span role="status" class="rvis-setting-hint">
            {!terms().length ? "" : !visible().size ? t("No matching settings")
              : visible().size === 1 ? t("1 setting found") : t("{count} settings found", { count: visible().size })}
          </span>
          <Show when={undo() || modified().length}>
            <button
              type="button"
              class="wb-setting-reset"
              aria-label={undo() && t("Undo: {label}", { label: t("Reset All") })}
              onClick={(event) => {
                // A double click must not take the reset back.
                if (event.detail > 1) return;
                const restore = undo();
                if (restore) props.perform("settings.change", restore);
                else resetAll();
              }}
            >{undo() ? t("Undo") : t("Reset All")}</button>
          </Show>
        </div>
        <div
          class="wb-settings-sections"
          role="toolbar"
          aria-orientation="vertical"
          aria-label={t("Settings sections")}
          on:keydown={navigate}
        >
          <For each={shown().filter((section) => !section.application)}>{({ key, title }) => entry(key, title)}</For>
          <Show when={shown().some((section) => section.application)}>
            <div role="group" aria-labelledby={`${id}-application`}>
              <div id={`${id}-application`} class="wb-settings-application">{application()}</div>
              <For each={shown().filter((section) => section.application)}>{({ key, title }) => entry(key, title)}</For>
            </div>
          </Show>
          <Show when={props.pages.length}>
            <div role="group" class="wb-settings-pages" aria-label={t("Shortcuts, profiles and sync")}>
              <For each={props.pages}>{(key) => entry(key, pages[key])}</For>
            </div>
          </Show>
        </div>
        <select
          class="wb-settings-jump rvis-input-base"
          aria-label={t("Settings sections")}
          onChange={(event) => choose(event.currentTarget.value)}
          on:keydown={(event) => {
            const key = marked();
            if (event.key === "Tab" && key) enter(event, key);
          }}
        >
          <For each={entries()}>
            {({ key, title }) => <option value={key} selected={marked() === key}>{t(title)}</option>}
          </For>
        </select>
        <div ref={content} class="wb-settings-content" on:scroll={followScroll} on:keydown={leave}>
          <Switch>
            <Match when={page() === "settings"}>
              <Show when={!visible().size}>
                <button type="button" class="rvis-button-base rvis-button-secondary wb-settings-clear" onClick={clear}>
                  {t("Clear Search")}
                </button>
              </Show>
              <SettingsList panel={panel} sections={props.sections} visible={visible()} application={application()} />
            </Match>
            <Match when={page() === "shortcuts"}>
              <div class="wb-settings-page">
                <ShortcutEditor store={store} live={props.live} query={query()} />
              </div>
            </Match>
            <Match when={page() === "profiles"}><Profiles preferences={preferences} /></Match>
            <Match when={page() === "sync"}><UserDataSettings preferences={preferences} sync={props.sync} /></Match>
          </Switch>
        </div>
        <Status preferences={preferences} sync={props.sync} page={page()} profiles={props.pages.includes("profiles")} />
        <WorkbenchDialog.CloseButton />
      </div>
    </div>
  );
}

/** The Settings panel, and everything that makes its values take effect while it is closed. */
export function WorkbenchSettings(props: {
  store: WorkbenchStore;
  live?: boolean;
  widgetShortcut?: WidgetShortcut;
  /** The host's own command for this panel, which replaces Open Settings. */
  action?: string;
  /** The host's element, which shows the language too. */
  host?: HTMLElement;
  /** The host has notifications for Do Not Disturb to hold back. */
  notifications?: boolean;
  /** Always offer separate User and Workspace values. */
  workspaceSettings?: boolean;
  /** The pages that follow the settings. All of them by default. */
  pages?: readonly SettingsPage[];
  /** Interactions that the host's stories declare. */
  interactions?: ReadonlySet<string>;
  /** Every value in effect, on mount and after each change. */
  onChange?: (values: SettingValues) => void;
  /** Receives the function that opens the panel, at a section or page title if given. */
  opener?: (open: (section?: string) => boolean) => void;
}) {
  const store = props.store;
  const preferences = store.preferences;
  const theme = useTheme();
  const [destination, setDestination] = createSignal<Destination>();
  const sync = usePreferenceSync(preferences);
  const offered = props.pages ?? allPages;
  const sections = createMemo(() => settingSections(preferences.catalog(), !!props.notifications));

  onCleanup(preferences.watchStorage(document.defaultView!));
  onCleanup(bindThemes(preferences, theme));
  useLanguage(preferences, props.host);
  createEffect(on(theme.appearanceStorageScope, (scope, prior) => {
    if (scope || prior) preferences.setWorkspace(scope ?? "");
  }));
  createEffect(on(preferences.profile, (name) => {
    theme.setAppearanceProfile(name === defaultProfile ? undefined : name);
  }));
  createEffect(() => {
    if (store.dialog()?.open || store.quickPick()) setDestination(undefined);
  });
  onCleanup(onEditorDocument(store, (doc) =>
    bindWorkbenchShortcuts(store, doc, () => !!props.live, props.widgetShortcut)
  ));

  const rejected = createMemo(() => preferences.rejectedSettings().join(", "));
  createEffect(() => {
    if (rejected()) console.warn(`Ignored saved settings that are not valid: ${rejected()}`);
  });
  const values = createMemo<SettingValues>(preferences.settingValues, {}, {
    equals(a, b) {
      const ids = Object.keys(b);
      return ids.length === Object.keys(a).length && ids.every((id) => a[id] === b[id]);
    },
  });
  const opened = createMemo(() => !!destination());
  createEffect(() => {
    const next: Record<string, unknown> = { settingsOpen: opened() };
    for (const [id, value] of Object.entries(values())) next[`config.${id}`] = value;
    store.setContextKeys((keys) => ({ ...keys, ...next }));
  });
  createEffect(on(values, (current) => props.onChange?.(current)));

  function open(title?: string) {
    if (store.dialog()?.open) return false;
    const page = offered.find((key) => pages[key] === title);
    const section = sections().find((item) => item.title === title)?.key;
    if (title !== undefined && !page && !section) return false;
    setDestination({ page: page ?? "settings", section });
    return true;
  }
  props.opener?.(open);

  const commands = [
    ["local.settings", message("Open Settings"), undefined, "Ctrl+,"],
    ["local.shortcuts", message("Open Keyboard Shortcuts"), "shortcuts"],
    ["local.profiles", message("Switch Profile"), "profiles"],
    ["local.settingsSync", message("Settings Sync: Import and Export User Data"), "sync"],
  ] as const;
  const { action } = props;
  if (action) onCleanup(store.onActionInvoke((id) => { if (id === action) open(); }));
  for (const [order, [id, title, page, shortcut]] of commands.entries()) {
    if (page ? !offered.includes(page) : action) continue;
    onCleanup(store.registerLocalAction({
      id, title, shortcut, category: message("Preferences"),
      placements: [{ surface: "menubar.view", group: 10, order }],
    }, () => { open(page && pages[page]); }, () => ({ enabled: !store.dialog()?.open })));
  }

  const perform: SettingsPanel["perform"] = (interaction, run) => {
    if (props.interactions?.has(interaction)) store.performAction(interaction, "click", run);
    else run();
  };
  return (
    <Show when={destination()}>
      {(target) => (
        <WorkbenchDialog
          open
          size="lg"
          onOpenChange={(value) => {
            if (!value) setDestination(undefined);
          }}
          onOpenAutoFocus={(event) => {
            event.preventDefault();
            (event.target as HTMLElement).querySelector<HTMLInputElement>('[type="search"]')!.focus();
          }}
        >
          <Panel
            store={store}
            live={!!props.live}
            sync={sync}
            sections={sections()}
            destination={target()}
            go={setDestination}
            pages={offered}
            workspaceSettings={!!props.workspaceSettings}
            perform={perform}
            close={() => setDestination(undefined)}
          />
        </WorkbenchDialog>
      )}
    </Show>
  );
}
