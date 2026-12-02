/**
 * VS Code Theme Catalog
 *
 * Real theme JSON files from VS Code source (extensions/theme-defaults).
 * These are the actual themes shipped with VS Code.
 */

import type { VSCodeTheme } from "../../VSCodeTheme.ts";

// Theme JSON imports (using dynamic import for lazy loading)
const themeModules = {
  darkModern: () => import("./catalog/dark_modern.json"),
  lightModern: () => import("./catalog/light_modern.json"),
  hcBlack: () => import("./catalog/hc_black.json"),
  hcLight: () => import("./catalog/hc_light.json"),
  monokai: () => import("./catalog/monokai.json"),
  solarizedDark: () => import("./catalog/solarized_dark.json"),
};

/**
 * Theme metadata for display in UI
 */
export interface ThemeMetadata {
  id: string;
  name: string;
  type: "dark" | "light" | "hc" | "hcLight";
  author: string;
  description: string;
  preview?: {
    background: string;
    foreground: string;
    accent: string;
  };
}

/**
 * Catalog of available VS Code themes
 */
export const themeCatalog: Record<string, ThemeMetadata> = {
  darkModern: {
    id: "darkModern",
    name: "Dark Modern",
    type: "dark",
    author: "Microsoft",
    description: "VS Code's modern dark theme (default since 2024)",
    preview: {
      background: "#1F1F1F",
      foreground: "#CCCCCC",
      accent: "#0078D4",
    },
  },
  lightModern: {
    id: "lightModern",
    name: "Light Modern",
    type: "light",
    author: "Microsoft",
    description: "VS Code's modern light theme (default since 2024)",
    preview: {
      background: "#FFFFFF",
      foreground: "#3B3B3B",
      accent: "#005FB8",
    },
  },
  hcBlack: {
    id: "hcBlack",
    name: "High Contrast Dark",
    type: "hc",
    author: "Microsoft",
    description: "Maximum contrast dark theme for accessibility",
    preview: {
      background: "#000000",
      foreground: "#FFFFFF",
      accent: "#F38518",
    },
  },
  hcLight: {
    id: "hcLight",
    name: "High Contrast Light",
    type: "hcLight",
    author: "Microsoft",
    description: "Maximum contrast light theme for accessibility",
    preview: {
      background: "#FFFFFF",
      foreground: "#292929",
      accent: "#006BBD",
    },
  },
  monokai: {
    id: "monokai",
    name: "Monokai",
    type: "dark",
    author: "Wimer Hazenberg",
    description: "Classic Monokai color scheme",
    preview: {
      background: "#272822",
      foreground: "#F8F8F2",
      accent: "#F92672",
    },
  },
  solarizedDark: {
    id: "solarizedDark",
    name: "Solarized Dark",
    type: "dark",
    author: "Ethan Schoonover",
    description: "Precision colors for machines and people",
    preview: {
      background: "#002B36",
      foreground: "#839496",
      accent: "#268BD2",
    },
  },
};

/**
 * Load a theme by ID
 */
export async function loadTheme(
  themeId: keyof typeof themeModules,
): Promise<VSCodeTheme> {
  const loader = themeModules[themeId];
  if (!loader) {
    throw new Error(`Theme "${themeId}" not found in catalog`);
  }

  const themeJson = await loader();
  const metadata = themeCatalog[themeId];

  // Parse the theme JSON
  // VS Code themes have an "include" directive for base themes
  // For now, we'll just use the colors directly
  const colors = (themeJson as any).colors || {};

  return {
    name: metadata.name,
    type: metadata.type,
    colors,
  };
}

/**
 * Get all available themes (without loading them)
 */
export function getAvailableThemes(): ThemeMetadata[] {
  return Object.values(themeCatalog);
}

/**
 * Get themes by type
 */
export function getThemesByType(
  type: "dark" | "light" | "hc" | "hcLight",
): ThemeMetadata[] {
  return Object.values(themeCatalog).filter((theme) => theme.type === type);
}

/**
 * Example usage:
 *
 * // Load Dark Modern theme
 * const theme = await loadTheme("darkModern");
 * themeContext.setVSCodeTheme(theme.colors, theme.type);
 *
 * // List all dark themes
 * const darkThemes = getThemesByType("dark");
 */
