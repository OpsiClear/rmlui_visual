# VS Code visual parity

Status: draft for review. Date: 2026-11-30. Reference: VS Code 1.148.0
(commit `661626d0e72f97806550790a98fb87116c9db825`), classic layout.

## Intent

The workbench should look and behave like VS Code wherever VS Code has an
equivalent part. VS Code is the measure: its colors, sizes, states and icon
grid, read from its source instead of judged by eye. Any VS Code color theme
should load and look as it does in VS Code.

This document covers the visual pass. A later component pass, with its own
design, turns Settings into an editor and Extensions into a side-bar view.

Decided by the user:
- VS Code is the standard reference.
- No accent bar on the left of items. VS Code keeps one only in the activity
  bar.
- Icon scale and sizing follow one grid, and the icons come from Google's
  Material Symbols.
- The new look replaces the current one for every host, including the
  downstream host. There is no opt-in theme.
- VS Code color themes are supported natively.
- The work runs as two passes: this visual pass, then the component pass.
- The downstream host moves to the new look in a separate plan in its own
  repository, run concurrently. This pass changes only the library, and keeps
  the host's existing stylesheet working until that plan lands.
- The title bar follows VS Code's standard. On Windows the workbench draws its
  own title bar with the window controls in it, as VS Code does.

Why: the product promise is a workbench as clean as VS Code. The design review
of 2026-11-30 found the gap concentrated in a few places:
- letters instead of icons;
- accent rails;
- the two-row side bar header;
- boxed lists;
- broken breadcrumbs;
- a title bar that ignores the theme;
- popups without depth.

## Goals

1. **Themes.**
   - Colors are VS Code color IDs, exposed to RCSS as VS Code's own CSS
     variables (`--vscode-list-activeSelectionBackground`).
   - The built-in themes are VS Code's current defaults, Dark 2026 and Light
     2026, plus its two high-contrast themes.
   - Hosts load VS Code theme files and unpacked theme extensions.
   - Colors a theme leaves out resolve through VS Code's own default rules.
2. **Sizes.** Every part uses VS Code's sizes (see Sizes).
3. **States.** Selection, hover and focus look like VS Code's: fills and thin
   outlines, with no side rails.
4. **Icons.** Material Symbols on VS Code's icon grid: 16 px, and 24 px in the
   activity bar.
5. **Structure, where looks alone cannot match.**
   - a one-row side bar title, with collapsible view sections or one row of
     view tabs;
   - editor actions in the tab strip;
   - one command-center pill;
   - breadcrumbs that truncate;
   - shadows under popups.
6. **A custom title bar on Windows**, as VS Code draws it: app icon, menu bar,
   command center, layout controls and window controls in one themed bar. The
   window keeps native resizing, snapping, maximizing and the system menu.

## Non-goals

- The Settings editor and the Extensions view (component pass).
- Syntax colors (`tokenColors`, `semanticTokenColors`): there is no code
  editor.
- File-icon and product-icon themes: the icons are Material Symbols, not
  Codicons.
- Installing `.vsix` archives, which needs zip support. Unpacked extension
  folders load.
- Pixel-identical text. Fonts are supplied by the host, and FreeType rasterizes
  differently from Chromium. VS Code uses Segoe UI on Windows; hosts may pass
  it.
- Shadows on the Dawn renderer. The GPU slice leaves RmlUi layers unsupported
  there, so they need a follow-up GPU task.
- VS Code's experimental floating-panels ("Modern UI") mode.
- The custom title bar on Linux and macOS. Both keep the native title bar in
  this pass.
- Moving the downstream host onto the new look. That is its own plan, in its
  own repository.

## Anti-goals

- Two looks to maintain.
- Side accent rails anywhere except the activity bar.
- Literal colors in embedded RCSS. The token rule stays; only its vocabulary
  changes.
- A loaded theme that renders a part in colors different from VS Code's for
  that part.

## Constraints

- **Language and dependencies:**
  - C++17, with RmlUi pinned at the current revision.
  - No new required dependency.
  - The icon font is vendored under Apache-2.0.
  - Data derived from VS Code (theme values, default rules) is MIT and gets a
    notice through `cmake/InstallNotices.cmake`.
- **Compatibility:**
  - Public API changes are additions or coordinated changes.
  - The downstream host passes its own document and stylesheet. That sheet
    keeps working unchanged until the host's migration plan lands:
    - The body keeps its `light` and `contrast` classes, which now follow the
      theme type. VS Code's own type classes (`vs`, `vs-dark`, `hc-black`,
      `hc-light`) are added beside them.
    - The `--workbench-contrast-*` system-color variables stay defined under
      high contrast.
  - The token-literal rule still forbids `.light` rules in the library's own
    embedded sheets.
  - Hosts that draw part of their UI with another toolkit read resolved theme
    colors through `Workbench::theme_color(id)` (see Applying).
  - Saved layouts (version 3) and extension manifests (versions 1–6) keep
    loading unchanged.
- **RmlUi:**
  - RmlUi keeps custom property names exactly as written and case-sensitive, so
    VS Code's names work unchanged. Names inside `var()` cannot contain `,` or
    `)`, and VS Code IDs never do.
  - There is no text shaping, so icons are addressed by codepoint, never by
    ligature name.
- **Order:**
  - This lands after the GPU slice (branch `gpu-slice`).
  - The GPU slice's Dawn pixel tests assert today's token colors, and this
    pass updates them.

## Approaches

**Rollout.**
- **A. Replace the current look for every host.** Chosen by the user: there is
  one look to keep right.
- **B. An opt-in theme.** Rejected: two looks to maintain and test.

**Color vocabulary.**
1. **VS Code color IDs as the tokens,** resolved per theme in C++ and written as
   `--vscode-*` variables. Chosen. Themes load without a translation layer, and
   each part reads exactly the ID VS Code reads for it.
2. **Keep today's role tokens and map VS Code IDs onto them.** Rejected. VS Code
   distinguishes many more roles than eight (for example
   `list.activeSelectionBackground` and `list.inactiveSelectionBackground`), so
   a mapped theme would render some parts wrong.

**Icons.**
1. **Material Symbols as a font, through the existing text path.** Chosen (the
   user asked for Google Fonts icons).
2. **SVG icons rasterized into the existing icon meshes.** Rejected: it needs
   an SVG rasterizer the build does not have.

## Design

### Color themes

**Data, in `model`** (headless, no JSON):
- `ColorThemeType` with `Dark`, `Light`, `HighContrastDark` and
  `HighContrastLight`.
- `ColorTheme`: a label, a type, and a map from color ID to RGBA.
- A color registry with each color ID the workbench uses.
  - Each ID has VS Code's default per theme type.
  - Defaults may reference other IDs or apply VS Code's transforms: `darken`,
    `lighten`, `transparent`, `opacity`, `opaque`, `oneOf`, `lessProminent`,
    `ifDefinedThenElse` and `mix`.
  - The transforms are ported from `src/vs/platform/theme/common/colorUtils.ts`
    and `src/vs/base/common/color.ts` at 1.148.0.
- `resolve_colors(theme, customizations)` gives every registered ID its final
  color, in VS Code's lookup order: customizations, then the theme's colors,
  then the registry default for the theme's type.
- **Built-in themes** are generated data:
  - Dark 2026 and Light 2026, with their full include chains;
  - High Contrast and High Contrast Light.
- **Generation:**
  - A script run with `uv run` reads VS Code's theme and registry files at the
    reference tag and emits C++ sources.
  - The generated sources are committed together with the script.
  - Each starts with a header that names the tag and commit.

**Loading, in `extensions`** (which already parses JSON and owns on-disk
packages):
- `load_color_theme(path, type)` follows VS Code's loader:
  - JSONC, with comments and trailing commas;
  - an `include` resolves relative to the including file and applies first, and
    later files win per ID;
  - `"default"` deletes an inherited value;
  - non-string values are ignored;
  - colors are `#RGB`, `#RGBA`, `#RRGGBB` or `#RRGGBBAA`.

  An invalid color string becomes red, as in VS Code, and is reported in the
  load diagnostics. A JSON syntax error or a non-object file rejects the theme.
- `read_theme_extension(folder)` reads `contributes.themes[]` from
  `package.json`: label, id, path, and the type from `uiTheme`:
  - `vs` is light;
  - `vs-dark` is dark;
  - `hc-black` is high-contrast dark;
  - `hc-light` is high-contrast light;
  - a missing `uiTheme` means dark.

  The theme file's own `type` field is ignored, as in VS Code.

**Applying, in `workbench`:**
- `Workbench::set_color_theme(std::shared_ptr<const ColorTheme>)`. Null returns
  to the built-ins, where `Frame::light` picks Light 2026 or Dark 2026.
- `Workbench::set_color_customizations(...)`, the equivalent of
  `workbench.colorCustomizations`.
- **The theme sheet:**
  - Resolved colors become `--vscode-<id>` declarations, with each `.` replaced
    by `-`.
  - They live in the generated sheet that holds the design tokens today.
  - That sheet stays first in every workbench document, so a host stylesheet
    can still redefine any variable in `body { … }`.
  - A theme change rebuilds the sheet and applies it to the live documents.
  - The `body.light` rules go away.
- **High contrast:**
  - When `Frame::contrast` holds system colors, the built-in high-contrast
    theme applies whose lightness matches the window background's.
  - The system colors then override the IDs they correspond to.
  - This replaces today's mapping in `contrast_stylesheet`.
- **Host documents:** hosts style their own content documents with the same
  sheet, from a public `theme_stylesheet()` accessor.
- **Other toolkits:** `Workbench::theme_color(std::string_view id)` returns the
  active theme's resolved color for a registered ID as RGBA, or nothing for an
  unknown ID. A host that draws with another toolkit (for example ImGui) reads
  its colors there, so its own parts follow the same theme.
- **Theme-type classes:** the body carries VS Code's type class (`vs`,
  `vs-dark`, `hc-black`, `hc-light`) and keeps `light` and `contrast` for host
  sheets written against them.

**`CLAUDE.md` token rules change accordingly:**
- Colors come only from `--vscode-*` variables.
- A part uses the color ID VS Code uses for the equivalent part.
- There are no literals and no `.light` rules.
- Metric tokens keep their names and take VS Code's values.

### Sizes

VS Code 1.148.0, classic layout. Metric tokens carry these values. Sizes that
only C++ geometry uses stay named `constexpr` values.

| Part | Value |
|---|---|
| Base text | 13 px; line height 1.4 |
| Section headers, panel tabs | 11 px uppercase |
| Status bar text | 12 px |
| Corner radii | 2, 4, 6, 8 and 12 px (`cornerRadius` xSmall, small, medium, large, xLarge) |
| Shadows | `lg` = 0 0 12px at 14 % black; `xl` = 0 0 20px at 15 % black |
| Activity bar | 48 px wide; 48 × 48 items; 24 px icons; 2 px full-height active bar |
| Activity badge | 16 px tall, 9 px semibold text, radius 20, at top 24 / right 8 |
| Title bar | 35 px |
| Command center | 22 px tall, radius 6, 1 px border, width 38 % of the window up to 600 px, 14 px search icon |
| Side bar title | 35 px; label 11 px uppercase, normal weight, starting 20 px in; 22 px action buttons 4 px apart |
| View section header | 22 px; 11 px bold uppercase; 16 px chevron |
| List and tree rows | 22 px; 8 px indent per level; 16 px twistie; 16 px icon with 6 px gap |
| Row description | same line, 0.9 em, 70 % opacity, 0.5 em after the label |
| Editor tab strip | 35 px; tabs 10 px left padding, 120 px wide or wider to fit the label; 16 px close icon in a 28 px slot; 1 px active top border |
| Editor actions | right end of the tab strip; 22 px buttons, 16 px icons, 4 px apart, radius 6 |
| Breadcrumbs | 22 px; 13 px text; 16 px chevron separators |
| Panel title | 35 px; tabs 11 px uppercase, 10 px side padding; 1 px underline inset 10 px, 2 px above the bottom |
| Status bar | 22 px; items 5 px padding plus 3 px margin; 16 px icons |
| Quick Pick | 600 px or 62 % of the window, whichever is smaller; 6 px below the top when the command center shows; radius 12; `xl` shadow |
| Quick Pick rows | 22 px (44 px with a detail line); 30 px separators with 11 px labels; row radius 3 |
| Keybinding chips | 11 px, 3 × 5 px padding, radius 3, 1 px border |
| Context menus | radius 8, min width 160, 4 px vertical padding; 24 px items with radius 6 and 4 px side margins; 11 px separators; `lg` shadow |
| Toolbar buttons | 22 × 22, 16 px icon, radius 6; 1 × 16 px separators |
| Scrollbars | 10 px, square slider |
| Focus | 1 px solid `focusBorder` outline, inset 1 px (tabs inset 2 px) |
| Hover tooltip | radius 5, padding 4 × 8, `lg` shadow |
| Toasts | at most 450 px wide, radius 4, `lg` shadow, 18 px severity icon |

### States

- **Lists and trees:**
  - Selection, hover and focus are full-row fills.
  - Hover uses `list.hoverBackground`.
  - Selection uses `list.activeSelectionBackground` and `-Foreground` while the
    list has focus, and `list.inactiveSelectionBackground` otherwise.
  - The focused row draws a 1 px inset outline in `list.focusOutline` when the
    theme defines it.
  - The list itself never draws an outline.
- **Quick Pick rows:** a `quickInputList.focusBackground` fill with radius 3.
- **Menus:** a `menu.selectionBackground` fill.
- **Toasts:** no colored stripe. Severity shows as an 18 px icon in the
  notification icon color for that severity.
- **Activity bar:**
  - A 2 px full-height bar in `activityBar.activeBorder` sits on the edge facing
    the side bar.
  - The active icon uses `activityBar.foreground` and the others use
    `activityBar.inactiveForeground`.
  - Hover changes only the icon color.
- **Editor tabs:** the active tab has a 1 px top border in `tab.activeBorderTop`.
- **Panel tabs:** a 1 px underline in `panelTitle.activeBorder`.
- **Focus:** a 1 px solid outline in `focusBorder`, inset 1 px, on buttons,
  inputs and other tabbable elements.

### Icons

- **The font:**
  - Material Symbols Outlined, from google/material-design-icons at commit
    `10ecc14790612ca8fd164e3f4ffe9c16fc50d5b7`. It is Apache-2.0.
  - It is made static with fontTools at FILL 0, GRAD 0, opsz 20 and wght 300,
    then subset to a curated list kept in the repository.
  - The subset is vendored with the license and the generation script.
  - It is embedded in `workbench` and registered when the workbench starts.
- **Referencing icons** uses VS Code's own syntax, `$(name)`, with Material
  Symbols names (for example `$(search)`).
  - **Glyph fields:** a glyph string `$(name)` renders that icon. This works
    wherever a host already passes a glyph: controls, activity items and view
    header items. An unknown name throws
    `std::invalid_argument("Unknown icon: <name>")` where it is registered.
  - **Labels:** inside label text, `$(name)` renders the icon inline, as in VS
    Code's status bar, so one item can carry several icons. This covers status
    items, which have no glyph field. In a label, an unknown name renders as
    the literal text.
  - **Extension manifests:** version 7 adds an optional `activityIcon` (a
    Material Symbols name) beside the one-letter `activityGlyph`. Versions 1–6
    load unchanged.
- **Sizes:**
  - 16 px everywhere;
  - 24 px in the activity bar;
  - 14 px for the command center's search icon;
  - 18 px in toasts.
- **Built-in glyphs that become icons:** close, chevrons, more, check, search,
  the palette button, twisties and breadcrumb separators.

### Structure

1. **Command center.**
   - It becomes one pill with a search icon and its label.
   - The palette action stays as a trailing icon button inside the pill, so both
     `CommandCenterAction` values remain.
2. **Side bar.**
   - One 35 px title row shows the active container's title, with its actions on
     the right.
   - A stacked container shows its views as collapsible sections.
   - A tabbed container shows its views as one row of tabs in the title row, the
     way VS Code's panel shows its views. The tabs are 11 px uppercase labels,
     and the active one has a 1 px underline.
   - Both presentations, the saved layout format and manifest version 5's
     `presentation` field stay as they are.
   - With the activity bar on top or hidden, the title row shows the
     containers' icons instead, with a 1 px underline on the active one, as VS
     Code does.
3. **Lists.**
   - No border.
   - One-line rows, with the description on the same line.
   - Progress rows and badges keep their behavior.
4. **Breadcrumbs.** One line; items shrink and their labels end in an ellipsis.
5. **Editor actions.**
   - Editor tab headers carry trailing actions at the right end of the tab
     strip.
   - Notes stops placing a separate toolbar row.
6. **Shadows.**
   - Quick Pick uses `xl`; menus, tooltips and toasts use `lg`.
   - They render through RmlUi's `box-shadow` on the OpenGL renderer.
   - The Dawn renderer warns once, until its follow-up lands.
7. **Scrollbars:** colors from `scrollbarSlider.*`.

### Custom title bar (Windows)

VS Code's standard on Windows is a custom title bar
(`window.titleBarStyle: custom`).

- **Opting in:** a host opts in with `Options::title_bar = TitleBar::Custom`. The
  default stays `TitleBar::Native`, so no existing host's window changes behavior
  until it adopts the bar.
  - Notes, the example and the studio opt in.
  - The downstream host adopts it in its own plan.
- **Layout,** in one 35 px bar painted in `titleBar.activeBackground`, from left
  to right:
  - the host's app icon (16 px in a 35 px slot);
  - the menu bar;
  - the command center pill, centered;
  - optional layout controls (22 px buttons);
  - the window controls: minimize, maximize or restore, and close. Each is 46 px
    wide with a 16 px icon. Hover fills are 10 % white (10 % black in light
    themes), and the close button's is VS Code's red at 90 %.
- **Window frame:**
  - The workbench subclasses the GLFW window's procedure to extend the client
    area over the caption (`WM_NCCALCSIZE`).
  - It answers `WM_NCHITTEST`:
    - resize edges and corners within the system's frame size for the window's
      DPI;
    - the bar's empty space as caption, so dragging, double-click to maximize
      and Aero Snap work;
    - the maximize button as the maximize button, so the Windows 11 snap-layout
      flyout appears;
    - every interactive element as client area.
  - When the window is maximized, the client area is inset by the frame size.
  - The DWM frame keeps its shadow, and its border follows the theme type.
  - The system menu (Alt+Space) and Alt+F4 keep working.
- **Menu bar:**
  - The host's menus move into the title bar, as in VS Code. Top-level menus
    come from the host as titles bound to `ActionRegistry` surfaces (for
    example "File" to `menubar.file`).
  - A menu opens as the workbench's existing menu presentation, anchored under
    its title.
  - Alt focuses the menu bar, the arrow keys move between menus, and Escape
    leaves.
  - Without a custom title bar, a host can still place the same menu bar in its
    own top region.
- **Accessibility:** the window controls and menu titles are UI Automation
  buttons, with names from the host's `Translate` callback.
- **Other platforms:** the custom bar falls back to the native title bar on
  Linux and macOS in this pass.

## Testing

**Headless tests** cover the theme engine:
- each transform, against values worked out from VS Code's formulas;
- Dark 2026 and Light 2026 resolved values for a sample of IDs, equal to VS
  Code's values;
- JSONC comments and trailing commas;
- include order and overriding;
- `"default"`;
- invalid colors and diagnostics;
- extension folders and `uiTheme`.

**Example `--check`:**
- pixel checks against the built-in themes: title bar, side bar, editor,
  selected row, focus outline;
- at a selected row's left edge, the pixel equals the row's fill, so there is
  no rail;
- an icon renders at 16 px and 24 px;
- loading a fixture VS Code theme recolors those pixels;
- customizations override the theme.

**Title bar:**
- **Headless:** the hit-test mapping is a pure function from a point, the
  window size, the DPI frame size and the interactive rectangles to a region.
  Unit tests cover:
  - edges and corners;
  - the caption;
  - each window control;
  - interactive elements;
  - the maximized inset.
- **Example `--check` on Windows,** with a hidden window that opts in:
  - the client area covers the former caption;
  - `WM_NCHITTEST` sent to its own window returns the expected regions;
  - the window-control commands minimize and restore the window;
  - the menu bar opens a menu that lists its surface's actions.

**Other suites:**
- Notes `--check` is updated for side-bar sections and editor actions in the
  tab strip.
- The GPU slice's Dawn pixel tests take the new built-in colors.
- `design_tokens_literals` keeps checking every embedded sheet, including new
  ones.

## Left to the builder

- The generator script and the final list of color IDs. Start from the IDs the
  parts above use.
- The high-contrast mapping from system colors to color IDs.
- How the rebuilt theme sheet reaches live documents.
- The curated icon list beyond the built-in icons.
- Whether 24 px icons need an opsz 24 instance. Judge by rendered stroke width
  next to the 16 px icons.
- The migration order, keeping every commit green.
- The window-procedure subclassing mechanism (`SetWindowSubclass` or a stored
  previous procedure). It must chain to GLFW's procedure for every message it
  does not answer.

## Calls made in this design (open to correction)

- **Tabbed side-bar containers stay,** drawn as one row of view tabs in the
  title row. Removing them would break saved layouts, manifest version 5 and
  existing hosts.
- **Icons use VS Code's `$(name)` syntax** in glyphs and labels. Manifest
  version 7 adds `activityIcon`.
- **The custom title bar is opt-in,** with the native bar as the default, so no
  host's window changes behavior until it adopts the bar. The repository's own
  apps opt in.
- **The menu bar moves into the custom title bar,** fed by `ActionRegistry`
  surfaces, as VS Code does.
- **The body keeps its `light` and `contrast` classes, and
  `--workbench-contrast-*` stays,** so the downstream host's sheet works until
  its migration plan lands.
