import type { ColorCustomizations } from "./colorResolver.ts";

/**
 * Theme Type Definitions
 *
 * TypeScript interfaces for the viser style management system.
 * Follows VSCode-inspired token architecture with semantic naming.
 */

// =============================================================================
// Semantic Tokens (UI)
// =============================================================================

export interface ColorTokens {
  surface: {
    primary: string; // Main background
    secondary: string; // Cards, panels
    tertiary: string; // Nested containers
    inverse: string; // Inverted sections
  };
  text: {
    primary: string; // Main text
    secondary: string; // Dimmed/muted text
    inverse: string; // On dark backgrounds
    disabled: string; // Disabled state
    link: string; // Links
  };
  border: {
    default: string;
    strong: string;
    focus: string;
  };
  interactive: {
    default: string; // Buttons, clickable
    hover: string;
    active: string;
    disabled: string;
  };
  status: {
    success: string;
    warning: string;
    error: string;
    info: string;
  };
  brand: {
    primary: string;
    primaryHover: string;
    primaryActive: string;
    secondary: string; // Light variant
  };
}

export interface SpacingTokens {
  xxs: string; // 2px
  xs: string; // 4px
  sm: string; // 8px
  md: string; // 16px
  lg: string; // 24px
  xl: string; // 32px
  xxl: string; // 48px
}

export interface TypographyTokens {
  fontFamily: {
    sans: string;
    mono: string;
  };
  fontSize: {
    xs: string; // 0.75rem
    sm: string; // 0.875rem
    md: string; // 1rem
    lg: string; // 1.125rem
    xl: string; // 1.25rem
    xxl: string; // 1.5rem
  };
  fontWeight: {
    normal: string; // 400
    medium: string; // 500
    semibold: string; // 600
    bold: string; // 700
  };
  lineHeight: {
    tight: string; // 1.25
    normal: string; // 1.5
    relaxed: string; // 1.75
  };
}

export interface RadiusTokens {
  none: string; // 0
  xs: string; // 2px
  sm: string; // 4px
  md: string; // 8px
  lg: string; // 16px
  xl: string; // 24px
  full: string; // 9999px
}

export interface ShadowTokens {
  none: string;
  sm: string;
  md: string;
  lg: string;
  xl: string;
}

export interface MotionTokens {
  fast: string; // 100ms
  normal: string; // 200ms
  slow: string; // 300ms
}

export interface ZIndexTokens {
  base: string;
  sticky: string;
  dropdown: string;
  modal: string;
  popover: string;
  notification: string;
  tooltip: string;
  overlay: string;
}

export interface ComponentTokens {
  activityBar: {
    width: string;
    itemSize: string;
    iconSize: string;
    indicatorWidth: string;
  };
  input: {
    height: string;
    fontSize: string;
    padding: string;
  };
  button: {
    height: string;
    fontSize: string;
    padding: string;
  };
  slider: {
    trackHeight: string;
    thumbSize: string;
  };
  checkbox: {
    size: string;
  };
  icon: {
    xs: string;
    sm: string;
    md: string;
    lg: string;
    xl: string;
  };
}

export interface SemanticTokens {
  color: ColorTokens;
  spacing: SpacingTokens;
  typography: TypographyTokens;
  radius: RadiusTokens;
  shadow: ShadowTokens;
  motion: MotionTokens;
  zIndex: ZIndexTokens;
  component: ComponentTokens;
}

// =============================================================================
// Visualization Tokens (3D)
// =============================================================================

export interface VisualizationTokens {
  mesh: {
    default: string;
    selected: string;
    hovered: string;
    wireframe: string;
  };
  point: {
    default: string;
    selected: string;
    trajectory: string;
  };
  axis: {
    x: string; // Red convention
    y: string; // Green convention
    z: string; // Blue convention
  };
  grid: {
    major: string;
    minor: string;
    background: string;
  };
  light: {
    main: string;
    ambient: string;
  };
  label: {
    text: string;
    background: string;
  };
}

// =============================================================================
// Theme Mode
// =============================================================================

export type ThemeMode = "light" | "dark";

export interface ThemeAppearanceStatus {
  source: "fallback" | "server-default" | "user-preference";
  hasServerDefaultVSCodeTheme: boolean;
  hasUserVSCodeTheme: boolean;
  hasExplicitModePreference: boolean;
  usesLocalThemeOverride: boolean;
  usesLocalModeOverride: boolean;
}

// =============================================================================
// Deep Partial Utility
// =============================================================================

/**
 * Recursively makes all properties optional.
 * Properly handles primitives, arrays, functions, and nested objects.
 */
export type DeepPartial<T> = T extends ((...args: unknown[]) => unknown) ? T // Functions are not made partial
  : T extends Array<infer U> ? Array<DeepPartial<U>> // Arrays preserve structure, elements made partial
  : T extends object ? { [P in keyof T]?: DeepPartial<T[P]> }
  : T; // Primitives stay as-is

// =============================================================================
// Combined Theme
// =============================================================================

export interface Theme {
  semantic: SemanticTokens;
  viz: VisualizationTokens;
}

// =============================================================================
// VS Code Theme Types
// =============================================================================

export interface VSCodeThemeColors {
  [key: string]: string | undefined;
}

export interface VSCodeThemeConfig {
  name: string;
  type: "dark" | "light" | "hc" | "hcLight";
  colors: VSCodeThemeColors;
}

// Alias for compatibility
export type VSCodeTheme = VSCodeThemeConfig;

// =============================================================================
// Theme Context Value
// =============================================================================

export interface ThemeContextValue {
  colorCustomizations: () => ColorCustomizations;
  setColorCustomizations: (customizations: ColorCustomizations) => void;
  /** The resolved color, or undefined when VS Code leaves it unset. */
  resolveThemeColor: (id: string) => string | undefined;
  mode: () => ThemeMode;
  resolvedMode: () => "light" | "dark";
  appearanceStatus: () => ThemeAppearanceStatus;
  setMode: (mode: ThemeMode) => void;
  setAppearanceStorageScope: (scope: string | null | undefined) => void;
  setVizTokens: (tokens: DeepPartial<VisualizationTokens>) => void;
  /**
   * Apply the current backend-provided default VS Code theme JSON.
   *
   * Frontend-owned appearance overrides remain authoritative when present.
   */
  setServerDefaultVSCodeTheme: (json: string | null) => void;
  /** Load a VS Code theme from JSON string */
  loadVSCodeTheme: (json: string) => boolean;
  /** Load a VS Code theme from colors object */
  setVSCodeTheme: (
    colors: VSCodeThemeColors,
    type?: "dark" | "light" | "hc" | "hcLight",
  ) => void;
  /** Clear the VS Code theme and revert to default */
  clearVSCodeTheme: () => void;
  /** Clear local appearance overrides and follow the active server/default */
  resetAppearanceOverrides: () => void;
  /** Whether a VS Code theme is currently active */
  hasVSCodeTheme: () => boolean;
}
