/**
 * VS Code Theme Presets
 *
 * Pre-bundled VS Code themes that can be applied without fetching external files.
 * These themes use the official VS Code color keys and can be applied directly.
 */

import type { VSCodeTheme } from "../../VSCodeTheme.ts";

import {
  type BuiltinColorThemeData,
  VSCODE_BUILTIN_THEMES,
} from "../../generated/vscodeBuiltinThemes.generated.ts";
import obsidianColors from "../native/obsidian.json" with { type: "json" };
import paperColors from "../native/paper.json" with { type: "json" };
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

// Keep the mutable preset colors separate from the source used by UI configs.
const builtins = Object.values(VSCODE_BUILTIN_THEMES);
const builtinPresets = Object.fromEntries<VSCodeTheme>(builtins.map((data) => [
  data.preset,
  { ...data, name: data.label, colors: { ...data.colors } },
])) as Record<BuiltinColorThemeData["preset"], VSCodeTheme>;

export const obsidian: VSCodeTheme = cloneTheme(obsidianColors);
export const paper: VSCodeTheme = cloneTheme(paperColors);

export const nativeThemes: readonly BuiltinColorThemeData[] = [
  {
    id: "obsidian",
    preset: "obsidian" as BuiltinColorThemeData["preset"],
    builtin: "Obsidian" as BuiltinColorThemeData["builtin"],
    label: "Obsidian",
    type: "dark",
    colors: obsidianColors.colors,
  },
  {
    id: "paper",
    preset: "paper" as BuiltinColorThemeData["preset"],
    builtin: "Paper" as BuiltinColorThemeData["builtin"],
    label: "Paper",
    type: "light",
    colors: paperColors.colors,
  },
];

export const {
  "dark-2026": dark2026,
  "light-2026": light2026,
  "high-contrast-light": highContrastLight,
  "high-contrast-dark": highContrastDark,
  monokai,
  "solarized-dark": solarizedDark,
  "solarized-light": solarizedLight,
} = builtinPresets;
export const vscodeDark = obsidian;
export const vscodeLight = paper;

/** Look up a portable preset, VS Code catalog ID or UI config builtin. */
export function findBuiltinColorTheme(id: string): BuiltinColorThemeData | undefined {
  // Default modes use DesignVerify-native Obsidian/Paper; explicit VS Code IDs remain selectable.
  switch (id) {
    case "dark":
    case "obsidian":
    case "Obsidian": return nativeThemes[0];
    case "light":
    case "paper":
    case "Paper": return nativeThemes[1];
    case "monokai-classic": return VSCODE_BUILTIN_THEMES.monokai;
    case "solarized-dark-classic": return VSCODE_BUILTIN_THEMES.solarizedDark;
    case "solarized-light-classic": return VSCODE_BUILTIN_THEMES.solarizedLight;
  }
  return builtins.find((data) => data.preset === id || data.id === id || data.builtin === id);
}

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
  obsidian,
  paper,
  ...builtinPresets,
  dark: vscodeDark,
  light: vscodeLight,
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
