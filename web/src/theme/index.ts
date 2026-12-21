/**
 * Theme System - Public API
 */

export type {
  ThemeAppearanceStatus,
  ThemeContextValue,
  ThemeMode,
  ThemePreset,
  VSCodeThemeConfig,
} from "./types.ts";

export {
  ThemeProvider,
  type ThemeProviderProps,
  useTheme,
} from "./ThemeProvider.tsx";

export {
  APPEARANCE_PREFERENCES_STORAGE_KEY,
  appearanceForPreset,
  type AppearancePreferences,
  createAppearancePreferencesStorageKey,
  createInitialAppearancePreferences,
  getAppearanceStatus,
  inferThemeModeFromVSCodeThemeJson,
  isValidVSCodeThemeJson,
  parseAppearancePreferences,
  presetFor,
  readStoredAppearancePreferences,
  resolveAppearanceState,
  type ResolvedAppearanceState,
  sanitizeAppearancePreferences,
  serializeAppearancePreferences,
} from "./appearancePreferences.ts";

export {
  createViewerAppearanceStorageScope,
  type ViewerAppearanceStorageScopeInput,
} from "./appearanceScope.ts";

export {
  applyTheme,
  applyThemeColors,
  clearThemeColors,
  colorKeyToCssVar,
  fetchVSCodeTheme,
  fetchVSCodeThemeWithIncludes,
  getVSCodeDefaultColors,
  loadVSCodeThemeFromFile,
  mergeWithDefaults,
  parseThemeJson,
  type VSCodeTheme,
  type VSCodeThemeColors,
} from "./VSCodeTheme.ts";

export {
  dark2026,
  findBuiltinColorTheme,
  getDefaultVSCodeTheme,
  getVSCodeThemePreset,
  highContrastDark,
  highContrastLight,
  light2026,
  monokai,
  solarizedDark,
  solarizedLight,
  vscodeDark,
  vscodeLight,
  type VSCodeThemePresetName,
  vscodeThemePresets,
} from "./themes/vscode/index.ts";

export {
  type ColorCustomizations,
  formatCssColor,
  parseThemeColor,
  type ResolvableColorTheme,
  resolveColorRegistry,
  resolveThemeVariables,
  type ThemeRgba,
  WEB_COMPAT_COLOR_FALLBACKS,
} from "./colorResolver.ts";
export {
  type ColorRegistryEntry,
  type ColorValueExpr,
  VSCODE_COLOR_IDS,
  VSCODE_COLOR_REGISTRY,
} from "./generated/vscodeColorRegistry.generated.ts";
export {
  type BuiltinColorThemeData,
  VSCODE_BUILTIN_THEMES,
} from "./generated/vscodeBuiltinThemes.generated.ts";
