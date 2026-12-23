import { parseThemeEntry, type VSCodeTheme } from "./VSCodeTheme.ts";
import { vscodeThemePresets } from "./themes/vscode/index.ts";
import type { ThemeAppearanceStatus, ThemeMode, ThemePreset } from "./types.ts";
import { appearanceSettings } from "./generated/appearanceContract.ts";

export const APPEARANCE_PREFERENCES_STORAGE_KEY =
  "rmlui_visual.appearance-preferences.v1";

export function createAppearancePreferencesStorageKey(
  scope: string | null | undefined,
  profile?: string,
): string {
  const key = scope && scope.length > 0
    ? `${APPEARANCE_PREFERENCES_STORAGE_KEY}:${encodeURIComponent(scope)}`
    : APPEARANCE_PREFERENCES_STORAGE_KEY;
  return profile ? `${key}:profile:${encodeURIComponent(profile)}` : key;
}

export interface AppearancePreferences {
  /**
   * Explicit user mode preference.
   *
   * Null means "follow the effective theme source" instead of forcing light or
   * dark mode. User-selected VS Code theme JSON remains authoritative for
   * light/dark mode, while explicit mode overrides backend-provided default
   * theme seeds.
   */
  mode: ThemeMode | null;
  /**
   * User-selected VS Code theme JSON.
   *
   * When null, the provider falls back to a server-provided default theme JSON
   * if one exists.
   */
  vscodeThemeJson: string | null;
}

export interface ResolvedAppearanceState {
  mode: ThemeMode;
  effectiveVSCodeThemeJson: string | null;
  source: "fallback" | "server-default" | "user-preference";
}

export function createInitialAppearancePreferences(): AppearancePreferences {
  return {
    mode: null,
    vscodeThemeJson: null,
  };
}

export function sanitizeAppearancePreferences(
  value: Partial<AppearancePreferences> | null | undefined,
): AppearancePreferences {
  const initial = createInitialAppearancePreferences();
  if (!value) return initial;

  const mode = value.mode;
  const vscodeThemeJson = value.vscodeThemeJson;

  return {
    mode: mode && appearanceSettings.theme.choices.includes(mode) ? mode : initial.mode,
    vscodeThemeJson: typeof vscodeThemeJson === "string"
      ? vscodeThemeJson
      : initial.vscodeThemeJson,
  };
}

export function parseAppearancePreferences(
  raw: string | null | undefined,
): AppearancePreferences {
  if (!raw) return createInitialAppearancePreferences();

  try {
    const parsed = JSON.parse(raw) as Partial<AppearancePreferences>;
    return sanitizeAppearancePreferences(parsed);
  } catch {
    return createInitialAppearancePreferences();
  }
}

export function readStoredAppearancePreferences(
  storage: Pick<Storage, "getItem"> | undefined,
  key: string,
): AppearancePreferences {
  if (!storage) return createInitialAppearancePreferences();

  const scopedRaw = storage.getItem(key);
  if (scopedRaw !== null) {
    return parseAppearancePreferences(scopedRaw);
  }

  // A new named profile follows the host, never the legacy user's theme.
  if (key !== APPEARANCE_PREFERENCES_STORAGE_KEY && !key.includes(":profile:")) {
    const legacyRaw = storage.getItem(APPEARANCE_PREFERENCES_STORAGE_KEY);
    if (legacyRaw !== null) {
      return parseAppearancePreferences(legacyRaw);
    }
  }

  return createInitialAppearancePreferences();
}

export function serializeAppearancePreferences(
  preferences: AppearancePreferences,
): string {
  return JSON.stringify(preferences);
}

function readTheme(json: string | null | undefined) {
  if (!json) return null;
  try {
    return parseThemeEntry(json);
  } catch {
    return null;
  }
}

export function themeMode(theme: VSCodeTheme | undefined): ThemeMode | null {
  if (!theme) return null;
  return theme.type === "light" || theme.type === "hcLight" ? "light" : "dark";
}

export function inferThemeModeFromVSCodeThemeJson(
  vscodeThemeJson: string | null | undefined,
): ThemeMode | null {
  return themeMode(readTheme(vscodeThemeJson)?.theme);
}

const presetAppearances = new Map<ThemePreset, AppearancePreferences>();

export function appearanceForPreset(id: ThemePreset): AppearancePreferences {
  let value = presetAppearances.get(id);
  if (!value) {
    value = Object.freeze({ mode: null, vscodeThemeJson: JSON.stringify(vscodeThemePresets[id]) });
    presetAppearances.set(id, value);
  }
  return value;
}

// Dark+/Light+ and the Visual Studio themes share workbench colors. Use
// identity to break ties, but never mistake a customized copy for a preset.
export function presetForTheme(local: VSCodeTheme): ThemePreset | "custom" {
  const keys = Object.keys(local.colors);
  let match: ThemePreset | undefined;
  for (const id of appearanceSettings.theme.presets) {
    const preset = vscodeThemePresets[id];
    if (local === preset) return id;
    if (preset.type !== local.type || !keys.every((key) => local.colors[key] === preset.colors[key]) ||
      keys.length !== Object.keys(preset.colors).length) continue;
    if (local.preset === id || (!local.preset && local.name === preset.name)) return id;
    match ??= id;
  }
  return match ?? "custom";
}

export function presetFor(
  saved: AppearancePreferences,
  local = readTheme(saved.vscodeThemeJson)?.theme,
): ThemePreset | "custom" | undefined {
  if (!saved.vscodeThemeJson) {
    return saved.mode ? presetForTheme(vscodeThemePresets[saved.mode]) : undefined;
  }
  return local ? presetForTheme(local) : "custom";
}

export function isValidVSCodeThemeJson(
  vscodeThemeJson: string | null | undefined,
): vscodeThemeJson is string {
  return inferThemeModeFromVSCodeThemeJson(vscodeThemeJson) !== null;
}

export interface ResolveAppearanceStateInput {
  preferences: AppearancePreferences;
  serverDefaultVSCodeThemeJson: string | null;
  fallbackMode?: ThemeMode;
}

export function resolveAppearance(input: ResolveAppearanceStateInput, liveHost = false) {
  const { preferences } = input;
  const host = readTheme(input.serverDefaultVSCodeThemeJson);
  const user = readTheme(preferences.vscodeThemeJson)?.theme;
  const local = liveHost ? undefined : user;
  const mode = liveHost ? null : preferences.mode;
  const theme = local ?? (mode === null ? host?.theme : undefined);
  const status: ThemeAppearanceStatus = {
    source: local ? "user-preference" : theme ? "server-default" : "fallback",
    hasServerDefaultVSCodeTheme: !!host,
    hasUserVSCodeTheme: !!user,
    hasExplicitModePreference: preferences.mode !== null,
    usesLocalThemeOverride: !!local,
    usesLocalModeOverride: !local && mode !== null,
  };
  return {
    status,
    theme,
    mode: themeMode(theme) ?? mode ?? input.fallbackMode ?? appearanceSettings.theme.default,
    presetColors: host?.presetColors,
  };
}

export function resolveAppearanceState(
  input: ResolveAppearanceStateInput,
): ResolvedAppearanceState {
  const { mode, status: { source } } = resolveAppearance(input);
  return {
    mode,
    source,
    effectiveVSCodeThemeJson: source === "user-preference" ? input.preferences.vscodeThemeJson
      : source === "server-default" ? input.serverDefaultVSCodeThemeJson : null,
  };
}

export function getAppearanceStatus(
  input: ResolveAppearanceStateInput,
): ThemeAppearanceStatus {
  return resolveAppearance(input).status;
}
