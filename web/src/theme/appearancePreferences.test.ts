import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import {
  APPEARANCE_PREFERENCES_STORAGE_KEY,
  createAppearancePreferencesStorageKey,
  createInitialAppearancePreferences,
  getAppearanceStatus,
  inferThemeModeFromVSCodeThemeJson,
  isValidVSCodeThemeJson,
  parseAppearancePreferences,
  readStoredAppearancePreferences,
  resolveAppearanceState,
  sanitizeAppearancePreferences,
  serializeAppearancePreferences,
} from "./appearancePreferences.ts";

const DARK_THEME_JSON = JSON.stringify({
  name: "Test Dark",
  type: "dark",
  colors: {
    "editor.background": "#111111",
  },
});

const LIGHT_THEME_JSON = JSON.stringify({
  name: "Test Light",
  type: "light",
  colors: {
    "editor.background": "#ffffff",
  },
});

Deno.test("parseAppearancePreferences falls back to defaults for invalid JSON", () => {
  assertEquals(
    parseAppearancePreferences("{not-json"),
    createInitialAppearancePreferences(),
  );
});

Deno.test("sanitizeAppearancePreferences keeps only supported values", () => {
  assertEquals(
    sanitizeAppearancePreferences({
      mode: "dark",
      vscodeThemeJson: DARK_THEME_JSON,
    }),
    {
      mode: "dark",
      vscodeThemeJson: DARK_THEME_JSON,
    },
  );

  assertEquals(
    sanitizeAppearancePreferences({
      mode: "system" as never,
      vscodeThemeJson: 123 as never,
    }),
    createInitialAppearancePreferences(),
  );
});

Deno.test("serializeAppearancePreferences round-trips user preferences", () => {
  const serialized = serializeAppearancePreferences({
    mode: "light",
    vscodeThemeJson: LIGHT_THEME_JSON,
  });

  assertEquals(parseAppearancePreferences(serialized), {
    mode: "light",
    vscodeThemeJson: LIGHT_THEME_JSON,
  });
});

Deno.test("createAppearancePreferencesStorageKey scopes preferences by viewer context", () => {
  assertEquals(
    createAppearancePreferencesStorageKey("viewer|ws://localhost:8080"),
    "rmlui_visual.appearance-preferences.v1:viewer%7Cws%3A%2F%2Flocalhost%3A8080",
  );
  assertEquals(
    createAppearancePreferencesStorageKey(null),
    "rmlui_visual.appearance-preferences.v1",
  );
});

Deno.test("high contrast is a theme, not a mode that can override the host", () => {
  const highContrast = JSON.stringify({ name: "Readable", type: "hcLight", colors: {} });
  const preferences = parseAppearancePreferences('{"mode":"hc-dark"}');
  const resolved = resolveAppearanceState({ preferences, serverDefaultVSCodeThemeJson: highContrast });
  assertEquals(resolved.source, "server-default");
  assertEquals(resolved.mode, "light");
  assertEquals(resolved.effectiveVSCodeThemeJson, highContrast);
});

Deno.test("resolveAppearanceState prefers user-selected theme over server defaults", () => {
  const resolved = resolveAppearanceState({
    preferences: {
      mode: "dark",
      vscodeThemeJson: LIGHT_THEME_JSON,
    },
    serverDefaultVSCodeThemeJson: DARK_THEME_JSON,
    fallbackMode: "dark",
  });

  assertEquals(resolved, {
    mode: "light",
    effectiveVSCodeThemeJson: LIGHT_THEME_JSON,
    source: "user-preference",
  });
});

Deno.test("resolveAppearanceState uses server defaults when user has no override", () => {
  const resolved = resolveAppearanceState({
    preferences: createInitialAppearancePreferences(),
    serverDefaultVSCodeThemeJson: DARK_THEME_JSON,
    fallbackMode: "light",
  });

  assertEquals(resolved, {
    mode: "dark",
    effectiveVSCodeThemeJson: DARK_THEME_JSON,
    source: "server-default",
  });
});

Deno.test("resolveAppearanceState lets explicit mode override server default theme seeds", () => {
  const resolved = resolveAppearanceState({
    preferences: {
      mode: "light",
      vscodeThemeJson: null,
    },
    serverDefaultVSCodeThemeJson: DARK_THEME_JSON,
    fallbackMode: "dark",
  });

  assertEquals(resolved, {
    mode: "light",
    effectiveVSCodeThemeJson: null,
    source: "fallback",
  });
});

Deno.test("resolveAppearanceState keeps explicit mode when the user preference JSON is invalid", () => {
  const resolved = resolveAppearanceState({
    preferences: {
      mode: "light",
      vscodeThemeJson: "{broken",
    },
    serverDefaultVSCodeThemeJson: DARK_THEME_JSON,
    fallbackMode: "light",
  });

  assertEquals(resolved, {
    mode: "light",
    effectiveVSCodeThemeJson: null,
    source: "fallback",
  });
});

Deno.test("resolveAppearanceState falls back to a valid server theme when there is no explicit mode override", () => {
  const resolved = resolveAppearanceState({
    preferences: {
      mode: null,
      vscodeThemeJson: "{broken",
    },
    serverDefaultVSCodeThemeJson: DARK_THEME_JSON,
    fallbackMode: "light",
  });

  assertEquals(resolved, {
    mode: "dark",
    effectiveVSCodeThemeJson: DARK_THEME_JSON,
    source: "server-default",
  });
});

Deno.test("readStoredAppearancePreferences migrates from the legacy unscoped key", () => {
  const storage = {
    getItem: (key: string) =>
      key === APPEARANCE_PREFERENCES_STORAGE_KEY
        ? serializeAppearancePreferences({
          mode: "dark",
          vscodeThemeJson: LIGHT_THEME_JSON,
        })
        : null,
  };

  assertEquals(
    readStoredAppearancePreferences(
      storage,
      createAppearancePreferencesStorageKey("viewer|ws://localhost:8080"),
    ),
    {
      mode: "dark",
      vscodeThemeJson: LIGHT_THEME_JSON,
    },
  );
});

Deno.test("switching themes keeps named profiles isolated from legacy and workspace overrides", () => {
  const alice = createAppearancePreferencesStorageKey("one", "Alice:Blue");
  const defaultKey = createAppearancePreferencesStorageKey("one");
  const json = (vscodeThemeJson: string) =>
    serializeAppearancePreferences({ mode: null, vscodeThemeJson });
  const values: Record<string, string> = {
    [APPEARANCE_PREFERENCES_STORAGE_KEY]: json(DARK_THEME_JSON),
    [defaultKey]: json(DARK_THEME_JSON),
    [alice]: json(LIGHT_THEME_JSON),
  };
  const storage = { getItem: (key: string) => values[key] ?? null };
  const theme = (key: string) => readStoredAppearancePreferences(storage, key).vscodeThemeJson;
  assertEquals(theme(defaultKey), DARK_THEME_JSON);
  assertEquals(theme(alice), LIGHT_THEME_JSON);
  assertEquals(theme(createAppearancePreferencesStorageKey("one", "Bob")), null);
  assertEquals(theme(createAppearancePreferencesStorageKey("two", "Alice:Blue")), null);
  assertEquals(theme(defaultKey), DARK_THEME_JSON);
});

Deno.test("getAppearanceStatus reports a local theme override over the active server theme", () => {
  assertEquals(
    getAppearanceStatus({
      preferences: {
        mode: null,
        vscodeThemeJson: LIGHT_THEME_JSON,
      },
      serverDefaultVSCodeThemeJson: DARK_THEME_JSON,
      fallbackMode: "dark",
    }),
    {
      source: "user-preference",
      hasServerDefaultVSCodeTheme: true,
      hasUserVSCodeTheme: true,
      hasExplicitModePreference: false,
      usesLocalThemeOverride: true,
      usesLocalModeOverride: false,
    },
  );
});

Deno.test("getAppearanceStatus reports a local mode override over the active server theme", () => {
  assertEquals(
    getAppearanceStatus({
      preferences: {
        mode: "light",
        vscodeThemeJson: null,
      },
      serverDefaultVSCodeThemeJson: DARK_THEME_JSON,
      fallbackMode: "dark",
    }),
    {
      source: "fallback",
      hasServerDefaultVSCodeTheme: true,
      hasUserVSCodeTheme: false,
      hasExplicitModePreference: true,
      usesLocalThemeOverride: false,
      usesLocalModeOverride: true,
    },
  );
});

Deno.test("getAppearanceStatus reports when the active server default is in control", () => {
  assertEquals(
    getAppearanceStatus({
      preferences: createInitialAppearancePreferences(),
      serverDefaultVSCodeThemeJson: DARK_THEME_JSON,
      fallbackMode: "light",
    }),
    {
      source: "server-default",
      hasServerDefaultVSCodeTheme: true,
      hasUserVSCodeTheme: false,
      hasExplicitModePreference: false,
      usesLocalThemeOverride: false,
      usesLocalModeOverride: false,
    },
  );
});

Deno.test("inferThemeModeFromVSCodeThemeJson returns null for invalid themes", () => {
  assertEquals(inferThemeModeFromVSCodeThemeJson("{oops"), null);
});

Deno.test("isValidVSCodeThemeJson rejects invalid JSON and accepts valid themes", () => {
  assertEquals(isValidVSCodeThemeJson(DARK_THEME_JSON), true);
  assertEquals(isValidVSCodeThemeJson("{oops"), false);
});
