import { parseThemeJson } from "./VSCodeTheme.ts";
import type { ThemeAppearanceStatus, ThemeMode } from "./types.ts";

export const APPEARANCE_PREFERENCES_STORAGE_KEY =
  "viser.appearance-preferences.v1";

export function createAppearancePreferencesStorageKey(
  scope: string | null | undefined,
): string {
  return scope && scope.length > 0
    ? `${APPEARANCE_PREFERENCES_STORAGE_KEY}:${encodeURIComponent(scope)}`
    : APPEARANCE_PREFERENCES_STORAGE_KEY;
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
    mode: mode === "light" || mode === "dark" ? mode : initial.mode,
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

  if (key !== APPEARANCE_PREFERENCES_STORAGE_KEY) {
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

export function inferThemeModeFromVSCodeThemeJson(
  vscodeThemeJson: string | null | undefined,
): ThemeMode | null {
  if (!vscodeThemeJson) return null;

  try {
    const theme = parseThemeJson(vscodeThemeJson);
    return theme.type === "light" || theme.type === "hcLight"
      ? "light"
      : "dark";
  } catch {
    return null;
  }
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

export function resolveAppearanceState(
  input: ResolveAppearanceStateInput,
): ResolvedAppearanceState {
  const fallbackMode = input.fallbackMode ?? "dark";
  const userVSCodeThemeJson = isValidVSCodeThemeJson(
      input.preferences.vscodeThemeJson,
    )
    ? input.preferences.vscodeThemeJson
    : null;
  const serverDefaultVSCodeThemeJson = isValidVSCodeThemeJson(
      input.serverDefaultVSCodeThemeJson,
    )
    ? input.serverDefaultVSCodeThemeJson
    : null;

  if (userVSCodeThemeJson !== null) {
    return {
      mode: inferThemeModeFromVSCodeThemeJson(userVSCodeThemeJson) ??
        fallbackMode,
      effectiveVSCodeThemeJson: userVSCodeThemeJson,
      source: "user-preference",
    };
  }

  if (input.preferences.mode !== null) {
    return {
      mode: input.preferences.mode,
      effectiveVSCodeThemeJson: null,
      source: "fallback",
    };
  }

  if (serverDefaultVSCodeThemeJson !== null) {
    return {
      mode: inferThemeModeFromVSCodeThemeJson(serverDefaultVSCodeThemeJson) ??
        fallbackMode,
      effectiveVSCodeThemeJson: serverDefaultVSCodeThemeJson,
      source: "server-default",
    };
  }

  return {
    mode: fallbackMode,
    effectiveVSCodeThemeJson: null,
    source: "fallback",
  };
}

export function getAppearanceStatus(
  input: ResolveAppearanceStateInput,
): ThemeAppearanceStatus {
  const resolved = resolveAppearanceState(input);
  const hasServerDefaultVSCodeTheme = isValidVSCodeThemeJson(
    input.serverDefaultVSCodeThemeJson,
  );
  const hasUserVSCodeTheme = isValidVSCodeThemeJson(
    input.preferences.vscodeThemeJson,
  );
  const hasExplicitModePreference = input.preferences.mode !== null;

  return {
    source: resolved.source,
    hasServerDefaultVSCodeTheme,
    hasUserVSCodeTheme,
    hasExplicitModePreference,
    usesLocalThemeOverride: resolved.source === "user-preference",
    usesLocalModeOverride: resolved.source === "fallback" &&
      hasExplicitModePreference,
  };
}
