import type { ColorCustomizations } from "./colorResolver.ts";

/**
 * Theme Type Definitions
 *
 * TypeScript interfaces for the runtime VS Code theme and appearance system.
 */

export type ThemeMode = "light" | "dark";

export interface ThemeAppearanceStatus {
  source: "fallback" | "server-default" | "user-preference";
  hasServerDefaultVSCodeTheme: boolean;
  hasUserVSCodeTheme: boolean;
  hasExplicitModePreference: boolean;
  usesLocalThemeOverride: boolean;
  usesLocalModeOverride: boolean;
}

export interface VSCodeThemeColors {
  [key: string]: string | undefined;
}

export interface VSCodeThemeConfig {
  name: string;
  type: "dark" | "light" | "hc" | "hcLight";
  colors: VSCodeThemeColors;
}

export type VSCodeTheme = VSCodeThemeConfig;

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
