/**
 * Viser Theme System - Public API
 *
 * This module exports all public types, contracts, themes, and utilities
 * for the viser style management system.
 */

// =============================================================================
// Types
// =============================================================================

export type {
  // Token interfaces (from types.ts - semantic/viz)
  ColorTokens,
  DeepPartial,
  MotionTokens,
  RadiusTokens,
  SemanticTokens,
  ShadowTokens,
  SpacingTokens,
  Theme,
  ThemeAppearanceStatus,
  ThemeContextValue,
  // Theme types
  ThemeMode,
  TypographyTokens,
  VisualizationTokens,
  // VS Code theme types
  VSCodeThemeConfig,
  ZIndexTokens,
} from "./types.ts";

// =============================================================================
// Contracts (CSS Variable Structure)
// =============================================================================

export { vizContract, type VizContractType } from "./contract.css.ts";

// =============================================================================
// Theme Definitions
// =============================================================================

export { darkVizTheme, lightVizTheme } from "./themes/visualization.ts";

// =============================================================================
// Static Tokens (not mode-dependent)
// =============================================================================

export {
  type ComponentTokens,
  componentTokens,
} from "./tokens/componentTokens.ts";
export { type LayoutTokens, layoutTokens } from "./tokens/layoutTokens.ts";

// =============================================================================
// Primitives
// =============================================================================

export {
  type ColorScale,
  type ColorShade,
  primitiveColors,
} from "./primitives/colors.ts";

// =============================================================================
// Provider & Hooks
// =============================================================================

export {
  applyThemeFromMessage,
  ThemeProvider,
  type ThemeProviderProps,
  useTheme,
} from "./ThemeProvider.tsx";

export {
  APPEARANCE_PREFERENCES_STORAGE_KEY,
  type AppearancePreferences,
  createAppearancePreferencesStorageKey,
  createInitialAppearancePreferences,
  getAppearanceStatus,
  inferThemeModeFromVSCodeThemeJson,
  isValidVSCodeThemeJson,
  parseAppearancePreferences,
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

// =============================================================================
// Utilities
// =============================================================================

export {
  deepMerge,
  deepMergeAll,
  flattenToCssVars,
} from "./utils/deepMerge.ts";

// =============================================================================
// VS Code Theme Support
// =============================================================================

export {
  // Theme application
  applyTheme,
  applyThemeColors,
  clearThemeColors,
  colorKeyToCssVar,
  fetchVSCodeTheme,
  getVSCodeDefaultColors,
  loadVSCodeThemeFromFile,
  mergeWithDefaults,
  // Theme loading and parsing
  parseThemeJson,
  // Types
  type VSCodeTheme,
  type VSCodeThemeColors,
} from "./VSCodeTheme.ts";

// =============================================================================
// VS Code Theme Presets
// =============================================================================

export {
  dark2026,
  getDefaultVSCodeTheme,
  getVSCodeThemePreset,
  highContrastDark,
  highContrastLight,
  light2026,
  monokai,
  solarizedDark,
  solarizedLight,
  // Built-in VS Code themes
  vscodeDark,
  vscodeLight,
  type VSCodeThemePresetName,
  // Theme preset utilities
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
