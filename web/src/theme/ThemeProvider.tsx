/**
 * Theme Provider Component
 *
 * SolidJS context provider for runtime theme management.
 * Uses native VS Code themes for colors, with fixed layout/component tokens.
 */

import {
    batch,
    createContext,
    createEffect,
    createMemo,
    createSignal,
    on,
    onCleanup,
    type ParentComponent,
    useContext,
} from "solid-js";
import {
    clearThemeColors,
    parseThemeJson,
    type VSCodeTheme,
    type VSCodeThemeColors,
} from "./VSCodeTheme.ts";
import {
    type ColorCustomizations,
    formatCssColor,
    resolveColorRegistry,
    resolveThemeVariablesFromResolved,
} from "./colorResolver.ts";
import { appearanceSettings } from "./generated/appearanceContract.ts";
import { VSCODE_COLOR_REGISTRY } from "./generated/vscodeColorRegistry.generated.ts";
import { getDefaultVSCodeTheme } from "./themes/vscode/index.ts";
import type {
    ProfileAppearanceStore, ThemeContextValue,
    ThemeMode
} from "./types.ts";
import {
    appearanceForPreset,
    type AppearancePreferences,
    createAppearancePreferencesStorageKey,
    createInitialAppearancePreferences,
    presetForTheme,
    readStoredAppearancePreferences,
    resolveAppearance,
    serializeAppearancePreferences,
} from "./appearancePreferences.ts";

// =============================================================================
// Context
// =============================================================================

const ThemeContext = createContext<ThemeContextValue>();

/**
 * Hook to access theme context.
 * Must be used within a ThemeProvider.
 */
export function useTheme(): ThemeContextValue {
  const context = useContext(ThemeContext);
  if (!context) {
    throw new Error("useTheme must be used within a ThemeProvider");
  }
  return context;
}

// =============================================================================
// Theme Provider Component
// =============================================================================

export interface ThemeProviderProps {
  /** Optional fallback when no user or host theme is active. */
  defaultMode?: ThemeMode;
  /** Initial backend-provided default VS Code theme JSON (optional) */
  initialVSCodeTheme?: string;
  persistAppearance?: boolean;
  /** Initial VS Code color customization overrides. */
  colorCustomizations?: ColorCustomizations;
  /** Optional scope used to isolate persisted appearance preferences. */
  appearanceStorageScope?: string;
  /** Called after applying colors, including a change within the same mode. */
  onThemeChange?: (mode: ThemeMode, name: string) => void;
}

export const ThemeProvider: ParentComponent<ThemeProviderProps> = (props) => {
  const [colorCustomizations, setColorCustomizations] = createSignal<
    ColorCustomizations
  >(props.colorCustomizations ?? {});
  const [appearanceStorageScope, setAppearanceStorageScope] = createSignal<
    string | null | undefined
  >(props.appearanceStorageScope);
  const [appearanceProfile, setAppearanceProfile] = createSignal<string>();
  const appearanceStorageKey = () =>
    createAppearancePreferencesStorageKey(appearanceStorageScope(), appearanceProfile());
  const transient = new Map<string, AppearancePreferences>();
  const [appearanceSaved, setAppearanceSaved] = createSignal(true);
  let failedWrites: Set<string> | undefined;
  const loadAppearancePreferences = (key: string) => {
    const cached = transient.get(key);
    if (cached) return cached;
    if (props.persistAppearance === false) {
      return createInitialAppearancePreferences();
    }
    try {
      const next = readStoredAppearancePreferences(
        globalThis.localStorage,
        key,
      );

      if (
        !key.includes(":profile:") && key !== createAppearancePreferencesStorageKey(undefined) &&
        globalThis.localStorage?.getItem(key) === null &&
        globalThis.localStorage?.getItem(
            createAppearancePreferencesStorageKey(undefined),
          ) !== null
      ) {
        try {
          globalThis.localStorage?.setItem(
            key,
            serializeAppearancePreferences(next),
          );
        } catch {
          // Ignore quota/storage errors during preference migration.
        }
      }

      return next;
    } catch {
      return createInitialAppearancePreferences();
    }
  };
  let loadedKey = appearanceStorageKey();
  const [appearancePreferences, setAppearancePreferences] = createSignal(
    loadAppearancePreferences(loadedKey),
  );
  const [profileStore, setProfileStore] = createSignal<ProfileAppearanceStore>();
  const retainedAppearance = createMemo(() =>
    profileStore()?.read(appearanceProfile()) ?? appearancePreferences()
  );
  const [liveHost, setLiveHost] = createSignal(false);
  const [serverDefaultVSCodeThemeJson, setServerDefaultVSCodeThemeJson] =
    createSignal<string | null>(props.initialVSCodeTheme ?? null);

  function saveAppearance(key: string, next: AppearancePreferences) {
    if (props.persistAppearance === false) {
      transient.set(key, next);
      return;
    }
    // A profile switch can synchronously reload the key before a microtask runs.
    try {
      globalThis.localStorage.setItem(key, serializeAppearancePreferences(next));
      transient.delete(key);
      if (failedWrites?.delete(key)) setAppearanceSaved(!failedWrites.size);
    } catch {
      transient.set(key, next);
      (failedWrites ??= new Set()).add(key);
      setAppearanceSaved(false);
    }
  }

  function commitAppearancePreferences(
    value: AppearancePreferences | ((current: AppearancePreferences) => AppearancePreferences),
  ) {
    const next = typeof value === "function" ? value(retainedAppearance()) : value;
    writeProfileAppearance(appearanceProfile(), next);
  }

  const keyForProfile = (name: string | undefined) =>
    createAppearancePreferencesStorageKey(appearanceStorageScope(), name);
  function writeProfileAppearance(name: string | undefined, value: AppearancePreferences) {
    batch(() => {
      if (name === appearanceProfile()) setLiveHost(false);
      const store = profileStore();
      if (store) return store.write(name, value);
      const key = keyForProfile(name);
      saveAppearance(key, value);
      if (key === loadedKey) setAppearancePreferences(value);
    });
  }

  const view = globalThis.document?.defaultView;
  if (view) {
    const changed = (event: StorageEvent) => {
      if (props.persistAppearance === false || transient.has(loadedKey) ||
        (event.key !== null && event.key !== loadedKey)) return;
      if (event.storageArea && event.storageArea !== globalThis.localStorage) return;
      setAppearancePreferences(loadAppearancePreferences(loadedKey));
    };
    view.addEventListener("storage", changed);
    onCleanup(() => view.removeEventListener("storage", changed));
  }

  createEffect(() => {
    setAppearanceStorageScope(props.appearanceStorageScope);
  });

  createEffect(on(appearanceStorageScope, () => {
    setServerDefaultVSCodeThemeJson(props.initialVSCodeTheme ?? null);
  }, { defer: true }));
  createEffect(on(appearanceStorageKey, (key) => {
    if (loadedKey !== key) {
      loadedKey = key;
      setLiveHost(false);
      setAppearancePreferences(loadAppearancePreferences(key));
    }
  }));

  createEffect(on(retainedAppearance, (next, prior) => {
    if (next.mode !== prior?.mode || next.vscodeThemeJson !== prior?.vscodeThemeJson) setLiveHost(false);
  }, { defer: true }));

  const setMode = (newMode: ThemeMode) => {
    commitAppearancePreferences((current) => ({
      ...current,
      mode: newMode,
    }));
  };

  const resolvedAppearance = createMemo(() =>
    resolveAppearance({
      preferences: profileStore()?.session() ?? retainedAppearance(),
      serverDefaultVSCodeThemeJson: serverDefaultVSCodeThemeJson(),
      fallbackMode: props.defaultMode,
    }, liveHost())
  );

  // Resolved mode is derived from local appearance preferences first, then
  // server-provided defaults, then the provider fallback mode.
  const mode = createMemo<ThemeMode>(
    () => resolvedAppearance().mode,
  );
  const resolvedMode = createMemo<ThemeMode>(() => mode());

  const resolvedVSCodeTheme = createMemo(() => {
    const { theme, status, presetColors } = resolvedAppearance();
    const baseTheme = theme ?? getDefaultVSCodeTheme(resolvedMode());
    // Keep host colors out of the retained preset and below explicit customizations.
    const preset = presetColors && (status.usesLocalThemeOverride || status.usesLocalModeOverride)
      ? presetForTheme(baseTheme)
      : undefined;
    const palette = preset && preset !== "custom" ? presetColors?.[preset] : undefined;
    return {
      theme: baseTheme,
      type: baseTheme.type,
      colors: palette ? { ...baseTheme.colors, ...palette } : baseTheme.colors,
    };
  });

  const resolvedColors = createMemo(() =>
    resolveColorRegistry(
      VSCODE_COLOR_REGISTRY,
      resolvedVSCodeTheme(),
      colorCustomizations(),
    )
  );
  const themeVariables = createMemo(() =>
    resolveThemeVariablesFromResolved(
      resolvedVSCodeTheme(),
      resolvedColors(),
      colorCustomizations(),
    )
  );

  // ==========================================================================
  // Effect 1: Apply VS Code theme colors (primary source of truth for colors)
  // Dependencies: resolvedVSCodeTheme()
  // ==========================================================================
  createEffect(() => {
    if (typeof document === "undefined") return;
    const root = document.documentElement;

    // Clean up previous VS Code theme variables
    clearThemeColors(root);

    for (const [key, value] of Object.entries(themeVariables())) {
      root.style.setProperty(key, value);
    }
    onCleanup(() => clearThemeColors(root));
  });

  // ==========================================================================
  // Effect 4: Apply data attributes and classes (theme mode indicators)
  // Dependencies: resolvedMode(), resolvedVSCodeTheme().type
  // ==========================================================================
  createEffect(() => {
    if (typeof document === "undefined") return;
    const root = document.documentElement;
    const currentMode = resolvedMode();
    const themeType = resolvedVSCodeTheme().type;

    // Set data attributes for CSS selectors (useful for legacy styles and High Contrast detection)
    root.dataset.theme = currentMode;
    root.dataset.rvisTheme = currentMode;

    // Set VS Code theme kind attribute for High Contrast CSS selectors
    // Maps internal theme types to VS Code theme kind strings
    const themeKindMap: Record<string, string> = {
      dark: "vscode-dark",
      light: "vscode-light",
      hc: "vscode-high-contrast",
      hcLight: "vscode-high-contrast-light",
    };
    const themeKind = themeKindMap[themeType] || themeKindMap[currentMode];
    root.setAttribute("data-vscode-theme-kind", themeKind);

    const classes = [
      "vs",
      "vs-dark",
      "hc-black",
      "hc-light",
      "light",
      "contrast",
      "dark",
    ];
    const kindClass = {
      dark: "vs-dark",
      light: "vs",
      hc: "hc-black",
      hcLight: "hc-light",
    }[themeType];
    const targets = [root, document.body].filter((
      element,
    ): element is HTMLElement => element !== null);
    for (const element of targets) {
      element.classList.remove(...classes);
      element.classList.add(kindClass);
      element.classList.toggle(
        "light",
        themeType === "light" || themeType === "hcLight",
      );
      element.classList.toggle(
        "contrast",
        themeType === "hc" || themeType === "hcLight",
      );
      element.classList.toggle("dark", currentMode === "dark");
      element.setAttribute("data-vscode-theme-kind", themeKind);
    }
    onCleanup(() => {
      for (const element of targets) {
        element.classList.remove(...classes);
        element.removeAttribute("data-vscode-theme-kind");
      }
    });

    // Set color-scheme for native form elements (date picker, color picker popups)
    root.style.colorScheme = currentMode;
  });

  const notify = props.onThemeChange;
  if (notify) createEffect(on(themeVariables, () => notify(mode(), resolvedVSCodeTheme().theme.name)));

  // Cleanup on unmount
  onCleanup(() => {
    if (typeof document === "undefined") return;
    const root = document.documentElement;
    clearThemeColors(root);

    // Remove data attributes
    delete root.dataset.theme;
    delete root.dataset.rvisTheme;
    root.removeAttribute("data-vscode-theme-kind");
    root.classList.remove("dark");
    root.style.colorScheme = "";
  });

  // VS Code theme methods
  const setServerDefaultVSCodeTheme = (json: string | null): void => {
    batch(() => {
      setLiveHost(false);
      setServerDefaultVSCodeThemeJson(json);
    });
  };

  const setServerLiveTheme = (json: string | null): void => {
    // A live host temporarily controls rendering, not the user's saved selection.
    batch(() => {
      setLiveHost(true);
      setServerDefaultVSCodeThemeJson(json);
    });
  };

  const loadVSCodeTheme = (json: string): boolean => {
    try {
      parseThemeJson(json);
      commitAppearancePreferences((current) => ({
        ...current,
        // Follow the imported theme's own type unless the user explicitly
        // chooses a mode later.
        mode: null,
        vscodeThemeJson: json,
      }));
      return true;
    } catch (e) {
      console.error("Failed to load VS Code theme:", e);
      return false;
    }
  };

  const setVSCodeTheme = (
    colors: VSCodeThemeColors,
    type: VSCodeTheme["type"] = appearanceSettings.theme.default,
    name = "Custom VS Code Theme",
  ): void => {
    // Clone colors to avoid SolidJS store proxy issues (causes stack overflow when spreading)
    const plainColors = structuredClone(colors) as VSCodeThemeColors;
    const theme: VSCodeTheme = {
      name,
      type,
      colors: plainColors,
    };
    commitAppearancePreferences((current) => ({
      ...current,
      mode: null,
      vscodeThemeJson: JSON.stringify(theme),
    }));
  };

  const clearVSCodeTheme = (): void => {
    commitAppearancePreferences((current) => ({
      ...current,
      vscodeThemeJson: null,
    }));
  };

  const resetAppearanceOverrides = (): void => {
    commitAppearancePreferences({
      mode: null,
      vscodeThemeJson: null,
    });
  };


  // Context value
  const contextValue: ThemeContextValue = {
    colorCustomizations,
    setColorCustomizations: (customizations) =>
      setColorCustomizations({ ...customizations }),
    resolveThemeColor: (id) => {
      const color = resolvedColors()[id];
      return color ? formatCssColor(color) : undefined;
    },
    mode,
    resolvedMode,
    appearanceStatus: () => resolvedAppearance().status,
    appearanceStorageScope,
    setAppearanceProfile,
    bindProfileAppearance(store) {
      setProfileStore(store);
      return () => setProfileStore(undefined);
    },
    retainedAppearance,
    readProfileAppearance: (name) => profileStore()?.read(name) ?? loadAppearancePreferences(keyForProfile(name)),
    writeProfileAppearance,
    appearanceSaved,
    themeName: () => resolvedVSCodeTheme().theme.name,
    defaultTheme: () => {
      const { theme, mode } = resolveAppearance({
        preferences: createInitialAppearancePreferences(),
        serverDefaultVSCodeThemeJson: serverDefaultVSCodeThemeJson(),
        fallbackMode: props.defaultMode,
      });
      return { name: (theme ?? getDefaultVSCodeTheme(mode)).name, mode };
    },
    themePreset: () => {
      const { theme } = resolvedVSCodeTheme();
      // Inline host colors modify its declared builtin, not the user's saved preset.
      if (resolvedAppearance().status.source === "server-default" && theme.preset) {
        const id = appearanceSettings.theme.presets.find((id) => id === theme.preset);
        if (id) return id;
      }
      return presetForTheme(theme);
    },
    setThemePreset: (id) => commitAppearancePreferences(appearanceForPreset(id)),
    setMode,
    setAppearanceStorageScope,
    setServerDefaultVSCodeTheme,
    setServerLiveTheme,
    loadVSCodeTheme,
    setVSCodeTheme,
    clearVSCodeTheme,
    resetAppearanceOverrides,
    hasVSCodeTheme: (): boolean => {
        return resolvedAppearance().theme !== undefined;
    },
  };

  return (
    <ThemeContext.Provider value={contextValue}>
      {props.children}
    </ThemeContext.Provider>
  );
};

// =============================================================================
// Default Export
// =============================================================================

export default ThemeProvider;
