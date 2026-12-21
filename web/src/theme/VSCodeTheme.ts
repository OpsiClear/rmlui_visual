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

import type { ThemePresetColors, VSCodeTheme, VSCodeThemeColors } from "./types.ts";
import {
  type ColorCustomizations,
  formatCssColor,
  resolveColorRegistry,
  resolveThemeVariables,
} from "./colorResolver.ts";
import { VSCODE_COLOR_REGISTRY } from "./generated/vscodeColorRegistry.generated.ts";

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
  // Removing a declaration renumbers the live CSSOM list.
  for (let i = style.length - 1; i >= 0; i--) {
    const prop = style.item(i);
    if (
      prop.startsWith("--vscode-") ||
      prop.startsWith("--workbench-contrast-") ||
      prop === "--window-control-hover" || prop === "--window-close-hover"
    ) {
      style.removeProperty(prop);
    }
  }
}

// =============================================================================
// Theme JSON Parsing
// =============================================================================

function stripJsonc(text: string): string {
  const output: string[] = [];
  let inString = false;
  let previousToken = "";
  let trailingComma = -1;

  for (let i = 0; i < text.length; i++) {
    const char = text[i];
    if (inString) {
      output.push(char);
      if (char === "\\" && i + 1 < text.length) {
        output.push(text[++i]);
      } else if (char === '"') {
        inString = false;
      }
      continue;
    }

    if (char === "/" && text[i + 1] === "/") {
      i++;
      while (i + 1 < text.length && !/[\r\n]/.test(text[i + 1])) i++;
      continue;
    }

    if (char === "/" && text[i + 1] === "*") {
      const end = text.indexOf("*/", i + 2);
      if (end === -1) throw new SyntaxError("Unterminated block comment");
      // Keep adjacent tokens from joining across a comment.
      output.push(" ");
      i = end + 1;
      continue;
    }

    if (!/[ \t\r\n]/.test(char)) {
      if ((char === "}" || char === "]") && trailingComma !== -1) {
        output[trailingComma] = "";
      }
      trailingComma = char === "," && previousToken !== "[" &&
          previousToken !== "{"
        ? output.length
        : -1;
      previousToken = char;
      inString = char === '"';
    }
    output.push(char);
  }

  return output.join("");
}

function normalizeThemeType(value: unknown): VSCodeTheme["type"] {
  if (value === undefined) return "dark";
  switch (value) {
    case "dark":
    case "vs-dark":
      return "dark";
    case "light":
    case "vs":
      return "light";
    case "hc":
    case "hc-black":
      return "hc";
    case "hcLight":
    case "hc-light":
      return "hcLight";
    default:
      throw new Error(`Unsupported theme type: ${String(value)}`);
  }
}

function isPlainRecord(value: unknown): value is Record<string, unknown> {
  return typeof value === "object" && value !== null && !Array.isArray(value);
}

export function parseThemeEntry(json: string): {
  theme: VSCodeTheme;
  include?: string;
  presetColors?: ThemePresetColors;
} {
  const parsed: unknown = JSON.parse(stripJsonc(json.replace(/^\uFEFF/, "")));
  if (!isPlainRecord(parsed)) {
    throw new Error("Theme JSON must be an object");
  }
  const include = parsed.include;
  if (include !== undefined && (typeof include !== "string" || !include.trim())) {
    throw new Error("Theme include must be a nonempty path");
  }
  const colors: Record<string, string> = {};
  if (parsed.colors !== undefined) {
    if (!isPlainRecord(parsed.colors)) {
      throw new Error("Theme colors must be an object");
    }
    for (const [key, val] of Object.entries(parsed.colors)) {
      if (typeof val === "string" && (val !== "default" || include)) colors[key] = val;
    }
  }
  return {
    theme: {
      name: typeof parsed.name === "string" && parsed.name ? parsed.name
        : typeof parsed.label === "string" && parsed.label ? parsed.label : "Imported Theme",
      ...(typeof parsed.preset === "string" ? { preset: parsed.preset } : {}),
      type: normalizeThemeType(parsed.type),
      colors,
    },
    include,
    presetColors: isPlainRecord(parsed.presetColors) ? (parsed.presetColors as ThemePresetColors) : undefined,
  };
}

/**
 * Parse VS Code theme JSON (supports JSONC format with comments).
 */
export function parseThemeJson(json: string): VSCodeTheme {
  const { theme, include } = parseThemeEntry(json);
  if (include) throw new Error(`Cannot resolve theme include "${include}" without a URL. Import from URL instead.`);
  return theme;
}

// =============================================================================
// Theme Fetching
// =============================================================================

async function fetchThemeResponse(url: string, signal?: AbortSignal) {
  const response = await fetch(url, { signal });
  if (!response.ok) {
    throw new Error(`Failed to fetch theme: ${response.status} ${response.statusText} (${url})`);
  }
  return response;
}

/** Fetch a standalone JSONC theme without following external references. */
export async function fetchVSCodeTheme(url: string, signal?: AbortSignal): Promise<VSCodeTheme> {
  const response = await fetchThemeResponse(url, signal);
  return parseThemeJson(await response.text());
}

/**
 * Fetch a VS Code theme with support for the "include" directive.
 */
export function fetchVSCodeThemeWithIncludes(
  url: string,
  signal?: AbortSignal,
): Promise<VSCodeTheme> {
  const documentBase = globalThis.document?.baseURI;
  const relativeOrigin = "https://relative.invalid";
  const visited = new Set<string>();

  function visit(url: URL) {
    url.hash = "";
    if (visited.has(url.href)) throw new Error(`Cyclic theme include: ${url.href}`);
    visited.add(url.href);
  }

  async function load(requestUrl: string, depth = 0): Promise<VSCodeTheme> {
    if (depth > 16) throw new Error(`Theme includes exceed 16 levels at ${requestUrl}`);
    let base = new URL(requestUrl, documentBase ?? relativeOrigin);
    visit(base);
    const response = await fetchThemeResponse(requestUrl, signal);
    if (response.redirected) {
      base = new URL(response.url);
      visit(base);
    }
    const { theme, include } = parseThemeEntry(await response.text());
    if (!include) return theme;
    const parent = new URL(include, base);
    if (parent.protocol !== "http:" && parent.protocol !== "https:") {
      throw new Error(`Unsupported theme include URL: ${parent.href}`);
    }
    parent.hash = "";
    let parentUrl = parent.href;
    if (!documentBase && parent.origin === relativeOrigin) {
      // Keep path-only requests usable when there is no browser base URL.
      const path = parent.pathname + parent.search;
      parentUrl = requestUrl.startsWith("/") || include.startsWith("/") ? path : path.slice(1);
    }
    // A failed parent invalidates the chain; never install a partial palette.
    const inherited = await load(parentUrl, depth + 1);
    for (const [key, value] of Object.entries(theme.colors)) {
      if (value === "default") delete inherited.colors[key];
      else inherited.colors[key] = value;
    }
    theme.colors = inherited.colors;
    return theme;
  }

  return load(url);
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
