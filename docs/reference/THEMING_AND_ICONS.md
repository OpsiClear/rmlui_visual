# Theming and Icons Reference

> Deep reference extracted from `README.md`. Start with [`README.md`](../../README.md) and [`docs/NATIVE_UI_INTEGRATION.md`](../NATIVE_UI_INTEGRATION.md) for the concise native integration guide and starter example.

## Theming and VS Code parity

The workbench follows VS Code 1.148.0: its color themes and color IDs, its
part sizes, its title bar and menu bar, and its icon placement, with Material
Symbols in place of VS Code's codicons. This section is the theming guide.
[Migrating from the previous look](#migrating-from-the-previous-look) lists
what changed for existing hosts.

### Color themes

Desktop and web support VS Code **workbench color themes**. All 19 built-in
color themes from VS Code 1.148.0 are available offline. Choose **Color Theme**
in Settings or set `theme.builtin` in the UI configuration, for example
`{"schemaVersion": 1, "theme": {"builtin": "SolarizedDark"}}`. Portable
profiles use the preset ID, not the display label.

| Color Theme | Preset ID | `theme.builtin` / C++ `BuiltinTheme` |
| --- | --- | --- |
| Dark 2026 | `dark-2026` | `Dark2026` |
| Light 2026 | `light-2026` | `Light2026` |
| Dark High Contrast | `high-contrast-dark` | `HighContrastDark` |
| Light High Contrast | `high-contrast-light` | `HighContrastLight` |
| Dark+ | `dark-plus` | `DarkPlus` |
| Light+ | `light-plus` | `LightPlus` |
| Dark Modern | `dark-modern` | `DarkModern` |
| Light Modern | `light-modern` | `LightModern` |
| Dark (Visual Studio) | `visual-studio-dark` | `VisualStudioDark` |
| Light (Visual Studio) | `visual-studio-light` | `VisualStudioLight` |
| Abyss | `abyss` | `Abyss` |
| Kimbie Dark | `kimbie-dark` | `KimbieDark` |
| Monokai | `monokai` | `Monokai` |
| Monokai Dimmed | `monokai-dimmed` | `MonokaiDimmed` |
| Quiet Light | `quiet-light` | `QuietLight` |
| Red | `red` | `Red` |
| Solarized Dark | `solarized-dark` | `SolarizedDark` |
| Solarized Light | `solarized-light` | `SolarizedLight` |
| Tomorrow Night Blue | `tomorrow-night-blue` | `TomorrowNightBlue` |

In C++, include `<rmlui_visual/color_theme.hpp>`. Enumerate
`builtin_color_themes()` for each preset's `id`, `label` and `theme`, or
look up a preset with `find_builtin_color_theme("solarized-dark")`. It returns
`std::nullopt` for an unknown ID. `builtin_color_theme()` takes the enum and
returns the corresponding `ColorTheme`. Pass a shared pointer to a theme to
`set_color_theme()`. Passing null restores Dark 2026, or Light 2026 when
`Frame::light` is set.

In an embedded browser workbench, import `VSCODE_BUILTIN_THEMES` from
`@rmlui/visual`. Use `Object.values(VSCODE_BUILTIN_THEMES)` for records with
`preset`, `builtin`, `label`, `type` and `colors`. On the result of
`mountWorkbench`, call `showColorThemePicker()` to let the user choose or
`setBuiltinColorTheme("solarized-dark")` to select by preset ID. Use
`onThemeChange(mode, name)` to refresh host drawings even when switching
between two dark themes.

The `colors` object controls workbench surfaces such as the activity bar,
tabs, lists, buttons and editor background. See the [supported color IDs](../../tools/vscode_themes/color_ids.txt).
`vscode_color_registry()` includes their defaults and dependencies. Each ID
resolves to the customization first, then the theme color, then the registry
default for the theme's type. The workbench does not apply syntax or semantic
token rules (`tokenColors`, `semanticTokenColors`), file or product icon
themes, or extension code.

#### Loading a custom color theme

Use a VS Code JSON or JSONC theme file. Comments and trailing commas are
allowed. Use `#RGB`, `#RGBA`, `#RRGGBB` or `#RRGGBBAA` for colors. Each
`include` is relative to the file that names it. The parent loads first;
a child color overrides it and `"default"` removes an inherited value.
For example:

```jsonc
{
  "include": "./base.json",
  "colors": {
    "activityBar.background": "#172840",
    "sideBar.background": "default"
  }
}
```

In a native or standalone web UI configuration, set `theme.path` relative to
the configuration file and `theme.type` to `dark`, `light`, `hc` or `hcLight`.
Use `theme.inlineColors` to override file colors and `theme.colorCustomizations`
for user overrides. On the web, `fetchVSCodeThemeWithIncludes(url)` from
`@rmlui/visual` loads a theme and its parents. Use `parseThemeJson(text)` or
`loadVSCodeThemeFromFile(file)` for a self-contained theme; a single browser
file selection does not grant access to adjacent files.

In C++, `load_color_theme()` from `<rmlui_visual/color_theme_loader.hpp>`
takes the type and label from the caller. Missing files and include cycles
produce an `error` instead of a partial theme. Invalid color strings appear
in `diagnostics` and draw red.

```cpp
auto loaded = load_color_theme(path, ColorThemeType::Dark, "My Theme");
if (loaded.theme)
    workbench.set_color_theme(std::make_shared<const ColorTheme>(std::move(*loaded.theme)));
```

For a trusted, unpacked extension, pass the folder containing `package.json`
to `read_theme_extension()`. Choose an entry from `contributes.themes` and
pass its `file`, `type` and `label` to `load_color_theme()`. The reader maps
`uiTheme` to `ColorThemeType`: `vs` is light, `vs-dark` dark, `hc-black`
high-contrast dark and `hc-light` high-contrast light. It does not download
extensions or unpack `.vsix` archives. File and include paths are not confined
to the extension directory.

#### Color overrides and host drawing

`set_color_customizations()` is the equivalent of VS Code's
`workbench.colorCustomizations` and replaces the previous set. A color
overrides the theme's color for its ID. A `std::nullopt` value is VS Code's
`"default"`: it hides the theme's color, so the registry default applies.

`Frame::contrast` wins over a host theme, as VS Code's
`window.autoDetectHighContrast` does. A palette whose window color has a
relative luminance below 0.5 selects the built-in high-contrast dark theme,
and any other palette selects high-contrast light. The palette then customizes
that theme after the host's customizations: the window color sets its
backgrounds, the text color its foregrounds and contrast borders, the
highlight its focus border, selection and button backgrounds, the highlight
text its selection and button text, and the disabled text its disabled and
description text.

`theme_color(id)` returns the active theme's resolved color for a registered
ID, for example to draw native controls beside the workbench. It returns
`std::nullopt` for an unknown ID or an ID without a color. A theme or the
customizations can set IDs outside the registry. They get no variable, and
`theme_color()` reports nothing for them. It also reports nothing for an ID
the theme leaves undefined where the sheet shows a fallback from the table
below. A host that draws with another toolkit applies the same fallbacks:
it tries each candidate in order and takes the first with a color, and a
candidate that is itself in the table may take its own fallback.

| Undefined ID | Shows the first candidate with a color |
|---|---|
| `sideBar.foreground` | `foreground` |
| `sideBarTitle.foreground` | `sideBar.foreground` |
| `sideBarSectionHeader.foreground` | `sideBar.foreground` |
| `list.activeSelectionForeground` | `foreground` |
| `list.inactiveSelectionForeground` | `foreground` |
| `list.focusAndSelectionOutline` | `contrastActiveBorder`, `list.focusOutline` |
| `activityBar.activeFocusBorder` | `focusBorder`; high contrast tries `contrastActiveBorder` first |
| `list.hoverForeground` | `menu.foreground` |
| `quickInputList.focusForeground` | `quickInput.foreground` |
| `menu.border` | `editorWidget.border` |
| `menu.selectionForeground` | `menu.foreground` |
| `menu.selectionBorder` (keyboard focus) | `focusBorder` |
| `activityBar.border` | `contrastBorder`, `activityBar.background` |
| `sideBar.border` | `contrastBorder` |
| `statusBar.border` | `contrastBorder` |
| `activityWarningBadge.background` | `activityBarBadge.background` |
| `statusBar.background` | `editor.background` |
| `editorGroupHeader.tabsBackground` | `editor.background` |
| `editorGroupHeader.tabsBorder` | none; high contrast tries `tab.border`, `contrastBorder` |
| `tab.hoverBackground` | `tab.inactiveBackground` |
| `tab.hoverForeground` | `tab.inactiveForeground` |
| `tab.activeBorder` | `editorGroupHeader.tabsBorder`, `tab.activeBackground` |

Each registered color reaches RCSS as a `--vscode-<id>` variable on `body`,
named after its ID with `.` replaced by `-`, as in
`--vscode-sideBar-background`. An ID without a color is `#00000000`, so a
missing border draws nothing. An ID in the table above instead names the
color VS Code shows in its place, as in
`--vscode-sideBar-foreground: var(--vscode-foreground)`. The workbench's own sheets read colors only
from these variables. The same sheet holds the metric tokens and the popup
shadows, `--vscode-shadow-lg` and `--vscode-shadow-xl`. The shadows are
`filter` values, `drop-shadow(…)` or `none` without layers, so a host sheet
that reuses them must use them in `filter`, not `box-shadow`. The sheet comes
first in the workbench and Quick Pick documents, so a host stylesheet
redefines any variable in its own `body { … }` rule. A change of theme,
customizations, `Frame::light` or `Frame::contrast` replaces the sheet in the
live documents without a reload. `theme_stylesheet()` returns the active
sheet followed by the icon rule, which draws `$(name)` glyphs in `.icon`
elements and centers the glyph of a `button.has-icon`. Put it first in the
host's own documents and replace it there after such a change, so their
glyphs and colors follow the theme.

The body classes follow the theme type: `vs` for light, `vs-dark` for dark,
`hc-black` for high-contrast dark and `hc-light` for high-contrast light. The
light type also sets `light`, and both high-contrast types set `contrast`.
`theme_type()` returns the active theme's `ColorThemeType`. Put the same class
on the body of each host document, so its sheets can scope rules by the theme
type as the workbench's do; the studio sets it on its content document after
each theme change.
Without a system palette, a high-contrast theme defines the
`--workbench-contrast-*` colors from its editor background, foreground, focus
border and disabled foreground. They remain for host stylesheets. Under a
high-contrast theme the workbench outlines the hovered, selected and checked
item in `contrastActiveBorder`, as VS Code does. Keyboard focus, which high
contrast gives the same color, draws at twice that width.

### Icons

The workbench draws Material Symbols Outlined icons from an embedded subset,
at 16 dp in controls, rows and menus and at 24 dp in the activity bar. Write `$(name)` wherever the workbench takes a glyph:
`Control::glyph`, activity items, view header items, editor actions and
`TitleBarContent::app_icon`. A glyph is exactly one token or a short text
glyph. A glyph shaped as one token whose name is not a known icon, such as
`$(chevron-right)` or `$(Search)`, throws `std::invalid_argument`.
Status item labels and Quick Pick rows may mix tokens with text, and an
unknown name there stays literal. Write `\$(name)`, in a glyph or a label, to
show the literal text `$(name)`.

A collection row can start with an icon instead of a color swatch. Set
`CollectionRow::icon`, and say in `icon_label` what the icon means if the
row's text does not. Screen readers and the tooltip use that label. The fields
are `icon` and `iconLabel` in the browser. Set `separated` on a row that
starts a new part of the list, to put a line and a little space above it.

`third_party/material-symbols/icons.txt` lists the available names, and
`codepoints.txt` beside it gives their codepoints. `icon_codepoint()` in
`<rmlui_visual/icon_names.hpp>` looks a name up without linking the
workbench. For native controls or another toolkit, `icon_font()` returns the
embedded font as a `FontFace` whose family is `icon_font_family`. The
workbench loads that font into RmlUi, so a host's own RmlUi document can draw
an icon with `font-family` set to `icon_font_family` and the codepoint as its
text. In a `DocumentFiles` workspace, leave each control element empty and the
workbench renders its `$(name)` glyph into it. A version 7 extension manifest
names its activity bar icon with `container.activityIcon`; see
[Local UI extensions](WORKBENCH_REFERENCE.md#local-ui-extensions).

### Title bar and menu bar

Set `Options::title_bar` to `TitleBar::Custom` to draw VS Code's title bar in
place of the native caption on Windows, and call `place_title_bar()` each
frame. It places the app icon, the menu bar, the command center, the layout
controls and the window controls, and returns the height to reserve at the
top. A host that places the title bar does not call `place_command_center()`.
Layout controls are registered controls named in
`TitleBarContent::layout_controls`. Set their `ControlState::visible` to
false to keep them out of the toolbar; the title bar shows them regardless.
Their activations arrive from `take_commands()`.

The custom frame moves the caption into the client area, so the client area
is one caption taller than the size the window was created or resized with.
Read the window and framebuffer sizes from GLFW each frame. Over the caption,
only the parts the bar places take input, and the rest of the bar drags the
window. The close button only sets `glfwWindowShouldClose()`; the host's loop
decides what happens next. Alt+F4 closes the window and Alt+Space opens the
window menu. The control IDs `title_bar_id`, `window_minimize_id`,
`window_maximize_id`, `window_close_id` and `application_menu_id` are
reserved, and registering a control with one of them throws
`std::invalid_argument`.

Fill `TitleBarContent::menus` with `MenuBarMenu` entries to show a menu bar.
Each frame, drain `take_menu_bar_request()` and the open menu's
`take_quick_pick_result()`, in either order, then open the requested menu with
`open_menu_bar_menu()` and place it with `place_view_menu()` below the
request's anchor. The studio and Notes drain the request first. List the actions on the request's surface, such as
`menubar.edit`, with their placement group as the row category so groups
draw separators. A narrow bar collapses the titles into one `$(menu)` title
whose request lists the menus. `GlfwInput` focuses the bar on Alt and
restores focus when the bar is left. A host without `GlfwInput` calls
`focus_menu_bar()` itself and, when `take_menu_bar_return()` is true, restores
its own focus. The bullets under
[Embed in an application](WORKBENCH_REFERENCE.md#embed-in-an-application) give each call's
contract, and the studio and Notes show the whole flow.

With a workbench manifest, a menu on the surface `menubar.help` also lists the
Command Palette, and in the browser Accessibility Help, below the host's items.

### Migrating from the previous look

The look changed for every host. The public API gained additions and lost
two things: the `--color-*` role tokens (see **Colors**) and the no-argument
`design_tokens_stylesheet()` (see **Content documents**). Saved layouts of
versions 1 to 4 and manifests of versions 1 to 6 load unchanged, and
`Options::title_bar` defaults to `TitleBar::Native`.

**Colors.** The `--color-*` role tokens are gone, and `body.light` no longer
switches token values. Read the `--vscode-<id>` variable of the matching VS
Code color instead, or change a color for every part that uses it with
`set_color_customizations()`.

| Removed token | Read instead |
|---|---|
| `--color-bg` | `--vscode-editor-background` |
| `--color-surface` | `--vscode-sideBar-background` |
| `--color-surface-rail` | `--vscode-activityBar-background` |
| `--color-hover` | `--vscode-list-hoverBackground` |
| `--color-border` | `--vscode-sideBar-border` |
| `--color-border-strong` | `--vscode-input-border` |
| `--color-fg` | `--vscode-foreground` |
| `--color-fg-muted` | `--vscode-descriptionForeground` |
| `--color-accent` | `--vscode-focusBorder` |
| `--color-accent-wash` | `--vscode-list-activeSelectionBackground` |
| `--color-accent-fill` | `--vscode-button-background` |
| `--color-on-accent-fill` | `--vscode-button-foreground` |
| `--color-on-badge` | `--vscode-badge-foreground` |
| `--color-warning` | `--vscode-editorWarning-foreground` |
| `--color-danger` | `--vscode-errorForeground` |
| `--color-scrollbar` | `--vscode-scrollbarSlider-background` |
| `--color-scrollbar-active` | `--vscode-scrollbarSlider-activeBackground` |

The body keeps its `light` and `contrast` classes, and `--workbench-contrast-*`
stays defined under high contrast.

**Sizes.** Metric tokens keep their names and take VS Code's values. These
changed: `--size-control` 28 to 22 dp, `--line-control` 26 to 20 dp,
`--line-tab` 25 to 32 dp, `--size-scrollbar` 8 to 10 dp, `--size-popup-max`
320 to 450 dp, `--size-menu-min` 120 to 160 dp and `--font-micro` 10 to 9 dp.
New tokens cover window headers (`--size-header`, `--line-header`), view titles
(`--size-view-header`, `--line-view-header`), inputs
(`--size-input`), the Quick Pick (`--size-quick-pick`,
`--size-quick-pick-separator`, `--line-quick-pick-separator`, `--line-detail`),
menus (`--size-menu-item`, `--line-menu-item`, `--size-menu-separator`,
`--space-menu-separator`), editor tabs (`--line-editor-tab`,
`--size-editor-tab`, `--size-tab-close`, `--space-tab`, `--space-tab-inset`),
the title bar (`--size-window-control`, `--size-menubar-more`,
`--space-menubar`, `--space-title`, `--size-icon-search`), lists
(`--space-indent`, `--space-description`, `--font-description`,
`--opacity-description`, `--radius-row`), status items (`--space-status`,
`--space-status-margin`), and the remaining details (`--space-chip-x`,
`--space-chip-y`, `--space-icon`, `--size-icon-toast`,
`--size-toolbar-separator`, `--radius-xl`, `--radius-xxl`, `--radius-hover`).
Tokens the library stopped using stay defined.

**Content documents.** The no-argument `design_tokens_stylesheet()` is gone.
It returned a fixed dark sheet that did not follow the theme. Put
`Workbench::theme_stylesheet()` first in each content document instead. To
detect a theme change, compare that string after each `update()` with the
one the document holds, and when it differs, replace the document's style
sheet, for example with `Rml::Factory::InstanceStyleSheetString()` and
`ElementDocument::SetStyleSheetContainer()`. It changes with
`set_color_theme()`, `set_color_customizations()`, `Frame::light` and
`Frame::contrast`. The studio does this in `apps/studio/src/studio.cpp`.

**Behavior hosts will notice.**

- Each region has one 32 dp title row, and its view options open as a menu in
  the Quick Pick. A host that places view headers must route Quick Pick input
  and render the Quick Pick (see
  [View and command contributions](WORKBENCH_REFERENCE.md#view-and-command-contributions)).
- `ActivityBarPosition::Top` and `Bottom` reserve a horizontal strip. With
  `HorizontalActivityBarMode::InlineHeader`, both use icon tabs in the primary
  side bar's title row instead. `PanelPosition::Top` supports the same
  horizontal alignments as `Bottom`.
- A container with a single view has no view tab, and dragging its container
  tab moves that view.
- Tabs that do not fit in a title row are listed in its view menu.
- Editor actions sit at the end of the editor tab strip. When its overflow
  command arrives, call `open_view_header_overflow()`, which lists the tabs
  and actions that do not fit. A host that shows its own overflow picker must
  list the omitted actions too: an omitted control has zero-width bounds.
- Menus draw a category change as a separator without the category text and
  keep a check slot on every row; set `CommandContribution::checked` to fill
  it.
- Lists draw no border and paint the background of their part: pass the
  view's `ViewArea` to `place_collection()`. A list without an area, or in
  `ViewArea::Floating`, now paints `sideBar.background` instead of
  `editor.background`.
- Progress rows have no track: a row at 0 % draws no bar.
- A pinned tab shows its pin in the close button's slot.
- The Quick Pick takes at most `--size-quick-pick` or 62 % of the window
  width and centers in its limits.
- Popup shadows are `filter` values in `--vscode-shadow-lg` and
  `--vscode-shadow-xl`. They are `none` on a backend whose
  `RenderBackend::supports_layers()` returns false. Popups draw no shadow
  under high contrast; the tokens keep their values there, so a host sheet
  that reuses them still casts one.
  A custom backend that supports layers but not filters logs
  "Could not compile filter" through `Options::log`; return false from
  `supports_layers()` there.
- Control glyphs are icons. Replace single-letter glyphs with `$(name)`.
- `icon` and `has-icon` are reserved class names. The workbench styles them
  in every document, a host's own `DocumentFiles` and content documents
  included: `.icon` sets the icon font in a 16 dp box, and a `button` with
  `has-icon` centers its content with flex layout. Rename host classes that
  use either name. A content document gets these rules from
  `theme_stylesheet()` (see
  [Migrating from earlier releases](MIGRATION.md#migrating-from-earlier-releases)).
- `OperatorRegistry` places Undo and Redo on the `menubar.edit` surface as
  well as on `palette`. A host that builds its Edit menu from that surface and
  also lists them by hand shows them twice.
