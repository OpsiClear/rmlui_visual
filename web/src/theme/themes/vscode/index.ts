/**
 * VS Code Theme Presets
 *
 * Pre-bundled VS Code themes that can be applied without fetching external files.
 * These themes use the official VS Code color keys and can be applied directly.
 */

import type { VSCodeTheme } from "../../VSCodeTheme.ts";

// Import theme JSON files
import darkDefaultColors from "./dark-default.json" with { type: "json" };
import lightDefaultColors from "./light-default.json" with { type: "json" };
import monokaiColors from "./monokai.json" with { type: "json" };
import solarizedDarkColors from "./solarized-dark.json" with { type: "json" };
import solarizedLightColors from "./solarized-light.json" with { type: "json" };
import highContrastDarkColors from "./high-contrast-dark.json" with {
  type: "json",
};
import draculaColors from "./dracula.json" with { type: "json" };
import oneDarkProColors from "./one-dark-pro.json" with { type: "json" };
import githubDarkColors from "./github-dark.json" with { type: "json" };
import nordColors from "./nord.json" with { type: "json" };
import catppuccinMochaColors from "./catppuccin-mocha.json" with {
  type: "json",
};
import gruvboxDarkColors from "./gruvbox-dark.json" with { type: "json" };

// Deep clone to ensure plain objects (avoid proxy issues with SolidJS)
function cloneTheme(theme: unknown): VSCodeTheme {
  return structuredClone(theme) as VSCodeTheme;
}

/**
 * VS Code Dark (Visual Studio) theme
 */
export const vscodeDark: VSCodeTheme = cloneTheme(darkDefaultColors);

/**
 * VS Code Light (Visual Studio) theme
 */
export const vscodeLight: VSCodeTheme = cloneTheme(lightDefaultColors);

/**
 * Monokai theme
 */
export const monokai: VSCodeTheme = cloneTheme(monokaiColors);

/**
 * Solarized Dark theme
 */
export const solarizedDark: VSCodeTheme = cloneTheme(solarizedDarkColors);

/**
 * Solarized Light theme
 */
export const solarizedLight: VSCodeTheme = cloneTheme(solarizedLightColors);

/**
 * High Contrast Dark theme
 */
export const highContrastDark: VSCodeTheme = cloneTheme(highContrastDarkColors);

/**
 * Dracula theme
 */
export const dracula: VSCodeTheme = cloneTheme(draculaColors);

/**
 * One Dark Pro theme
 */
export const oneDarkPro: VSCodeTheme = cloneTheme(oneDarkProColors);

/**
 * GitHub Dark theme
 */
export const githubDark: VSCodeTheme = cloneTheme(githubDarkColors);

/**
 * Nord theme
 */
export const nord: VSCodeTheme = cloneTheme(nordColors);

/**
 * Catppuccin Mocha theme
 */
export const catppuccinMocha: VSCodeTheme = cloneTheme(catppuccinMochaColors);

/**
 * Gruvbox Dark theme
 */
export const gruvboxDark: VSCodeTheme = cloneTheme(gruvboxDarkColors);

/**
 * Map of all available VS Code theme presets
 */
export const vscodeThemePresets = {
  "dark": vscodeDark,
  "light": vscodeLight,
  "monokai": monokai,
  "solarized-dark": solarizedDark,
  "solarized-light": solarizedLight,
  "high-contrast-dark": highContrastDark,
  "dracula": dracula,
  "one-dark-pro": oneDarkPro,
  "github-dark": githubDark,
  "nord": nord,
  "catppuccin-mocha": catppuccinMocha,
  "gruvbox-dark": gruvboxDark,
} as const;

export type VSCodeThemePresetName = keyof typeof vscodeThemePresets;

/**
 * Get a VS Code theme preset by name
 */
export function getVSCodeThemePreset(name: VSCodeThemePresetName): VSCodeTheme {
  return vscodeThemePresets[name];
}

/**
 * Get default VS Code theme based on mode
 */
export function getDefaultVSCodeTheme(mode: "dark" | "light"): VSCodeTheme {
  return mode === "dark" ? vscodeDark : vscodeLight;
}
