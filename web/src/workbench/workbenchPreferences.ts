import { batch, createSignal } from "solid-js";
import {
  type AppearancePreferences,
  createInitialAppearancePreferences,
  sanitizeAppearancePreferences,
} from "../theme/appearancePreferences.ts";
import { frameworkSettings } from "./generated/settingsContract.ts";
import { message } from "./locale.ts";
import {
  canRecordShortcut,
  defaultShortcut,
  normalizeShortcut,
  shortcutFromEvent,
  type ShortcutKeyEvent,
  shortcutKeys,
} from "./shortcutKeys.ts";
import {
  fitsSetting,
  type ProfileTheme,
  readUserData,
  type SettingsCatalog,
  type SettingValue,
  UserDataError,
  type UserProfile,
  validProfileName,
  validProfileTheme,
  writeUserData,
} from "./workbenchPreferencesData.ts";

const { quickInputPosition: quickInput, theme, ...shared } = frameworkSettings;

/** Framework settings by the short key that saved profiles use. The profile's theme is stored apart. */
export const settings = Object.freeze({ ...shared, quickInput });
export const themeSetting = theme.id;
export const themeTitle = theme.title;
/** The theme before the last light/dark switch, which the next one goes back to. */
export const previousThemeSetting = settings.previousTheme.id;

type Field<S> = S extends { default: boolean } ? boolean
  : S extends { choices: readonly { value: infer Value }[] } ? (Value extends number ? number : Value)
  : S extends { default: string } ? string
  : string[];
export type SettingKey = keyof typeof settings;
export type PreferenceValues = { [K in SettingKey]: Field<(typeof settings)[K]> };

type Key = SettingKey;
export type PreferenceScope = "user" | "workspace";
type Overrides = Partial<PreferenceValues>;
type Bindings = Record<string, string | null>;
/** Values as stored, including those this version does not know or accept. */
type Saved = Readonly<Record<string, unknown>>;

const settingKeys = Object.keys(settings) as Key[];
const keysById = new Map<string, Key>(settingKeys.map((key) => [settings[key].id, key]));
const defaults = Object.fromEntries(
  settingKeys.map((key) => [key, settings[key].default]),
) as unknown as PreferenceValues;

export const defaultProfile = "Default";

interface Profile extends Omit<UserProfile, "user" | "theme"> {
  user: Saved;
  /** Application settings by ID. Like the appearance, they share the profile's atomic write but are never exported. */
  settings: Saved;
  theme?: string;
  appearance?: AppearancePreferences;
}

interface ProfileThemes {
  read(name: string): Readonly<AppearancePreferences>;
  preset(appearance: AppearancePreferences): ProfileTheme | "custom" | undefined;
  resolve(preset: ProfileTheme): AppearancePreferences;
}

interface Workspace {
  profiles: Profile[];
  active: string;
  workspace: Saved;
  workspaceSettings: Saved;
}

/** Why the browser's copy is not this window's state. The next change replaces a damaged copy. */
export type StorageProblem = "conflict" | "full" | "blocked" | "damaged";

interface PendingSave {
  before: Workspace;
  state: Workspace;
  stored: string | null;
  problem?: StorageProblem;
  writing?: Promise<void>;
}

/** How one setting looks from the User or the Workspace scope. */
export interface SettingState {
  /** The scope's own value or the one it inherits. A session value hides both. */
  value: unknown;
  /** The scope saves a value that differs from the one it inherits. */
  modified: boolean;
  /** Decides the value in effect. */
  source: "session" | "workspace" | "user" | "default";
  /** The scope has a saved value that cannot be used. */
  rejected: boolean;
}

/** Where a setting is kept, and what it accepts. */
interface Slot {
  id: string;
  name: string;
  framework: boolean;
  initial: unknown;
  accepts(value: unknown): boolean;
}

type PreferenceStorage = Pick<Storage, "getItem" | "setItem">;
const localObservers = new Set<(area: PreferenceStorage, key: string) => void>();

function newProfile(name: string): Profile {
  return { name, user: {}, settings: {}, bindings: {} };
}

function validSetting<K extends Key>(key: K, value: unknown): value is PreferenceValues[K] {
  if (!Object.hasOwn(settings, key)) return false;
  return Array.isArray(defaults[key])
    ? Array.isArray(value) && value.every((id) => typeof id === "string")
    : fitsSetting(settings[key], value);
}

function accepted(saved: Saved): Overrides {
  return Object.fromEntries(Object.entries(saved).filter(([key, value]) => validSetting(key as Key, value)));
}

function savedValues(raw: unknown): Saved {
  return raw && typeof raw === "object" && !Array.isArray(raw) ? raw as Saved : {};
}

export const sameValue = (a: unknown, b: unknown) =>
  a === b || (Array.isArray(a) && JSON.stringify(a) === JSON.stringify(b));

function problemOf(cause: unknown): StorageProblem {
  return cause instanceof Error && cause.name === "QuotaExceededError" ? "full" : "blocked";
}

function newWorkspace(): Workspace {
  return { profiles: [newProfile(defaultProfile)], active: defaultProfile, workspace: {}, workspaceSettings: {} };
}

/** Undefined for text that no version of the workbench wrote. */
function loadWorkspace(raw: string | null): Workspace | undefined {
  if (!raw) return newWorkspace();
  let data;
  try {
    data = JSON.parse(raw);
  } catch {
    return;
  }
  if (savedValues(data) !== data) return;
  const profiles = [newProfile(defaultProfile)];
  if (Array.isArray(data.profiles)) {
    for (const item of data.profiles) {
      if (typeof item?.name !== "string" || !item.name.trim() || !item.name.isWellFormed()) continue;
      const profile = newProfile(item.name.trim());
      profile.user = savedValues(item.user);
      profile.settings = savedValues(item.settings);
      if (typeof item.theme === "string") profile.theme = item.theme;
      else if (item.appearance) profile.appearance = sanitizeAppearancePreferences(item.appearance);
      if (item.bindings && typeof item.bindings === "object") {
        for (const [id, label] of Object.entries(item.bindings)) {
          const key = typeof label === "string" && normalizeShortcut(label);
          if (label === null || (key && canRecordShortcut(key))) {
            Object.defineProperty(profile.bindings, id, { value: key || null, enumerable: true });
          }
        }
      }
      if (profile.name === defaultProfile) profiles[0] = profile;
      else if (!profiles.some((other) => other.name === profile.name)) profiles.push(profile);
    }
  }
  return {
    profiles,
    active: profiles.find(({ name }) => name === data.active)?.name ?? defaultProfile,
    workspace: savedValues(data.workspace),
    workspaceSettings: savedValues(data.workspaceSettings),
  };
}

export function parseUserData(json: string) {
  return readUserData(json, validSetting);
}

// A different window may have committed a change before its storage event arrives.
// Rebase independent field edits, never implicitly resolve an overlapping change.
function mergeFields<T extends object>(before: T, local: T, remote: T): T | undefined {
  const next = { ...remote };
  for (const key of new Set([...Object.keys(before), ...Object.keys(local)]) as Set<keyof T>) {
    if (before[key] === local[key]) continue;
    if (JSON.stringify(remote[key]) !== JSON.stringify(before[key]) &&
      JSON.stringify(remote[key]) !== JSON.stringify(local[key])) return;
    if (Object.hasOwn(local, key)) next[key] = local[key];
    else delete next[key];
  }
  return next;
}

function rebase(before: Workspace, local: Workspace, remote: Workspace): Workspace | undefined {
  for (const key of ["workspace", "workspaceSettings"] as const) {
    if (local[key] === before[key]) continue;
    const merged = mergeFields(before[key], local[key], remote[key]);
    if (!merged) return;
    remote[key] = merged;
  }
  if (local.active === before.active && local.profiles === before.profiles) return remote;
  if (remote.active !== before.active) return;
  if (JSON.stringify(before.profiles) === JSON.stringify(remote.profiles)) {
    return { ...remote, active: local.active, profiles: local.profiles };
  }
  if (local.profiles === before.profiles) {
    if (remote.profiles.some((item) => item.name === local.active)) return { ...remote, active: local.active };
    return;
  }
  const index = before.profiles.findIndex((item) => item.name === before.active);
  if (local.active !== before.active || local.profiles.length !== before.profiles.length ||
    local.profiles.some((item, i) => i !== index && item !== before.profiles[i])) return;
  const target = remote.profiles.find((item) => item.name === remote.active)!;
  const previous = before.profiles[index];
  const changes = local.profiles[index];
  const user = mergeFields(previous.user, changes.user, target.user);
  const application = mergeFields(previous.settings, changes.settings, target.settings);
  const bindings = mergeFields(previous.bindings, changes.bindings, target.bindings);
  if (!user || !application || !bindings) return;
  if (changes.theme !== previous.theme || changes.appearance !== previous.appearance) {
    const current = JSON.stringify(target.theme ?? target.appearance);
    if (current !== JSON.stringify(previous.theme ?? previous.appearance) &&
      current !== JSON.stringify(changes.theme ?? changes.appearance)) return;
    target.theme = changes.theme;
    target.appearance = changes.appearance;
  }
  target.user = user;
  target.settings = application;
  target.bindings = bindings;
  return remote;
}

export interface WorkbenchPreferences {
  values(): PreferenceValues;
  saved(): boolean;
  saving(): boolean;
  flushStorage(): Promise<void>;
  storageConflict(): boolean;
  storageProblem(): StorageProblem | undefined;
  resolveStorageConflict(useSaved: boolean): void;
  watchStorage(view: Window): () => void;
  workspaceScope(): string | undefined;
  setWorkspace(scope: string): void;
  exportUserData(): string;
  importUserData(json: string): void;
  bindProfileThemes(themes: ProfileThemes): () => void;
  profileAppearance(name: string): AppearancePreferences | undefined;
  setProfileAppearance(name: string, value: AppearancePreferences): void;
  /** A theme held for this session only. */
  sessionAppearance(): AppearancePreferences | undefined;
  /** The application's settings, and which optional framework settings it offers. */
  catalog(): SettingsCatalog;
  setCatalog(next: SettingsCatalog): void;
  /** The value in effect, in the form shared with the desktop: a theme is "" while it follows the host, a list is joined. */
  setting(id: string): SettingValue | undefined;
  /** Every value in effect, by setting ID. */
  settingValues(): Readonly<Record<string, SettingValue>>;
  settingState(id: string, scope: PreferenceScope): SettingState | undefined;
  /** Save a value where the current one is kept, or hold it for this session. False when it does not fit. */
  setSetting(id: string, value: unknown, scope?: PreferenceScope | "session"): boolean;
  resetSetting(id: string, scope?: PreferenceScope): void;
  /** Reset several settings in one save. The result puts back exactly what they held, in one save too. */
  resetSettings(ids: readonly string[], scope?: PreferenceScope): () => void;
  /** Save every change that `change` makes at once. */
  saveOnce(change: () => void): void;
  /** IDs of settings whose saved value cannot be used. */
  rejectedSettings(): string[];
  hasWorkspaceValues(): boolean;
  set<K extends Key>(key: K, value: PreferenceValues[K], scope?: PreferenceScope): void;
  reset(key: Key, scope?: PreferenceScope): void;
  setEffective<K extends Key>(key: K, value: PreferenceValues[K]): void;
  stepZoom(direction: -1 | 0 | 1): void;
  scoped(scope: PreferenceScope): Readonly<Overrides>;
  inherited<K extends Key>(key: K, scope: PreferenceScope): PreferenceValues[K];
  has(key: Key, scope: PreferenceScope): boolean;
  profile(): string;
  profiles(): string[];
  createProfile(input: string, copyCurrent?: boolean): boolean;
  renameProfile(input: string): boolean;
  deleteProfile(name: string): boolean;
  selectProfile(name: string): boolean;
  shortcut(id: string, label?: string): string | undefined;
  keys(id: string, label?: string): string[];
  matches(id: string, event: ShortcutKeyEvent, label?: string): boolean;
  bindings(): Readonly<Bindings>;
  isBound(id: string): boolean;
  setShortcut(id: string, label: string | null): boolean;
  resetShortcut(id: string): void;
}

/** SDK stores stay in memory until Studio supplies the viewer's workspace scope. */
export function createWorkbenchPreferences(options: {
  createSignal?: typeof createSignal;
  storage?: PreferenceStorage;
  /** Normalized contributed bindings take precedence over workbench defaults, not user overrides. */
  reservedShortcuts?: ReadonlySet<string>;
  withLock?: (key: string, write: () => void) => Promise<void>;
} = {}): WorkbenchPreferences {
  const signal = options.createSignal ?? createSignal;
  const [workspace, setState] = signal(newWorkspace());
  const [current, setCurrent] = signal(workspace().profiles[0]);
  const [values, setValues] = signal<PreferenceValues>(defaults);
  const [session, setSession] = signal<Saved>({});
  const [catalog, setCatalog] = signal<SettingsCatalog>({ title: "", settings: [] });
  const [saved, setSaved] = signal(true);
  const [saving, setSaving] = signal(false);
  const [storageProblem, setStorageProblem] = signal<StorageProblem>();
  const [workspaceScope, setScope] = signal<string>();
  let storageKey: string | undefined;
  let stored: string | null = null;
  let grouped = false;
  const pending = new Map<string, PendingSave>();
  let themes: ProfileThemes | undefined;
  const storage = () => options.storage ?? globalThis.localStorage;
  const storageConflict = () => storageProblem() === "conflict";
  const bindings = () => current().bindings;

  function layer(framework: boolean, scope: PreferenceScope): Saved {
    if (scope === "user") return framework ? current().user : current().settings;
    return framework ? workspace().workspace : workspace().workspaceSettings;
  }
  const scoped = (scope: PreferenceScope) => accepted(layer(true, scope));

  function slot(id: string): Slot | undefined {
    const key = keysById.get(id);
    if (key) {
      return { id, name: key, framework: true, initial: defaults[key], accepts: (value) => validSetting(key, value) };
    }
    const definition = catalog().settings.find((item) => item.id === id);
    return definition && {
      id, name: id, framework: false, initial: definition.default, accepts: (value) => fitsSetting(definition, value),
    };
  }
  const slotFor = (key: Key) => slot(settings[key].id)!;

  function savedIn({ name, framework, accepts }: Slot, scope: PreferenceScope): unknown {
    const saved = layer(framework, scope);
    return Object.hasOwn(saved, name) && accepts(saved[name]) ? saved[name] : undefined;
  }
  const inheritedBy = (item: Slot, scope: PreferenceScope): unknown =>
    (scope === "workspace" ? savedIn(item, "user") : undefined) ?? item.initial;

  function inherited<K extends Key>(key: K, scope: PreferenceScope): PreferenceValues[K];
  function inherited(key: Key, scope: PreferenceScope) {
    return inheritedBy(slotFor(key), scope);
  }
  const has = (key: Key, scope: PreferenceScope) => savedIn(slotFor(key), scope) !== undefined;

  function present(next: Workspace, held = session()) {
    const profile = next.profiles.find(({ name }) => name === next.active)!;
    if (profile.user !== current().user || next.workspace !== workspace().workspace || held !== session()) {
      const heldValues = Object.entries(held).flatMap(([id, value]) => {
        const key = keysById.get(id);
        return key ? [[key, value]] : [];
      });
      setValues({ ...defaults, ...accepted(profile.user), ...accepted(next.workspace), ...Object.fromEntries(heldValues) });
    }
    setSession(held);
    setState(next);
    setCurrent(profile);
  }

  function publish(local: Workspace) {
    const before = workspace();
    batch(() => {
      present(local);
      if (!grouped) save(before);
    });
  }

  function saveOnce(change: () => void) {
    const before = workspace();
    batch(() => {
      grouped = true;
      try {
        change();
      } finally {
        grouped = false;
        if (workspace() !== before) save(before);
      }
    });
  }

  /** Save the presented state, where `before` is the one that it was changed from. */
  function save(before: Workspace) {
    const key = storageKey;
    if (!key) return;
    // Consecutive UI edits join the same draft while the origin-wide lock is queued.
    const draft: PendingSave = pending.get(key) ?? { before, state: workspace(), stored };
    draft.state = workspace();
    if (draft.writing || draft.problem === "conflict") return;
    draft.problem = undefined;
    pending.set(key, draft);

    function failed(problem: StorageProblem) {
      draft.writing = undefined;
      draft.problem = problem;
      if (key === storageKey) batch(() => {
        setSaving(false);
        setSaved(false);
        setStorageProblem(problem);
      });
    }

    const write = () => {
      const area = storage();
      const raw = area.getItem(key);
      // Damaged text has nothing to merge with, so the draft replaces it.
      const theirs = raw === draft.stored ? undefined : loadWorkspace(raw);
      const next = theirs ? rebase(draft.before, draft.state, theirs) : draft.state;
      if (!next) return failed("conflict");
      const json = JSON.stringify(next);
      area.setItem(key, json);
      pending.delete(key);
      if (key === storageKey) batch(() => {
        stored = json;
        if (next !== draft.state) present(next);
        setSaving(false);
        setSaved(true);
        setStorageProblem(undefined);
      });
      // The browser only dispatches storage events to other documents.
      for (const observer of localObservers) observer(area, key);
    };

    try {
      const locks = globalThis.document?.defaultView?.navigator.locks;
      if (options.withLock || locks) {
        setSaving(true);
        setSaved(false);
        const result = options.withLock ? options.withLock(key, write) : locks!.request(key, write);
        draft.writing = result.catch((cause) => failed(problemOf(cause)));
      } else write();
    } catch (cause) {
      failed(problemOf(cause));
    }
  }

  function refreshStorage(discardLocal = false) {
    if (!storageKey || (!discardLocal && pending.has(storageKey))) return;
    try {
      const raw = storage().getItem(storageKey);
      if (!discardLocal && raw === stored) return;
      const next = loadWorkspace(raw);
      stored = raw;
      pending.delete(storageKey);
      batch(() => {
        setSaved(true);
        setStorageProblem(next ? undefined : "damaged");
        if (next) present(next);
      });
    } catch {
      blocked();
    }
  }

  function blocked() {
    batch(() => {
      setSaved(false);
      setStorageProblem("blocked");
    });
  }

  function watchStorage(view: Window) {
    function notified(area: PreferenceStorage | null, key: string | null) {
      if (!storageKey || (key !== null && key !== storageKey)) return;
      try {
        if (!area || area === storage()) refreshStorage();
      } catch {
        blocked();
      }
    }
    const changed = (event: StorageEvent) => notified(event.storageArea, event.key);
    function beforeUnload(event: BeforeUnloadEvent) {
      // Writing here would bypass the lock, and another tab that holds it could overwrite the change.
      // Staying helps only a change that waits for the lock or for a decision, not one that the browser refused.
      if ([...pending.values()].some(({ problem }) => !problem || problem === "conflict")) event.preventDefault();
    }
    localObservers.add(notified);
    view.addEventListener("storage", changed);
    view.addEventListener("beforeunload", beforeUnload);
    return () => {
      localObservers.delete(notified);
      view.removeEventListener("storage", changed);
      view.removeEventListener("beforeunload", beforeUnload);
    };
  }

  function resolveStorageConflict(useSaved: boolean) {
    if (!storageConflict() || !storageKey) return;
    if (useSaved) return refreshStorage(true);
    const draft = pending.get(storageKey)!;
    try {
      draft.stored = storage().getItem(storageKey);
      draft.before = loadWorkspace(draft.stored) ?? draft.before;
    } catch {
      return blocked();
    }
    draft.problem = undefined;
    setStorageProblem(undefined);
    publish(workspace());
  }

  function setWorkspace(scope: string) {
    const key = scope ? `rmlui_visual.workbench-preferences.v1:${encodeURIComponent(scope)}` : undefined;
    if (key === storageKey) return;
    storageKey = key;
    const entry = key ? pending.get(key) : undefined;
    stored = entry?.stored ?? null;
    batch(() => {
      setScope(scope || undefined);
      setStorageProblem(entry?.problem);
      setSaving(!!entry?.writing);
      setSaved(!entry);
      present(entry?.state ?? newWorkspace());
      refreshStorage();
    });
  }

  function bindProfileThemes(store: ProfileThemes) {
    themes = store;
    return () => { themes = undefined; };
  }

  function profileAppearance(name: string) {
    const item = current().name === name ? current() : workspace().profiles.find((item) => item.name === name);
    return validProfileTheme(item?.theme) ? themes?.resolve(item.theme) : item?.appearance;
  }

  function sessionAppearance() {
    const preset = session()[themeSetting];
    if (preset === "") return createInitialAppearancePreferences();
    return validProfileTheme(preset) ? themes?.resolve(preset) : undefined;
  }

  function setProfileAppearance(name: string, value: AppearancePreferences) {
    const item = workspace().profiles.find((profile) => profile.name === name);
    if (!item) return;
    const preset = !value.mode && themes?.preset(value);
    const updated: Profile = { ...item };
    if (preset && preset !== "custom") {
      updated.theme = preset;
      delete updated.appearance;
    } else {
      updated.appearance = value;
      delete updated.theme;
    }
    batch(() => {
      if (item === current()) endSession(themeSetting);
      publish({ ...workspace(), profiles: workspace().profiles.map((profile) => profile === item ? updated : profile) });
    });
  }

  function exportUserData() {
    refreshStorage();
    const { active, profiles } = workspace();
    const portable = profiles.map(({ name, user, bindings, theme, appearance }) => {
      const preset = validProfileTheme(theme) ? theme : themes?.preset(appearance ?? themes.read(name));
      return { name, user: accepted(user), bindings, theme: preset === "custom" ? undefined : preset };
    });
    return writeUserData({ active, profiles: portable }, validSetting);
  }

  function importUserData(json: string) {
    const data = parseUserData(json);
    const previous = workspace();
    refreshStorage();
    if (storageConflict()) {
      throw new UserDataError(message("Resolve the browser storage conflict before importing."));
    }
    if (previous !== workspace()) {
      throw new UserDataError(message("Another window changed these preferences. Review the file again."));
    }
    const { profiles: existing, workspace: shared, workspaceSettings } = workspace();
    const profiles = data.profiles.map((incoming): Profile => {
      // The file cannot carry application settings or keys from a newer version. Keep them.
      const local = existing.find(({ name }) => name === incoming.name);
      const unknown = Object.entries(local?.user ?? {}).filter(([key]) => !Object.hasOwn(settings, key));
      const item: Profile = {
        ...incoming,
        user: { ...Object.fromEntries(unknown), ...incoming.user },
        settings: local?.settings ?? {},
      };
      if (!themes) return item;
      const retained = themes.read(item.name);
      if (themes.preset(retained) === "custom") {
        if (item.theme) {
          throw new UserDataError(
            message("Reset the custom theme in “{name}” before importing a replacement."), { name: item.name },
          );
        }
        return { ...item, appearance: retained };
      }
      return item.theme ? item : { ...item, appearance: createInitialAppearancePreferences() };
    });
    publish({ active: data.active, profiles, workspace: shared, workspaceSettings });
  }

  function editProfile(changes: Partial<Omit<Profile, "name">>) {
    const active = current();
    publish({
      ...workspace(),
      profiles: workspace().profiles.map((item) =>
        item === active ? { ...item, ...changes } : item
      ),
    });
  }

  function selectProfile(name: string) {
    if (!workspace().profiles.some((item) => item.name === name)) return false;
    if (name !== workspace().active) publish({ ...workspace(), active: name });
    return true;
  }

  function unusedName(name: string) {
    return validProfileName(name) && !workspace().profiles.some((item) => item.name === name);
  }

  function copyProfile(source: Profile, name: string): Profile {
    const copy = { ...source, name };
    if (themes && !copy.theme && !copy.appearance) copy.appearance = themes.read(source.name);
    return copy;
  }

  function createProfile(input: string, copyCurrent = false) {
    const name = input.trim();
    if (!unusedName(name)) return false;
    const profile = copyCurrent ? copyProfile(current(), name)
      : { ...newProfile(name), appearance: createInitialAppearancePreferences() };
    publish({ ...workspace(), active: name, profiles: [...workspace().profiles, profile] });
    return true;
  }

  function renameProfile(input: string) {
    const name = input.trim();
    const active = current();
    if (active.name === defaultProfile || !unusedName(name)) return false;
    const profiles = workspace().profiles.map((item) => item === active ? copyProfile(active, name) : item);
    publish({ ...workspace(), active: name, profiles });
    return true;
  }

  function deleteProfile(name: string) {
    if (name === defaultProfile || name !== current().name) return false;
    const profiles = workspace().profiles.filter((item) => item.name !== name);
    publish({ ...workspace(), active: defaultProfile, profiles });
    return true;
  }

  function endSession(id: string) {
    if (!Object.hasOwn(session(), id)) return;
    const { [id]: _, ...rest } = session();
    present(workspace(), rest);
  }

  /** Undefined removes the scope's own value. */
  function store(item: Slot, scope: PreferenceScope, value: unknown) {
    batch(() => {
      endSession(item.id);
      const { [item.name]: previous, ...rest } = layer(item.framework, scope);
      if (previous === value) return;
      const next = value === undefined ? rest : { ...rest, [item.name]: value };
      if (scope === "user") editProfile(item.framework ? { user: next } : { settings: next });
      else publish({ ...workspace(), [item.framework ? "workspace" : "workspaceSettings"]: next });
    });
  }

  function set<K extends Key>(key: K, value: PreferenceValues[K], scope: PreferenceScope = "user") {
    if (validSetting(key, value)) store(slotFor(key), scope, value);
  }

  function reset(key: Key, scope: PreferenceScope = "user") {
    store(slotFor(key), scope, undefined);
  }

  /** Change the value in effect. A return to the inherited value leaves nothing saved, so the setting is unmodified. */
  function choose(item: Slot, value: unknown, scope?: PreferenceScope) {
    const target = scope ?? (savedIn(item, "workspace") === undefined ? "user" : "workspace");
    store(item, target, sameValue(value, inheritedBy(item, target)) ? undefined : value);
  }

  function setEffective<K extends Key>(key: K, value: PreferenceValues[K]) {
    if (validSetting(key, value)) choose(slotFor(key), value);
  }

  function setTheme(value: unknown, scope?: PreferenceScope | "session") {
    if ((value !== "" && !validProfileTheme(value)) || scope === "workspace") return false;
    if (scope === "session") {
      present(workspace(), { ...session(), [themeSetting]: value });
      return true;
    }
    const { theme: _theme, appearance: _appearance, ...profile } = current();
    const updated: Profile = value === ""
      ? { ...profile, appearance: createInitialAppearancePreferences() }
      : { ...profile, theme: value };
    batch(() => {
      endSession(themeSetting);
      publish({ ...workspace(), profiles: workspace().profiles.map((item) => item.name === profile.name ? updated : item) });
    });
    return true;
  }

  function setSetting(id: string, value: unknown, scope?: PreferenceScope | "session") {
    if (id === themeSetting) return setTheme(value, scope);
    const item = slot(id);
    if (!item?.accepts(value)) return false;
    if (scope === "session") present(workspace(), { ...session(), [id]: value });
    else choose(item, value, scope);
    return true;
  }

  function resetSetting(id: string, scope: PreferenceScope = "user") {
    if (id === themeSetting) setTheme("");
    else {
      const item = slot(id);
      if (item) store(item, scope, undefined);
    }
  }

  function resetSettings(ids: readonly string[], scope: PreferenceScope = "user") {
    const held = session();
    const { theme, appearance } = current();
    const before = ids.flatMap((id) => {
      const item = slot(id);
      return item ? [{ item, value: layer(item.framework, scope)[item.name] }] : [];
    });
    saveOnce(() => {
      for (const id of ids) resetSetting(id, scope);
    });
    return () => saveOnce(() => {
      for (const { item, value } of before) store(item, scope, value);
      if (ids.includes(themeSetting)) editProfile({ theme, appearance });
      present(workspace(), held);
    });
  }

  function themeState(): SettingState {
    const held = session()[themeSetting];
    const { name, theme } = current();
    const known = validProfileTheme(theme);
    const own = (themes ? themes.preset(themes.read(name)) : known ? theme : undefined) ?? "";
    return {
      value: held ?? own,
      modified: own !== "",
      source: held !== undefined ? "session" : own ? "user" : "default",
      rejected: theme !== undefined && !known,
    };
  }

  function settingState(id: string, scope: PreferenceScope): SettingState | undefined {
    if (id === themeSetting) return scope === "user" ? themeState() : undefined;
    const item = slot(id);
    if (!item) return;
    const { value, source } = resolve(item);
    const own = savedIn(item, scope);
    const inherited = inheritedBy(item, scope);
    return {
      value: source === "session" ? value : own ?? inherited,
      modified: own !== undefined && !sameValue(own, inherited),
      source,
      rejected: rejectedIn(item, scope),
    };
  }

  /** The value in effect and the layer that decides it. */
  function resolve(item: Slot): Pick<SettingState, "value" | "source"> {
    const held = session();
    if (Object.hasOwn(held, item.id) && item.accepts(held[item.id])) return { value: held[item.id], source: "session" };
    for (const source of ["workspace", "user"] as const) {
      const value = savedIn(item, source);
      if (value !== undefined) return { value, source };
    }
    return { value: item.initial, source: "default" };
  }

  function rejectedIn(item: Slot, scope: PreferenceScope) {
    const saved = layer(item.framework, scope);
    return Object.hasOwn(saved, item.name) && !item.accepts(saved[item.name]);
  }

  function setting(id: string) {
    const item = slot(id);
    const value = id === themeSetting ? themeState().value : item && resolve(item).value;
    return Array.isArray(value) ? value.join(",") : value as SettingValue | undefined;
  }

  const slots = () => [...settingKeys.map(slotFor), ...catalog().settings.map(({ id }) => slot(id)!)];

  function settingValues() {
    const result: Record<string, SettingValue> = {};
    for (const id of [themeSetting, ...slots().map((item) => item.id)]) {
      const value = setting(id);
      if (value !== undefined) result[id] = value;
    }
    return result;
  }

  function rejectedSettings() {
    const rejected = slots().filter((item) => rejectedIn(item, "user") || rejectedIn(item, "workspace"))
      .map(({ id }) => id);
    return themeState().rejected ? [themeSetting, ...rejected] : rejected;
  }

  const hasWorkspaceValues = () => slots().some((item) => savedIn(item, "workspace") !== undefined);

  function stepZoom(direction: -1 | 0 | 1) {
    const levels: readonly number[] = settings.zoom.choices.map(({ value }) => value);
    const index = levels.indexOf(values().zoom) + direction;
    const zoom = direction === 0 ? defaults.zoom : levels[index];
    if (zoom !== undefined && zoom !== values().zoom) setEffective("zoom", zoom);
  }

  const isBound = (id: string) => Object.hasOwn(bindings(), id);
  function shortcut(id: string, label?: string) {
    if (isBound(id)) return bindings()[id] ?? undefined;
    const key = defaultShortcut(id, label);
    if (key && options.reservedShortcuts?.size && (id.startsWith("local.") || id.startsWith("workbench.action."))) {
      const normalized = normalizeShortcut(key);
      if (normalized && options.reservedShortcuts.has(normalized)) return;
    }
    return key;
  }
  function keys(id: string, label?: string) {
    return shortcutKeys(id, shortcut(id, label), isBound(id));
  }
  function matches(id: string, event: ShortcutKeyEvent, label?: string) {
    const key = shortcutFromEvent(event);
    return !!key && keys(id, label).includes(key);
  }
  function setShortcut(id: string, label: string | null) {
    const key = label === null ? null : normalizeShortcut(label);
    if (key === undefined || (key !== null && !canRecordShortcut(key))) return false;
    editProfile({ bindings: { ...bindings(), [id]: key } });
    return true;
  }
  function resetShortcut(id: string) {
    if (!isBound(id)) return;
    const next = { ...bindings() };
    delete next[id];
    editProfile({ bindings: next });
  }

  return {
    values, saved, saving, storageConflict, storageProblem, resolveStorageConflict, watchStorage, workspaceScope,
    setWorkspace, saveOnce,
    flushStorage: () => (storageKey && pending.get(storageKey)?.writing) || Promise.resolve(),
    profileAppearance, setProfileAppearance, sessionAppearance,
    catalog, setCatalog: (next) => { setCatalog(next); },
    setting, settingValues, settingState, setSetting, resetSetting, resetSettings, rejectedSettings, hasWorkspaceValues,
    exportUserData, importUserData, bindProfileThemes, set, reset, setEffective, stepZoom, scoped, inherited, has,
    profile: () => workspace().active,
    profiles: () => workspace().profiles.map(({ name }) => name),
    createProfile, renameProfile, deleteProfile, selectProfile,
    shortcut, keys, matches, bindings, isBound, setShortcut, resetShortcut,
  };
}
