# Viser Theme System

A VS Code-compatible theming system for viser's UI components.

## Features

- **VS Code Theme Compatibility**: Load any VS Code color theme
- **20+ Built-in Themes**: Popular themes like Dracula, Nord, Catppuccin, etc.
- **Theme Browser UI**: Visual theme selector with previews
- **Custom Theme Import**: Load themes from URL, JSON, or file upload
- **JSONC Support**: Handles JSON with comments (common in VS Code themes)
- **Include Resolution**: Supports themes that extend other themes

## Architecture

```
theme/
├── index.ts                 # Main exports
├── types.ts                 # TypeScript types
├── contract.css.ts          # CSS variable contract (vanilla-extract)
├── ThemeProvider.tsx        # SolidJS context provider
├── VSCodeTheme.ts           # VS Code theme parser/loader
├── VSCodeThemeCatalog.ts    # Curated theme catalog
└── themes/
    ├── light.ts             # Light semantic tokens
    ├── dark.ts              # Dark semantic tokens
    └── vscode/              # VS Code theme JSONs
        ├── index.ts         # Theme exports
        ├── dracula.json
        ├── nord.json
        └── ...
```

## Client-Side API

### useTheme() Hook

```typescript
import { useTheme } from "./theme";

function MyComponent() {
  const theme = useTheme();

  // Get the effective mode
  // If a valid VS Code theme JSON is active, its theme type wins.
  const mode = theme.mode(); // "light" | "dark"
  const resolved = theme.resolvedMode(); // "light" | "dark"
  const status = theme.appearanceStatus();

  // Set a local mode preference. This overrides backend-provided default theme
  // seeds, but user-selected VS Code theme JSON remains authoritative.
  theme.setMode("dark");
  theme.setMode("light");

  // Apply or clear the current app-provided default theme JSON
  theme.setServerDefaultVSCodeTheme(appDefaultThemeJson);

  // VS Code themes
  theme.loadVSCodeTheme(jsonString); // Persist a user-selected theme JSON
  theme.setVSCodeTheme(colors, "dark"); // Persist custom theme colors
  theme.clearVSCodeTheme(); // Remove local override, fall back to app default
  theme.resetAppearanceOverrides(); // Follow the active server/default again
  theme.hasVSCodeTheme(); // Check if any effective VS Code theme is active

  // Custom tokens
  theme.setVizTokens({ point: { default: "#00ff00" } });
}
```

Persisted appearance preferences are scoped per viewer context rather than one
global key for the whole origin. The default scope includes the current path
plus the active backend server or playback path, and existing unscoped
preferences are migrated forward the first time a scoped viewer loads.

The theme browser also surfaces the current ownership status for the active
server or playback source, including whether a local theme override, a local
mode override, a server default, or the built-in fallback is currently active.

### Loading VS Code Themes

```typescript
import {
  fetchVSCodeTheme,
  fetchVSCodeThemeWithIncludes,
  loadVSCodeThemeFromFile,
  parseThemeJson,
} from "./theme/VSCodeTheme";

// Fetch from URL (simple)
const theme = await fetchVSCodeTheme(
  "https://raw.githubusercontent.com/.../theme.json",
);

// Fetch with include resolution (handles themes that extend others)
const theme = await fetchVSCodeThemeWithIncludes(
  "https://raw.githubusercontent.com/.../theme.json",
);

// Parse JSON string
const theme = parseThemeJson(jsonString);

// Load from File input
const theme = await loadVSCodeThemeFromFile(file);

// Apply to document
applyThemeColors(theme.colors, document.documentElement);
```

### Built-in Theme Presets

```typescript
import {
  getVSCodeThemePreset,
  vscodeThemePresets,
} from "./theme/themes/vscode";

// Available presets
const presets = Object.keys(vscodeThemePresets);
// ["dark", "light", "dracula", "one-dark-pro", "github-dark", "nord",
//  "catppuccin-mocha", "gruvbox-dark", "monokai", "solarized-dark",
//  "solarized-light", "high-contrast-dark"]

// Get a preset
const dracula = getVSCodeThemePreset("dracula");
```

### Theme Catalog (Remote Themes)

```typescript
import {
  getPopularThemes,
  getThemesByType,
  searchThemes,
  vscodeThemeCatalog,
} from "./theme/VSCodeThemeCatalog";

// All themes in catalog
console.log(vscodeThemeCatalog);

// Filter by type
const darkThemes = getThemesByType("dark");
const lightThemes = getThemesByType("light");

// Popular themes
const popular = getPopularThemes();

// Search
const results = searchThemes("catppuccin");
```

## CSS Variables

The theme system generates CSS variables that components use:

### VS Code Variables (from theme JSON)

```css
--vscode-editor-background
--vscode-editor-foreground
--vscode-activityBar-background
--vscode-activityBar-foreground
--vscode-sideBar-background
--vscode-statusBar-background
--vscode-button-background
--vscode-input-background
--vscode-input-border
/* ... 100+ more */
```

### Viser Component Variables (from semantic tokens)

```css
--viser-component-activityBar-width
--viser-component-activityBar-iconSize
--viser-component-input-height
--viser-component-input-fontSize
--viser-component-button-height
--viser-component-slider-thumbSize
/* ... */
```

## Adding New Themes

### Bundled Theme (instant load)

1. Create JSON file in `themes/vscode/my-theme.json`:

```json
{
  "$schema": "vscode://schemas/color-theme",
  "name": "My Theme",
  "type": "dark",
  "colors": {
    "editor.background": "#1e1e1e",
    "editor.foreground": "#d4d4d4"
    // ... add all needed color keys
  }
}
```

2. Export in `themes/vscode/index.ts`:

```typescript
import myThemeColors from "./my-theme.json" with { type: "json" };
export const myTheme: VSCodeTheme = myThemeColors as VSCodeTheme;

export const vscodeThemePresets = {
  // ...existing
  "my-theme": myTheme,
};
```

3. The theme will automatically appear in `ThemeBrowserDialog.tsx` (bundled presets section)

### Catalog Theme (fetched on-demand)

Add to `VSCodeThemeCatalog.ts`:

```typescript
{
  id: "my-theme",
  name: "My Theme",
  author: "Author Name",
  type: "dark",
  description: "A cool theme",
  url: "https://raw.githubusercontent.com/.../theme.json",
  preview: {
    background: "#1e1e1e",
    foreground: "#d4d4d4",
    accent: "#007acc",
    secondary: "#252526",
  },
  tags: ["dark", "modern"],
}
```

## VS Code Theme Format

VS Code themes use this JSON structure:

```json
{
  "$schema": "vscode://schemas/color-theme",
  "name": "Theme Name",
  "type": "dark", // "dark" | "light" | "hc" | "hcLight"
  "include": "./base.json", // Optional: extend another theme
  "colors": {
    "editor.background": "#1e1e1e",
    "editor.foreground": "#d4d4d4"
    // ... UI colors
  },
  "tokenColors": [ // Syntax highlighting (ignored by viser)
    // ...
  ]
}
```

### Key Color Categories

| Category     | Keys            | Usage                     |
| ------------ | --------------- | ------------------------- |
| Editor       | `editor.*`      | Main content area         |
| Activity Bar | `activityBar.*` | Left icon bar             |
| Side Bar     | `sideBar.*`     | File explorer, panels     |
| Status Bar   | `statusBar.*`   | Bottom status bar         |
| Title Bar    | `titleBar.*`    | Window title              |
| Buttons      | `button.*`      | Primary/secondary buttons |
| Inputs       | `input.*`       | Text inputs, dropdowns    |
| Lists        | `list.*`        | List items, selections    |
| Menu         | `menu.*`        | Dropdown menus            |
| Tabs         | `tab.*`         | Editor tabs               |

## Where to Find VS Code Themes

1. **GitHub**: Search for "vscode theme" - look for `.json` files in `themes/` folder
2. **Official Repos**:
   - https://github.com/dracula/visual-studio-code
   - https://github.com/catppuccin/vscode
   - https://github.com/arcticicestudio/nord-visual-studio-code
   - https://github.com/primer/github-vscode-theme
3. **VS Code Extensions Folder**: `~/.vscode/extensions/[theme-name]/themes/`
