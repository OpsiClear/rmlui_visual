# Web frontend theme system

The workbench uses VS Code color IDs and shares generated themes and design
tokens with the native workbench.

## Architecture

```text
theme/
  index.ts                               Public exports
  types.ts                               Theme and context types
  ThemeProvider.tsx                      Appearance state and CSS variable application
  appearancePreferences.ts               Appearance precedence and persistence
  appearanceScope.ts                     Viewer-specific storage scope
  colorResolver.ts                       Registry evaluation and CSS variable mapping
  VSCodeTheme.ts                         JSONC parsing, loading, and CSS helpers
  VSCodeThemeCatalog.ts                  Bundled and remote theme catalog
  contract.css.ts                        Visualization CSS variable contract
  themes/
    visualization.ts                     Light and dark visualization defaults
    vscode/
      index.ts                           Generated built-ins and bundled JSON presets
      *.json                             Bundled third-party palettes
  tokens/
    componentTokens.ts                   Static component tokens
    layoutTokens.ts                      Static layout tokens
  primitives/
    colors.ts                            Primitive color scales
  utils/
    deepMerge.ts                         Token merging and flattening
  generated/
    vscodeColorRegistry.generated.ts     Color IDs, transforms, and fallback data
    vscodeBuiltinThemes.generated.ts      Built-in palettes
    designTokens.generated.css           CSS metric and shadow variables
    designTokens.generated.ts            TypeScript metric and shadow tokens
```

[`tools/vscode_themes/generate.py`](../../../tools/vscode_themes/generate.py)
generates the VS Code registry and built-in palettes. The web generator can read
the committed C++ output in `core/model/src`.
[`tools/design_tokens/generate.py`](../../../tools/design_tokens/generate.py)
generates the C++ and web design tokens from
[`tools/design_tokens/tokens.json`](../../../tools/design_tokens/tokens.json).
Run these commands from the repository root to regenerate the web outputs.

```sh
uv run tools/vscode_themes/generate.py --from-cpp core/model/src --web-output web/src/theme/generated
uv run tools/design_tokens/generate.py
```

`ThemeProvider.tsx` memoizes one call to `resolveColorRegistry` per effective
theme or customization change. It shares the resolved colors between
`useTheme().resolveThemeColor` and `resolveThemeVariablesFromResolved` in
`colorResolver.ts`. The latter derives the `--vscode-*` variables and applies
the display fallback chain. The provider writes those variables to the document
root, along with the visualization and static token variables.

`VSCodeTheme.ts` parses JSONC with a string-aware scanner, so comment markers
and escaped quotes inside strings are preserved. It accepts line comments,
block comments, and trailing commas. `fetchVSCodeThemeWithIncludes` resolves each
`include` relative to the theme that declares it and tracks normalized URLs to
stop cycles. Child colors override parent colors. A failed include is logged
and the loader keeps the colors it can load.

## Client API

- `useTheme()` reads the active `ThemeProvider`. Use `mode()` and
  `appearanceStatus()` to inspect appearance, `setMode` or `loadVSCodeTheme`
  to set a local preference, and `resetAppearanceOverrides()` to follow the
  active default again. Viewer persistence is scoped by path and backend or
  playback source.
- `useTheme().setVizTokens` overrides selected visualization defaults. For
  example, `theme.setVizTokens({ point: { default: "#00ff00" } })` changes the
  default point color.
- `VSCodeTheme` describes a theme's `name`, `type`, and `colors`.
  `parseThemeJson` parses text, `loadVSCodeThemeFromFile` reads an uploaded
  file, and `fetchVSCodeTheme` loads a URL. Import
  `fetchVSCodeThemeWithIncludes` directly from
  [`VSCodeTheme.ts`](VSCodeTheme.ts) when a URL theme uses inheritance.
- `applyThemeColors(colors, target)` writes the supplied colors as CSS
  variables on an element. Use `applyTheme(theme, target)` to resolve and apply
  a complete theme. Both default to `document.documentElement`.
- `VSCodeThemeCatalog.ts` exports `vscodeThemeCatalog` and `loadTheme`, which
  the [theme browser](../solid-components/ThemeBrowserDialog.tsx) uses to display
  and load entries. Each `CatalogTheme` has a `source` containing a bundled
  `VSCodeTheme` or a URL.

Use `getVSCodeThemePreset` and `vscodeThemePresets` from
[`themes/vscode/index.ts`](themes/vscode/index.ts) to access bundled presets.
To add a theme to the browser, add its entry in
[`VSCodeThemeCatalog.ts`](VSCodeThemeCatalog.ts). For a bundled theme, keep the
JSON under `themes/vscode/` and use the imported palette as the entry's
`source`.
