# Contrast and Focus by Construction Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Every text, boundary and focus colour pair the workbench draws is declared in one parity manifest, evaluated by each frontend's own colour resolver in every built-in and bundled theme, and passes; focus stays visible on filled controls, and no selection or key state is carried by hue alone.

**Architecture:** `tests/parity/contrast_pairs.json` declares each pair (a role token over a background stack, plus the sheet rules that must use it), the raw theme IDs that sheets may no longer use, and the value each new role token must resolve to. A Deno test and a C++ test evaluate it with the resolvers' own arithmetic, and one sheet scan covers web CSS and native RCSS. Failures are repaired in the role-token layer of both resolvers (`web/src/theme/colorResolver.ts:391-432`, `core/workbench/src/design_tokens.cpp:170-209`); sheets then move from raw IDs to role tokens. The pixel-sampling harness (`tests/parity/workbench_states.json`) is left as it is.

**Tech Stack:** C++17 (RmlUi RCSS, the `rv-rounded-box` decorator, nlohmann_json, CTest), TypeScript on Deno (`deno test`), SolidJS, CSS custom properties.

**Spec:** `docs/superpowers/specs/2026-12-19-design-rules-audit.md`, section "I3 Contrast and focus by construction"

Rules closed (all `must`, principle Contrast, threshold 1.0: every item must pass):
- color-contrast: "Text meets 4.5:1 against its actual surface; large text (18 pt, or 14 pt bold) and essential UI boundaries meet 3:1; 7:1 where AAA is the target."
- state-focus-visible: "Keyboard focus is always visible, never obscured, and at least 3:1 against what surrounds it."
- color-not-alone: "State is never carried by hue alone: pair it with an icon, a label or a stroke style."

Task 8 is optional and addresses a fourth `must` rule, shape-signifiers ("shows what it accepts before hover"), for one cause: a text button with no fill and no edge. Decision D9 was accepted on 2026-12-19 (spec section 6.1), so it runs.

## Global Constraints

- "Preserve public C++ APIs and Layer 1 protocol compatibility for downstream hosts." Changes are additive and defaulted; a new protocol field is optional and old peers keep working. This plan adds one public function (Task 7) and no protocol field.
- Layering: `model`, `extensions`, `operators`, the headless domain models, `web_bridge` and `session` stay independent of the RmlUi/GLFW workbench and its renderer modules; `checkWebLayerBoundaries` in `web/scripts/checkRepoContracts.ts` enforces the web layering.
- Strict design tokens: no literal colours or lengths in linted sheets (`deno task check:tokens`, `cmake/CheckDesignTokens.cmake`). New numbers go into `tools/design_tokens/tokens.json` and are regenerated, never typed into a sheet. This plan needs no new length: every line it draws is `var(--border-width)`.
- Native and web stay in parity; shared C++, TypeScript and Python fixtures live in `tests/parity/`.
- Conventions: sparse `//` comments that explain a non-obvious why; `PascalCase` types, `snake_case` functions and fields, trailing `_` for private C++ members; `std::string_view` parameters; short error-string fragments without trailing periods.
- From the design rules: "Fix causes, not instances. When a rule fails, fix the shared layout, token or renderer logic, not one component with an offset." and "Numbers say what they depend on. A number either follows from profile values through a stated formula, or is marked `chosen: true`." Here a row's `minimum` follows from its `kind` (text 4.5, boundary 3, focus 3) and the test asserts that.
- "A state change never moves or resizes anything": every new line is drawn in space that is already reserved (an existing border) or by paint-only properties (`outline`, `box-shadow`, `decorator`).
- The working tree carries a large amount of uncommitted work on `main`. A commit step stages only the files its task names, and is run only if the user has asked for commits.
- Out of scope: viewport overlay colours and 3D selection; any built-in theme's raw colours; `tests/parity/workbench_states.json`, `web/scripts/workbench_states.tsx`, `tests/workbench_states.hpp`.
- Do not run in parallel with the I7 plan (same sheets). If `tools/design_rules/baseline.yaml` exists (I1 landed), each task deletes the baseline entries it fixes in the same change.
- Commands. Web, from `web/`: `deno test --allow-read --allow-env <file>`. Native, from the repo root, in the existing workbench build tree: `cmake --build build-dawn --config Release --target <target>` then `ctest --test-dir build-dawn -C Release -R "^<name>$" --output-on-failure` (a passing binary prints `<file>: N cases passed`).

## Review Focus

1. A bundled theme whose own `foreground` is unreadable on a role's surface (Solarized Light and Dark: placeholder 3.07 and 4.01 today). Expected: the role resolves to black or white, never to an unreadable theme colour. Pinned in Task 3.
2. A translucent focus colour on a surface the role never composited (Dark 2026 `focusBorder` `#3994bcb3`: 2.98 on popups, 2.74 on a hovered row, 2.40 on a selected row). Expected: one ring colour that reaches 3:1 on every surface it is drawn on. Pinned in Task 3 (expected value) and Task 4 (the row's 31 stacks).
3. A primary fill equal to the focus colour while the button's label colour is also close to it (Nord, Solarized Light). Expected: the inner line falls through to the editor background, then to black or white. Pinned in Task 3.
4. A manifest row that names a token no resolver emits, or a theme that leaves the ID unset. Expected: the evaluator fails naming the row; it never skips. Pinned in Tasks 1 and 2.
5. A banned raw ID, or `opacity` on cited text, reintroduced in a sheet the strict token gate does not lint (`web/src/component-styles.css`, `web/src/modules/timeline/*.css`, RCSS raw strings inside `.cpp` files) or inside an at-rule. Expected: the sheet scan reports file, selector and property. Pinned in Task 1.

## Shared definitions

- **Theme keys:** `dark-2026`, `light-2026`, `high-contrast-dark`, `high-contrast-light` (keys of `vscodeThemePresets` in `web/src/theme/themes/vscode/index.ts`; natively `BuiltinTheme::{Dark2026, Light2026, HighContrastDark, HighContrastLight}`). **Bundled themes:** the nine `web/src/theme/themes/vscode/*.json` files.
- **Tokens** are CSS variable names. `--vscode-a-b` is theme ID `a.b`; `--workbench-contrast-*` is a role token emitted by both resolvers.
- **Arithmetic** (what `role()` already does on both sides): compositing truncates each channel; luminance uses the 0.03928 knee and is rounded to 4 decimals; ratio = (lighter + 0.05) / (darker + 0.05). A background stack lists its top layer first and is composited over `--vscode-editor-background`. An unset colour is transparent.
- **S** (13 surfaces): `editor.background`, `sideBar.background`, `panel.background`, `menu.background`, `quickInput.background`, `input.background`, `activityBar.background`, `statusBar.background`, `titleBar.activeBackground`, `editorGroupHeader.tabsBackground`, `notifications.background`, `editorWidget.background`, `dropdown.background`.
- **L** (list surfaces): `sideBar.background`, `editor.background`, `panel.background`. **F** (row fills): `list.hoverBackground`, `list.focusBackground`, `list.activeSelectionBackground`, `list.inactiveSelectionBackground`.
- **RING** (31 stacks): each of S alone; each of F over each of L; `list.hoverBackground` over `quickInput.background`; `button.secondaryBackground`; `button.secondaryHoverBackground`; `toolbar.hoverBackground` over each of `sideBar.background`, `panel.background`, `titleBar.activeBackground`.

---

### Task 1: Manifest, web evaluator and sheet scan; fields and placeholders adopt their role tokens

**Files:**
- Create: `tests/parity/contrast_pairs.json`, `web/scripts/contrastPairs.test.ts`
- Modify: `web/src/workbench/workbenchChrome.css:1221-1246`, `web/src/component-styles.css:61,369,393-396`, `web/src/workbench/views/collectionViews.css:347-349`, `web/src/modules/timeline/AnimationEditor.css:51-62,88-93`, `core/workbench/src/quick_pick_view.cpp:37-48,131`, `modules/timeline/include/rmlui_visual/timeline_stylesheet.hpp:107-111`, `apps/studio/src/studio_stylesheet.hpp:64-65`, and any other rule the scan reports

**Interfaces:**
- Produces the manifest schema every later task extends:

```json
{
  "pairs": [
    { "id": "placeholder", "kind": "text", "minimum": 4.5,
      "foreground": "--workbench-contrast-placeholder",
      "backgrounds": [["--vscode-input-background"]],
      "where": [{ "file": "web/src/workbench/workbenchChrome.css",
                  "selector": ".workbench-quick-pick-input::placeholder", "property": "color" }] }
  ],
  "banned": [{ "token": "--vscode-input-border", "use": "--workbench-contrast-input-border" }],
  "roles": {}
}
```

- `where[]` entry: `{ file, selector, property, value?, absent? }`. Default expectation: a rule whose selector list contains `selector` (whitespace-normalised, exact) declares `property` with a value containing `var(<pair.foreground>`. `value` replaces that with an exact value; `absent: true` means no rule with that selector declares the property. A cited rule may not declare `opacity` unless the entry is about `opacity`.
- `banned[]` entry: `{ token, use, selectors? }`: no declaration in any sheet may contain `var(<token>`; with `selectors` (a regular expression) only rules whose selector matches are checked.
- `roles`: `{ "<token>": { "<theme key>": "<exact resolved value>" } }` (filled in Task 3).
- Sheets scanned: every `web/src/**/*.css` except `web/src/theme/generated/`, and the text inside every `R"rcss(` ... `)rcss"` block of `.hpp` and `.cpp` files under `core/`, `modules/` and `apps/`. Comments are stripped; rules nested in at-rules are read.

- [ ] **Step 1: Write the manifest** with `roles: {}`, these `banned` entries and these `pairs` (each `where` cites the rules at the lines given under Files):

| banned token | use |
|---|---|
| `--vscode-input-placeholderForeground` | `--workbench-contrast-placeholder` |
| `--vscode-input-border` | `--workbench-contrast-input-border` |
| `--vscode-dropdown-border` | `--workbench-contrast-input-border` |

| id | kind | foreground | backgrounds | where |
|---|---|---|---|---|
| `placeholder` | text | `--workbench-contrast-placeholder` | `[input.background]` | `::placeholder` rules: workbenchChrome.css:1238, component-styles.css:393, quick_pick_view.cpp:43 |
| `quick-pick-hint` | text | `--workbench-contrast-placeholder` | `[quickInput.background]` | workbenchChrome.css:1246, quick_pick_view.cpp:48 |
| `gallery-note` | text | `--workbench-contrast-property-label` | each of L | collectionViews.css:347 |
| `field-edge` | boundary | `--workbench-contrast-input-border` | `[input.background]`, `[dropdown.background]`, `[sideBar.background]`, `[panel.background]`, `[quickInput.background]`, `[editor.background]` | workbenchChrome.css:1221, component-styles.css:61 and :369, AnimationEditor.css:51 and :88, quick_pick_view.cpp:37, timeline_stylesheet.hpp:107 and :110 |

- [ ] **Step 2: Write `web/scripts/contrastPairs.test.ts`** in the style of `web/src/theme/colorResolver.test.ts` (`Deno.test`, `assertEquals` from `https://deno.land/std@0.224.0/assert/mod.ts`, files read through `new URL(..., import.meta.url)`), resolving themes with `resolveThemeVariables` and following `var()` chains. Tests:
  - `"contrast manifest rows are well formed"`: ids unique; `minimum === { text: 4.5, boundary: 3, focus: 3 }[kind]`; every row has at least one background and one `where`.
  - `"contrast pairs meet their minimum in every built-in theme"`: collect `"<theme> <id> <stack> <ratio>"` for every ratio below `minimum`; `assertEquals(failures, [])`.
  - `"a pair naming a token the resolver does not emit fails"`: evaluating a row whose foreground is `--workbench-contrast-nope` throws an `Error` containing `unknown token --workbench-contrast-nope`.
  - `"a translucent foreground is composited over its background stack"`: variables `{ "--a": "#ffffff80", "--b": "#000000ff" }`, foreground `--a` over `[["--b"]]` gives a ratio above 5.2 and below 5.35 (uncomposited it would be 21).
  - `"every cited rule uses its pair's token"` and `"no sheet uses a banned raw token"`: each collects `"<file> <selector> <property>"` and asserts the list is empty.
  - `"the sheet scan reads rules inside at-rules and native raw strings"`: the scan of `@media (min-width: 0) { .a:focus { color: var(--vscode-input-border); } }` and of `x = R"rcss(.b { opacity: 1; color: var(--vscode-input-border); })rcss";` reports `.a:focus` and `.b`, each with property `color`.

- [ ] **Step 3: Run and see it fail**

Run (from `web/`): `deno test --allow-read --allow-env scripts/contrastPairs.test.ts`
Expected: the evaluation tests pass (the three tokens already exist); `"every cited rule uses its pair's token"` and `"no sheet uses a banned raw token"` FAIL, listing about 26 declarations in the files above.

- [ ] **Step 4: Move the sheets to the role tokens.** Replace `var(--vscode-input-placeholderForeground)` with `var(--workbench-contrast-placeholder)`, except `collectionViews.css:348`, which becomes `var(--workbench-contrast-property-label)` (it is a note, not a placeholder). Replace `var(--vscode-input-border)` and `var(--vscode-dropdown-border)` with `var(--workbench-contrast-input-border)`, also where one is a `var()` fallback or an `rv-rounded-box(...)` argument. Leave focus declarations for Task 4.

- [ ] **Step 5: Run and see it pass**

Run: the Step 3 command; `deno task check:tokens`; from the repo root `cmake -DROOT=. -P cmake/CheckDesignTokens.cmake`.
Expected: `ok | 7 passed | 0 failed`; both gates exit 0.

- [ ] **Step 6: Commit** (only if commits were requested): the files above; message `Add the contrast-pair manifest and move fields and placeholders to role tokens`.

### Task 2: Native evaluator

**Files:**
- Create: `tests/contrast_pairs_test.cpp`
- Modify: `tests/CMakeLists.txt` (inside the `if(TARGET rmlui_visual::workbench)` block at line 70), `.github/workflows/ci.yml:93-95`

**Interfaces:**
- Consumes: the manifest schema from Task 1; `builtin_color_theme`, `resolve_colors(vscode_color_registry(), theme)`, `design_tokens_stylesheet(colors, theme.type, false)` (call pattern at `tests/viewport_test.cpp:165-166`).
- Produces: CTest `contrast_pairs`; later tasks add cases to this file.

- [ ] **Step 1: Write the test** in the style of `tests/color_theme_test.cpp` (`check`, `run_cases` from `tests/check.hpp`; repo root from `argv[1]` as `tests/parity_test.cpp` does). A role token's value is the `    --name: value;` line of the stylesheet text; `var(--vscode-a-b)` resolves through `ResolvedColors` under ID `a.b`; `#rrggbbaa` through `parse_theme_color`. Implement the shared arithmetic locally (about 25 lines). Cases: `builtin_themes_meet_every_pair`, `unknown_token_is_a_failure`, `translucent_foreground_is_composited`, with the assertions of the Task 1 tests of the same meaning.

- [ ] **Step 2: Register it**

```cmake
add_executable(contrast_pairs_test contrast_pairs_test.cpp)
target_link_libraries(contrast_pairs_test PRIVATE rmlui_visual::workbench nlohmann_json::nlohmann_json)
add_test(NAME contrast_pairs COMMAND contrast_pairs_test "${PROJECT_SOURCE_DIR}")
```

In `ci.yml` add `contrast_pairs_test` to the target list at line 93 and a line `ctest --test-dir build-ui -R '^contrast_pairs$' --no-tests=error --verbose` after line 95.

- [ ] **Step 3: Prove it can fail, then see it pass.** Temporarily change the `placeholder` row's foreground to `--vscode-input-placeholderForeground`; build `contrast_pairs_test` and run CTest `contrast_pairs`. Expected: FAIL naming `dark-2026 placeholder` and `light-2026 placeholder` (ratios near 2.3 and 2.9). Restore the row; expected: `contrast_pairs_test.cpp: 3 cases passed`.

- [ ] **Step 4: Commit** (only if commits were requested): the three files; message `Evaluate the contrast-pair manifest with the native resolver`.

### Task 3: Role layer: checked fallback, multi-surface roles, six new tokens, bundled themes

**Files:**
- Modify: `web/src/theme/colorResolver.ts:391-432`, `core/workbench/src/design_tokens.cpp:170-209`, `tests/parity/contrast_pairs.json` (`roles`)
- Test: `web/src/theme/colorResolver.test.ts`, `web/scripts/contrastPairs.test.ts`, `tests/contrast_pairs_test.cpp`

**Interfaces:**
- Produces (both resolvers, same outputs): `--workbench-contrast-focus-ring`, `--workbench-contrast-focus-inner`, `--workbench-contrast-icon-muted`, `--workbench-contrast-warning-icon`, `--workbench-contrast-alert-badge`, `--workbench-contrast-toolbar-panel`; `--workbench-contrast-property-focus` now carries the focus ring's value.
- New helper beside `role`: TypeScript `roleOn(name: string, candidates: string[], papers: string[][], minimum: number, solid = false)`; C++ lambda `role_on(const char* name, std::initializer_list<const char*> candidates, const std::vector<std::vector<const char*>>& papers, double minimum, bool solid = false)`. Algorithm:
  1. A paper is its stack composited top to bottom over `editor.background`.
  2. Take the first candidate that is not fully transparent and whose ratio, composited over each paper, is at least `minimum` on every paper; emit `var(--vscode-<id>)`.
  3. With `solid`, a translucent candidate that fails is tried again at full alpha before the next candidate; if that passes, emit it as a literal `#rrggbbff`.
  4. If no candidate passes, emit `#ffffffff` or `#000000ff`, whichever has the larger worst ratio over the papers (white on a tie).
- `role()` change: when neither `id` nor `fallback` is readable, `foreground` is used only if it is readable too; otherwise the existing black-or-white branch runs. Built-in themes resolve exactly as before.

| token | candidates, in order | papers | minimum | solid |
|---|---|---|---|---|
| `focus-ring` | `focusBorder`, `foreground` | RING | 3 | yes |
| `focus-inner` | `button.foreground`, `editor.background`, `foreground` | `[button.background]`, `[button.hoverBackground]` | 3 | no |
| `icon-muted` | `disabledForeground`, `descriptionForeground`, `icon.foreground` | `[panel.background]`, `[toolbar.hoverBackground, panel.background]`, `[list.hoverBackground, panel.background]` | 3 | no |
| `warning-icon` | `notificationsWarningIcon.foreground`, `charts.yellow`, `foreground` | `[notifications.background]`, `[sideBar.background]`, `[editor.background]`, `[panel.background]` | 3 | no |
| `alert-badge` | `activityWarningBadge.foreground` | `[activityWarningBadge.background, activityBar.background]` | 4.5 | no |
| `toolbar-panel` | `titleBar.activeForeground`, `foreground` | `[toolbar.hoverBackground, titleBar.activeBackground]`, `[toolbar.hoverBackground]` | 4.5 | no |

The inner colour is tested against the fills it is drawn on, not against the ring: in High Contrast Dark no colour is 3:1 against both the black fill and the orange ring's neighbour, and there the ring already reads 8.18 against the fill.

- [ ] **Step 1: Write the failing tests**
  - Manifest `roles` (computed from the built-in themes with the algorithm above):

| token | dark-2026 | light-2026 | high-contrast-dark | high-contrast-light |
|---|---|---|---|---|
| `--workbench-contrast-focus-ring`, `--workbench-contrast-property-focus` | `#3994bcff` | `var(--vscode-focusBorder)` | `var(--vscode-focusBorder)` | `var(--vscode-focusBorder)` |
| `--workbench-contrast-focus-inner` | `var(--vscode-button-foreground)` | same | same | same |
| `--workbench-contrast-icon-muted` | `var(--vscode-descriptionForeground)` | `var(--vscode-descriptionForeground)` | `var(--vscode-disabledForeground)` | `var(--vscode-disabledForeground)` |
| `--workbench-contrast-warning-icon` | `var(--vscode-notificationsWarningIcon-foreground)` | `var(--vscode-charts-yellow)` | `var(--vscode-notificationsWarningIcon-foreground)` | `var(--vscode-notificationsWarningIcon-foreground)` |
| `--workbench-contrast-alert-badge` | `var(--vscode-activityWarningBadge-foreground)` | same | same | `#000000ff` |
| `--workbench-contrast-toolbar-panel` | `var(--vscode-foreground)` | `var(--vscode-titleBar-activeForeground)` | same as light | same as light |

  - `contrastPairs.test.ts`: `"role tokens resolve to the manifest's values"` (`assertEquals` per token and theme) and `"role-token pairs hold in every bundled theme"` (every `vscodeThemePresets` key outside the four theme keys, `dark` and `light`; only rows whose foreground starts with `--workbench-contrast-`; same failure list).
  - `contrast_pairs_test.cpp`: cases `role_tokens_match_the_manifest` and `bundled_themes_meet_role_pairs` (each file through `load_color_theme(path, type)` with `type` read from the file's `"type"`; a load error is a failure, not a skip).
  - Both `colorResolver.test.ts` and `contrast_pairs_test.cpp`, on synthetic themes:
    - `"role tokens check the theme foreground before using it"` / `foreground_is_checked_before_it_is_used`: light theme with `editor.background` and `input.background` `#fdf6e3`, and `input.placeholderForeground`, `descriptionForeground`, `foreground` all `#93a1a1`: `--workbench-contrast-placeholder` is `#000000ff`.
    - `"the focus inner colour falls through to the editor background, then to an extreme"` / `inner_colour_falls_through`: `button.background` and `button.hoverBackground` `#88c0d0`, `button.foreground` `#8fbcbb`, `editor.background` `#2e3440`: `--workbench-contrast-focus-inner` is `var(--vscode-editor-background)`. With `editor.background` and `foreground` also `#88c0d0` it is `#000000ff`.

- [ ] **Step 2: Run and see them fail**

Run: `deno test --allow-read --allow-env scripts/contrastPairs.test.ts src/theme/colorResolver.test.ts`; build and run CTest `contrast_pairs`.
Expected: the role-value tests fail on `--workbench-contrast-focus-ring` being undefined; the bundled test fails with rows that include `solarized-dark placeholder`, `solarized-light placeholder` and `solarized-light gallery-note`; the synthetic placeholder test gets `var(--vscode-foreground)`.

- [ ] **Step 3: Implement** `roleOn` / `role_on`, the `role()` change, the six calls from the table, and `property-focus` as the focus ring's value, identically in both resolvers.

- [ ] **Step 4: Run and see them pass**

Run: the Step 2 commands, then `deno task typecheck` and `deno task lint`.
Expected: all pass; `contrast_pairs_test.cpp: 7 cases passed`. If a bundled theme still fails a row, the role's papers and the row's backgrounds differ: make them equal, do not edit the theme.

- [ ] **Step 5: Commit** (only if commits were requested): the five files; message `Add multi-surface contrast roles and check the role fallback`.

### Task 4: One focus ring token, two-tone on filled controls

**Files:**
- Modify: `tests/parity/contrast_pairs.json`; every web sheet and native RCSS block the scan reports (18 CSS files and 11 native files reference `--vscode-focusBorder` today; only focus rules change), including `web/src/component-styles.css:458-461` (the global `:focus-visible` rule)
- Modify (two-tone): `web/src/workbench/views/workbenchViews.css:50-60`, `web/src/workbench/views/viewControls.css:890-893`, `core/workbench/include/rmlui_visual/workbench_views_stylesheet.hpp:821`, `modules/inspector/include/rmlui_visual/inspector_stylesheet.hpp:42`, `core/workbench/src/default_stylesheet.hpp:36-52,253-254,359-372`
- Modify (tests that pin the ring to raw `focusBorder`): `tests/canvas_harness.hpp`, `tests/timeline_test.cpp:4424-4542` (five sites), `tests/workbench_chrome.hpp:450`, `web/scripts/workbench_chrome.tsx:246`, `web/scripts/workbenchLayoutGeometry.tsx:303`
- Test: `tests/workbench_views_test.cpp`, `web/scripts/contrastPairs.test.ts`

**Interfaces:**
- Consumes: `--workbench-contrast-focus-ring`, `--workbench-contrast-focus-inner` (Task 3).
- Produces: `std::array<std::uint8_t, 4> theme_token(std::string_view name) const` on the harness in `tests/canvas_harness.hpp`, beside `theme_color`: the resolved colour of a `--workbench-contrast-*` variable read from `workbench().theme_stylesheet()`. Tasks 5 and 6 use it.

- [ ] **Step 1: Extend the manifest**
  - `banned`: `{ "token": "--vscode-focusBorder", "use": "--workbench-contrast-focus-ring", "selectors": ":focus|data-workbench-focus|focus-ring|check-focus" }`. Marquees, drop indicators, the playhead and pressed markers keep the raw ID.
  - Pair `focus-ring` (focus, 3, `--workbench-contrast-focus-ring`, backgrounds RING); `where`: the focus rules at workbenchViews.css:50-60, viewControls.css:890-893, component-styles.css:458, workbench_views_stylesheet.hpp:821, inspector_stylesheet.hpp:42, default_stylesheet.hpp:52 and :446.
  - Pair `focus-inner` (focus, 3, `--workbench-contrast-focus-inner`, backgrounds `[button.background]`, `[button.hoverBackground]`); `where`: the seven declarations of Step 4 (`box-shadow` on web, `decorator` or `border-color` natively).

- [ ] **Step 2: Write the failing native test** in `tests/workbench_views_test.cpp`, case `focused_primary_button_is_two_tone`: for `Light2026`, `Dark2026` and `HighContrastLight`, open a dialog with a primary action (as the case near line 375 does) and focus that action with the keyboard. Assert: the pixel at the centre of its left border is within 2 per channel of `theme_token("--workbench-contrast-focus-ring")`; the pixel one border width further in is within 2 of `theme_token("--workbench-contrast-focus-inner")` and is not `theme_color("button.background")`; the button's border-box offset and size equal their values before focus.

- [ ] **Step 3: Run and see it fail.** `deno test --allow-read --allow-env scripts/contrastPairs.test.ts` fails in the two sheet tests (about 70 focus declarations). CTest `workbench_views` fails `focused_primary_button_is_two_tone` in Light 2026: the inner pixel is the button fill.

- [ ] **Step 4: Edit the sheets**
  - Sweep: in every reported rule replace `var(--vscode-focusBorder)` with `var(--workbench-contrast-focus-ring)`. Geometry stays as it is.
  - Web inner line, added to the focus rule of each filled control with that rule's own selector: `.wb-view-primary:focus-visible` and `.workbench-view-action:where(:focus-visible, [data-workbench-focus="keyboard"]):not([data-workbench-focus="pointer"])` get `box-shadow: inset 0 0 0 var(--border-width) var(--workbench-contrast-focus-inner);`. The ring is the inset outline over the border, so the shadow lies directly inside it. `.rvis-button-base` and `.workbench-toast-action` need none: their ring is drawn outside with a gap, so it borders the surface on both sides.
  - Native inner line. The ring stays on the reserved border; the inner line is a decorator painted on the padding box, whose edge is as thick as the element's border: `decorator: rv-rounded-box(transparent var(--workbench-contrast-focus-inner) transparent) padding-box;` on `.rv-view-button.primary:focus`, `.gui-button:focus-visible` and `.keyboard-navigation .workbench-overlay button.primary:focus`. On the filled `.collection-empty-action` focus rule (default_stylesheet.hpp:370-372) list it first so it paints on top: `decorator: rv-rounded-box(transparent var(--workbench-contrast-focus-inner) transparent) padding-box, rv-rounded-box(var(--action-fill) var(--action-edge) var(--collection-background)) border-box;`. A selected toolbar button's fill is a child mask that would cover a decorator, so use its existing `.focus-ring` child: `.keyboard-navigation .toolbar button.selected:focus .focus-ring { display: block; border-color: var(--workbench-contrast-focus-inner); }`, laid out as the activity bar's ring is (default_stylesheet.hpp:394-397) on the padding box with a `var(--border-width)` border.

- [ ] **Step 5: Update the pinned tests.** Add `theme_token` to the harness. At each site listed under Files replace the expected `focusBorder` colour with the resolved ring token (`theme_token("--workbench-contrast-focus-ring")` natively; in the two web scripts the computed value of `--workbench-contrast-focus-ring` on `document.documentElement`, resolved to a colour the way their `theme()` helper resolves an ID). `apps/studio/src/checks/check_scene.cpp:411` (marquee) and `check_timeline.cpp:804` (playhead) stay on `focusBorder`.

- [ ] **Step 6: Run and see it pass.** Run the Step 3 commands, CTest `timeline` and `contrast_pairs`, `deno task check:tokens`, `cmake -DROOT=. -P cmake/CheckDesignTokens.cmake`, and `deno task check:ui`. Expected: all exit 0. If the inner pixel assertion still fails, the decorator is not where the test looks: report what was drawn instead of moving the assertion.

- [ ] **Step 7: Commit** (only if commits were requested): the files above; message `Draw focus in one role token and add an inner line on filled controls`.

### Task 5: List and table focus; a selection rail

**Files:**
- Modify: `tests/parity/contrast_pairs.json`, `web/src/workbench/workbenchChrome.css:1727-1741`, `web/src/workbench/views/workbenchViews.css:363-384`, `core/workbench/src/default_stylesheet.hpp:302-311`, `core/workbench/include/rmlui_visual/workbench_views_stylesheet.hpp:297-321`
- Test: `tests/workbench_views_test.cpp`, `web/scripts/contrastPairs.test.ts`

**Interfaces:**
- Consumes: `--workbench-contrast-focus-ring` (Task 3), the existing `--workbench-contrast-selection`, `theme_token` (Task 4).

- [ ] **Step 1: Extend the manifest**
  - `banned`: `--vscode-list-focusOutline` → `--workbench-contrast-focus-ring`; `--vscode-list-focusAndSelectionOutline` → `--workbench-contrast-selection`.
  - Pair `selection-rail` (boundary, 3, `--workbench-contrast-selection`; backgrounds: `list.activeSelectionBackground` and `list.inactiveSelectionBackground` over each of L, and each of L alone); `where`: the four rail declarations of Step 4.
  - Pair `list-focus-selected` (focus, 3, `--workbench-contrast-selection`; backgrounds: `list.activeSelectionBackground` over each of L); `where`: workbenchChrome.css:1740, workbenchViews.css:382, default_stylesheet.hpp:310, workbench_views_stylesheet.hpp:319.

- [ ] **Step 2: Write the failing native test**, case `selected_row_shows_a_rail_without_moving`: in `Dark2026` and `Light2026`, a flat list collection with one selected row and the list unfocused. Assert: the pixel at the centre of the selected row's left border is within 2 per channel of `theme_token("--workbench-contrast-selection")`; the pixel at the centre of its top border is the selection fill; its border-box offset and size equal those of the same row unselected. In `HighContrastDark` the left border pixel is `theme_color("contrastActiveBorder")`. With the list focused and the selected row focused, the left border pixel is still the selection token's colour.

- [ ] **Step 3: Run and see it fail.** Sheet tests list the four raw list-outline declarations and the missing rail rules; `selected_row_shows_a_rail_without_moving` fails on the left border pixel (it is the selection fill).

- [ ] **Step 4: Edit the sheets**
  - Focus: a focused row outlines in `var(--workbench-contrast-focus-ring)`; a focused selected row in `var(--workbench-contrast-selection)`, as tables already do (workbenchViews.css:383, workbench_views_stylesheet.hpp:320).
  - Rail, web (paint only): `.workbench-list-row.selected` and `.wb-table-row.wb-table-selected` get `box-shadow: inset var(--border-width) 0 0 0 var(--workbench-contrast-selection);`.
  - Rail, native (reserved border): in both `.collection-row.selected` rules (default_stylesheet.hpp:302-303 and :306-308) replace `border-color` with four longhands, `border-left-color: var(--workbench-contrast-selection)` and the other three in the fill colour; write the two focus rules as longhands too (the pitfall recorded at default_stylesheet.hpp:345: variable-bearing border shorthands expand in unordered batches). Tables: `.rv-table-row.selected .rv-table-outline { border-left-color: var(--workbench-contrast-selection); }`. The high-contrast rules in `contrast_stylesheet.hpp` keep their full `contrastActiveBorder` outline. Tree rows already pair selection with bold (default_stylesheet.hpp:326); their unfocused rounded fill (304-305) is not changed.

- [ ] **Step 5: Run and see it pass.** The Step 3 commands plus both token gates and `deno task check:ui`; expected: all exit 0.

- [ ] **Step 6: Commit** (only if commits were requested): the files above; message `Give selection a rail and list focus a readable outline`.

### Task 6: Muted icon, warning icon, badge, toolbar text, hints, dimmed groups

**Files:**
- Modify: `tests/parity/contrast_pairs.json`, `web/src/modules/timeline/AnimationTracks.css:198-200`, `modules/timeline/include/rmlui_visual/timeline_stylesheet.hpp:76`, `web/src/workbench/workbenchChrome.css:291,489-492,1165-1167,1285-1343,1502-1503`, `web/src/app/chrome/assistant.css:75-78`, `web/src/workbench/layout/AppLayout.css:47-53`, `web/src/workbench/components/editorArea.css:276-277`, `core/workbench/src/default_stylesheet.hpp:75-79,242,404-405`, `core/workbench/src/quick_pick_view.cpp:110-152`, `core/workbench/src/contrast_stylesheet.hpp`
- Test: `web/scripts/contrastPairs.test.ts`, `tests/contrast_pairs_test.cpp`

**Interfaces:**
- Consumes: the Task 3 tokens.

- [ ] **Step 1: Extend the manifest** (`banned`: `--vscode-notificationsWarningIcon-foreground` → `--workbench-contrast-warning-icon`):

| id | kind | foreground | backgrounds | where (property `color` unless stated) |
|---|---|---|---|---|
| `icon-muted` | boundary | `--workbench-contrast-icon-muted` | the role's three papers | AnimationTracks.css:198, timeline_stylesheet.hpp:76 |
| `warning-icon` | boundary | `--workbench-contrast-warning-icon` | the role's four papers | workbenchChrome.css:1502, assistant.css:75, default_stylesheet.hpp:242 |
| `alert-badge` | text | `--workbench-contrast-alert-badge` | `[activityWarningBadge.background, activityBar.background]` | workbenchChrome.css:489, default_stylesheet.hpp:404 |
| `toolbar-panel-text` | text | `--workbench-contrast-toolbar-panel` | the role's two papers | AppLayout.css:47 |
| `status-hint` | text | `--vscode-statusBar-foreground` | `[statusBar.background]` | `.workbench-status-hover`, property `opacity`, `absent: true` |
| `quick-pick-hover-detail` | text | `--vscode-quickInput-foreground` | `[list.hoverBackground, quickInput.background]` | the two new rules of Step 3 |
| `dimmed-editor-high-contrast` | text | `--vscode-editor-foreground` | `[editor.background]` | `:root:is(.contrast, .hc-black, .hc-light) .workbench-editor-group.is-dimmed:not(:focus-within)`, `opacity`, value `1`; `body.contrast .workbench-editor-shade`, `display`, value `none` |

- [ ] **Step 2: Run and see it fail.** `deno test --allow-read --allow-env scripts/contrastPairs.test.ts`: the sheet tests list every `where` above and the five raw warning-icon uses.

- [ ] **Step 3: Edit the sheets.** Point each cited `color` at its row's token. Delete `opacity` from the `.workbench-status-hover` rule at workbenchChrome.css:1165-1167. Quick pick: a hovered, unselected row's category and detail take the row's own text colour: web `.workbench-quick-pick-results[role="listbox"] .workbench-quick-pick-row:not(.selected, [aria-disabled="true"]):hover :is(.workbench-quick-pick-category, .workbench-quick-pick-detail) { color: var(--vscode-quickInput-foreground); }`; native `#quick-pick:not(.view-menu) .quick-pick-row.available:not(.selected):hover .quick-pick-category, #quick-pick:not(.view-menu) .quick-pick-row.available:not(.selected):hover .quick-pick-reason { color: var(--vscode-quickInput-foreground); }`. Add the two high-contrast resets named in the last row (web in `editorArea.css`, native in `contrast_stylesheet.hpp`).

- [ ] **Step 4: Run and see it pass.** The Step 2 command, CTest `contrast_pairs`, `workbench_views` and `timeline`, both token gates. Expected: all exit 0; a native check that pinned a raw ID replaced here is updated to `theme_token(...)`.

- [ ] **Step 5: Commit** (only if commits were requested): the files above; message `Move muted, warning, badge and toolbar colours to role tokens`.

### Task 7: Key states differ by glyph and stroke

**Files:**
- Modify: `core/workbench/include/rmlui_visual/property_panel.hpp`, `core/workbench/src/property_panel.cpp:14,29-38`, `modules/inspector/src/properties_pane.cpp:76-83`, `apps/studio/src/studio_stylesheet.hpp:51-52`, `web/src/modules/inspector/PropertyPanelView.tsx:48-74`, `web/src/workbench/views/viewControls.css:867-873`, `tests/parity/contrast_pairs.json`
- Test: `tests/property_panel_test.cpp:282-318`, `apps/studio/src/checks/check_timeline.cpp:334-355`, `web/src/workbench/views/workbenchViews.test.tsx:4084-4110`

**Interfaces:**
- Produces (public, additive): `std::string property_key_icon_markup(PropertyKeyState state);` in `property_panel.hpp`: the inner markup of a key button. `Animated` uses `$(polyline)`; `Unkeyed` and `Keyed` use `$(diamond)`. Both glyphs are already in `third_party/material-symbols/icons.txt`; the subset is pinned at `FILL=0`, so a filled variant of one glyph is not available.
- State table: Unkeyed = diamond; Animated = polyline in `charts.green`; Keyed = diamond in `charts.yellow` plus a one-border-width ring of the same colour drawn inside the border, so hover and focus, which recolour the border, do not remove it.

- [ ] **Step 1: Write the failing tests**
  - `tests/property_panel_test.cpp`, in `key_buttons_are_named_buttons_after_their_inputs`: the Animated `inspector-location-x-key` button contains `name="polyline"` and no `name="diamond"`; the Unkeyed `inspector-location-z-key` and the Keyed `inspector-color-key` contain `name="diamond"`.
  - `apps/studio/src/checks/check_timeline.cpp`, in the three existing checks that follow `inspector-location-x-key` through Keyed (line 334), Animated (343-344) and Keyed again (355), where `show_key` restyles the button in place: also require the button's inner RML to contain `name="diamond"`, then `name="polyline"`, then `name="diamond"`.
  - `workbenchViews.test.tsx`, in the PropertyPanelView test at line 4084: add a field `{ id: "bias", label: "Bias", kind: "Real", draft: "0", key: "Unkeyed", enabled: true }`; with `icon(label)` the `innerHTML` of `.workbench-icon` inside `button[aria-label="Key <label>"]`: `assert.notEqual(icon("Scale"), icon("Count"))` and `assert.equal(icon("Bias"), icon("Count"))`.
  - Manifest pairs `key-animated` (boundary, 3, `--vscode-charts-green`) and `key-keyed` (boundary, 3, `--vscode-charts-yellow`), backgrounds `[sideBar.background]`, `[panel.background]`; `where`: the `color` declarations at viewControls.css:868-872 and studio_stylesheet.hpp:51-52, plus for `key-keyed` the two ring declarations of Step 3.

- [ ] **Step 2: Run and see them fail.** CTest `property_panel`; the Studio check (`cmake --build build-dawn --config Release --target rmlui_visual_studio`, then from the repo root `build-dawn/Release/rmlui_visual_studio examples/notes/resources/IBMPlexSans-Regular.ttf --check`, which exits 0 only when every check passes); from `web/`, `deno test -A scripts/workbenchViewHarness.ts` and `deno test --allow-read --allow-env scripts/contrastPairs.test.ts`. Expected: the Animated assertions find `diamond`; the sheet test lists the two missing ring declarations.

- [ ] **Step 3: Implement.** `property_field_markup` and `show_key` both render the button's icon through `property_key_icon_markup`. `KeyButton` renders `<WorkbenchIcon name={props.state === "Animated" ? "polyline" : "diamond"} />`. Ring: web `.workbench-property-key.keyed { box-shadow: inset 0 0 0 var(--border-width) var(--vscode-charts-yellow); }`; native `.property-key.property-keyed { decorator: rv-rounded-box(transparent var(--vscode-charts-yellow) transparent) padding-box; }`. The existing `color` and `border-color` declarations stay.

- [ ] **Step 4: Run and see them pass**, then run every gate once: `deno task check:tokens`, `deno task check:contracts`, `deno task typecheck`, `deno task lint`, `deno task test`, `deno task check:ui` (from `web/`); `uv run tools/design_tokens/generate.py --check`, `cmake -DROOT=. -P cmake/CheckDesignTokens.cmake`, `cmake -DROOT=. -P cmake/CheckCodeStyle.cmake`, `cmake -DROOT=. -P cmake/CheckBoundaries.cmake`, `ctest --test-dir build-dawn -C Release --output-on-failure` (from the repo root). Expected: all exit 0; `contrast_pairs_test.cpp: 7 cases passed`.

- [ ] **Step 5: Commit** (only if commits were requested): the files above; message `Give animated keys their own glyph and keyed keys a ring`.

### Task 8: a secondary button always has an edge

In Dark 2026 `button.secondaryBackground` is transparent, and `viewControls.css:105-109` sets the secondary button's edge to zero width outside high-contrast themes, so "Add Track" and "Add Clip" (`AnimationEditor.tsx:114,121`) and the collection's secondary actions are drawn as plain text. Light 2026 gives the same buttons a fill, and the Jobs card's button already has an edge in both themes (`workbenchViews.css:558`). The native timeline uses icon buttons here and native text actions already carry an edge, so the sheet change is web only; the manifest row covers both.

**Files:**
- Modify: `tests/parity/contrast_pairs.json`, `web/src/workbench/views/viewControls.css:98-109`, `web/src/component-styles.css:661`, `web/src/workbench/workbenchChrome.css:1520`, `VSCODE_PARITY_CHECKLIST.md`
- Test: `web/scripts/contrastPairs.test.ts`, `tests/contrast_pairs_test.cpp`

**Interfaces:**
- Consumes: the existing `--workbench-contrast-button-border` (`colorResolver.ts:423`, and its twin in `design_tokens.cpp`), `roleOn` / `role_on` (Task 3).

- [ ] **Step 1: Extend the manifest**
  - `banned`: `--vscode-button-secondaryBorder` → `--workbench-contrast-button-border`.
  - Pair `secondary-button-edge` (boundary, 3, `--workbench-contrast-button-border`; backgrounds: `button.secondaryBackground` over each of L, and each of L alone, since the edge has the fill on one side and the surface on the other); `where`: `.workbench-view-action--secondary` property `border` (viewControls.css:103), `.wb-job-action` property `border` (workbenchViews.css:558), and the two native declarations at workbench_views_stylesheet.hpp:400 and :787.
  - Row `secondary-button-edge-width`: `where` `:root:not(.contrast, .hc-black, .hc-light) .workbench-view-action--secondary`, property `--action-edge`, `absent: true`.

- [ ] **Step 2: Run and see it fail.** `deno test --allow-read --allow-env scripts/contrastPairs.test.ts`: the sheet tests list the three raw `--vscode-button-secondaryBorder` declarations and the `--action-edge: 0px` rule. If the pair test also fails on a list surface, the role was only checked against the button's own fill (`colorResolver.ts:423`): move `button-border` to `roleOn` / `role_on` with the row's backgrounds as papers and candidates `button.secondaryBorder`, `descriptionForeground`, `foreground`, identically in both resolvers, and add its resolved value per built-in theme to the manifest's `roles`.

- [ ] **Step 3: Edit the sheets.** Delete the `@media (forced-colors: none)` block at viewControls.css:105-109, so `--action-edge` is one border width in every theme; the `padding-inline` at :100 already subtracts the edge, so the button's width does not change. Replace `var(--vscode-button-secondaryBorder)` with `var(--workbench-contrast-button-border)` at the three sites.

- [ ] **Step 4: Run and see it pass.** The Step 2 command, CTest `contrast_pairs`, `deno task check:tokens`, `deno task check:ui`. Expected: the manifest tests pass. `check:ui` reports a screenshot difference on every secondary text button in the non-contrast themes; that difference is the fix. Stop and show the before and after images: a baseline in `tests/parity/screenshots/` is updated only after review. A height change of any button is a failure, not a baseline update.

- [ ] **Step 5: Record the two decisions** in `VSCODE_PARITY_CHECKLIST.md`: secondary buttons draw an edge in every theme (a departure where a theme's own secondary border is below 3:1), and title-bar and view-header buttons that appear on hover stay as they are (they match VS Code and are reachable from the keyboard).

- [ ] **Step 6: Commit** (only if commits were requested): the files above; message `Give secondary buttons an edge in every theme`.
