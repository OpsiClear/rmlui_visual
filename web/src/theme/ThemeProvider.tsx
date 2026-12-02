/**
 * Theme Provider Component
 *
 * SolidJS context provider for runtime theme management.
 * Uses native VS Code themes for colors, with fixed layout/component tokens.
 */

import {
  createContext,
  createEffect,
  createMemo,
  createSignal,
  on,
  onCleanup,
  onMount,
  type ParentComponent,
  useContext,
} from "solid-js";
import { assignInlineVars } from "@vanilla-extract/dynamic";
import { vizContract } from "./contract.css.ts";
import { darkVizTheme, lightVizTheme } from "./themes/visualization.ts";
import { deepMerge } from "./utils/deepMerge.ts";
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
  resolveThemeVariables,
} from "./colorResolver.ts";
import { VSCODE_COLOR_REGISTRY } from "./generated/vscodeColorRegistry.generated.ts";
import { getDefaultVSCodeTheme } from "./themes/vscode/index.ts";
import { componentTokens } from "./tokens/componentTokens.ts";
import { layoutTokens } from "./tokens/layoutTokens.ts";
import type {
  DeepPartial,
  ThemeAppearanceStatus,
  ThemeContextValue,
  ThemeMode,
  VisualizationTokens,
} from "./types.ts";
import {
  createAppearancePreferencesStorageKey,
  createInitialAppearancePreferences,
  getAppearanceStatus,
  readStoredAppearancePreferences,
  resolveAppearanceState,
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
// Built-in Themes
// =============================================================================

const vizThemes: Record<"light" | "dark", VisualizationTokens> = {
  light: lightVizTheme,
  dark: darkVizTheme,
};

type TokenTree = {
  readonly [key: string]: string | TokenTree | undefined;
};

function isTokenTree(
  value: TokenTree[string],
): value is TokenTree {
  return typeof value === "object" && value !== null;
}

// =============================================================================
// Theme Provider Component
// =============================================================================

export interface ThemeProviderProps {
  /** Initial theme mode (default: "dark") */
  defaultMode?: ThemeMode;
  /** Initial custom visualization token overrides */
  initialVizTokens?: DeepPartial<VisualizationTokens>;
  /** Initial backend-provided default VS Code theme JSON (optional) */
  initialVSCodeTheme?: string;
  persistAppearance?: boolean;
  /** Initial VS Code color customization overrides. */
  colorCustomizations?: ColorCustomizations;
  /** Optional scope used to isolate persisted appearance preferences. */
  appearanceStorageScope?: string;
}

export const ThemeProvider: ParentComponent<ThemeProviderProps> = (props) => {
  const [colorCustomizations, setColorCustomizations] = createSignal<
    ColorCustomizations
  >(props.colorCustomizations ?? {});
  const [appearanceStorageScope, setAppearanceStorageScope] = createSignal<
    string | null | undefined
  >(props.appearanceStorageScope);
  const appearanceStorageKey = () =>
    createAppearancePreferencesStorageKey(appearanceStorageScope());
  const loadAppearancePreferences = (key: string) => {
    if (props.persistAppearance === false) {
      return createInitialAppearancePreferences();
    }
    try {
      const next = readStoredAppearancePreferences(
        globalThis.localStorage,
        key,
      );

      if (
        key !== createAppearancePreferencesStorageKey(undefined) &&
        globalThis.localStorage?.getItem(key) === null &&
        globalThis.localStorage?.getItem(
            createAppearancePreferencesStorageKey(undefined),
          ) !== null
      ) {
        globalThis.localStorage?.setItem(
          key,
          serializeAppearancePreferences(next),
        );
      }

      return next;
    } catch {
      return createInitialAppearancePreferences();
    }
  };
  const [appearancePreferences, setAppearancePreferences] = createSignal(
    loadAppearancePreferences(appearanceStorageKey()),
  );
  const [serverDefaultVSCodeThemeJson, setServerDefaultVSCodeThemeJson] =
    createSignal<string | null>(props.initialVSCodeTheme ?? null);
  const [vizTokens, setVizTokens] = createSignal<
    DeepPartial<VisualizationTokens>
  >(
    props.initialVizTokens ?? {},
  );

  const commitAppearancePreferences = (
    nextPreferences:
      | ReturnType<typeof createInitialAppearancePreferences>
      | ((
        current: ReturnType<typeof createInitialAppearancePreferences>,
      ) => ReturnType<typeof createInitialAppearancePreferences>),
  ) => {
    setAppearancePreferences((current) => {
      const next = typeof nextPreferences === "function"
        ? nextPreferences(current)
        : nextPreferences;
      const storageKey = appearanceStorageKey();

      if (props.persistAppearance === false) return next;
      queueMicrotask(() => {
        try {
          globalThis.localStorage?.setItem(
            storageKey,
            serializeAppearancePreferences(next),
          );
        } catch {
          // Ignore localStorage failures.
        }
      });

      return next;
    });
  };

  createEffect(() => {
    setAppearanceStorageScope(props.appearanceStorageScope);
  });

  createEffect(
    on(appearanceStorageKey, (key, previousKey) => {
      if (previousKey !== undefined && previousKey !== key) {
        setServerDefaultVSCodeThemeJson(props.initialVSCodeTheme ?? null);
      }
      setAppearancePreferences(loadAppearancePreferences(key));
    }),
  );

  const setMode = (newMode: ThemeMode) => {
    commitAppearancePreferences((current) => ({
      ...current,
      mode: newMode,
    }));
  };

  const resolvedAppearance = createMemo(() =>
    resolveAppearanceState({
      preferences: appearancePreferences(),
      serverDefaultVSCodeThemeJson: serverDefaultVSCodeThemeJson(),
      fallbackMode: props.defaultMode ?? "dark",
    })
  );
  const appearanceStatus = createMemo<ThemeAppearanceStatus>(() =>
    getAppearanceStatus({
      preferences: appearancePreferences(),
      serverDefaultVSCodeThemeJson: serverDefaultVSCodeThemeJson(),
      fallbackMode: props.defaultMode ?? "dark",
    })
  );

  // Resolved mode is derived from local appearance preferences first, then
  // server-provided defaults, then the provider fallback mode.
  const mode = createMemo<ThemeMode>(
    () => resolvedAppearance().mode,
  );
  const resolvedMode = createMemo<"light" | "dark">(() => mode());

  // Compute merged visualization theme using proper deep merge (memoized)
  const mergedVizTheme = createMemo((): VisualizationTokens => {
    const baseTheme = vizThemes[resolvedMode()];
    const custom = vizTokens();
    if (!custom || Object.keys(custom).length === 0) {
      return baseTheme;
    }
    return deepMerge<VisualizationTokens>(baseTheme, custom);
  });

  // Track previous CSS variable keys for cleanup
  let previousVizVarKeys: string[] = [];

  // Helper to apply nested token object as CSS variables
  const applyTokenVars = (
    obj: TokenTree,
    prefix: string,
    root: HTMLElement,
  ) => {
    for (const [key, value] of Object.entries(obj)) {
      if (isTokenTree(value)) {
        applyTokenVars(value, `${prefix}-${key}`, root);
      } else if (typeof value === "string") {
        root.style.setProperty(`${prefix}-${key}`, value);
      }
    }
  };

  let lastInvalidThemeJson: string | null = null;

  const resolvedUserOrServerTheme = createMemo<VSCodeTheme | null>(() => {
    const vscodeThemeJson = resolvedAppearance().effectiveVSCodeThemeJson;
    if (vscodeThemeJson === null) {
      lastInvalidThemeJson = null;
      return null;
    }

    try {
      const parsedTheme = parseThemeJson(vscodeThemeJson);
      lastInvalidThemeJson = null;
      return parsedTheme;
    } catch (error) {
      if (vscodeThemeJson !== lastInvalidThemeJson) {
        lastInvalidThemeJson = vscodeThemeJson;
        console.error("Failed to load VS Code theme:", error);
      }
      return null;
    }
  });

  // Memoize the resolved VS Code theme and its colors
  // This prevents recalculating on every effect run
  const resolvedVSCodeTheme = createMemo(() => {
    const currentMode = resolvedMode();
    const theme = resolvedUserOrServerTheme();
    const baseTheme = theme ?? getDefaultVSCodeTheme(currentMode);
    const themeType = baseTheme.type ||
      (currentMode === "dark" ? "dark" : "light");
    return {
      theme: baseTheme,
      type: themeType,
      colors: baseTheme.colors,
    };
  });

  const resolvedColors = createMemo(() =>
    resolveColorRegistry(
      VSCODE_COLOR_REGISTRY,
      {
        type: resolvedVSCodeTheme().type,
        colors: resolvedVSCodeTheme().colors,
      },
      colorCustomizations(),
    )
  );
  const themeVariables = createMemo(() =>
    resolveThemeVariables(
      {
        type: resolvedVSCodeTheme().type,
        colors: resolvedVSCodeTheme().colors,
      },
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
  // Effect 2: Apply visualization theme CSS variables (3D colors)
  // Dependencies: mergedVizTheme()
  // ==========================================================================
  createEffect(() => {
    if (typeof document === "undefined") return;
    const root = document.documentElement;
    const viz = mergedVizTheme();

    // Clean up previous visualization CSS variables
    previousVizVarKeys.forEach((key) => {
      root.style.removeProperty(key);
    });

    // Apply visualization theme CSS variables (mode-dependent for 3D colors)
    const vizVars = assignInlineVars(vizContract, viz) as Record<
      string,
      string
    >;
    previousVizVarKeys = Object.keys(vizVars);
    Object.entries(vizVars).forEach(([key, value]) => {
      root.style.setProperty(key, value);
    });
  });

  // ==========================================================================
  // onMount: Apply static tokens (component and layout tokens)
  // These are static values that only need to be applied once on mount
  // ==========================================================================
  onMount(() => {
    if (typeof document === "undefined") return;
    const root = document.documentElement;

    // Apply static component tokens (fixed sizing, not mode-dependent)
    applyTokenVars(
      componentTokens,
      "--viser-component",
      root,
    );

    // Apply static layout tokens (fixed spacing/typography, not mode-dependent)
    applyTokenVars(
      layoutTokens.spacing,
      "--viser-spacing",
      root,
    );
    applyTokenVars(
      layoutTokens.typography,
      "--viser-typography",
      root,
    );
    applyTokenVars(
      layoutTokens.radius,
      "--viser-radius",
      root,
    );
    applyTokenVars(
      layoutTokens.shadow,
      "--viser-shadow",
      root,
    );
    applyTokenVars(
      layoutTokens.overlay,
      "--viser-overlay",
      root,
    );
    applyTokenVars(
      layoutTokens.error,
      "--viser-error",
      root,
    );
    applyTokenVars(
      layoutTokens.panel,
      "--viser-panel",
      root,
    );
    applyTokenVars(
      layoutTokens.opacity,
      "--viser-opacity",
      root,
    );
    applyTokenVars(
      layoutTokens.motion,
      "--viser-motion",
      root,
    );
    applyTokenVars(
      layoutTokens.zIndex,
      "--viser-zIndex",
      root,
    );

    // Apply shorthand font size aliases for backwards compatibility
    root.style.setProperty(
      "--font-size-sm",
      layoutTokens.typography.fontSize.sm,
    );
    root.style.setProperty(
      "--font-size-md",
      layoutTokens.typography.fontSize.md,
    );
    root.style.setProperty(
      "--font-size-lg",
      layoutTokens.typography.fontSize.lg,
    );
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
    root.dataset.viserTheme = currentMode;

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

  // Cleanup on unmount
  onCleanup(() => {
    if (typeof document === "undefined") return;
    const root = document.documentElement;

    // Remove all applied CSS variables
    previousVizVarKeys.forEach((key) => {
      root.style.removeProperty(key);
    });
    clearThemeColors(root);

    // Remove data attributes
    delete root.dataset.theme;
    delete root.dataset.viserTheme;
    root.removeAttribute("data-vscode-theme-kind");
    root.classList.remove("dark");
    root.style.colorScheme = "";
  });

  // VS Code theme methods
  const setServerDefaultVSCodeTheme = (json: string | null): void => {
    setServerDefaultVSCodeThemeJson(json);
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
    type: "dark" | "light" | "hc" | "hcLight" = "dark",
  ): void => {
    // Clone colors to avoid SolidJS store proxy issues (causes stack overflow when spreading)
    const plainColors = structuredClone(colors) as VSCodeThemeColors;
    const theme: VSCodeTheme = {
      name: "Custom VS Code Theme",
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

  const hasVSCodeTheme = (): boolean => {
    return resolvedAppearance().effectiveVSCodeThemeJson !== null;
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
    appearanceStatus,
    setMode,
    setAppearanceStorageScope,
    setVizTokens: (tokens) => setVizTokens(tokens),
    setServerDefaultVSCodeTheme,
    loadVSCodeTheme,
    setVSCodeTheme,
    clearVSCodeTheme,
    resetAppearanceOverrides,
    hasVSCodeTheme,
  };

  return (
    <ThemeContext.Provider value={contextValue}>
      {props.children}
    </ThemeContext.Provider>
  );
};

// =============================================================================
// Utility Functions for External Theme Updates
// =============================================================================

/**
 * Apply theme configuration from external source (e.g., WebSocket message).
 * This can be called from outside component context.
 */
export function applyThemeFromMessage(config: {
  mode?: ThemeMode;
  vizTokens?: DeepPartial<VisualizationTokens>;
}): void {
  // This will be connected to the theme store/context
  // For now, apply directly to document
  if (typeof document === "undefined") return;

  if (config.mode) {
    document.documentElement.dataset.theme = config.mode;
  }

  if (config.vizTokens) {
    applyTokensToRoot(config.vizTokens, "--viser-viz");
  }
}

/**
 * Helper to apply nested token object as CSS variables
 */
function applyTokensToRoot(
  tokens: TokenTree,
  prefix: string,
): void {
  function recurse(obj: TokenTree, path: string[]): void {
    for (const key in obj) {
      const value = obj[key];
      if (isTokenTree(value)) {
        recurse(value, [...path, key]);
      } else if (value !== undefined && value !== null) {
        const varName = [prefix, ...path, key].join("-");
        document.documentElement.style.setProperty(varName, String(value));
      }
    }
  }
  recurse(tokens, []);
}

// =============================================================================
// Default Export
// =============================================================================

export default ThemeProvider;
