import { batch, createSignal } from "solid-js";
import {
  type AppearancePreferences,
  createInitialAppearancePreferences,
  sanitizeAppearancePreferences,
} from "../theme/appearancePreferences.ts";
import { appearanceSettings } from "../theme/generated/appearanceContract.ts";
import {
  canRecordShortcut,
  defaultShortcut,
  normalizeShortcut,
  shortcutFromEvent,
  type ShortcutKeyEvent,
  shortcutKeys,
} from "./shortcutKeys.ts";
import {
  type ProfileTheme,
  readUserData,
  type UserData,
  type UserProfile,
  validProfileName,
  validProfileTheme,
  writeUserData,
} from "./workbenchPreferencesData.ts";

const toggle = [false, true] as const;

export const settings = Object.freeze({
  density: appearanceSettings.density,
  zoom: appearanceSettings.zoom,
  textSize: appearanceSettings.textSize,
  reducedMotion: appearanceSettings.reducedMotion,
  signals: appearanceSettings.signals,
  enablePreview: {
    id: "workbench.editor.enablePreview", category: "Editor", title: "Enable preview tabs",
    keywords: "temporary reuse single click", choices: toggle,
  },
  pinnedSizing: {
    id: "workbench.editor.pinnedTabSizing", category: "Editor", title: "Pinned tab sizing",
    keywords: "width size", choices: ["normal", "shrink", "compact"],
  },
  pinnedRow: {
    id: "workbench.editor.pinnedTabsOnSeparateRow", category: "Editor", title: "Separate row for pinned tabs",
    choices: toggle,
  },
  dimInactive: {
    id: "workbench.editor.dimInactiveGroups", category: "Editor", title: "Dim inactive editor groups", choices: toggle,
  },
  quickInput: {
    id: "workbench.quickInputPosition", category: "Layout", title: "Quick Input position",
    keywords: "quick open command palette picker", choices: ["top", "center"],
  },
  compactRail: {
    id: "workbench.compactActivityBar", category: "Layout", title: "Compact Activity Bar", choices: toggle,
  },
  centeredLayout: {
    id: "workbench.centeredLayout", category: "Layout", title: "Centered layout", choices: toggle,
  },
  statusBarVisible: {
    id: "workbench.statusBar.visible", category: "Layout", title: "Show Status Bar", choices: toggle,
  },
  doNotDisturb: {
    id: "notifications.doNotDisturb", category: "Notifications", title: "Notifications: Do Not Disturb",
    keywords: "silence mute toast", choices: toggle,
  },
} as const);

export type SettingKey = keyof typeof settings;
export type PreferenceValues = {
  [K in SettingKey]: (typeof settings)[K]["choices"][number] extends number
    ? number
    : (typeof settings)[K]["choices"][number];
} & { hiddenTools: string[]; hiddenStatus: string[] };

type Key = keyof PreferenceValues;
export type PreferenceScope = "user" | "workspace";
type Overrides = Partial<PreferenceValues>;
type Bindings = Record<string, string | null>;

const defaults: PreferenceValues = {
  density: settings.density.default,
  zoom: settings.zoom.default,
  textSize: settings.textSize.default,
  dimInactive: false,
  reducedMotion: settings.reducedMotion.default,
  signals: settings.signals.default,
  enablePreview: true,
  quickInput: "top",
  pinnedSizing: "normal",
  pinnedRow: false,
  compactRail: false,
  centeredLayout: false,
  statusBarVisible: true,
  doNotDisturb: false,
  hiddenTools: [],
  hiddenStatus: [],
};

export const defaultProfile = "Default";

interface Profile extends UserProfile {
  // Local-only overrides share the profile's atomic write, never its portable projection.
  appearance?: AppearancePreferences;
}

interface ProfileThemes {
  read(name: string): Readonly<AppearancePreferences>;
  preset(appearance: AppearancePreferences): ProfileTheme | "custom" | undefined;
  resolve(preset: ProfileTheme): AppearancePreferences;
}

interface Workspace extends UserData {
  profiles: Profile[];
  workspace: Overrides;
}

interface PendingSave {
  before: Workspace;
  state: Workspace;
  stored: string | null;
  conflict?: boolean;
  writing?: Promise<void>;
}

type PreferenceStorage = Pick<Storage, "getItem" | "setItem">;
const localObservers = new Set<(area: PreferenceStorage, key: string) => void>();

function newProfile(name: string): Profile {
  return { name, user: {}, bindings: {} };
}

function validSetting<K extends Key>(key: K, value: unknown): value is PreferenceValues[K] {
  if (key === "hiddenTools" || key === "hiddenStatus") {
    return Array.isArray(value) && value.every((id) => typeof id === "string");
  }
  return Object.hasOwn(settings, key) &&
    (settings[key as SettingKey].choices as readonly unknown[]).includes(value);
}

function overrides(raw: unknown): Overrides {
  if (!raw || typeof raw !== "object") return {};
  return Object.fromEntries(Object.entries(raw).filter(([key, value]) => validSetting(key as Key, value)));
}

function loadWorkspace(raw?: string | null): Workspace {
  const profiles = [newProfile(defaultProfile)];
  if (!raw) return { profiles, active: defaultProfile, workspace: {} };
  const data = JSON.parse(raw);
  if (Array.isArray(data?.profiles)) {
    for (const item of data.profiles) {
      if (typeof item?.name !== "string" || !item.name.trim() || !item.name.isWellFormed()) continue;
      const profile = newProfile(item.name.trim());
      profile.user = overrides(item.user);
      if (validProfileTheme(item.theme)) profile.theme = item.theme;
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
    active: profiles.find(({ name }) => name === data?.active)?.name ?? defaultProfile,
    workspace: overrides(data?.workspace),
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
  if (local.workspace !== before.workspace) {
    const workspace = mergeFields(before.workspace, local.workspace, remote.workspace);
    if (!workspace) return;
    remote.workspace = workspace;
  }
  if (local.active === before.active && local.profiles === before.profiles) return remote;
  if (remote.active !== before.active) return;
  if (JSON.stringify(before.profiles) === JSON.stringify(remote.profiles)) {
    return { ...local, workspace: remote.workspace };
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
  const bindings = mergeFields(previous.bindings, changes.bindings, target.bindings);
  if (!user || !bindings) return;
  if (changes.theme !== previous.theme || changes.appearance !== previous.appearance) {
    const current = JSON.stringify(target.theme ?? target.appearance);
    if (current !== JSON.stringify(previous.theme ?? previous.appearance) &&
      current !== JSON.stringify(changes.theme ?? changes.appearance)) return;
    target.theme = changes.theme;
    target.appearance = changes.appearance;
  }
  target.user = user;
  target.bindings = bindings;
  return remote;
}

export interface WorkbenchPreferences {
  values(): PreferenceValues;
  saved(): boolean;
  saving(): boolean;
  flushStorage(): Promise<void>;
  storageConflict(): boolean;
  resolveStorageConflict(useSaved: boolean): void;
  watchStorage(view: Window): () => void;
  workspaceScope(): string | undefined;
  setWorkspace(scope: string): void;
  exportUserData(): string;
  importUserData(json: string): void;
  bindProfileThemes(themes: ProfileThemes): () => void;
  profileAppearance(name: string): AppearancePreferences | undefined;
  setProfileAppearance(name: string, value: AppearancePreferences): void;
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
  const [workspace, setState] = signal(loadWorkspace());
  const [current, setCurrent] = signal(workspace().profiles[0]);
  const [values, setValues] = signal<PreferenceValues>(defaults);
  const [saved, setSaved] = signal(true);
  const [saving, setSaving] = signal(false);
  const [storageConflict, setStorageConflict] = signal(false);
  const [workspaceScope, setScope] = signal<string>();
  let storageKey: string | undefined;
  let stored: string | null = null;
  const pending = new Map<string, PendingSave>();
  let themes: ProfileThemes | undefined;
  const storage = () => options.storage ?? globalThis.localStorage;
  const bindings = () => current().bindings;
  const scoped = (scope: PreferenceScope) => scope === "user" ? current().user : workspace().workspace;
  const inherited = <K extends Key>(key: K, scope: PreferenceScope): PreferenceValues[K] =>
    (scope === "workspace" ? current().user[key] : undefined) ?? defaults[key];
  const has = (key: Key, scope: PreferenceScope) => Object.hasOwn(scoped(scope), key);

  function present(next: Workspace) {
    const profile = next.profiles.find(({ name }) => name === next.active)!;
    if (profile.user !== current().user || next.workspace !== workspace().workspace) {
      setValues({ ...defaults, ...profile.user, ...next.workspace });
    }
    setState(next);
    setCurrent(profile);
  }

  function publish(local: Workspace) {
    const key = storageKey;
    const before = workspace();
    batch(() => {
      present(local);
      if (!key) return;
      // Consecutive UI edits join the same draft while the origin-wide lock is queued.
      const draft: PendingSave = pending.get(key) ?? { before, state: local, stored };
      draft.state = local;
      if (draft.writing || draft.conflict) return;
      pending.set(key, draft);

      function failed(conflict = false) {
        draft.writing = undefined;
        draft.conflict = conflict;
        if (key === storageKey) batch(() => {
          setSaving(false);
          setSaved(false);
          setStorageConflict(conflict);
        });
      }

      const write = () => {
        const area = storage();
        const raw = area.getItem(key);
        const next = raw === draft.stored ? draft.state : rebase(draft.before, draft.state, loadWorkspace(raw));
        if (!next) return failed(true);
        const json = JSON.stringify(next);
        area.setItem(key, json);
        pending.delete(key);
        if (key === storageKey) batch(() => {
          stored = json;
          if (next !== draft.state) present(next);
          setSaving(false);
          setSaved(true);
          setStorageConflict(false);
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
          draft.writing = result.catch(() => failed());
        } else write();
      } catch {
        failed();
      }
    });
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
        setStorageConflict(false);
        present(next);
      });
    } catch {
      setSaved(false);
    }
  }

  function watchStorage(view: Window) {
    function notified(area: PreferenceStorage | null, key: string | null) {
      if (!storageKey || (key !== null && key !== storageKey)) return;
      try {
        if (!area || area === storage()) refreshStorage();
      } catch {
        setSaved(false);
      }
    }
    const changed = (event: StorageEvent) => notified(event.storageArea, event.key);
    function beforeUnload(event: BeforeUnloadEvent) {
      if (pending.size) event.preventDefault();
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
      draft.before = loadWorkspace(draft.stored);
    } catch {
      setSaved(false);
      return;
    }
    draft.conflict = false;
    setStorageConflict(false);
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
      setStorageConflict(entry?.conflict ?? false);
      setSaving(!!entry?.writing);
      setSaved(!entry);
      present(entry?.state ?? loadWorkspace());
      refreshStorage();
    });
  }

  function bindProfileThemes(store: ProfileThemes) {
    themes = store;
    return () => { themes = undefined; };
  }

  function profileAppearance(name: string) {
    const item = current().name === name ? current() : workspace().profiles.find((item) => item.name === name);
    return item?.theme ? themes?.resolve(item.theme) : item?.appearance;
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
    publish({ ...workspace(), profiles: workspace().profiles.map((profile) => profile === item ? updated : profile) });
  }

  function exportUserData() {
    refreshStorage();
    const { active, profiles } = workspace();
    const portable = profiles.map(({ name, user, bindings, theme, appearance }) => {
      const preset = theme ?? themes?.preset(appearance ?? themes.read(name));
      return { name, user, bindings, theme: preset === "custom" ? undefined : preset };
    });
    return writeUserData({ active, profiles: portable }, validSetting);
  }

  function importUserData(json: string) {
    const data = parseUserData(json);
    const previous = workspace();
    refreshStorage();
    if (storageConflict()) throw new Error("Resolve the browser storage conflict before importing.");
    if (previous !== workspace()) throw new Error("Another window changed these preferences. Review the file again.");
    const profiles = data.profiles.map((item): Profile => {
      if (!themes) return item;
      const retained = themes.read(item.name);
      if (themes.preset(retained) === "custom") {
        if (item.theme) throw new Error(`Reset the custom theme in “${item.name}” before importing a replacement.`);
        return { ...item, appearance: retained };
      }
      return item.theme ? item : { ...item, appearance: createInitialAppearancePreferences() };
    });
    publish({ ...data, profiles, workspace: workspace().workspace });
  }

  function editProfile(changes: Partial<Pick<Profile, "bindings" | "user">>) {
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

  function change(scope: PreferenceScope, next: Overrides) {
    if (scope === "workspace") publish({ ...workspace(), workspace: next });
    else editProfile({ user: next });
  }

  function set<K extends Key>(key: K, value: PreferenceValues[K], scope: PreferenceScope = "user") {
    if (!validSetting(key, value) || scoped(scope)[key] === value) return;
    change(scope, { ...scoped(scope), [key]: value });
  }

  function reset(key: Key, scope: PreferenceScope = "user") {
    if (!has(key, scope)) return;
    const next = { ...scoped(scope) };
    delete next[key];
    change(scope, next);
  }

  function setEffective<K extends Key>(key: K, value: PreferenceValues[K]) {
    set(key, value, has(key, "workspace") ? "workspace" : "user");
  }

  function stepZoom(direction: -1 | 0 | 1) {
    const levels: readonly number[] = settings.zoom.choices;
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
    values, saved, saving, storageConflict, resolveStorageConflict, watchStorage, workspaceScope, setWorkspace,
    flushStorage: () => (storageKey && pending.get(storageKey)?.writing) || Promise.resolve(),
    profileAppearance, setProfileAppearance,
    exportUserData, importUserData, bindProfileThemes, set, reset, setEffective, stepZoom, scoped, inherited, has,
    profile: () => workspace().active,
    profiles: () => workspace().profiles.map(({ name }) => name),
    createProfile, renameProfile, deleteProfile, selectProfile,
    shortcut, keys, matches, bindings, isBound, setShortcut, resetShortcut,
  };
}
