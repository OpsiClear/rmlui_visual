# VS Code Visual Parity Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** The workbench looks and behaves like VS Code 1.148.0, loads VS Code color themes natively, draws Material
Symbols icons on VS Code's grid, and on Windows can draw VS Code's custom title bar.

**Architecture:** Four tracks.
- **Themes (A):** a headless theme engine in `model` resolves VS Code color IDs through VS Code's own default rules.
  A loader in `extensions` reads VS Code theme files and theme extensions. The workbench writes the resolved colors as
  `--vscode-*` variables.
- **Icons (B):** a Material Symbols subset is embedded in `workbench`, and glyphs and labels resolve `$(name)` to it.
- **Title bar (C):** a pure hit-test model drives a Win32 custom frame, which holds the command center, the window
  controls and a menu bar.
- **Restyle (D):** moves every embedded sheet onto VS Code's IDs, sizes and states, and fixes the structural parts.

**Tech Stack:** C++17, RmlUi (pinned), GLFW, Win32 (DWM, window subclassing), nlohmann_json, Python with fontTools
run through `uv run` (development-time generators only), CMake, CTest.

**Spec:** `docs/superpowers/specs/2026-11-30-vscode-visual-parity-design.md` (approved). It depends on the GPU slice
(`docs/superpowers/plans/2026-11-30-gpu-slice.md`), whose Dawn pixel tests this plan updates.

## Execution and parallelism

- **Integration branch:** `vscode-parity`, created from `gpu-slice` once the GPU plan's two chains have merged. The
  final `gpu-slice` merges in again before Task D8.
- **Lanes:** each lane is a worktree under `.worktrees/` (git-ignored) on its own branch from `vscode-parity`. Each
  worktree builds its own `build/`, `build-notes/` and `build-dawn/`.
  - Inside a lane, tasks run in order.
  - A finished task merges into `vscode-parity`.
  - Before a task whose prerequisites live in another lane, the lane merges `vscode-parity` in.

| Task | Needs | Lane (branch) |
|---|---|---|
| A1 | — | `parity-themes` |
| A2 | A1 | `parity-themes` |
| A3 | A1 | `parity-loader` (parallel with A2) |
| A4 | A2, A3 | `parity-themes` |
| B1, then B2, then B3 | — | `parity-icons` |
| C1 | — | `parity-titlebar` |
| C2 | C1, B2, D2 | `parity-titlebar` |
| C3 | C2, B3 | `parity-titlebar` |
| D1 | — | `parity-restyle` |
| D2 | D1, A4 | `parity-restyle` |
| D4, then D5, then D6 | D2, B2 | `parity-restyle` |
| D3, then D7 | D2, B2 | `parity-states` |
| D8 | all | `vscode-parity` |

The first wave is A1, B1, C1 and D1. The critical path is A1, A2, A4, D2, D4, D5, D6 and D8. Lanes that run at the
same time edit different regions of `default_stylesheet.hpp`, `workbench.cpp` and `examples/notes/notes.cpp`. The
controller resolves conflicts at each merge and runs `VERIFY` on the merged result.

## Global Constraints

- **Language and dependencies:**
  - C++17, with RmlUi pinned at the current revision.
  - No new runtime dependency.
  - Generators are Python, run with `uv run`. Their outputs are committed, and the build never runs them.
- **References:**
  - VS Code 1.148.0 (commit `661626d0e72f97806550790a98fb87116c9db825`) is the only source for color defaults,
    built-in themes and sizes.
  - Material Symbols Outlined comes from google/material-design-icons at commit
    `10ecc14790612ca8fd164e3f4ffe9c16fc50d5b7`. It is made static at FILL 0, GRAD 0, opsz 20 and wght 300.
- **Token rules,** which apply in full from Task D2 on:
  - Embedded RCSS reads colors only from `--vscode-<id>` variables, each named after a VS Code color ID with `.`
    replaced by `-`.
  - The exceptions are the few values VS Code hard-codes in its CSS: `--vscode-shadow-lg` and `--vscode-shadow-xl`
    (VS Code's own variable names), and `--window-control-hover` and `--window-close-hover`. They are defined in
    C++ next to the other tokens.
  - Sizes come only from metric tokens. Existing metric tokens keep their names, because host sheets read them, and
    take VS Code's values. New sizes get new tokens.
  - There are no literal colors or `dp` lengths and no `.light` rules in embedded sheets.
  - High-contrast rules may be scoped by the classes `hc-black`, `hc-light` or `contrast`.
- **Compatibility:**
  - `Options::title_bar` defaults to `TitleBar::Native`.
  - The body keeps its `light` and `contrast` classes.
  - The `--workbench-contrast-*` variables stay under high contrast.
  - Metric tokens the library stops using stay defined.
  - Saved layouts (version 3) and manifests (versions 1–6) load unchanged.
  - Public changes are additions.
- **States:** no left accent rails anywhere except the activity bar's 2 px full-height indicator.
- **Licenses:**
  - Material Symbols is Apache-2.0.
  - VS Code-derived data is MIT.
  - Both notices ship through `cmake/InstallNotices.cmake`.
- **Checks:** the example and Notes `--check` modes pass after every task, and CTest passes in `build/` and in the
  lane's `build-dawn/`. GPU tests pass, not skip.
- **Code style:** follow `CLAUDE.md` "Code style". Built-in user-visible strings are full sentences and go through
  the host's `Translate`.
- **Public repository:**
  - no personal absolute paths;
  - no downstream host names;
  - no AI co-author trailers;
  - commit messages read `<area>: <summary>`.

Commands use the GPU plan's shell variables (`CM`, `CT`, `F`, `SDK`) and its `VERIFY` and `VERIFY_DAWN` blocks, run
from the lane's worktree. In a nested worktree, set `SDK` by absolute path to the staged SDK, and never commit that
path. Line numbers below are approximate; function names are the anchors.

## Review Focus

1. **Translucent theme colors.** VS Code themes use `#RRGGBBAA` everywhere (Dark 2026's `list.hoverBackground` is
   `#FFFFFF14`). They must blend over what is beneath, not render opaque or be dropped. Test: Task A4,
   `translucent_colors_blend`.
2. **Theme files that loop or point nowhere.** An `include` cycle or a missing included file returns an error, never
   a hang or a crash. Test: Task A3, `include_cycle_and_missing_file_fail`.
3. **A maximized window.** The client area insets by the frame size so nothing draws off-screen, and the resize edges
   disappear. Tests: Task C1, `maximized_has_no_resize_edges`; Task C2, `maximized_client_area_insets`.
4. **High DPI.** At scale 2, the title bar height and the resize border use the window's DPI. Test: Task C1,
   `scaled_geometry_hits`.
5. **A narrow window.** The title bar collapses menus into one overflow menu and shortens the command center. It
   never overlaps the window controls. Test: Task C3, `narrow_title_bar_keeps_controls_clear`.

---

### Task A1: Color math and resolution (`model`)

**Files:**
- Create: `core/model/include/rmlui_visual/color_theme.hpp`, `core/model/src/color_theme.cpp`
- Modify: `core/model/CMakeLists.txt`, `tests/CMakeLists.txt`
- Test: `tests/color_theme_test.cpp` (CTest `color_theme`)

**Interfaces — produces:**

```cpp
enum class ColorThemeType { Dark, Light, HighContrastDark, HighContrastLight };

// Straight (not premultiplied) RGBA: channels 0-255, alpha 0-1, as VS Code's Color.
struct ThemeColor {
    double r = 0, g = 0, b = 0, a = 1;
    bool operator==(const ThemeColor&) const;  // exact channel comparison after rounding to 8 bits
    bool operator!=(const ThemeColor&) const;
};
// #RGB, #RGBA, #RRGGBB or #RRGGBBAA; anything else is nullopt.
std::optional<ThemeColor> parse_theme_color(std::string_view text);
// Always "#rrggbbaa", lower case, channels rounded to the nearest integer.
std::string css_color(const ThemeColor& color);

// A VS Code ColorValue: nothing, a literal, a reference to another ID, or a transform.
struct ColorValue;
ColorValue no_color();
ColorValue literal(ThemeColor color);
ColorValue reference(std::string id);
ColorValue darken(ColorValue value, double factor);
ColorValue lighten(ColorValue value, double factor);
ColorValue transparent(ColorValue value, double factor);
ColorValue opacity(ColorValue value, double opacity);
ColorValue opaque(ColorValue value, ColorValue background);
ColorValue one_of(std::vector<ColorValue> values);
ColorValue less_prominent(ColorValue value, ColorValue background, double factor, double transparency);
ColorValue if_defined_then_else(std::string id, ColorValue then, ColorValue otherwise);
ColorValue mix(ColorValue color, ColorValue with, double ratio = 0.5);

struct ColorDefaults { ColorValue dark, light, high_contrast_dark, high_contrast_light; };

class ColorRegistry {
    // private: ordered map of id -> ColorDefaults
public:
    void add(std::string id, ColorDefaults defaults);  // a duplicate ID throws std::invalid_argument
    bool contains(std::string_view id) const;
    std::vector<std::string> ids() const;
};

struct ColorTheme {
    std::string label;
    ColorThemeType type = ColorThemeType::Dark;
    std::map<std::string, ThemeColor, std::less<>> colors;
};
using ColorCustomizations = std::map<std::string, ThemeColor, std::less<>>;
using ResolvedColors = std::map<std::string, ThemeColor, std::less<>>;

// VS Code's lookup order per ID: customizations, then the theme's colors, then the registry default for the theme's
// type. IDs that resolve to no color are absent. Reference cycles resolve to no color.
ResolvedColors resolve_colors(const ColorRegistry& registry, const ColorTheme& theme,
    const ColorCustomizations& customizations = {});
```

- [ ] **Step 1: Write the failing tests**

The transforms port `src/vs/platform/theme/common/colorUtils.ts` and `src/vs/base/common/color.ts` at 1.148.0. The
`mix` and `less_prominent` cases derive their expectations in a comment from the ported formula.

```cpp
{"parses_vscode_hex_forms", [] {
    check(parse_theme_color("#abc") == ThemeColor{170, 187, 204, 1}, "#RGB");
    check(css_color(*parse_theme_color("#AABBCCDD")) == "#aabbccdd", "#RRGGBBAA round trip");
    check(!parse_theme_color("abc") && !parse_theme_color("#ab") && !parse_theme_color("#gggggg"), "invalid forms");
}},
{"transforms_match_vscode", [] {
    // A registry with literal sources and one ID per transform, resolved for a Dark theme:
    // transparent(#ffffff, 0.5) -> #ffffff80; darken(#808080, 0.5) -> #404040ff; lighten(#404040, 0.5) -> #606060ff;
    // opaque(#ffffff40, #000000) -> #404040ff; one_of(no_color, ref(a)) -> a; if_defined_then_else(x, a, b) -> b when
    // x is unset and a when the theme sets x; mix and less_prominent per the formula comment.
}},
{"lookup_order_and_types", [] {
    // An ID with dark #111111 and light #eeeeee: a Light theme resolves #eeeeee; a theme color overrides the
    // default; a customization overrides the theme color.
}},
{"cycles_resolve_to_nothing", [] {
    // a = reference(b), b = reference(a): neither appears in resolve_colors()'s result, and the call returns.
}},
```

- [ ] **Step 2: Build and confirm the failure** — `color_theme.hpp` is not found.
- [ ] **Step 3: Implement.** `ColorValue` is a small tagged value: the kind, the color, the ID, and a shared pointer
  to the transform's operands. Resolution memoizes per call and marks IDs in progress to break cycles.
- [ ] **Step 4: Verify** — `ctest -R color_theme` passes 4 cases; `VERIFY` passes.
- [ ] **Step 5: Commit** — `model: VS Code color values, transforms and theme resolution`

---

### Task A2: VS Code color data and built-in themes (`model`, generated)

**Files:**
- Create: `tools/vscode_themes/generate.py`, `tools/vscode_themes/color_ids.txt`, `tools/vscode_themes/README.md`
- Create (generated, committed): `core/model/src/vscode_color_registry.cpp`, `core/model/src/vscode_builtin_themes.cpp`
- Create: `third_party/vscode/LICENSE.txt` (VS Code's MIT license)
- Modify: `core/model/include/rmlui_visual/color_theme.hpp`, `core/model/CMakeLists.txt`,
  `cmake/InstallNotices.cmake`
- Test: `tests/color_theme_test.cpp`

**Interfaces — produces:**

```cpp
// The registered defaults of every VS Code color ID listed in tools/vscode_themes/color_ids.txt.
const ColorRegistry& vscode_color_registry();
enum class BuiltinTheme { Dark2026, Light2026, HighContrastDark, HighContrastLight };
// The theme's own colors after following its include chain, as VS Code 1.148.0 ships it.
const ColorTheme& builtin_color_theme(BuiltinTheme theme);
```

**Generator:**
- It reads a local checkout of VS Code at tag 1.148.0, whose path is an argument. A shallow clone works.
- It parses every `registerColor(...)` call under `src/vs`, including:
  - the transform helpers;
  - a single default that applies to all four types;
  - `Color.white`, `Color.black`, `Color.transparent` and `Color.fromHex(...)`;
  - `null`.
- It follows identifier references to other registrations, and it pulls in every ID that a listed default depends
  on.
- It resolves `extensions/theme-defaults/themes/2026-dark.json`, `2026-light.json`, `hc_black.json` and
  `hc_light.json` through their include chains, with JSONC rules.
- It writes the two `.cpp` files with a header naming the tag and commit. An ID or construct it cannot translate
  fails the run and names it.

`color_ids.txt` lists every ID in Task D2's mapping table, plus these:
- `notificationsErrorIcon.foreground`, `notificationsWarningIcon.foreground` and `notificationsInfoIcon.foreground`;
- `editorHoverWidget.*`;
- `progressBar.background`.

- [ ] **Step 1: Write the failing test**

```cpp
{"builtin_themes_match_vscode", [] {
    const auto dark = resolve_colors(vscode_color_registry(), builtin_color_theme(BuiltinTheme::Dark2026));
    const auto is = [&](const char* id, const char* hex) { return dark.at(id) == *parse_theme_color(hex); };
    check(is("editor.background", "#121314") && is("sideBar.background", "#191A1B"), "Dark 2026 surfaces");
    check(is("titleBar.activeBackground", "#191A1B") && is("statusBar.background", "#191A1B"), "Dark 2026 bars");
    check(is("list.activeSelectionBackground", "#FFFFFF22") && is("list.hoverBackground", "#FFFFFF14"), "lists");
    check(is("focusBorder", "#3994BCB3") && is("tab.activeBorderTop", "#3994BC"), "accents");
    check(is("button.background", "#297AA0") && is("foreground", "#bfbfbf"), "button and text");
    const auto light = resolve_colors(vscode_color_registry(), builtin_color_theme(BuiltinTheme::Light2026));
    check(light.at("sideBar.background") == *parse_theme_color("#FAFAFD"), "Light 2026 side bar");
    check(light.at("button.background") == *parse_theme_color("#0069CC"), "Light 2026 button");
    // Every ID in color_ids.txt is registered. contrastBorder resolves in both high-contrast themes and is absent
    // from Dark 2026, as in VS Code.
}},
```

- [ ] **Step 2: Build and confirm the failure** — `vscode_color_registry` is undeclared.
- [ ] **Step 3: Write and run the generator** —
  `uv run tools/vscode_themes/generate.py <vscode-checkout> core/model/src`.
- [ ] **Step 4: Verify** — `color_theme` passes 5 cases. A second run of the generator leaves the generated files
  unchanged. `VERIFY` passes.
- [ ] **Step 5: Commit** — `model: VS Code 1.148 color defaults and built-in themes`

---

### Task A3: Theme loader (`extensions`)

**Files:**
- Create: `core/extensions/include/rmlui_visual/color_theme_loader.hpp`, `core/extensions/src/color_theme_loader.cpp`
- Create fixtures under `tests/theme_fixtures/`:
  - `base.jsonc`, with comments, a trailing comma and `"colors"`;
  - `child.json`: `include` base, override one ID, set another to `"default"`, set one to `"#12"`;
  - `broken.json`, with a syntax error;
  - `loop_a.json` and `loop_b.json`, which include each other;
  - `missing.json`, which includes `nowhere.json`;
  - `ext/package.json`, with `contributes.themes` entries whose `uiTheme` values are `vs`, `vs-dark`, `hc-black`,
    `hc-light`, and missing.
- Modify: `core/extensions/CMakeLists.txt`, `tests/CMakeLists.txt`
- Test: `tests/theme_loader_test.cpp` (CTest `theme_loader`)

**Interfaces — consumes** A1. **Produces:**

```cpp
struct ColorThemeLoad {
    std::optional<ColorTheme> theme;   // absent when the file cannot be loaded
    std::string error;                 // why it failed, a full sentence
    std::vector<std::string> diagnostics;  // invalid color strings and other recoverable problems
};
// VS Code's loader rules: JSONC, include first (relative to the including file, at most 16 deep), later files win per
// ID, "default" deletes, non-strings ignored, an invalid color becomes red with a diagnostic. Never throws for file
// content.
ColorThemeLoad load_color_theme(const std::filesystem::path& file, ColorThemeType type, std::string label = {});

struct ThemeContribution {
    std::string id, label;
    ColorThemeType type = ColorThemeType::Dark;   // from uiTheme; missing means Dark
    std::filesystem::path file;                   // absolute
};
struct ThemeExtension {
    std::vector<ThemeContribution> themes;
    std::string error;
};
ThemeExtension read_theme_extension(const std::filesystem::path& folder);
```

- [ ] **Step 1: Write the failing tests**

```cpp
{"jsonc_include_and_default", [] {
    // child.json: the included base color is present, the overridden ID has the child's value, the "default" ID is
    // absent, "#12" is red (#ff0000ff) with one diagnostic naming it, and type and label are as passed.
}},
{"syntax_errors_reject", [] {
    // broken.json: theme is absent and error is not empty.
}},
{"include_cycle_and_missing_file_fail", [] {
    // loop_a.json and missing.json: each returns an error without hanging.
}},
{"theme_extensions_map_ui_theme", [] {
    // ext/: five contributions with types Light, Dark, HighContrastDark, HighContrastLight, Dark, in order,
    // absolute files.
}},
```

- [ ] **Step 2: Build and confirm the failure** — `color_theme_loader.hpp` is not found.
- [ ] **Step 3: Implement.**
  - Use nlohmann_json's comment support.
  - Accept trailing commas: use the library's option if the pinned version has one, else strip them outside string
    literals before parsing.
- [ ] **Step 4: Verify** — `theme_loader` passes 4 cases; `VERIFY` passes.
- [ ] **Step 5: Commit** — `extensions: load VS Code color themes and theme extensions`

---

### Task A4: Apply themes in the workbench

**Files:**
- Modify: `core/workbench/include/rmlui_visual/workbench.hpp`, `core/workbench/src/workbench.cpp` (`Workbench::reload`
  and `Workbench::update`, where the `light` class and `apply_contrast` are applied today)
- Modify: `core/workbench/src/design_tokens.cpp` and `.hpp` (the sheet becomes metrics plus resolved colors),
  `core/workbench/src/quick_pick_view.cpp` (`markup()` and `present()` use the same sheet),
  `core/workbench/src/contrast_stylesheet.cpp`, `README.md`
- Test: `examples/workbench.cpp`, plus updated color assertions in `examples/notes/notes.cpp` and
  `tests/gpu_dawn_test.cpp`

**Interfaces — consumes** A1, A2 and A3. **Produces** (on `Workbench`):

```cpp
// Null returns to the built-in themes, where Frame::light picks Light 2026 or Dark 2026.
void set_color_theme(std::shared_ptr<const ColorTheme> theme);
// The equivalent of VS Code's workbench.colorCustomizations; replaces the previous set.
void set_color_customizations(ColorCustomizations colors);
// The active theme's resolved color for a registered ID; nullopt for an unknown ID or no color.
std::optional<ThemeColor> theme_color(std::string_view id) const;
// Metric tokens and the active theme's --vscode-* variables, for hosts' own documents.
const std::string& theme_stylesheet() const;
```

**Sheet:**
- `body { … }` holds the metric tokens and one `--vscode-<id>: <css_color>;` line for every registered ID. An ID
  with no color is written as `#00000000`, so a missing border draws nothing, as in VS Code.
- The body classes follow the theme type:
  - `vs` for light;
  - `vs-dark` for dark;
  - `hc-black` for high-contrast dark;
  - `hc-light` for high-contrast light;
  - `light` only for the light type;
  - `contrast` for both high-contrast types.
- A change of theme, customizations, `Frame::light` or `Frame::contrast` rebuilds the sheet. It reaches the live
  workbench and Quick Pick documents without reloading them, and the sheet stays first in the cascade, so host
  sheets still override any variable in `body { … }`.

**Bridge until Task D2:** the old role tokens are written with the resolved colors of their VS Code counterparts:

| Role token | VS Code ID | Role token | VS Code ID |
|---|---|---|---|
| `--color-bg` | `editor.background` | `--color-accent` | `focusBorder` |
| `--color-surface` | `sideBar.background` | `--color-accent-wash` | `list.activeSelectionBackground` |
| `--color-surface-rail` | `activityBar.background` | `--color-accent-fill` | `button.background` |
| `--color-hover` | `list.hoverBackground` | `--color-on-accent-fill` | `button.foreground` |
| `--color-border` | `sideBar.border` | `--color-on-badge` | `badge.foreground` |
| `--color-border-strong` | `input.border` | `--color-warning` | `editorWarning.foreground` |
| `--color-fg` | `foreground` | `--color-danger` | `errorForeground` |
| `--color-fg-muted` | `descriptionForeground` | `--color-scrollbar` / `-active` | `scrollbarSlider.background` / `.activeBackground` |

**High contrast:**
- `Frame::contrast` wins over a host theme, as VS Code's `window.autoDetectHighContrast` does.
- It selects HighContrastDark when the window color's relative luminance is below 0.5, and HighContrastLight
  otherwise.
- It then applies these customizations, after the host's:

| System color | VS Code IDs |
|---|---|
| `window` | `editor.background`, `sideBar.background`, `activityBar.background`, `panel.background`, `titleBar.activeBackground`, `statusBar.background`, `quickInput.background`, `menu.background`, `input.background` |
| `text` | `foreground`, `editor.foreground`, `sideBar.foreground`, `activityBar.foreground`, `statusBar.foreground`, `titleBar.activeForeground`, `input.foreground`, `contrastBorder` |
| `highlight` | `focusBorder`, `contrastActiveBorder`, `list.activeSelectionBackground`, `button.background` |
| `highlight_text` | `list.activeSelectionForeground`, `button.foreground` |
| `disabled_text` | `disabledForeground`, `descriptionForeground` |

`--workbench-contrast-*` stays as today.

- [ ] **Step 1: Write the failing checks** in `examples/workbench.cpp`:

```cpp
// verify_theme_pixels: the toolbar pixel equals theme_color("sideBar.background") in Dark 2026 (#191a1b), Light 2026
// (#fafafd) and high contrast (window #101010), then Dark 2026 again.
// verify_color_themes:
//   a theme file written at check time to a temporary directory ({"colors": {"sideBar.background": "#123456"}})
//   and loaded with load_color_theme recolors that pixel;
//   set_color_customizations({{"sideBar.background", #654321}}) wins over it;
//   theme_color("nope") is empty;
//   the body classes are "vs-dark" for Dark 2026, "vs light" for Light 2026, and "hc-black contrast" under the dark
//   contrast colors;
//   after set_color_theme, the token-override document's host sheet still wins for the variable it redefines;
//   translucent_colors_blend: a hovered collection row's pixel equals theme_color("list.hoverBackground") blended
//   over the background beneath the row, within 2 per channel.
```

  Notes' pixel assertions (tab hover, picker text and the progress fill, in `examples/notes/notes.cpp` at about lines
  1295, 1461-1462 and 1740-1745) compute their expectations from `workbench.theme_color()` instead of constants. So
  do the color expectations in `tests/gpu_dawn_test.cpp`, such as the dark surface `0x25, 0x25, 0x26`.
- [ ] **Step 2: Build and confirm the failure** — `set_color_theme` is not a member of `Workbench`.
- [ ] **Step 3: Implement** as described above. Write the README section "Color themes" in the host-facing voice.
- [ ] **Step 4: Verify** — `VERIFY` and `VERIFY_DAWN` pass.
- [ ] **Step 5: Commit** — `workbench: resolve VS Code color themes into --vscode-* variables`

---

### Task B1: Material Symbols font

**Files:**
- Create: `tools/material_symbols/subset.py`, `third_party/material-symbols/` containing:
  - `MaterialSymbolsOutlined-subset.ttf`, the static subset;
  - `LICENSE`;
  - `icons.txt`;
  - `codepoints.txt`;
  - `README.md`, with provenance and commands.
- Create: `cmake/EmbedBinary.cmake` (a generated C++ byte array), `core/workbench/include/rmlui_visual/icons.hpp`,
  `core/workbench/src/icons.cpp`
- Modify: `core/workbench/CMakeLists.txt`, `core/workbench/src/workbench.cpp` (`Workbench::start` registers the
  font), `cmake/InstallNotices.cmake`
- Test: `tests/icons_test.cpp` (CTest `icons`, links `rmlui_visual::workbench`)

**Interfaces — produces:**

```cpp
inline constexpr std::string_view icon_font_family = "Material Symbols";
// The codepoint of a Material Symbols name in the embedded subset; nullopt when the subset lacks it.
std::optional<char32_t> icon_codepoint(std::string_view name);
// The embedded subset (FontFace from workbench.hpp), for hosts that draw the same icons with another toolkit, such
// as Dear ImGui. The bytes live as long as the process.
FontFace icon_font();
```

**`icons.txt`:**
- menu, close, search, settings, more_horiz, more_vert, chevron_right, chevron_left, expand_more, expand_less, add,
  remove, check, undo, redo, folder, folder_open, description, extension, account_tree, view_sidebar, dock_to_bottom,
  dock_to_left, dock_to_right, splitscreen, palette, terminal, notifications, info, warning, error, filter_list,
  refresh, delete, edit, open_in_new, history, star, bookmark, visibility, visibility_off, lock, play_arrow, pause,
  stop, deployed_code, view_in_ar, 3d_rotation, layers, tune, schema, hub, keyboard, code, bug_report;
- minimize, crop_square, filter_none, push_pin, arrow_upward, arrow_downward.

**The script:**
1. subsets the variable font to those codepoints with `pyftsubset` (`--layout-features=` and `--no-hinting`);
2. pins FILL=0, GRAD=0, opsz=20 and wght=300 with `fonttools varLib.instancer --static`;
3. writes `codepoints.txt` in `name hex` format.

`Workbench::start` loads the embedded bytes with `Rml::LoadFontFace(..., icon_font_family, Normal, Normal, false)`
after the host's fonts. One instance serves every size; Task D8's hand check judges the 24 px stroke next to the
16 px icons.

- [ ] **Step 1: Write the failing test** — `icon_codepoint("search") == 0xEF7A`, `icon_codepoint("close") == 0xE5CD`,
  `icon_codepoint("minimize")` has a value, `icon_codepoint("not_an_icon")` is empty, and `icon_font()` has a
  nonzero size and the family `icon_font_family`.
- [ ] **Step 2: Build and confirm the failure** — `icons.hpp` is not found.
- [ ] **Step 3: Generate and implement** — `uv run tools/material_symbols/subset.py <material-design-icons checkout>`.
- [ ] **Step 4: Verify** — `icons` passes. `VERIFY` passes, since the example constructs workbenches and so loads the
  font.
- [ ] **Step 5: Commit** — `workbench: embed a Material Symbols subset`

---

### Task B2: `$(name)` icons in glyphs and labels; manifest version 7

**Files:**
- Create: `core/workbench/src/icon_markup.hpp`, `core/workbench/src/icon_markup.cpp`
- Modify: `core/workbench/src/workbench.cpp`:
  - `default_markup` (controls);
  - `render_activity`;
  - `HeaderMount::rebuild`;
  - `ActionBarMount::rebuild`;
  - `validate_options`.
- Modify: `core/workbench/src/status_bar_view.cpp` (labels), `core/workbench/src/quick_pick_view.cpp` (row labels),
  `core/workbench/src/default_stylesheet.hpp` (an `.icon` rule), `core/extensions/src/extensions.cpp` (manifest
  version and `activityGlyph` parsing), `core/extensions/include/rmlui_visual/extensions.hpp`, `README.md` (manifest
  version 7), `examples/notes/extensions/org.rmlui-visual.document-tools.rvis.json` (version 7,
  `activityIcon: "description"`)
- Test: `examples/workbench.cpp`, `tests/extensions_manifest_test.cpp` (CTest `extensions_manifest`)

**Interfaces — consumes** B1. **Produces:**

```cpp
// "$(name)" alone becomes an icon span; other text is escaped. An unknown name throws
// std::invalid_argument("Unknown icon: " + name).
std::string glyph_markup(std::string_view glyph);
// Each "$(name)" with a known name becomes an icon span; unknown names and "\$(" stay literal; the rest is escaped.
std::string label_markup(std::string_view label);
```

- The icon span is `<span class="icon" aria-hidden="true">&#x…;</span>`. The `.icon` rule sets the icon font,
  `font-size: var(--size-icon-s)` and a line height equal to the icon size. The activity bar's icons use
  `--size-icon-l`.
- Names match `[a-z0-9_]+`.
- **Where an unknown glyph throws:**
  - control glyphs, from `validate_options`, so the constructor throws;
  - container and header glyphs, from the `update` or `place_*` call that first renders them.
- **Manifest version 7:**
  - It accepts `container.activityIcon`, a Material Symbols name.
  - An unknown name is a manifest error: "An extension activity icon needs a known Material Symbols name."
  - Versions 1–6 load unchanged, and version 8 is rejected.
  - `ExtensionInfo` gains `std::string activity_icon`. `activity_destinations()` passes `$(name)` as the glyph when
    it is set.

- [ ] **Step 1: Write the failing checks.**

```cpp
// Example:
//   a toolbar Control with glyph "$(search)" renders a 16 px icon: inside its bounds some pixel differs from the
//   toolbar background, and no "$" text node exists in the button;
//   an activity item with glyph "$(search)" renders its icon 24 px tall: the icon span's box height is 24 × scale;
//   Options with glyph "$(nope)" makes the constructor throw std::invalid_argument "Unknown icon: nope";
//   a status item labelled "$(check) Ready" contains one .icon span and the text "Ready";
//   "$(nope) Ready" shows literally.
// extensions_manifest: a version 7 manifest with activityIcon "description" yields
//   activity_destinations()[0].glyph == "$(description)"; activityIcon "nope" is rejected with the message above;
//   apiVersion 8 is rejected.
```

- [ ] **Step 2: Build and confirm the failure** — `icon_markup.hpp` is not found.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Verify** — `VERIFY` and `ctest -R extensions_manifest` pass.
- [ ] **Step 5: Commit** — `workbench: $(name) icons in glyphs and labels; manifest version 7`

---

### Task B3: Icons for host documents

Added after the downstream host's migration plan surveyed its needs (ruling P17).

**Files:**
- Modify: `third_party/material-symbols/icons.txt` and the regenerated subset files,
  `core/workbench/src/workbench.cpp` (`Workbench::reload`, for controls in a host document),
  `core/model/include/rmlui_visual/quick_pick.hpp` (`CommandContribution`), `core/workbench/src/quick_pick_view.cpp`
  (menu rows), `README.md`
- Test: `tests/icons_test.cpp`, `examples/workbench.cpp`

**Interfaces:** `CommandContribution` gains `bool checked = false;`, appended as its last field.

**Behavior:**
- `icons.txt` gains fit_screen, restart_alt, save, note_add, link, content_copy, content_paste, download, upload,
  arrow_back, arrow_forward, select_all, deselect, arrow_selector_tool, rectangle, circle, pentagon, polyline,
  scatter_plot, shape_line, donut_large, image, format_shapes, check_circle and biotech. The generator reruns, and a
  name the pinned font lacks fails it.
- In a host's `DocumentFiles` document, a control element with no children renders its `Control::glyph` through
  `glyph_markup` when the document loads, so hosts write `$(name)` instead of codepoints. An element with children
  keeps the host's markup.
- A checked `CommandContribution` shows a 16 px `$(check)` in its menu row's leading slot. Unchecked rows keep the slot
  empty, so labels align, as in VS Code's menus.

- [ ] **Step 1: Write the failing checks:**
  - `icon_codepoint("biotech")` has a value;
  - a workbench with a custom document whose control element is empty, for a Control with glyph `$(search)`,
    renders one `.icon` span in it;
  - a view menu with one checked and one unchecked row shows exactly one `.icon` check, and both labels start at the
    same x.
- [ ] **Step 2: Build and confirm the failure** — `icon_codepoint("biotech")` is empty.
- [ ] **Step 3: Implement**, and rerun `uv run tools/material_symbols/subset.py` with the same input files.
- [ ] **Step 4: Verify** — `VERIFY` passes.
- [ ] **Step 5: Commit** — `workbench: host icon names, glyphs in host documents, checked menu rows`

---

### Task C1: Title bar hit testing (`model`)

**Files:**
- Create: `core/model/include/rmlui_visual/title_bar.hpp`, `core/model/src/title_bar.cpp`
- Modify: `core/model/CMakeLists.txt`, `tests/CMakeLists.txt`
- Test: `tests/title_bar_test.cpp` (CTest `title_bar`)

**Interfaces — produces** (`Rect` comes from `<rmlui_visual/accessibility.hpp>`):

```cpp
enum class TitleBarRegion { Client, Caption, Minimize, Maximize, Close,
    Left, Right, Top, Bottom, TopLeft, TopRight, BottomLeft, BottomRight };

// Physical pixels relative to the window's client origin after the caption is removed.
struct TitleBarGeometry {
    float width = 0, height = 0;   // client size
    float bar_height = 0;          // 35 px times the scale
    float resize_border = 0;       // the system frame size for the window's DPI
    bool maximized = false;
    Rect minimize, maximize, close;
    std::vector<Rect> interactive; // menus, the command center, layout controls
};
TitleBarRegion hit_test_title_bar(const TitleBarGeometry& geometry, float x, float y);
```

**Precedence:**
1. Resize edges and corners, unless maximized. A corner wins over an edge, within `resize_border` of both sides.
2. The window controls.
3. Interactive rectangles, which are Client.
4. Caption, for `y < bar_height`.
5. Client.

- [ ] **Step 1: Write the failing tests** — `edges_and_corners`, `controls_and_interactive_beat_caption`,
  `caption_below_bar_is_client`, `maximized_has_no_resize_edges` and `scaled_geometry_hits`. The last one uses
  scale 2: bar 70, border 16, and each point's expected region.
- [ ] **Step 2: Build and confirm the failure** — `title_bar.hpp` is not found.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Verify** — `title_bar` passes 5 cases.
- [ ] **Step 5: Commit** — `model: title bar hit testing`

---

### Task C2: Custom title bar and command center

**Files:**
- Create: `core/workbench/src/title_bar_frame.hpp`, `core/workbench/src/title_bar_frame.cpp` (Win32; a no-op on
  other platforms), `core/workbench/src/title_bar_stylesheet.hpp` (title bar and command center rules, prepended to
  every document, hosts' own `DocumentFiles` documents included, as the icon sheet is)
- Modify: `core/workbench/include/rmlui_visual/workbench.hpp`, `core/workbench/src/workbench.cpp`
  (`Workbench::place_command_center`, `command_center_control`), `core/workbench/src/default_stylesheet.hpp` (remove
  the command center rules), `core/workbench/src/design_tokens.cpp` (window-control tokens),
  `cmake/CheckDesignTokens.cmake` (scan the new sheet), `core/workbench/src/window_accessibility.cpp` (only if
  needed), `core/workbench/CMakeLists.txt` (link `dwmapi`), `examples/notes/notes.cpp`, `examples/workbench.cpp`
- Test: `examples/workbench.cpp` (`verify_custom_title_bar`, Windows only), `examples/notes/notes.cpp`

**Interfaces — consumes** C1, A4 and B2. **Produces:**

```cpp
enum class TitleBar { Native, Custom };
// In Options: TitleBar title_bar = TitleBar::Native;

struct TitleBarContent {
    std::string app_icon;                 // a glyph or "$(name)"; empty draws nothing
    CommandCenterLabels labels;
    bool quick_open_enabled = true, palette_enabled = true;
    std::vector<std::string> layout_controls;  // action IDs, drawn as 22 px icon buttons and reported by take_commands()
};
// Lays out the title bar across the top of the window and returns its height in logical pixels (35 × scale).
// With TitleBar::Native it draws the same bar inside the client area without window controls.
float place_title_bar(const TitleBarContent& content);
```

**Command center:**
- It is one pill, 22 px tall, with a 6 px radius (`--radius-l`) and a 1 px `commandCenter.border`.
- Inside it are a 14 px `$(search)` (`--size-icon-search`) and the label, then a trailing 22 px palette button,
  drawn as an icon, inside the same border.
- In the title bar it is centered and `min(38 % of the window, 600 px)` wide. Those two numbers are `constexpr`
  policy in C++.
- `place_command_center` draws the same pill in a host's slot. Both `CommandCenterAction` values stay.
- No ">" text remains.

**The Win32 frame**, active only with `TitleBar::Custom` on Windows:
- Subclass with `SetWindowSubclass`, chaining with `DefSubclassProc` for everything else. This keeps Alt+Space and
  Alt+F4 working.
- `WM_NCCALCSIZE`: remove the caption. When maximized, inset by the DPI frame size:
  `GetSystemMetricsForDpi(SM_CXSIZEFRAME) + SM_CXPADDEDBORDER`.
- `WM_NCHITTEST` uses `hit_test_title_bar`:
  - Caption maps to HTCAPTION.
  - Maximize maps to HTMAXBUTTON, which enables the snap-layout flyout. The click is handled on
    `WM_NCLBUTTONDOWN`/`UP`.
  - Minimize, close and interactive areas map to HTCLIENT, and the workbench handles their clicks.
  - Edges map to the HT edge codes.
- `DwmExtendFrameIntoClientArea` gets a 1 px top margin, which keeps the shadow.
- `DWMWA_USE_IMMERSIVE_DARK_MODE` follows the theme type.
- `SetWindowPos(SWP_FRAMECHANGED)` applies the frame at startup.

**Window controls:**
- Three retained buttons, each 46 px wide (`--size-window-control`) with a 16 px icon:
  - `$(minimize)`;
  - `$(crop_square)`, or `$(filter_none)` when maximized;
  - `$(close)`.
- Hover fills come from the theme sheet:
  - `--window-control-hover` is 10 % white in dark themes and 10 % black in light ones.
  - `--window-close-hover` is `rgba(232, 17, 35, 0.9)`.
- They act with `glfwIconifyWindow`, `glfwMaximizeWindow`/`glfwRestoreWindow` and `glfwSetWindowShouldClose`.
- They are exposed as UI Automation Buttons named through `Translate`: "Minimize", "Maximize"/"Restore", "Close".

- [ ] **Step 1: Write the failing check** (Windows, a hidden window, `title_bar = Custom`):
  - `client_covers_caption`: the client rect equals the window rect size;
  - `hit_test_messages`: `SendMessage(hwnd, WM_NCHITTEST, …)` at the caption, the maximize button, the close button
    and a left-edge point returns HTCAPTION, HTMAXBUTTON, HTCLIENT and HTLEFT;
  - `maximized_client_area_insets`: the `WM_NCCALCSIZE` result for a maximized window is inset by the frame size,
    checked by calling the frame's calculation helper directly;
  - `window_controls_are_accessible`: three Buttons named as above;
  - `command_center_is_one_pill`: one element holds both parts, and no ">" text exists in the document.

  The spec's check also asks the window-control commands to minimize and restore the window. That is not
  automated, because minimizing or restoring a hidden window shows it on the desktop. The human reviewer checks
  those clicks in Task D8.
- [ ] **Step 2: Build and confirm the failure** — `TitleBar` is not declared.
- [ ] **Step 3: Implement.** Notes and the example opt in with `TitleBar::Custom` and call `place_title_bar`. The
  studio follows in Task D8. Update Notes' command center assertions.
- [ ] **Step 4: Verify** — `VERIFY` passes on Windows.
- [ ] **Step 5: Commit** — `workbench: custom title bar and command center pill on Windows`

---

### Task C3: Menu bar

**Files:**
- Modify: `core/workbench/include/rmlui_visual/workbench.hpp`, `core/workbench/src/workbench.cpp`,
  `core/workbench/src/title_bar_stylesheet.hpp`, `examples/notes/notes.cpp` (File, Edit and View menus from
  `menubar.*` surfaces), `examples/workbench.cpp`, `README.md`
- Test: `examples/workbench.cpp`

**Interfaces — consumes** C2. **Produces:**

```cpp
struct MenuBarMenu { std::string id, title, surface; };   // surface: an ActionRegistry surface such as "menubar.file"
// In TitleBarContent: std::vector<MenuBarMenu> menus;
struct MenuBarRequest { std::string menu, surface; Rect anchor; };
// The menu the user opened this frame, in logical coordinates. The host opens it as it opens a view menu:
// open_quick_pick with QuickPickPresentation::Menu, then place_view_menu(items, anchor, limits) each frame.
std::optional<MenuBarRequest> take_menu_bar_request();
```

**Behavior:**
- Alt alone focuses the first menu title.
- Left and Right move between titles. While a menu is open, they also request the adjacent menu.
- Down or Enter requests the focused menu.
- Escape closes the open menu, or leaves the bar.
- When the bar is too narrow, the titles collapse into one `$(menu)` title whose request carries surface `menubar`.
  The host lists the top-level menus as submenus.
- Titles are UI Automation MenuItems, the role VS Code's menu bar exposes, and the open menu is a Menu. The spec
  says buttons; MenuItem lets screen readers announce the bar as a menu bar.

- [ ] **Step 1: Write the failing check:**
  - clicking "File" yields a request for `menubar.file`, anchored under its title;
  - the example host opens the request, and the menu lists the actions registered on `menubar.file`;
  - with that menu open, Right requests `menubar.edit`;
  - Escape closes it;
  - `narrow_title_bar_keeps_controls_clear`: at 360 logical px, the titles have collapsed into one, and no title or
    command center rectangle intersects the window controls.
- [ ] **Step 2: Build and confirm the failure** — `MenuBarMenu` is not declared.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Verify** — `VERIFY` passes.
- [ ] **Step 5: Commit** — `workbench: menu bar in the title bar`

---

### Task D1: VS Code sizes and type

**Files:**
- Modify: `core/workbench/src/design_tokens.cpp` (metric table), `core/workbench/src/default_stylesheet.hpp`,
  `core/workbench/src/quick_pick_view.cpp`, `core/workbench/src/status_bar_view.hpp`,
  `core/workbench/src/collection_view.cpp` (row pitch), `core/workbench/src/view_stack.cpp` (section header),
  `core/workbench/src/workbench.cpp` (the `HeaderMount` fitting constants)
- Test: `examples/workbench.cpp`, `examples/notes/notes.cpp`

The spec's Sizes table is the source.

**Existing tokens that change value:**

| Token | Value | Used for |
|---|---|---|
| `--size-control` | 22dp | toolbar and action buttons |
| `--size-scrollbar` | 10dp | scrollbars |
| `--size-menu-min` | 160dp | context menus |
| `--size-popup-max` | 450dp | toasts; Quick Pick gets its own token |
| `--font-micro` | 9dp | activity badge text |

- Each `--line-*` token stays its control's height minus the borders it carries.
- Unchanged and already VS Code's:
  - `--size-row` 22, `--size-rail` 48, `--size-icon-s` 16, `--size-icon-l` 24 and `--size-badge` 16;
  - `--font-caption` 11, `--font-small` 12, `--font-body` 13 and `--line-body` 18 (13 × 1.4);
  - `--radius-s` 2, `--radius` 4 and `--radius-l` 6;
  - `--border-indicator` 2.

**New tokens:**

| Token | Value | Used for |
|---|---|---|
| `--size-header` | 35dp | title bar, side bar title, editor tab strip, panel title |
| `--size-editor-tab` | 120dp | an editor tab's width; a longer label widens it |
| `--size-tab-close` | 28dp | the close slot in an editor tab |
| `--size-menu-item` | 24dp | context menu items |
| `--size-quick-pick` | 600dp | Quick Pick, at most 62 % of the window |
| `--size-quick-pick-separator` | 30dp | Quick Pick separators |
| `--size-window-control` | 46dp | window controls (Task C2) |
| `--size-icon-search` | 14dp | the command center's search icon |
| `--size-icon-toast` | 18dp | toast severity icons |
| `--radius-xl` | 8dp | context menus |
| `--radius-xxl` | 12dp | Quick Pick |
| `--radius-row` | 3dp | Quick Pick rows, keybinding chips |
| `--radius-hover` | 5dp | tooltips |

Paddings and gaps that the 2/4/8/12/16/24 spacing grid cannot express get role-named `--space-*` tokens. Examples
are `--space-tab` 10dp, status item padding 5dp, its 3dp margin, chip padding 3 × 5 and the 6dp icon gap.

**Sizes applied in this task:**
- **Editor tabs:**
  - the strip is 35 tall;
  - tabs have 10 px left padding, are 120 wide or wider to fit the label, and put a 16 px close icon in a 28 px
    slot.
- **Toolbars:** 22 × 22 buttons with a 16 px icon slot and radius 6 (`--radius-l`), and 1 × 16 separators.
- **Quick Pick:**
  - it is `min(600, 62 %)` wide, sits 6 px below the top when the command center shows, and has radius 12;
  - rows are 22 (44 with a detail line);
  - separators are 30, with 11 px labels.
- **Keybinding chips:** 11 px, 3 × 5 padding, radius 3, 1 px border.
- **Context menus:**
  - radius 8, min width 160, 4 px vertical padding;
  - 24 px items with radius 6 and 4 px side margins;
  - 11 px separators.
- **Tooltips:** radius 5 and padding 4 × 8.
- **Toasts:** at most 450 wide, radius 4.
- **Status bar:** 22 tall; items have 5 px padding plus a 3 px margin.
- **Activity badge:** 16 tall, 9 px semibold text, at top 24 and right 8.
- **Rows:** collection rows have a 22 px pitch, and stack section headers are 22.

- [ ] **Step 1: Write the failing checks:**
  - the example's toolbar button is 22 high;
  - a view menu with short items is 160 wide;
  - Quick Pick width at a 900 px frame is 558;
  - Notes' editor tab strip is 35 high and a single tab is 120 wide;
  - a stack section header is 22;
  - a one-line collection row pitch is 22;
  - the status bar is 22.

  Update Notes' size assertions in `examples/notes/notes.cpp` (about lines 1067-1104, 1114-1116, 1167, 1192-1211,
  1292, 1303, 1323, 1379-1383, 1408, 1429 and 1747-1754) and the example's default-menu comment (120dp becomes
  160dp). The token-override check keeps working with `--size-control: 40dp`.
- [ ] **Step 2: Build and confirm the failure** — the toolbar button is 28 high.
- [ ] **Step 3: Implement.** Update the `design_metric` callers and the C++ constants that mirror sizes.
  `refresh_design_metrics` covers the new tokens.
- [ ] **Step 4: Verify** — `VERIFY` and `VERIFY_DAWN` pass.
- [ ] **Step 5: Commit** — `workbench: VS Code sizes and type scale`

---

### Task D2: Colors onto VS Code IDs

**Files:**
- Modify: every embedded sheet (`default_stylesheet.hpp`, `status_bar_view.hpp`, `quick_pick_view.cpp`,
  `contrast_stylesheet.hpp`), `core/workbench/src/design_tokens.cpp` (remove the bridge and the role tokens),
  `cmake/CheckDesignTokens.cmake`, `CLAUDE.md` (token rules)
- Test: `examples/workbench.cpp`, `examples/notes/notes.cpp`, `tests/gpu_dawn_test.cpp`

**Mapping table:** each part reads exactly these IDs. Task C2 writes the title bar sheet with its row.

| Part | IDs |
|---|---|
| Activity bar | `activityBar.background`, `.foreground`, `.inactiveForeground`, `.activeBorder`, `.border`; badges `activityBarBadge.background`, `.foreground` |
| Title bar and command center | `titleBar.activeBackground`, `.activeForeground`, `.border`; `commandCenter.background`, `.foreground`, `.border`, `.activeBackground` |
| Side bar | `sideBar.background`, `.foreground`, `.border`; `sideBarTitle.foreground`; `sideBarSectionHeader.background`, `.foreground`, `.border` |
| Toolbars and action bars | `icon.foreground`, `toolbar.hoverBackground`, `toolbar.activeBackground` |
| Panel | `panel.background`, `panel.border`, `panelTitle.activeForeground`, `.inactiveForeground`, `.activeBorder` |
| Editor tabs | `editorGroupHeader.tabsBackground`, `.tabsBorder`; `tab.activeBackground`, `.inactiveBackground`, `.activeForeground`, `.inactiveForeground`, `.activeBorderTop`, `.border`, `.hoverBackground`; `editor.background` |
| Lists | `list.activeSelectionBackground`, `.activeSelectionForeground`, `.inactiveSelectionBackground`, `.hoverBackground`, `.focusOutline`, `.highlightForeground`; `tree.indentGuidesStroke`; `descriptionForeground` |
| Breadcrumbs | `breadcrumb.background`, `.foreground`, `.focusForeground`, `.activeSelectionForeground` |
| Status bar | `statusBar.background`, `.foreground`, `.border`; `statusBarItem.hoverBackground`, `.activeBackground`, `.errorBackground`, `.warningBackground` |
| Quick Pick | `quickInput.background`, `.foreground`; `quickInputList.focusBackground`, `.focusForeground`; `pickerGroup.border`, `.foreground`; `keybindingLabel.background`, `.foreground`, `.border`, `.bottomBorder`; `input.background`, `.foreground`, `.border`, `.placeholderForeground`; `widget.border` |
| Menus | `menu.background`, `.foreground`, `.selectionBackground`, `.selectionForeground`, `.border`, `.separatorBackground` |
| Toasts | `notifications.background`, `.foreground`, `.border`; `notificationToast.border`; `notifications{Error,Warning,Info}Icon.foreground` |
| Buttons | `button.background`, `.foreground`, `.hoverBackground`, `.secondaryBackground`, `.secondaryForeground` |
| Progress, badges, misc | `progressBar.background`, `badge.background`, `.foreground`, `focusBorder`, `disabledForeground`, `errorForeground`, `sash.hoverBorder`, `scrollbarSlider.background`, `.hoverBackground`, `.activeBackground`, `editorHoverWidget.background`, `.border`, `.foreground` |
| High contrast | `contrastBorder`, `contrastActiveBorder`, in rules scoped by `hc-black`, `hc-light` and `contrast` |

**The rule check:** `CheckDesignTokens.cmake` adds a failure for any `var(--color-` reference. It keeps rejecting
literals and `.light` selectors.

- [ ] **Step 1: Write the failing checks:**
  - every embedded sheet scans clean under the new rule, which fails before the migration;
  - the example's pixel checks compare each part against `theme_color()` of its ID: side bar, editor, status bar,
    Quick Pick background, selected row.
- [ ] **Step 2: Run and confirm the failure** — `design_tokens_literals` reports `var(--color-` hits.
- [ ] **Step 3: Implement.**
  - Migrate every rule.
  - Delete the role tokens and the bridge.
  - Rewrite `body.contrast` rules onto `contrastBorder` and `contrastActiveBorder` outlines, the way VS Code's
    high-contrast themes draw.
  - Rewrite the `CLAUDE.md` "Design tokens" section to the Global Constraints' token rules.
- [ ] **Step 4: Verify** — `VERIFY` and `VERIFY_DAWN` pass.
- [ ] **Step 5: Commit** — `workbench: embedded sheets read VS Code color IDs`

---

### Task D3: States without rails

**Files:**
- Modify: `core/workbench/src/default_stylesheet.hpp`, `core/workbench/src/quick_pick_view.cpp`,
  `core/workbench/src/status_bar_view.hpp`, `core/workbench/src/workbench.cpp` (`OverlayMount::rebuild` gains a
  severity icon)
- Test: `examples/workbench.cpp`

**States:**
- **Lists:**
  - full-row fills, with no border-left and no outline on the list itself;
  - hover `list.hoverBackground`;
  - selection `list.activeSelectionBackground` and `-Foreground` while the list has focus, and
    `list.inactiveSelectionBackground` otherwise;
  - the focused row gets a 1 px inset outline in `list.focusOutline`.
- **Quick Pick rows:** a `quickInputList.focusBackground` fill with radius 3 (`--radius-row`), and no border-left.
- **Menus:** a `list.hoverBackground` fill with `list.hoverForeground` text, as VS Code 1.148's menus draw it (ruling P24); `menu.selectionBorder` only for keyboard focus and high contrast.
- **Toasts:**
  - no stripe;
  - an 18 px `$(info)`, `$(warning)` or `$(error)` (`--size-icon-toast`) in its notification icon color, in a
    16 px slot, as VS Code lays it out.
- **Activity bar:**
  - a 2 px indicator in `activityBar.activeBorder` at the full 48 px item height, on the side facing the side bar;
  - the active icon in `activityBar.foreground` and the others in `.inactiveForeground`;
  - hover changes only the icon color.
- **Editor tabs:** a 1 px `tab.activeBorderTop`.
- **Status bar items:** a rectangular `statusBarItem.hoverBackground` fill.
- **Focus:** a 1 px `focusBorder` outline, inset 1 px (tabs 2 px), on buttons, inputs and other tabbable elements.

- [ ] **Step 1: Write the failing checks:**
  - `no_left_rails`: on a selected collection row and a selected Quick Pick row, the pixel 1 px inside the left edge
    equals the pixel at the row's center x on the same line (outside text);
  - `activity_indicator_full_height`: the indicator spans the item's top and bottom 2 px;
  - `toast_has_severity_icon`: a warning toast contains one `.icon` and no border-left;
  - `focus_outline`: a keyboard-focused toolbar button's edge pixel equals `focusBorder` blended over the toolbar
    background.
- [ ] **Step 2: Build and confirm the failure** — `no_left_rails` fails on the selected row's rail.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Verify** — `VERIFY` passes.
- [ ] **Step 5: Commit** — `workbench: VS Code selection, focus and indicator states`

---

### Task D4: Title rows, sections and view tabs

**Files:**
- Modify: `core/model/src/view_header.cpp` (`ViewHeader::present`),
  `core/model/include/rmlui_visual/view_header.hpp`, `core/model/src/workbench_layout.cpp` (`Top` no longer
  reserves a strip), `core/workbench/src/workbench.cpp` (`HeaderMount`, `render_activity`),
  `core/workbench/src/view_stack.cpp`, `core/workbench/src/widget_manager.cpp` (`present`),
  `core/workbench/src/default_stylesheet.hpp`, `README.md`
- Test: `examples/workbench.cpp`, `examples/notes/notes.cpp`

**Interfaces:** `ViewHeaderAction` gains `Title`, a non-interactive label item. Container items carry the container's
glyph in `ViewHeaderItem::glyph`.

**Behavior:** every area has one 35 px title row. `ViewHeader::present` reads the area and
`ViewLayout::activity_bar_position()`:
- **Primary side bar, activity bar on the side:** the title row shows a `Title` item with the active container's
  title, then its actions and the view menu on the right.
  - The title is 11 px uppercase, normal weight, starting 20 px in.
  - The action buttons are 22 px, 4 px apart.
  - There are no container tabs.
- **Primary side bar, activity bar on top or hidden:** the containers show in the title row as 16 px icons, with a
  1 px underline on the active one.
  - `WorkbenchLayout` no longer reserves a top strip for `ActivityBarPosition::Top`; its `activity_bar` rect is
    empty, as for Hidden.
- **Panel and secondary side bar:** the containers show as 11 px uppercase text tabs with 10 px side padding. The
  active one has a 1 px `panelTitle.activeBorder` underline, inset 10 px and 2 px above the bottom.
- **Tabbed containers** show their views as tabs of the same kind in the title row.
- **Stacked containers** show their views as sections with 22 px headers:
  - a `$(chevron_right)` or `$(expand_more)` twisty, then 11 px bold uppercase text;
  - order actions `$(arrow_upward)` and `$(arrow_downward)`, shown on hover or focus.
- **The view options row** (today's row 2) becomes a popup menu under the view-menu button, in the menu
  presentation. `ViewHeader` keeps its IDs and `invoke`, so hosts' dispatch stays the same.
- Layout version 3 and manifest `presentation` are unchanged.

- [ ] **Step 1: Write the failing checks:**
  - a primary side bar with two containers and the side activity bar presents one row, with a `Title` item and no
    container tab IDs;
  - with the activity bar on top, `WorkbenchLayout::activity_bar` is empty and the title row holds one icon per
    container;
  - a tabbed container's view tabs sit in the title row;
  - a stacked container's section headers are 22 high and show a chevron icon;
  - opening the view menu shows its options in a popup, not in a header row.

  Update Notes' header assertions.
- [ ] **Step 2: Build and confirm the failure** — `ViewHeaderAction::Title` is not declared.
- [ ] **Step 3: Implement.** Document the `Top` change in the README.
- [ ] **Step 4: Verify** — `VERIFY` passes.
- [ ] **Step 5: Commit** — `workbench: one VS Code title row per area, sections and view tabs`

---

### Task D5: Lists, breadcrumbs and built-in icons

**Files:**
- Modify: `core/workbench/src/collection_view.cpp` (row markup), `core/workbench/src/workbench.cpp`
  (`BreadcrumbsMount::rebuild`, `OverlayMount::rebuild`), `core/model/src/editor_tabs.cpp` (`editor_tab_header`
  glyphs), `core/workbench/src/widget_manager.cpp` (menu item glyphs), `core/workbench/src/default_stylesheet.hpp`,
  `cmake/CheckDesignTokens.cmake` (also scan `collection_view.cpp`)
- Test: `examples/workbench.cpp`, `examples/notes/notes.cpp`

**Behavior:**
- **Lists:**
  - no border;
  - one line per row, with the description inline after 0.5 em at 0.9 em size and 70 % opacity;
  - tree indent 8 px per level plus a 16 px twisty (`$(chevron_right)`/`$(expand_more)`);
  - a 16 px icon with a 6 px gap;
  - progress rows and badges unchanged.

  Inline swatch styles move to classes.
- **Breadcrumbs:**
  - one 22 px line with 13 px text;
  - items shrink, and their labels end in an ellipsis;
  - the separators are 16 px `$(chevron_right)`.
- **Built-in glyphs that become icons:**
  - overlay close `$(close)`;
  - toolbar and tab overflow `$(more_horiz)`;
  - editor close `$(close)` and pinned `$(push_pin)` (the dirty dot stays a text glyph);
  - checked menu items `$(check)`;
  - collection twisties.

- [ ] **Step 1: Write the failing checks:**
  - a long breadcrumb item stays one line, within 22 px, and ends in an ellipsis;
  - a collection row with a detail is one 22 px line;
  - no built-in "×", "…", "›", "+" or "−" text remains in the example's document.

  Update Notes' collection and breadcrumb assertions.
- [ ] **Step 2: Build and confirm the failure** — the breadcrumb wraps to a second line.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Verify** — `VERIFY` passes.
- [ ] **Step 5: Commit** — `workbench: VS Code lists, breadcrumbs and built-in icons`

---

### Task D6: Editor actions in the tab strip

**Files:**
- Modify: `core/model/include/rmlui_visual/editor_tabs.hpp`, `core/model/src/editor_tabs.cpp` (`editor_tab_header`),
  `core/workbench/src/workbench.cpp` (`HeaderMount` fitting), `examples/notes/notes.cpp` (the editor toolbar),
  `README.md`
- Test: `examples/notes/notes.cpp`

**Interfaces:** `editor_tab_header(tabs, more, close, blocked)` gains a trailing
`std::vector<ViewHeaderItem> actions = {}`.
- The actions are Command items at the right end of the strip, after the overflow item: 22 px buttons with 16 px
  icons, 4 px apart, radius 6.
- Fitting keeps the actions visible and drops tabs first.
- Notes moves `notes.new` (`$(add)`) and its "More tools" overflow (`$(more_horiz)`) into the strip. It stops calling
  `place_toolbar` for the editor row.

- [ ] **Step 1: Write the failing check:**
  - Notes' editor shows "New note" inside the tab strip's bounds;
  - the editor body starts directly below the 35 px strip;
  - narrowing the editor hides tabs before the actions.
- [ ] **Step 2: Build and confirm the failure** — "New note" lies outside the tab strip.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Verify** — `VERIFY` passes.
- [ ] **Step 5: Commit** — `workbench: editor actions at the end of the tab strip`

---

### Task D7: Shadows and scrollbars

**Files:**
- Modify: `core/workbench/src/design_tokens.cpp` (shadow tokens), `core/workbench/src/default_stylesheet.hpp`,
  `core/workbench/src/quick_pick_view.cpp`, `core/workbench/include/rmlui_visual/render_backend.hpp`,
  `core/gpu_dawn/include/rmlui_visual/dawn_backend.hpp` and its source, `README.md`
- Test: `examples/workbench.cpp`, `tests/gpu_dawn_test.cpp`

**Interfaces:** `RenderBackend` gains `virtual bool supports_layers() const { return true; }`. `DawnBackend` returns
false until the GPU follow-up implements layers.

**Values:**
- `--vscode-shadow-lg` is `0 0 12px` at `rgba(0, 0, 0, 0.14)`, for menus, tooltips and toasts.
- `--vscode-shadow-xl` is `0 0 20px` at `rgba(0, 0, 0, 0.15)`, for Quick Pick.
- Both render through RmlUi `box-shadow`, written in RmlUi's syntax.
- When the backend reports no layer support, the theme sheet writes both tokens as `none`. RmlUi bakes an element's
  background and border into its box-shadow texture (GPU plan ruling R13), so a shadow on Dawn would erase the
  popup's background.
- Scrollbars are 10 px with square sliders, filled from `scrollbarSlider.*`.

- [ ] **Step 1: Write the failing check** — with Quick Pick open over a uniform background, the pixel 4 px outside
  its right edge is darker than the background, and 30 px outside it equals the background.
- [ ] **Step 2: Build and confirm the failure** — the pixel 4 px outside equals the background.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Verify:**
  - `VERIFY` passes.
  - `VERIFY_DAWN` passes. On Dawn the popups have no shadows, as the spec allows: a pixel inside the open Quick
    Pick equals `theme_color("quickInput.background")`, and the log callback receives no "DawnBackend does not
    support layers" warning from the workbench's own sheets.
- [ ] **Step 5: Commit** — `workbench: popup shadows and VS Code scrollbars`

---

### Task D8: Integrate, finish the hosts and document

**Files:**
- Merge: the final `gpu-slice` into `vscode-parity`.
- Modify:
  - `apps/studio/src/*`: opt into `TitleBar::Custom`, use a menu bar, and replace any glyph letters with `$(name)`;
  - the studio and Dawn pixel expectations: compute them from `theme_color()`;
  - `README.md`: a theming guide covering color themes, customizations, `theme_stylesheet()`, theme-type classes,
    `$(name)` icons, the custom title bar and the menu bar;
  - `CLAUDE.md`: architecture, tokens and tests;
  - `docs/feature-coverage.md`: R2, R3 and the Icons and Theming rows.
- Test: every suite.

- [ ] **Step 1: Merge `gpu-slice` and resolve conflicts.** Run `VERIFY` and `VERIFY_DAWN` with `STUDIO` ON. Expect
  failures only in color and size expectations.
- [ ] **Step 2: Update the expectations and the studio.**
- [ ] **Step 3: Verify** — `VERIFY` and `VERIFY_DAWN` (studio `--check` included) pass with none skipped.
- [ ] **Step 4: Document.** The human reviewer then runs Notes and the studio by hand:
  - the title bar: drag, snap layouts, double-click, minimize, maximize, restore, close, Alt+Space and Alt+F4;
  - a VS Code marketplace theme folder loaded through a small host hook;
  - the 24 px icon stroke next to the 16 px icons.
- [ ] **Step 5: Commit** — `docs: VS Code parity theming guide; studio adopts the title bar`

## Execution rulings

Decisions made while this plan ran, one per line with its reason. Where a ruling disagrees with the text above,
the ruling describes what was built.

- P1: create vscode-parity now from gpu-slice@4464315 and start A1, B1 and C1 before the GPU chain merge; D1 waits until GPU Task 4 completes and gpu-slice merges into vscode-parity, because D1 and the Task 4 fix both edit the example and Notes checks — the plan said to branch after the chain merge; A1, B1 and C1 add mostly new files — cost if wrong: one extra merge of gpu-slice with small conflicts in CMake lists.
- P2: lanes run their task's Verify step; every merge into vscode-parity runs VERIFY and VERIFY_DAWN in the integration worktree, which satisfies the Global Constraints' 'CTest passes in the lane's build-dawn' at the integration point — model-only tasks cannot affect Dawn, and three build trees per lane multiply build cost — cost if wrong: a Dawn break surfaces at merge time instead of in the lane.
- P3: behavior changes the spec asks for (one title row per area, ActivityBarPosition::Top without a strip, the view options popup, the command center pill) are in scope; 'public changes are additions' binds the API, not the look — the spec replaces the look for every host — cost if wrong: hosts relying on the old header rows adapt in their migration plans.
- P4: C2 does not automate minimize/restore (a hidden window would show on the desktop) and C3 exposes menu titles as MenuItems (VS Code's role); both deviations were in the plan the user approved — cost if wrong: two check items move to D8's hand check or the role changes to Button.
- P5: B1's icons.txt is the explicit list now in the plan (55 researched names plus 6 additions); the earlier '56 names' text referenced a scratchpad file implementers cannot read — cost if wrong: none.
- P6: refine P2 — a merge that fast-forwards vscode-parity to a lane head the lane already verified needs no re-verification (the tree is identical); a merge that combines lanes runs VERIFY and VERIFY_DAWN in the integration worktree — cost if wrong: none.
- P7: resolve_colors may also return IDs that only the theme or customizations set — VS Code's getColor returns a theme's color for any ID; VS Code writes --vscode-* variables for registered IDs only, so Task A4 must too (carry into A4's dispatch) — cost if wrong: none; A4 filters.
- P8: invalid hex digits reject (the brief's test mandates it), so the loader turns them red with a diagnostic, where VS Code's parseHex reads bad digits as 0 — a typo in a theme file should be visible to its author — cost if wrong: a typo'd theme color renders red instead of VS Code's partly-zero color.
- P9: batch the integration checks — run VERIFY and VERIFY_DAWN in the integration worktree once A1 and the post-Task-4 gpu-slice have merged, and always before any lane branches from or merges in vscode-parity; C1, B1 and A1 touch disjoint files and no lane needs the combined tree yet — cost if wrong: a failure found later is attributed across three merges instead of one.
- P10 (from GPU ruling R13): D7 adds RenderBackend::supports_layers() (default true; DawnBackend false) and writes --vscode-shadow-lg/-xl as none when the backend lacks layers, because RmlUi bakes an element's background and border into its box-shadow texture and an unsupported layer would erase the popup background on Dawn. Plan D7 updated — cost if wrong: one virtual on RenderBackend that the GPU follow-up flips.
- P11: icon names are data, so the generated name table and icon_codepoint() move to model (<rmlui_visual/icon_names.hpp>); extensions validates activityIcon at manifest load with no host wiring; Extensions::register_icon_names is removed; workbench's icons.hpp keeps icon_font_family and icon_font() and includes icon_names.hpp, so existing includes keep compiling — a manifest error must never become a render-time exception in a host that skipped a registration call, and the plan added no such API — cost if wrong: a ~61-entry name table lives in model.
- P12: accessible names strip $(name) icon syntax as VS Code's stripIcons does (remove the token, collapse surrounding whitespace) for controls, status items, header items and Quick Pick rows — UIA names are a host contract and must not read '$(check) Ready'.
- P13: ColorCustomizations becomes std::map<std::string, std::optional<ThemeColor>, std::less<>>; nullopt means VS Code's "default" — skip the theme's color, use the registry default, and if_defined_then_else treats the ID as undefined — the spec calls set_color_customizations 'the equivalent of workbench.colorCustomizations', and changing the type before A4 consumes it costs one line — cost if wrong: hosts write std::optional in a map literal.
- P14 (narrows P12): strip icon tokens only where tokens render — status items and Quick Pick rows; AccessibleControl's constructor stays unchanged — the spec renders label tokens for status items (and the plan for Quick Pick rows), and a displayed literal must keep its literal name.
- P15: one segmenting tokenizer in model (icon_names.hpp) serves label_markup, label_text, strip_icons and manifest validation; '\$(name)' displays and names as the literal '$(name)' without the backslash, as VS Code's renderLabelWithIcons displays it.
- P16: A2 adds charts.foreground, charts.lines and charts.red/blue/yellow/orange/green/purple to color_ids.txt (message sent mid-task) — the host's success color and its charts read them through theme_color() — cost if wrong: eight extra registry entries.
- P17: new Task B3 (icons lane, after B2): the host's 25 icon names; Control::glyph rendered into empty control elements of a host DocumentFiles document; CommandContribution::checked with a $(check) slot in menu rows. C3 now needs B3 (checked menu-bar rows) — the library plan covered only its default document, and VS Code's menus show toggle checks — cost if wrong: one small task.
- P18: C2's title_bar_stylesheet is prepended to every document, including hosts' DocumentFiles documents, as icon_stylesheet is (B2 fix) — hosts with their own document must get the title bar and command center rules.
- P19: the Quick Pick search input gets its own token --size-input = 28dp (VS Code's monaco inputbox: 18 line + 2x4 padding + 2x1 border; research says derived ~28) with radius --radius-l (6); --size-control stays 22 for toolbar and action buttons, and its comment stops claiming inputs.
- P20: when a lane fast-forwards to vscode-parity right after a merge, the lane task's baseline VERIFY on that identical tree stands in for the integration check — A2 adds generated data, tests and notices only — cost if wrong: the A4 implementer meets a merge-caused failure and reports it.
- P21: the bridge writes the 17 old --color-* tokens as var(--vscode-<id>) references instead of copied values — same colors, and a host override of a --vscode-* variable now propagates; D2 removes the bridge — cost if wrong: none.
- P22: when a high-contrast theme applies without Frame::contrast, the sheet defines --workbench-contrast-* from the theme (window editor.background, text foreground, highlight focusBorder, highlight_text editor.background, disabled_text disabledForeground); a system palette still overrides them — the variables were undefined and RmlUi logged errors — cost if wrong: D2's contrast rewrite supersedes them.
- P23: for 11 IDs that resolve to no color, the theme sheet writes the color VS Code actually shows (its inherited or fallback color) instead of #00000000 — with transparent, side bar, selection and menu text vanish in high-contrast themes and Dark+ — cost if wrong: a wrong fallback shows a slightly different color than VS Code; the D2 reviewer verifies each against VS Code.
- P24: menus select with list.hoverBackground / list.hoverForeground and keep menu.selectionBorder for focus-visible and HC, and menu.border falls back to editorWidget.border — VS Code 1.148's defaultMenuStyles (defaultStyles.ts:242-249, controller-verified) — the spec's 'menu.selectionBackground fill' was a research error and its parity intent wins; plan D3 text updated — cost if wrong: menus use a subtler fill than menu.selectionBackground.
- P25: status bar items take statusBarItem.hoverForeground on hover and skip the :active fill under high contrast (statusbarpart.css:147-150, 166-168) — the plan's table omitted it — cost if wrong: none.
- P26: the activity indicator sits on the window edge, as VS Code 1.148 draws it (activityaction.css: .activitybar.left left:0), not on the side facing the side bar as the spec and brief said — the spec's wording was a research error and parity is its intent — cost if wrong: swap two rules.
- P27: accept I1 and I2 as requirements — VS Code's listWidget.ts draws them and the spec's intent is parity; the plan omitted them — cost if wrong: two extra IDs.
- P28: TitleBarContent::layout_controls names registered Options::controls entries (glyph, label, enabled/selected states; take_commands reports the ID; unknown ID throws), not ActionRegistry IDs — the workbench has no action registry and the struct carries no glyphs — cost if wrong: hosts register layout buttons as controls.
- P29: beside container tabs, a container's only view shows no tab of its own (VS Code shows one tab), and dragging that container tab moves its single view — cost if wrong: single-view drag starts from a different element.
- P30: WM_NCCALCSIZE removes only the caption (top); the native invisible resize borders stay on the left, right and bottom, so content is not covered by resize bands and the window keeps its requested size; only the top edge and top corners are hit-tested in the client — the spec says 'extend the client area over the caption' — cost if wrong: C1's side/bottom regions go unused under the real frame.
- P30b: omitted title-row tabs get a home in the view menu — the area's hidden containers and the container's hidden views are listed first as menu entries (checked when selected), invoked through the existing Container/View IDs, as VS Code's '…' overflow lists hidden items — cost if wrong: longer view menus in narrow areas.
- P31: a part-title row always fits like a compact row regardless of the compact argument (Menu and actions are never pushed past the clip) — cost if wrong: none; the old wrap no longer exists for these rows.
- P32: the popup view menu stays (the spec asks for it); README gets an explicit compatibility note that ViewHeader hosts must route Quick Pick input and render it, as place_view_menu users already do — cost if wrong: a host without Quick Pick wiring must add it when upgrading.
- P33: in the Menu presentation, categories only group rows (a separator between groups; no 'Category · ' text, width or accessible-name prefix), as VS Code menus do — the view menu needed a separator and host menus gain VS Code's look — cost if wrong: a host menu that relied on category text loses it (README note at D8).
- P34: popup shadows render with filter: drop-shadow (sigma = blur/2) instead of box-shadow; --vscode-shadow-lg/-xl hold the drop-shadow values and are 'none' on a backend without layers; README says the tokens are filter values — the spec's goal is VS Code's visible shadow, and box-shadow cannot draw it in this RmlUi; popups are few and transient, so a per-frame layer is acceptable — cost if wrong: one layer per open popup per frame on OpenGL.
- P35: a collection paints its part's background — sideBar.background in side bars, panel.background in the panel, editor.background in the editor area — because the library paints no part background behind view bodies and a list with no surface shows the host's clear color; the placement carries the area (optional, defaulting to the side bar) — VS Code's parts paint these backgrounds beneath their lists — cost if wrong: one optional parameter.
- P36: the request→menu link becomes explicit — hosts open a menu-bar menu with a call that names the MenuBarRequest (additive API; the collapsed application menu re-opens through the same call with the chosen top-level menu), and a plain open_quick_pick never takes menu-bar behavior — cost if wrong: one more host call.
- P37: minimum fix now — the slot also shows $(close) under keyboard focus; an Unpin action for the slot (VS Code's behavior; needs a new ViewHeaderAction and host handling) is a follow-up — cost if wrong: pinned tabs keep a close-on-click slot until then.
- P38: the editor strip's overflow menu also lists actions that do not fit, as a group after the tabs, invoked through their own Command IDs; fitting order stays overflow, actions, selected tab, other tabs, and a narrow group's selected tab is listed checked in the overflow — VS Code moves overflowing title actions into '…' — cost if wrong: longer overflow menus in narrow groups.
- P39: TestSceneRenderer takes an optional clear color (default the current 31,31,31, so viewport_test is unchanged) and the studio passes theme_color("editor.background") and follows theme changes — the viewport otherwise reads as a lighter block in Dark 2026 and a dark block in Light 2026 — cost if wrong: one optional parameter.
