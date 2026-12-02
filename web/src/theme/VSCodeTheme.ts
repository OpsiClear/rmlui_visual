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

/**
 * Get VS Code's computed default colors based on theme type.
 * These match the defaults from VS Code's source code.
 *
 * ALL variables used in CSS are defined here - no fallbacks needed.
 * Variables that are "not applicable" use transparent or inherit.
 *
 * Theme types:
 * - dark: Standard dark theme
 * - light: Standard light theme
 * - hc: High Contrast Dark
 * - hcLight: High Contrast Light
 */
export function getVSCodeDefaultColors(
  type: "dark" | "light" | "hc" | "hcLight",
): VSCodeThemeColors {
  const isDark = type === "dark" || type === "hc";
  const isHC = type === "hc" || type === "hcLight";

  // ==========================================================================
  // Base colors
  // ==========================================================================
  const foreground = {
    dark: "#CCCCCC",
    light: "#616161",
    hc: "#FFFFFF",
    hcLight: "#292929",
  }[type]!;

  const disabledForeground = {
    dark: "#CCCCCC80",
    light: "#61616180",
    hc: "#A5A5A5",
    hcLight: "#7F7F7F",
  }[type]!;

  const errorForeground = {
    dark: "#F48771",
    light: "#A1260D",
    hc: "#F48771",
    hcLight: "#B5200D",
  }[type]!;

  const focusBorder = {
    dark: "#007FD4",
    light: "#0090F1",
    hc: "#F38518",
    hcLight: "#006BBD",
  }[type]!;

  // contrastBorder: visible border in HC themes, transparent otherwise
  const contrastBorder = isHC
    ? (type === "hc" ? "#6FC3DF" : "#0F4A85")
    : "transparent";

  const iconForeground = {
    dark: "#C5C5C5",
    light: "#424242",
    hc: "#FFFFFF",
    hcLight: "#292929",
  }[type]!;

  const descriptionForeground = {
    dark: "#9D9D9D",
    light: "#717171",
    hc: "#FFFFFF",
    hcLight: "#292929",
  }[type]!;

  const widgetShadow = {
    dark: "#00000036",
    light: "#00000029",
    hc: "transparent",
    hcLight: "transparent",
  }[type]!;

  // ==========================================================================
  // Editor colors
  // ==========================================================================
  const editorBackground = {
    dark: "#1E1E1E",
    light: "#FFFFFF",
    hc: "#000000",
    hcLight: "#FFFFFF",
  }[type]!;

  const editorForeground = foreground;

  const editorWidgetBackground = {
    dark: "#252526",
    light: "#F3F3F3",
    hc: "#0C141F",
    hcLight: "#FFFFFF",
  }[type]!;

  const editorWidgetForeground = foreground;

  const editorWidgetBorder = {
    dark: "#454545",
    light: "#C8C8C8",
    hc: "#6FC3DF",
    hcLight: "#0F4A85",
  }[type]!;

  // ==========================================================================
  // Input colors
  // ==========================================================================
  const inputBackground = {
    dark: "#3C3C3C",
    light: "#FFFFFF",
    hc: "#000000",
    hcLight: "#FFFFFF",
  }[type]!;

  const inputForeground = foreground;

  // input.border: uses editorWidgetBorder for consistency, contrastBorder for HC
  const inputBorder = isHC ? contrastBorder : editorWidgetBorder;

  const inputPlaceholderForeground = {
    dark: "#A6A6A6",
    light: "#767676",
    hc: "#A6A6A6",
    hcLight: "#767676",
  }[type]!;

  // ==========================================================================
  // Button colors
  // ==========================================================================
  const buttonBackground = {
    dark: "#0E639C",
    light: "#007ACC",
    hc: "#000000",
    hcLight: "#0F4A85",
  }[type]!;

  const buttonForeground = "#FFFFFF";

  const buttonHoverBackground = {
    dark: "#1177BB",
    light: "#0062A3",
    hc: "#000000",
    hcLight: "#0F4A85",
  }[type]!;

  const buttonSecondaryBackground = {
    dark: "#3A3D41",
    light: "#5F6A79",
    hc: "#000000",
    hcLight: "#FFFFFF",
  }[type]!;

  const buttonSecondaryForeground = {
    dark: "#FFFFFF",
    light: "#FFFFFF",
    hc: "#FFFFFF",
    hcLight: foreground,
  }[type]!;

  const buttonSecondaryHoverBackground = {
    dark: "#45494E",
    light: "#4C5561",
    hc: "#000000",
    hcLight: "#FFFFFF",
  }[type]!;

  // button.border: transparent normally, contrastBorder for HC
  const buttonBorder = isHC ? contrastBorder : "transparent";

  // ==========================================================================
  // Dropdown colors
  // ==========================================================================
  const dropdownBackground = inputBackground;

  const dropdownForeground = {
    dark: "#F0F0F0",
    light: foreground,
    hc: "#FFFFFF",
    hcLight: foreground,
  }[type]!;

  const dropdownBorder = {
    dark: "#3C3C3C",
    light: "#CECECE",
    hc: contrastBorder,
    hcLight: contrastBorder,
  }[type]!;

  const dropdownListBackground = {
    dark: "#3C3C3C",
    light: "#FFFFFF",
    hc: "#000000",
    hcLight: "#FFFFFF",
  }[type]!;

  // ==========================================================================
  // Checkbox colors
  // ==========================================================================
  const checkboxBackground = inputBackground;
  const checkboxForeground = dropdownForeground;
  const checkboxBorder = dropdownBorder;

  // ==========================================================================
  // List colors
  // ==========================================================================
  const listActiveSelectionBackground = {
    dark: "#094771",
    light: "#0060C0",
    hc: "#000000",
    hcLight: "#0F4A85",
  }[type]!;

  const listActiveSelectionForeground = "#FFFFFF";

  const listInactiveSelectionBackground = {
    dark: "#37373D",
    light: "#E4E6F1",
    hc: "#000000",
    hcLight: "#E4E6F1",
  }[type]!;

  const listHoverBackground = {
    dark: "#2A2D2E",
    light: "#F0F0F0",
    hc: "#000000",
    hcLight: "#F0F0F0",
  }[type]!;

  const listHoverForeground = foreground;

  const listFocusOutline = focusBorder;

  // ==========================================================================
  // Panel colors
  // ==========================================================================
  const panelBackground = editorBackground;
  const panelBorder = {
    dark: "#80808059",
    light: "#80808059",
    hc: contrastBorder,
    hcLight: contrastBorder,
  }[type]!;

  // ==========================================================================
  // Sidebar colors
  // ==========================================================================
  const sideBarBackground = {
    dark: "#252526",
    light: "#F3F3F3",
    hc: "#000000",
    hcLight: "#FFFFFF",
  }[type]!;

  const sideBarForeground = foreground;

  const sideBarBorder = {
    dark: "transparent",
    light: "transparent",
    hc: contrastBorder,
    hcLight: contrastBorder,
  }[type]!;

  // Sidebar section header
  const sideBarSectionHeaderForeground = foreground;
  const sideBarSectionHeaderBackground = {
    dark: "transparent",
    light: "transparent",
    hc: "transparent",
    hcLight: "transparent",
  }[type]!;
  const sideBarSectionHeaderBorder = {
    dark: "#cccccc33",
    light: "#61616130",
    hc: contrastBorder,
    hcLight: contrastBorder,
  }[type]!;

  // ==========================================================================
  // Activity bar colors
  // ==========================================================================
  // Activity bar colors - matching VS Code Modern Light/Dark defaults
  // Note: VS Code's theme.ts has incorrect defaults for light mode (#2C2C2C background with white text)
  // but all actual light themes override this. We use light_modern.json values for proper contrast.
  const activityBarBackground = {
    dark: "#333333",
    light: "#F8F8F8",
    hc: "#000000",
    hcLight: "#FFFFFF",
  }[type]!;

  const activityBarForeground = {
    dark: "#FFFFFF",
    light: "#424242",
    hc: "#FFFFFF",
    hcLight: "#292929",
  }[type]!;

  const activityBarInactiveForeground = {
    dark: "#FFFFFF66",
    light: "#424242B3",
    hc: "#FFFFFF",
    hcLight: "#292929",
  }[type]!;

  const activityBarBorder = {
    dark: "transparent",
    light: "#E5E5E5",
    hc: contrastBorder,
    hcLight: contrastBorder,
  }[type]!;

  const activityBarActiveBorder = {
    dark: "#FFFFFF",
    light: "#007ACC",
    hc: contrastBorder,
    hcLight: focusBorder,
  }[type]!;

  // Activity bar hover colors (added in VS Code 2024)
  const activityBarHoverForeground = activityBarForeground;
  const activityBarHoverBackground = {
    dark: "#FFFFFF1A",
    light: "#0000001A",
    hc: "transparent",
    hcLight: "transparent",
  }[type]!;

  // ==========================================================================
  // Title bar colors
  // ==========================================================================
  const titleBarActiveBackground = {
    dark: "#3C3C3C",
    light: "#DDDDDD",
    hc: "#000000",
    hcLight: "#FFFFFF",
  }[type]!;

  const titleBarActiveForeground = {
    dark: "#CCCCCC",
    light: "#333333",
    hc: "#FFFFFF",
    hcLight: "#292929",
  }[type]!;

  const titleBarBorder = {
    dark: "transparent",
    light: "transparent",
    hc: contrastBorder,
    hcLight: contrastBorder,
  }[type]!;

  // ==========================================================================
  // Status bar colors
  // ==========================================================================
  const statusBarBackground = {
    dark: "#007ACC",
    light: "#007ACC",
    hc: "#000000",
    hcLight: "#FFFFFF",
  }[type]!;

  const statusBarForeground = {
    dark: "#FFFFFF",
    light: "#FFFFFF",
    hc: "#FFFFFF",
    hcLight: "#292929",
  }[type]!;

  const statusBarBorder = {
    dark: "transparent",
    light: "transparent",
    hc: contrastBorder,
    hcLight: contrastBorder,
  }[type]!;

  const statusBarHoverBackground = {
    dark: "#FFFFFF1F",
    light: "#FFFFFF1F",
    hc: "#FFFFFF1F",
    hcLight: "#0000001F",
  }[type]!;

  // ==========================================================================
  // Scrollbar colors
  // ==========================================================================
  const scrollbarSliderBackground = {
    dark: "#797979",
    light: "#646464",
    hc: "#6FC3DF",
    hcLight: "#0F4A85",
  }[type]!;

  const scrollbarSliderHoverBackground = {
    dark: "#808080",
    light: "#808080",
    hc: "#8FD3EF",
    hcLight: "#2F6AA5",
  }[type]!;

  const scrollbarSliderActiveBackground = {
    dark: "#BFBFBF",
    light: "#000000",
    hc: "#8FD3EF",
    hcLight: "#2F6AA5",
  }[type]!;

  // ==========================================================================
  // Menu colors
  // ==========================================================================
  const menuBackground = {
    dark: "#3C3C3C",
    light: "#FFFFFF",
    hc: "#000000",
    hcLight: "#FFFFFF",
  }[type]!;

  const menuForeground = foreground;

  const menuSelectionBackground = {
    dark: "#094771",
    light: "#0060C0",
    hc: "#000000",
    hcLight: "#0F4A85",
  }[type]!;

  const menuSelectionForeground = "#FFFFFF";

  const menuBorder = {
    dark: "#454545",
    light: "#C8C8C8",
    hc: contrastBorder,
    hcLight: contrastBorder,
  }[type]!;

  const menuSeparatorBackground = {
    dark: "#606060",
    light: "#D4D4D4",
    hc: contrastBorder,
    hcLight: contrastBorder,
  }[type]!;

  const menubarSelectionBackground = {
    dark: "#FFFFFF1A",
    light: "#0000001A",
    hc: "transparent",
    hcLight: "transparent",
  }[type]!;

  const menubarSelectionForeground = titleBarActiveForeground;

  // ==========================================================================
  // Toolbar colors
  // ==========================================================================
  const toolbarHoverBackground = {
    dark: "#5A5D5E50",
    light: "#B8B8B850",
    hc: "transparent",
    hcLight: "transparent",
  }[type]!;

  const toolbarActiveBackground = {
    dark: "#5A5D5E50",
    light: "#B8B8B850",
    hc: "transparent",
    hcLight: "transparent",
  }[type]!;

  // ==========================================================================
  // Tab colors
  // ==========================================================================
  const tabActiveBackground = editorBackground;

  const tabActiveForeground = {
    dark: "#FFFFFF",
    light: "#333333",
    hc: "#FFFFFF",
    hcLight: "#292929",
  }[type]!;

  const tabInactiveBackground = {
    dark: "#2D2D2D",
    light: "#ECECEC",
    hc: "transparent",
    hcLight: "transparent",
  }[type]!;

  const tabInactiveForeground = {
    dark: "#FFFFFF80",
    light: "#33333380",
    hc: "#FFFFFF",
    hcLight: "#292929",
  }[type]!;

  const tabBorder = {
    dark: "#252526",
    light: "#F3F3F3",
    hc: contrastBorder,
    hcLight: contrastBorder,
  }[type]!;

  const tabHoverBackground = {
    dark: "transparent",
    light: "transparent",
    hc: "transparent",
    hcLight: "transparent",
  }[type]!;

  const tabActiveBorder = {
    dark: "transparent",
    light: "transparent",
    hc: contrastBorder,
    hcLight: contrastBorder,
  }[type]!;

  // ==========================================================================
  // Misc colors
  // ==========================================================================
  const keybindingTableRowsBackground = {
    dark: "#2A2D2E",
    light: "#F0F0F0",
    hc: "transparent",
    hcLight: "transparent",
  }[type]!;

  const testingIconPassed = {
    dark: "#73C991",
    light: "#388A34",
    hc: "#73C991",
    hcLight: "#388A34",
  }[type]!;

  // ==========================================================================
  // Build the complete defaults object - ALL 73 variables
  // ==========================================================================
  return {
    // Base
    foreground,
    disabledForeground,
    errorForeground,
    focusBorder,
    contrastBorder,
    descriptionForeground,
    "icon.foreground": iconForeground,
    "widget.shadow": widgetShadow,

    // Editor
    "editor.background": editorBackground,
    "editor.foreground": editorForeground,
    "editorWidget.background": editorWidgetBackground,
    "editorWidget.foreground": editorWidgetForeground,
    "editorWidget.border": editorWidgetBorder,
    // Hover-widget fallbacks track editorWidget so light themes that
    // don't override the hover tokens automatically get a light bg with
    // dark text instead of the previous unset-then-dark-fallback path.
    "editorHoverWidget.background": editorWidgetBackground,
    "editorHoverWidget.foreground": editorWidgetForeground,
    "editorHoverWidget.border": editorWidgetBorder,

    // Input
    "input.background": inputBackground,
    "input.foreground": inputForeground,
    "input.border": inputBorder,
    "input.placeholderForeground": inputPlaceholderForeground,

    // Button
    "button.background": buttonBackground,
    "button.foreground": buttonForeground,
    "button.hoverBackground": buttonHoverBackground,
    "button.secondaryBackground": buttonSecondaryBackground,
    "button.secondaryForeground": buttonSecondaryForeground,
    "button.secondaryHoverBackground": buttonSecondaryHoverBackground,
    "button.border": buttonBorder,

    // Dropdown
    "dropdown.background": dropdownBackground,
    "dropdown.foreground": dropdownForeground,
    "dropdown.border": dropdownBorder,
    "dropdown.listBackground": dropdownListBackground,

    // Checkbox
    "checkbox.background": checkboxBackground,
    "checkbox.foreground": checkboxForeground,
    "checkbox.border": checkboxBorder,

    // List
    "list.activeSelectionBackground": listActiveSelectionBackground,
    "list.activeSelectionForeground": listActiveSelectionForeground,
    "list.inactiveSelectionBackground": listInactiveSelectionBackground,
    "list.hoverBackground": listHoverBackground,
    "list.hoverForeground": listHoverForeground,
    "list.focusOutline": listFocusOutline,

    // Panel
    "panel.background": panelBackground,
    "panel.border": panelBorder,

    // Sidebar
    "sideBar.background": sideBarBackground,
    "sideBar.foreground": sideBarForeground,
    "sideBar.border": sideBarBorder,
    "sideBarSectionHeader.foreground": sideBarSectionHeaderForeground,
    "sideBarSectionHeader.background": sideBarSectionHeaderBackground,
    "sideBarSectionHeader.border": sideBarSectionHeaderBorder,

    // Activity bar
    "activityBar.background": activityBarBackground,
    "activityBar.foreground": activityBarForeground,
    "activityBar.inactiveForeground": activityBarInactiveForeground,
    "activityBar.border": activityBarBorder,
    "activityBar.activeBorder": activityBarActiveBorder,
    "activityBar.hoverForeground": activityBarHoverForeground,
    "activityBar.hoverBackground": activityBarHoverBackground,

    // Title bar
    "titleBar.activeBackground": titleBarActiveBackground,
    "titleBar.activeForeground": titleBarActiveForeground,
    "titleBar.border": titleBarBorder,

    // Status bar
    "statusBar.background": statusBarBackground,
    "statusBar.foreground": statusBarForeground,
    "statusBar.border": statusBarBorder,
    "statusBar.hoverBackground": statusBarHoverBackground,

    // Scrollbar
    "scrollbarSlider.background": scrollbarSliderBackground,
    "scrollbarSlider.hoverBackground": scrollbarSliderHoverBackground,
    "scrollbarSlider.activeBackground": scrollbarSliderActiveBackground,

    // Menu
    "menu.background": menuBackground,
    "menu.foreground": menuForeground,
    "menu.selectionBackground": menuSelectionBackground,
    "menu.selectionForeground": menuSelectionForeground,
    "menu.border": menuBorder,
    "menu.separatorBackground": menuSeparatorBackground,
    "menubar.selectionBackground": menubarSelectionBackground,
    "menubar.selectionForeground": menubarSelectionForeground,

    // Toolbar
    "toolbar.hoverBackground": toolbarHoverBackground,
    "toolbar.activeBackground": toolbarActiveBackground,

    // Tab
    "tab.activeBackground": tabActiveBackground,
    "tab.activeForeground": tabActiveForeground,
    "tab.inactiveBackground": tabInactiveBackground,
    "tab.inactiveForeground": tabInactiveForeground,
    "tab.border": tabBorder,
    "tab.hoverBackground": tabHoverBackground,
    "tab.activeBorder": tabActiveBorder,

    // Misc
    "keybindingTable.rowsBackground": keybindingTableRowsBackground,
    "testing.iconPassed": testingIconPassed,
  };
}

// =============================================================================
// Theme Merge Utility
// =============================================================================

/**
 * Merge user theme colors with computed defaults.
 * User colors ALWAYS override defaults.
 */
export function mergeWithDefaults(
  colors: VSCodeThemeColors,
  type: "dark" | "light" | "hc" | "hcLight",
): VSCodeThemeColors {
  const defaults = getVSCodeDefaultColors(type);
  // Clone to avoid proxy issues, then merge
  try {
    const plainColors = structuredClone(colors);
    return { ...defaults, ...plainColors };
  } catch {
    try {
      const plainColors = JSON.parse(
        JSON.stringify(colors),
      ) as VSCodeThemeColors;
      return { ...defaults, ...plainColors };
    } catch {
      return defaults;
    }
  }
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
 * Apply a VS Code theme (with type info) as CSS variables.
 * Alias for applyThemeColors using theme.colors.
 */
export function applyTheme(
  theme: VSCodeTheme,
  target: HTMLElement = document.documentElement,
): void {
  applyThemeColors(theme.colors, target);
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
    if (prop.startsWith("--vscode-")) {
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
  return {
    name: mode === "dark" ? "Dark+ (default dark)" : "Light+ (default light)",
    type: mode,
    colors: getVSCodeDefaultColors(mode),
  };
}
