/**
 * VS Code Theme Loader and Applier
 *
 * This module handles loading and applying VS Code color themes.
 * It provides utilities to:
 * 1. Parse VS Code theme JSON files (including JSONC format)
 * 2. Apply theme colors as CSS custom properties
 * 3. Handle theme inheritance via the "include" directive
 * 4. Provide default colors matching VS Code's defaults
 */

import type { VSCodeTheme, VSCodeThemeColors } from "./types.ts";
import {
  type ColorCustomizations,
  formatCssColor,
  resolveColorRegistry,
  resolveThemeVariables,
} from "./colorResolver.ts";
import { VSCODE_COLOR_REGISTRY } from "./generated/vscodeColorRegistry.generated.ts";
import { VSCODE_BUILTIN_THEMES } from "./generated/vscodeBuiltinThemes.generated.ts";

// Re-export types for consumers that import from this module
export type { VSCodeTheme, VSCodeThemeColors } from "./types.ts";

// =============================================================================
// Color Key to CSS Variable Conversion
// =============================================================================

/**
 * Convert a VS Code color key to a CSS variable name.
 * E.g., "menu.background" becomes "--vscode-menu-background"
 */
export function colorKeyToCssVar(key: string): string {
  return `--vscode-${key.replace(/\./g, "-")}`;
}

// =============================================================================
// VS Code Default Colors
// =============================================================================

/** Registry defaults for an otherwise empty theme. */
export function getVSCodeDefaultColors(
  type: "dark" | "light" | "hc" | "hcLight",
): VSCodeThemeColors {
  return mergeWithDefaults({}, type);
}

/** Resolve theme overrides and all dependent registry defaults together. */
export function mergeWithDefaults(
  colors: VSCodeThemeColors,
  type: "dark" | "light" | "hc" | "hcLight",
  customizations: ColorCustomizations = {},
): VSCodeThemeColors {
  return Object.fromEntries(
    Object.entries(resolveColorRegistry(
      VSCODE_COLOR_REGISTRY,
      { type, colors },
      customizations,
    )).map(([id, color]) => [id, formatCssColor(color)]),
  );
}

// =============================================================================
// Theme Application
// =============================================================================

/**
 * Apply a VS Code theme's colors as CSS variables to the target element.
 */
export function applyThemeColors(
  colors: VSCodeThemeColors,
  target: HTMLElement = document.documentElement,
): void {
  for (const [key, value] of Object.entries(colors)) {
    if (value !== undefined && value !== null) {
      const cssVar = colorKeyToCssVar(key);
      target.style.setProperty(cssVar, value);
    }
  }
}

/**
 * Apply a complete resolved theme, including window controls and HC variables.
 */
export function applyTheme(
  theme: VSCodeTheme,
  target: HTMLElement = document.documentElement,
): void {
  clearThemeColors(target);
  for (const [key, value] of Object.entries(resolveThemeVariables(theme))) {
    target.style.setProperty(key, value);
  }
}

/**
 * Remove all VS Code theme CSS variables from the target element.
 */
export function clearThemeColors(
  target: HTMLElement = document.documentElement,
): void {
  const style = target.style;
  const toRemove: string[] = [];

  for (let i = 0; i < style.length; i++) {
    const prop = style[i];
    if (
      prop.startsWith("--vscode-") ||
      prop.startsWith("--workbench-contrast-") ||
      prop === "--window-control-hover" || prop === "--window-close-hover"
    ) {
      toRemove.push(prop);
    }
  }

  toRemove.forEach((prop) => style.removeProperty(prop));
}

// =============================================================================
// Theme JSON Parsing
// =============================================================================

/**
 * Parse VS Code theme JSON (supports JSONC format with comments).
 */
export function parseThemeJson(json: string): VSCodeTheme {
  // Remove single-line comments
  const withoutSingleLineComments = json.replace(/\/\/.*$/gm, "");
  // Remove multi-line comments
  const withoutComments = withoutSingleLineComments.replace(
    /\/\*[\s\S]*?\*\//g,
    "",
  );
  // Remove trailing commas
  const withoutTrailingCommas = withoutComments.replace(/,(\s*[}\]])/g, "$1");

  const parsed = JSON.parse(withoutTrailingCommas);

  return {
    name: parsed.name || "Imported Theme",
    type: parsed.type || "dark",
    colors: parsed.colors || {},
  };
}

// =============================================================================
// Theme Fetching
// =============================================================================

/**
 * Fetch and parse a VS Code theme from a URL.
 */
export async function fetchVSCodeTheme(url: string): Promise<VSCodeTheme> {
  const response = await fetch(url);
  if (!response.ok) {
    throw new Error(
      `Failed to fetch theme: ${response.status} ${response.statusText}`,
    );
  }
  const text = await response.text();
  return parseThemeJson(text);
}

/**
 * Fetch a VS Code theme with support for the "include" directive.
 */
export async function fetchVSCodeThemeWithIncludes(
  url: string,
): Promise<VSCodeTheme> {
  const theme = await fetchVSCodeTheme(url);

  // Check for include directive
  const baseUrl = url.substring(0, url.lastIndexOf("/") + 1);
  const rawTheme = JSON.parse(
    JSON.stringify(theme),
  ) as VSCodeTheme & { include?: string };

  if (rawTheme.include) {
    const includeUrl = rawTheme.include.startsWith("http")
      ? rawTheme.include
      : baseUrl + rawTheme.include;

    try {
      const parentTheme = await fetchVSCodeThemeWithIncludes(includeUrl);
      // Merge: parent colors as base, current colors override
      theme.colors = { ...parentTheme.colors, ...theme.colors };
    } catch (e) {
      console.warn("Failed to load included theme:", e);
    }
  }

  return theme;
}

/**
 * Load a VS Code theme from a File object.
 */
export async function loadVSCodeThemeFromFile(
  file: File,
): Promise<VSCodeTheme> {
  const text = await file.text();
  return parseThemeJson(text);
}

// =============================================================================
// Default Theme Getter
// =============================================================================

/**
 * Get a default VS Code theme for the given mode.
 */
export function getDefaultVSCodeTheme(mode: "light" | "dark"): VSCodeTheme {
  const theme =
    VSCODE_BUILTIN_THEMES[mode === "dark" ? "dark2026" : "light2026"];
  return { name: theme.label, type: theme.type, colors: { ...theme.colors } };
}
