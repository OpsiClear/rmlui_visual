import type { AppearancePreferences } from "./appearancePreferences.ts";
import type { ColorCustomizations } from "./colorResolver.ts";
import type { appearanceSettings } from "./generated/appearanceContract.ts";

/**
 * Theme Type Definitions
 *
 * TypeScript interfaces for the runtime VS Code theme and appearance system.
 */

export type ThemeMode = typeof appearanceSettings.theme.choices[number];
export type ThemePreset = typeof appearanceSettings.theme.presets[number];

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

export type ThemePresetColors = Record<string, Record<string, string>>;

export interface VSCodeThemeConfig {
  name: string;
  /** Distinguishes presets with the same workbench colors but different syntax themes. */
  preset?: string;
  type: "dark" | "light" | "hc" | "hcLight";
  colors: VSCodeThemeColors;
}

export type VSCodeTheme = VSCodeThemeConfig;

export interface ProfileAppearanceStore {
  read(name: string | undefined): AppearancePreferences | undefined;
  write(name: string | undefined, value: AppearancePreferences): void;
  /** A theme held above the profile's own, which stays as it is. */
  session(): AppearancePreferences | undefined;
}

export interface ThemeContextValue {
  colorCustomizations: () => ColorCustomizations;
  setColorCustomizations: (customizations: ColorCustomizations) => void;
  /** The resolved color, or undefined when VS Code leaves it unset. */
  resolveThemeColor: (id: string) => string | undefined;
  mode: () => ThemeMode;
  resolvedMode: () => ThemeMode;
  appearanceStatus: () => ThemeAppearanceStatus;
  appearanceStorageScope: () => string | null | undefined;
  setAppearanceProfile: (name: string | undefined) => void;
  bindProfileAppearance: (store: ProfileAppearanceStore) => () => void;
  retainedAppearance: () => Readonly<AppearancePreferences>;
  readProfileAppearance: (name: string | undefined) => Readonly<AppearancePreferences>;
  writeProfileAppearance: (name: string | undefined, value: AppearancePreferences) => void;
  appearanceSaved: () => boolean;
  themeName: () => string;
  /** The theme in effect when the user has not chosen one. */
  defaultTheme: () => { name: string; mode: ThemeMode };
  themePreset: () => ThemePreset | "custom";
  setThemePreset: (preset: ThemePreset) => void;
  setMode: (mode: ThemeMode) => void;
  setAppearanceStorageScope: (scope: string | null | undefined) => void;
  /**
   * Apply the current backend-provided default VS Code theme JSON.
   *
   * Frontend-owned appearance overrides remain authoritative when present.
   */
  setServerDefaultVSCodeTheme: (json: string | null) => void;
  /** Apply a live theme change pushed by the connected host. */
  setServerLiveTheme: (json: string | null) => void;
  /** Load a VS Code theme from JSON string */
  loadVSCodeTheme: (json: string) => boolean;
  /** Load a VS Code theme from colors object */
  setVSCodeTheme: (
    colors: VSCodeThemeColors,
    type?: "dark" | "light" | "hc" | "hcLight",
    name?: string,
  ) => void;
  /** Clear the VS Code theme and revert to default */
  clearVSCodeTheme: () => void;
  /** Clear local appearance overrides and follow the active server/default */
  resetAppearanceOverrides: () => void;
  /** Whether a VS Code theme is currently active */
  hasVSCodeTheme: () => boolean;
}
