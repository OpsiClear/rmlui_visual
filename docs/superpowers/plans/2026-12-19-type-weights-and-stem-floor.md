# Type Weights and Stem Floor Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Bold text is drawn with a real Semibold file on native and web, a gate keeps every sheet to weights a face declares, and each graded web face is switched on only at a device pixel ratio where its stems reach one device pixel.

**Architecture:** Studio finds the `-Semibold` sibling of its `-Regular` font file and registers it through the existing `FontFace::bold` (the weight-700 slot), so no public header changes; the Quick Pick shadow is replaced by `font-weight: bold`. The web default family declares the Semibold file for 600-700. Two static gates (`cmake/CheckCodeStyle.cmake`, `web/scripts/checkRepoContracts.ts`) hold `font-weight` values to declared faces. `tools/typography/generate.py` owns a table of grade blocks, measures each stem, derives each block's floor and emits the media-gated CSS; `index.css` keeps only the ungraded pixel-grid block.

**Tech Stack:** C++17 with RmlUi, CMake/CTest, Deno + SolidJS, headless Chromium through the existing `check:ui` harness, Python >= 3.10 PEP 723 `uv run` scripts (fonttools 4.69.1, brotli 1.2.1), `unittest`.

**Spec:** `docs/superpowers/specs/2026-12-19-design-rules-audit.md`, section "I4 Real weights and a stem floor".

**Rules closed (both `must`):**
- `type-families`: "At most two families (one UI sans, one monospace), shipped as real weight files with no synthetic bold."
- `type-stem-floor`: "Stems render at least one device pixel wide: size_px * stem_ratio * dpr >= 1. With typical ratios that means no weight below 400 under 24 px at 1x."

Also helps `type-weight-before-size` (should): "Build hierarchy with weight and luminance first, size second."

**Spec decision D5, decided 2026-12-19 (spec section 6.1):** the owner delegated the choice, and it is to gate each graded block at its stem floor. Today the graded faces are switched on at `max-resolution: 2dppx`, which is exactly where their stems are thinnest; Tasks 7 and 8 reverse that. Task 1 still produces the before and after captures and leaves them in `web/build/workbench-diffs/type-grades/` for the owner. The controller compares them before Task 7 starts and stops only if an after image shows text that is harder to read than its before image.

## Global Constraints

- "Preserve public C++ APIs and Layer 1 protocol compatibility for downstream hosts." Changes are additive and defaulted; a new protocol field is optional and old peers keep working. This plan changes no header under `include/rmlui_visual/` and no protocol message.
- Layering: `model`, `extensions`, `operators`, the headless domain models, `web_bridge` and `session` stay independent of the RmlUi/GLFW workbench and its renderer modules; `checkWebLayerBoundaries` in `web/scripts/checkRepoContracts.ts` enforces the web layering.
- Strict design tokens: no literal colours or lengths in linted sheets (`deno task check:tokens`, `cmake/CheckDesignTokens.cmake`). New numbers go into `tools/design_tokens/tokens.json` and are regenerated, never typed into a sheet. The dppx floors of this plan appear only in files `generate.py` writes, each beside the formula inputs that produced it.
- Native and web stay in parity; shared C++, TypeScript and Python fixtures live in `tests/parity/`.
- Conventions: sparse `//` comments that explain a non-obvious why; `PascalCase` types, `snake_case` functions and fields, trailing `_` for private C++ members; `std::string_view` parameters; short error-string fragments without trailing periods.
- From the design rules (`C:\Users\HEQ\Projects\design_rules\README.md`): "Fix causes, not instances. When a rule fails, fix the shared layout, token or renderer logic, not one component with an offset." and "Numbers say what they depend on. A number either follows from profile values through a stated formula, or is marked `chosen: true`."
- The working tree carries a large amount of uncommitted work on `main`. A commit step stages only the files its task names, and is run only if the user has asked for commits.
- "Bold" means the Semibold file on both frontends: native registers it in the 700 slot (`FontFace::bold`), web declares it for the range 600-700. Sheets ask for `bold` (native) or 600/700 (web); no other weight exists.
- Out of scope: the 9/11/12/13 px sizes, a monospace family, node-graph text, italic (Review Focus 5). Plex Regular itself is under one device pixel at 12 px and below at 1x (0.080 em stem); that is the recorded disagreement D6 and is not fixed here.
- Icons are not changed. Measured: the Material Symbols subset (weight 300, `tools/material_symbols/subset.py:30`) has a 52/960 = 0.054 em stroke, which is 0.87 device px at the 16 dp icon size at 1x, below one. `type-stem-floor` covers `elements: [type]`; icons fall under the proposed `shape-icons`. The upstream variable font is not in the repo, so the weight that clears the floor cannot be measured here.
- Commands. **BUILD `<target>`** = `cmake --build build-dawn --config Release --target <target>` (tree configured as README.md:1529-1533). **CTEST `<regex>`** = `ctest --test-dir build-dawn -C Release -R "<regex>" --output-on-failure`. Web tasks run from `web/`. Python runs through `uv run`. The `studio*` tests need a Vulkan GPU; "Skipped" (exit 77) is not a pass for this plan.

Measured stems (U+0131 bounding-box width / units per em, fontTools) and the floors the generator must reproduce, `floor = ceil(100 / (size_px * stem)) / 100`:

| Block | Face and grade | Stem (em) | Smallest size | Floor (dppx) |
| --- | --- | --- | --- | --- |
| `secondary` | Chrome, GRAD -0.29 | 0.0660 | `--line-badge` x `--font-body` / `--line-tight` = 11.375 px | 1.34 |
| `chrome` | Chrome, GRAD -0.29 | 0.0660 | `--font-micro` = 9 px | 1.69 |
| `accent-label` | Chrome, GRAD -0.72 | 0.0453 | `--font-body` = 13 px | 1.70 |
| `list` | Regular, GRAD -0.83 at 13 px; Regular, GRAD -0.61 at 11.375 px | 0.0400; 0.0506 | per pair | max(1.93, 1.74) = 1.93 |
| removed: inset | Regular, GRAD -0.83 | 0.0400 | 11.375 px | 2.20, above the 2 dppx cap |

Plex Regular is 0.080, Plex Semibold 0.128, both graded faces at GRAD 0 are 0.080.

## Review Focus

1. A host with one face: Studio given `font.ttf`, a `-Regular` file with no sibling, a font in a non-ASCII folder, or a downstream host that never sets `FontFace::bold`. Expected: bold requests draw the regular face, nothing is logged, nothing is synthesised; a Quick Pick match then differs by colour only. Pinned in Tasks 2, 3 and 4.
2. A weight no face declares reaches a sheet through a `var()` fallback, a `--*-weight` custom property, an inline TSX style, a template-string sheet or a C++ `SetProperty` call. Expected: the gate fails and names the file and value. Pinned in Tasks 5 and 6.
3. A fractional device pixel ratio next to a floor (1.25, 1.5, 1.75), and app zoom or text size below 1, which shrinks text under the table's smallest size. Expected: a block is on only at or above its floor and only when zoom x text size is in [1, 1.5]. Pinned in Tasks 7 and 8.
4. A graded face reaches text smaller than the size its floor was derived from, or a new block is added whose floor is above the cap. Expected: the browser check and the generator each fail. Pinned in Tasks 7 and 8.
5. Italic stays a known cross-frontend difference: native shears the regular face for preview tabs (`core/workbench/src/default_stylesheet.hpp:147`, `text_font_engine.cpp:427-433`), the web declares no italic face and sets `font-synthesis: none`, so its DOM text stays upright. No change. Pinned by the existing `missing_italic_slants_only_until_registered` (native) and a new assertion in Task 5 (web), so a change to either is deliberate.

## File Structure

| File | Change |
| --- | --- |
| `apps/studio/src/{main.cpp,studio.cpp,studio.hpp,studio_host.hpp,studio_check.cpp}` | Find, read and register the Semibold sibling; report the weight count in `--check` |
| `core/workbench/src/quick_pick_view.cpp`, `examples/workbench.cpp` | Real weight for a Quick Pick match |
| `tests/canvas_test.cpp`, `tests/CMakeLists.txt`, `tests/studio_cli_unicode.cmake` | Weight contract tests |
| `cmake/CheckCodeStyle.cmake`, `tests/style_fixture/core/model/src/bad_weight.cpp`, `CMakeLists.txt` | Native weight gate |
| `web/scripts/checkRepoContracts.ts` (+ `.test.ts`) | Web weight gate |
| `web/src/index.css`, `web/src/workbench/views/collectionViews.css` | Semibold face; neutral grade defaults; weight pin removed |
| `tools/typography/generate.py` (+ `test_generate.py`) | Grade blocks, stems, floors, generated CSS and TS |
| `web/src/theme/generated/workbenchScreenGrades.generated.{css,ts}` | Generated; the only place a floor is written |
| `web/src/workbench/workbenchAppearance.ts` | `data-workbench-screen-grade` |
| `web/scripts/workbenchTypeGrades.tsx` (new), `workbenchBrowser.ts`, `checkWorkbenchUi.ts`, `workbenchUiContract.tsx`, `workbenchAppearanceContract.tsx` | Specimen, captures, browser floor check |

---

### Task 1: Sign-off captures for the grade floor

**Files:**
- Create: `web/scripts/workbenchTypeGrades.tsx`
- Modify: `web/scripts/workbenchBrowser.ts` (after `saveVisualDiff`, :209), `web/scripts/checkWorkbenchUi.ts:17-56,95`, `web/scripts/workbenchUiContract.tsx:328-332`

**Interfaces:**
- Produces in `workbenchBrowser.ts`: `saveCapture(name: string, image: ImageData): Promise<string>`, sending driver command `"saveCapture"` with `{ name, png }`. The driver writes `web/build/workbench-diffs/type-grades/<name>.png`, rejects a name outside `/^[a-z0-9-]+$/`, and returns the path.
- Produces in `workbenchTypeGrades.tsx`: `mountGradeSpecimen(): () => void` and `captureTypeGrades(textReady: () => Promise<unknown>, detachText: () => void): Promise<void>`. Task 8 reuses `mountGradeSpecimen` and the `data-grade-use` names.

- [ ] **Step 1: Write the specimen.** `mountGradeSpecimen` renders into `#root` under `ThemeProvider` with `initialVSCodeTheme={JSON.stringify(VSCODE_BUILTIN_THEMES.dark2026)}`, sets `data-workbench-screen-type` on `<html>` (so it does not depend on `navigator.platform`), and returns a disposer that unmounts and restores the attribute. Everything sits in `<div class="app-workspace-area--inset-sidebars">`. Each row carries `data-grade-use` and matches the product selector that the block reaches. A row exercises the block's first face-and-grade pair unless it carries `data-grade-pair="1"`:

| `data-grade-use` | Markup | Text |
| --- | --- | --- |
| `chrome` | `div.workbench-sidebar-title[role=heading]`, `span.workbench-status-item`, `span.workbench-activity-badge`, a plain `p` | `EXPLORER`, `Ln 12, Col 4  UTF-8`, `12`, `The quick brown fox jumps over the lazy dog 0123456789` |
| `secondary` | `.workbench-inspector > span.workbench-property-label` | `Image width` |
| `list` | `.workbench-collection-inspector-list > .workbench-view-empty`; `.workbench-inspector > .workbench-inspector-caption` with `data-grade-pair="1"` | `No objects in this collection`; `Image width 132 µm` |
| `accent-label` | `.workbench-panel-content > .workbench-view-empty--guide > button.workbench-view-action` | `Add Cube` |
| `inset` | `.workbench-inspector > span` | `Transform Rotation Scale` |

- [ ] **Step 2: Add the capture mode.** In `checkWorkbenchUi.ts`: `case "saveCapture"` as above; when `Deno.env.get("RMLUI_VISUAL_TYPE_GRADES") === "1"`, set `document.documentElement.dataset.uiCaptures = "type-grades"` before the `runContract` call at :95 and print the output folder instead of the parity line. In `workbenchUiContract.tsx:330`, run `captureTypeGrades(textReady, detachText)` instead of `run()` when that dataset value is present. A normal `deno task check:ui` is unchanged.
- [ ] **Step 3: Write `captureTypeGrades`.** For `dpr` in `[1, 2]`: `await viewport(1280, 800, dpr)`; capture `before` (the sheet as it is), then append a `<style>` holding the block below for that `dpr`, capture `after`, remove the style. Do the whole loop twice: first with the text layer attached (`await textReady()` before each capture, names end `-painted`), then after `detachText()` (names end `-dom`). Names: `<before|after>-<1|2>x-<painted|dom>`, eight files. For each before/after pair, count differing pixels and print `type grades <dpr>x <layer>: <n> px differ` through `saveVisualDiff(report)`.

```css
/* after, 1x: every floor is above 1 dppx */
:root[data-workbench-screen-type][data-vscode-theme-kind="vscode-dark"] {
  --workbench-font-family: var(--workbench-plex);
  --workbench-inset-family: var(--workbench-plex-inset);
  --workbench-secondary-family: var(--workbench-plex-inset);
  --workbench-list-family: initial;
  --workbench-caption-grade: initial;
  --workbench-screen-grade: 0;
}
:root[data-workbench-screen-type] .workbench-view-empty--guide .workbench-view-action {
  font-variation-settings: "GRID" round(nearest, calc(var(--workbench-grid-em) / 1px), 1), "GRAD" 0 !important;
}
/* after, 2x: every block is on; only the removed inset family changes */
:root[data-workbench-screen-type][data-vscode-theme-kind="vscode-dark"] {
  --workbench-inset-family: var(--workbench-plex-inset);
}
```

- [ ] **Step 4: Run.** From `web/`: PowerShell `$env:RMLUI_VISUAL_TYPE_GRADES = "1"; deno task check:ui; Remove-Item Env:RMLUI_VISUAL_TYPE_GRADES`. Expected: eight PNGs in `web/build/workbench-diffs/type-grades/` and four `px differ` lines. Then `deno task check:ui` without the variable. Expected: `Chromium workbench UI parity passed`.
- [ ] **Step 5: Report the captures.** In the task report give the eight file paths, the four `px differ` lines, the floor table from Global Constraints, and these facts:
  - Studio installs a text layer (`web/src/workbench/typography/dom.ts`, `web/src/app/StudioApp.tsx:79`) that paints labels with the native engine's ungraded Plex Regular and Semibold. The `-painted` pairs show Studio as shipped; the `-dom` pairs show what a page without the layer, a focused field, or a failed engine shows.
  - After the change, by Windows display scaling: 100% and 125% no graded text (dark matches the weight light already has); 150% muted inset labels only; 175% adds body text, chrome labels and the accent label; 200% adds list empty text and inspector captions. The menu bar and inset panes are never graded, and `WorkbenchScreen-Semibold.woff2` is no longer shipped.
  - The harness runs Chromium with `--disable-lcd-text --font-render-hinting=none`, so the PNGs show greyscale antialiasing, not ClearType. Judge weight, not fringes.
  - The question: approve gating each block at its floor (Tasks 7-8), keep today's look and waive `type-stem-floor` for the graded faces, or remove the graded faces outright.
- [ ] **Step 6: Commit** (only if asked): stage the four files above; message `Add a type-grade specimen and capture mode to the UI contract harness`.

### Task 2: Font-engine weight contract

**Files:**
- Modify: `tests/canvas_test.cpp` (new case after `missing_italic_slants_only_until_registered`, :876; register it in `run_cases`, :3858), `tests/CMakeLists.txt:231-232`

**Interfaces:**
- Produces: compile definition `RMLUI_VISUAL_TEST_BOLD_FONT` on `canvas_test`, the absolute path of `examples/notes/resources/IBMPlexSans-Semibold.ttf`.

- [ ] **Step 1: Write the test.**

```cpp
void bold_falls_back_until_a_bold_face_is_registered() {
    CanvasHarness h(1, 640, 400);
    h.frame();
    auto* engine = Rml::GetFontEngineInterface();
    const auto& family = h.body().GetComputedValues().font_family();
    constexpr auto upright = Rml::Style::FontStyle::Normal;
    const auto face = [&](int weight) {
        return engine->GetFontFaceHandle(family, upright, static_cast<Rml::Style::FontWeight>(weight), 13);
    };
    const auto regular = face(400);
    check(regular && face(700) == regular && face(600) == regular, "a lone face does not serve every weight");
    check(engine->LoadFontFace(RMLUI_VISUAL_TEST_BOLD_FONT, 0, family, upright, Rml::Style::FontWeight::Bold, false),
        "cannot register the bold face");
    const auto bold = face(700);
    const Rml::String language, text = "Weights";
    const Rml::TextShapingContext context{language};
    check(face(400) == regular, "registering bold changed the regular face");
    check(bold && bold != regular, "bold did not select the registered bold face");
    check(face(600) == bold && face(500) == regular, "a weight between the faces did not take the nearer one");
    check(engine->GetStringWidth(bold, text, context) > engine->GetStringWidth(regular, text, context),
        "the bold face does not have Semibold advances");
}
```

- [ ] **Step 2: Run it and see it fail.** BUILD `canvas_test`. Expected: a compile error naming `RMLUI_VISUAL_TEST_BOLD_FONT`.
- [ ] **Step 3: Add the compile definition** beside `RMLUI_VISUAL_TEST_FONT`. No engine change is expected: this pins `match()` (`core/workbench/src/text_font_engine.cpp:460-468`) as the contract Tasks 3 and 4 rely on. If the test fails once it compiles, report it; do not weaken the assertions.
- [ ] **Step 4: Run it and see it pass.** BUILD `canvas_test`, then CTEST `^canvas$`. Expected: `canvas_test.cpp: <N> cases passed`, N one higher than before.
- [ ] **Step 5: Commit** (only if asked): stage the two files; message `Pin the font engine's weight fallback and bold selection`.

### Task 3: Studio registers Regular and Semibold

**Files:**
- Modify: `apps/studio/src/studio.hpp:129`, `apps/studio/src/studio_host.hpp:131-143`, `apps/studio/src/studio.cpp:68-82,1246`, `apps/studio/src/main.cpp:202-222,334-355`, `apps/studio/src/studio_check.cpp:697,734,772-802`
- Modify: `tests/studio_cli_unicode.cmake`, `web/src/workbench/views/collectionViews.css:39-43`, `README.md:2445`

**Interfaces:**
- Produces in `studio.hpp`: `std::filesystem::path bold_sibling(const std::filesystem::path& font);` (defined in `studio.cpp`) and `int run_studio_check(GLFWwindow* window, const std::vector<unsigned char>& font, const std::vector<unsigned char>* bold_font = nullptr);`
- Produces in `studio_host.hpp`: `const std::vector<unsigned char>* bold_font = nullptr;` in `StudioOptions`, non-owning, with the comment that the bytes outlive the studio as `font` does.
- `--check` prints `Studio font weights: <1|2>` on the line before `Studio check passed`.

- [ ] **Step 1: Record the native-against-web baseline before touching anything.** From `web/`: `deno task build`, then `deno run --allow-net --allow-run --allow-read --allow-write --allow-env scripts/verifyStudioBrowserSmoke.ts ../build-dawn/Release/rmlui_visual_studio.exe --compare --output ../build-dawn/render-gallery/weights-before`. Keep its `report.json` (one `changed` pixel count per state and theme).
- [ ] **Step 2: Write the failing tests.** In `tests/studio_cli_unicode.cmake`: after the existing run, fail unless `output` matches `Studio font weights: 1`; then copy `IBMPlexSans-Regular.ttf` and `IBMPlexSans-Semibold.ttf` into `Café 雪/` as `Sans-Regular.ttf` and `Sans-Semibold.ttf`, run `"${STUDIO}" ".../Sans-Regular.ttf" --check`, and fail unless the status is 0 and the output matches `Studio font weights: 2`. In `studio_check.cpp`, before the Studio is built at :779, check the pure mapping: `bold_sibling("a/IBMPlexSans-Regular.ttf") == "a/IBMPlexSans-Semibold.ttf"`, `bold_sibling("a/Sans-Regular.otf") == "a/Sans-Semibold.otf"`, and an empty path for `"a/font.ttf"`, `"a/Regular.ttf"` and `"a/Sans-Bold.ttf"`.
- [ ] **Step 3: Run and see them fail.** BUILD `rmlui_visual_studio` fails to compile (`bold_sibling` undeclared).
- [ ] **Step 4: Implement.**
  - `bold_sibling`: when `font.stem()` ends with `-Regular`, return the same folder, the stem with that suffix replaced by `-Semibold`, and the same extension; otherwise an empty path. It maps names only and does not touch the disk. Build the result from `std::filesystem::path` pieces, never from `path::string()`, so a non-ASCII folder survives.
  - `main.cpp` `run_with_font`: read the sibling the way `font` is read; an empty path or unreadable file means no bold face, silently. Pass `&bold` (or `nullptr`) in `StudioOptions::bold_font` for `run_studio` and as the third argument of `run_studio_check`. A sibling that is readable but not a font fails start-up with the existing `Cannot load workbench font` error, as a bad main font does.
  - `studio.cpp` `workbench_options` gains `const std::vector<unsigned char>* bold_font` and, when set, appends `{bold_font->data(), bold_font->size(), font_family, false, true}` to `options.fonts`.
  - `studio_check.cpp`: all three `Studio` constructions set `options.bold_font`. With the :779 studio alive, compute `weights = face(Bold) != face(Normal) ? 2 : 1` from `Rml::GetFontEngineInterface()->GetFontFaceHandle("Studio Sans", Rml::Style::FontStyle::Normal, weight, 13)`, `check(weights == (bold_font ? 2 : 1), "Studio did not register the bold face it was given")`, and print the count from the engine, not from the pointer.
  - `print_usage`: add the line `A font-file named *-Regular.* also loads *-Semibold.* beside it as the bold weight`. Add the same sentence under the Studio command at `README.md:2445`.
- [ ] **Step 5: Remove the web pin that mirrored the collapsed weight.** In `collectionViews.css`, delete `--collection-selected-weight: 400;` (:43) and write `font-weight: 600;` at :40. Native `.collection-row.selected .collection-title` is now Semibold too.
- [ ] **Step 6: Run and see them pass.** BUILD `rmlui_visual_studio`, then CTEST `^studio(_cli_unicode)?$`. Expected: both pass; with `-V` the `studio` log ends `Studio font weights: 2` then `Studio check passed`. If an existing geometry assertion fails on a bold label, its expectation encoded the Regular advance: update the number, do not pin the label back to normal.
- [ ] **Step 7: Compare native and web again.** `deno task build`, then the Step 1 command with `--output ../build-dawn/render-gallery/weights-after`. The script passes the Regular path (:291), so the sibling is found. Expected: no entry of `report.json` has a larger `changed` than in `weights-before`. Where one does, the element is one of the twelve native bold rules (`default_stylesheet.hpp:169,244,326`, `workbench_views_stylesheet.hpp:474,481,484,597,625,761`, `inspector_stylesheet.hpp:21,114,116`) or `viewport_stats.cpp:85`; set its web rule to 600.
- [ ] **Step 8: Commit** (only if asked): stage the files above; message `Load the Semibold sibling as Studio's bold weight`.

### Task 4: Quick Pick matches use the real weight

**Files:**
- Modify: `core/workbench/src/quick_pick_view.cpp:126-129,153-154`, `examples/workbench.cpp:1919-1927`

- [ ] **Step 1: Change the example's check first.** Replace the `has_font_effect()` assertion with: every match has `GetComputedValues().font_weight() == Rml::Style::FontWeight::Bold` and `!GetComputedValues().has_font_effect()`; message `A Quick Pick match is not bold`. Rewrite the comment at :1919 to say a match is bold, as VS Code's is.
- [ ] **Step 2: Run it and see it fail.** BUILD `rmlui_visual_example`, then `build-dawn/Release/rmlui_visual_example examples/notes/resources/IBMPlexSans-Regular.ttf --check`. Expected: non-zero exit with `A Quick Pick match is not bold`.
- [ ] **Step 3: Implement.** At :128-129 replace the `font-effect` declaration with `font-weight: bold;`. At :153-154 delete the `font-effect` declaration and keep the colour. Replace the comment at :126-127 with: `VS Code bolds a match. A host that registers one face draws it in the regular weight, told apart by color alone`.
- [ ] **Step 4: Run and see it pass.** The command of Step 2 exits 0 (this host has one face, which pins Review Focus 1). CTEST `^(studio|design_tokens_literals|code_style)$` passes.
- [ ] **Step 5: Commit** (only if asked): stage the two files; message `Bold Quick Pick matches with the registered weight instead of a shadow`.

### Task 5: Web default family declares Semibold, and a gate holds sheets to declared weights

**Files:**
- Modify: `web/scripts/checkRepoContracts.ts` (new exports; wiring in `main`, :651-674), `web/scripts/checkRepoContracts.test.ts`, `web/src/index.css:9-19,184`, `web/scripts/workbenchAppearanceContract.tsx:94,290`

**Interfaces:**
- Produces: `declaredFontWeights(css: string, family: string): [number, number][]` (one closed range per `@font-face` block of that family; a single value `w` is `[w, w]`, a missing descriptor `[400, 400]`) and `checkFontWeights(path: string, source: string, declared: readonly (readonly [number, number])[]): string[]`.
- `checkFontWeights` rules: mask `@font-face` blocks; read every `font-weight: v`, `"font-weight": v` and every custom property whose name ends in `-weight` or contains `fontWeight`; `normal` is 400, `bold` is 700, an integer is itself, `var(--x, v)` is checked as `v`; `var(--x)`, `inherit`, `initial`, `unset`, `revert` pass. A number in no range gives `<path>: font-weight <v> has no declared face (declared: 400, 600-700)`. Anything else (`bolder`, `lighter`, `calc()`) gives `<path>: font-weight <v> cannot be checked against the declared faces`. Paths under `src/icons/` (the icon family declares its own 300 face) and `*.test.ts(x)` are skipped.

- [ ] **Step 1: Write the failing tests** in `checkRepoContracts.test.ts`, using its `expectErrors`:

```ts
Deno.test("font weights resolve to a declared face", () => {
  const declared = declaredFontWeights(
    `@font-face { font-family: "IBM Plex Sans"; font-weight: 400; }
     @font-face { font-family: "IBM Plex Sans"; font-weight: 600 700; }
     @font-face { font-family: "Other"; font-weight: 300; }`, "IBM Plex Sans");
  if (JSON.stringify(declared) !== "[[400,400],[600,700]]") throw new Error(JSON.stringify(declared));
  expectErrors(checkFontWeights("src/a.css",
    ".a{font-weight:600}.b{font-weight:bold}.c{font-weight:var(--w, 400)}.d{font-weight:inherit}@font-face{font-weight:300}", declared));
  expectErrors(checkFontWeights("src/a.css", ".a { font-weight: 500; }", declared), "src/a.css: font-weight 500 has no declared face");
  expectErrors(checkFontWeights("src/a.css", ".a { font-weight: var(--w, 300); --row-weight: 800; }", declared), "font-weight 300", "font-weight 800");
  expectErrors(checkFontWeights("src/a.tsx", `<div style={{ "font-weight": "500" }} />; const s = { "font-weight": 900 };`, declared), "font-weight 500", "font-weight 900");
  expectErrors(checkFontWeights("src/a.ts", "const sheet = `.x { font-weight: 800; }`;", declared), "font-weight 800");
  expectErrors(checkFontWeights("src/a.css", ".a { font-weight: bolder; }", declared), "font-weight bolder cannot be checked");
  expectErrors(checkFontWeights("src/icons/workbenchIcon.css", ".i { font-weight: 300; }", declared));
});
Deno.test("the web declares no italic face and never synthesises one", async () => {
  const css = await Deno.readTextFile(new URL("../src/index.css", import.meta.url));
  if (/@font-face\s*\{[^}]*font-style:\s*(italic|oblique)/.test(css)) throw new Error("an italic face is declared: revisit native parity");
  if (!/font-synthesis:\s*none/.test(css)) throw new Error("font-synthesis: none is gone");
});
```

Also add a browser check, `checkBoldAdvances()`, in `workbenchAppearanceContract.tsx` beside `checkChromeAdvances` (:94), run where that one runs (:290). For every element with `data-workbench-text-run` whose computed `fontWeight` is 600 or more and whose `scrollWidth` does not exceed its `clientWidth`: select its contents with a `Range` and require `near("<selector> bold advance", range.getBoundingClientRect().width, Number.parseFloat(getComputedStyle(node, "::before").backgroundSize), 1)`, so the box the browser lays out is as wide as the run the text layer paints. It fails when it finds no such element. This is the cause of a finding in the audit (`type-title-priority`): the browser lays out bold text with Regular advances while the text layer paints Semibold, so the dialog title "New Document" gets a box 89.8 px wide, is painted 93 px wide, and loses part of its last glyph with no ellipsis.

- [ ] **Step 2: Run and see them fail.** `deno test --allow-read --allow-env scripts/checkRepoContracts.test.ts`. Expected: the first test fails on the missing exports. `deno task check:ui` fails in `checkBoldAdvances` with a bold label about 3 px narrower than its painted run.
- [ ] **Step 3: Implement the two functions and wire them.** In `main`, `declared = declaredFontWeights(await read("src/index.css"), "IBM Plex Sans")`, then `checkFontWeights` on every `.css`, `.ts` and `.tsx` under `src` (the loop reads stylesheets too now).
- [ ] **Step 4: See the gate fail on the product.** `deno task check:contracts`. Expected: exit 1 with one line per 600 or 700 use, for example `src/workbench/workbenchChrome.css: font-weight 700 has no declared face (declared: 400)`.
- [ ] **Step 5: Declare the face.** After `index.css:19` add an `@font-face` for `"IBM Plex Sans"` with `src: url("../../examples/notes/resources/IBMPlexSans-Semibold.ttf") format("truetype")`, `font-weight: 600 700`, `font-style: normal`, `ascent-override: 110%`, `descent-override: 20%`, `font-display: block`. Replace the comment at :184 with `/* A missing weight or style falls back to a declared face, as the native engine does. */`.
- [ ] **Step 6: Run and see it pass.** `deno task check:contracts` exits 0; `deno task test`, `deno task check:tokens`, `deno task typecheck`, `deno task lint`, `deno task build` pass; `deno task check:ui` prints `Chromium workbench UI parity passed`, `checkBoldAdvances` included. A `check:ui` failure on a 600/700 label means its expectation encoded the Regular advance: recompute it with `engine.measure(text, { px, weight: 600, spacing: 0 })`; do not pin the label to 400. If `tests/parity/screenshots/web.png` differs, export with `RMLUI_VISUAL_SCREENSHOTS=1`, review `web.diff.png`, and replace the baseline only for a bold-label change.
- [ ] **Step 7: Commit** (only if asked): stage the three files (and the baseline if replaced); message `Declare Plex Semibold for 600-700 on the web and gate font weights`.

### Task 6: Native gate for font weights

**Files:**
- Modify: `cmake/CheckCodeStyle.cmake:16-47` (inside the per-file loop), `CMakeLists.txt:85-88`
- Create: `tests/style_fixture/core/model/src/bad_weight.cpp`

This gate lives here, not in `CheckDesignTokens.cmake`, because it reads every C++ file of every unit (so it also sees `SetProperty("font-weight", ...)` and `modules/viewport`) and has a negative-fixture test.

- [ ] **Step 1: Write the fixture and its tests.** `bad_weight.cpp` holds two lines, one per form the gate must read: `const char* sheet = R"rcss(.title { font-weight: 600; })rcss";` and `void thin(Rml::Element* e) { e->SetProperty("font-weight", "lighter"); }`. In `CMakeLists.txt` add `code_style_detect_font_weight_rcss` and `code_style_detect_font_weight_cpp`, each the same command as `code_style_detect_violation`, with `PASS_REGULAR_EXPRESSION` `"bad_weight[.]cpp: font-weight 600 has no registered face"` and `"bad_weight[.]cpp: font-weight lighter has no registered face"`.
- [ ] **Step 2: Run and see it fail.** From the repo root: `cmake -DROOT="$PWD/tests/style_fixture" -P cmake/CheckCodeStyle.cmake`. Expected: the output has `bad.cpp: using namespace std is forbidden` and no `bad_weight.cpp` line.
- [ ] **Step 3: Implement.** For each scanned source, match `font-weight"?[ \t]*[:,][ \t]*"?([A-Za-z0-9_-]+)`; any value other than `normal` or `bold` appends `${shown}: font-weight ${value} has no registered face (FontFace registers normal and bold)`.
- [ ] **Step 4: Run and see it pass.** The Step 2 command now prints both `bad_weight.cpp` lines. `cmake -DROOT="$PWD" -P cmake/CheckCodeStyle.cmake` exits 0 with no output (all 21 current values are `normal` or `bold`). Then `cmake -S . -B build-dawn` and CTEST `^code_style`. Expected: 4 tests pass.
- [ ] **Step 5: Commit** (only if asked): stage the three files; message `Gate native font-weight values to the registered faces`.

### Task 7: The generator owns grade floors

**Files:**
- Modify: `tools/typography/generate.py`, `tools/typography/test_generate.py`, `.github/workflows/ci.yml:21`
- Create (generated): `web/src/theme/generated/workbenchScreenGrades.generated.css`, `web/src/theme/generated/workbenchScreenGrades.generated.ts`
- Delete: `web/src/theme/generated/WorkbenchScreen-Semibold.woff2`
- Modify: `web/src/index.css:1-7,60-74,104-118,157,163-165`, `web/src/workbench/workbenchAppearance.ts:75-99,123`

**Interfaces:**
- Produces in `generate.py`: `MAX_DPPX = 2.0` (comment: chosen; the grades correct low-density rasterisation); frozen dataclasses `GradePair(face: str, grade: float, families: tuple[str, ...], smallest: str)` and `GradeBlock(name: str, theme: str | None, declarations: tuple[str, ...], pairs: tuple[GradePair, ...])`; `GRADE_BLOCKS`, the four rows of the Global Constraints table in that order (`list` last, its first pair Regular -0.83 at `--font-body`); `stem_em(font: TTFont, grade: float | None = None) -> float`; `floor_dppx(size_px: float, stem: float) -> float`; `grade_floors(blocks=GRADE_BLOCKS) -> list[dict]` (per block `name`, `min_dppx`, `pairs`, and per pair `families`, `grade`, `stem_em`, `smallest_px`; it opens `OUTPUT / f"WorkbenchScreen-{face}.woff2"` as `ChromeTest` does, and calls `sys.exit(f"{name}: floor {floor} dppx is above the {MAX_DPPX} dppx cap")` when a block cannot be activated); `render_css(floors) -> str`; `render_ts(floors) -> str`. `smallest` is a token name, or `inset-caption`. Families: `chrome` `("Workbench Screen", "Workbench Screen Label")`, `secondary` `("Workbench Screen Secondary",)`, `accent-label` as `chrome`, `list` `("Workbench Screen List",)` for both pairs.
- Produces in the generated TS: `export const SCREEN_GRADE_BLOCKS = [{ name, minDppx, maxDppx, pairs: [{ families, grade, stemEm, smallestPx }] }, ...] as const;`
- Produces on `<html>`: attribute `data-workbench-screen-grade`.
- Declarations per block: `secondary`: `--workbench-secondary-family: "Workbench Screen Secondary", var(--workbench-plex-inset)`. `chrome`: `--workbench-font-family: "Workbench Screen", var(--workbench-plex)` and `--workbench-screen-grade: -0.29`. `accent-label` (theme `None`): `--workbench-accent-grade: -0.72`. `list`: `--workbench-list-family: "Workbench Screen List", var(--workbench-plex)` and `--workbench-caption-grade: "GRAD" -0.61`.

- [ ] **Step 1: Write the failing tests** in `test_generate.py` (add `import dataclasses`):

```python
class GradeFloorTest(unittest.TestCase):
    def test_floors_follow_from_stem_and_smallest_size(self):
        floors = {block["name"]: block for block in gen.grade_floors()}
        self.assertEqual({name: block["min_dppx"] for name, block in floors.items()},
                         {"secondary": 1.34, "chrome": 1.69, "accent-label": 1.70, "list": 1.93})
        for block in floors.values():
            for pair in block["pairs"]:
                self.assertGreaterEqual(pair["smallest_px"] * pair["stem_em"] * block["min_dppx"], 1.0)
                self.assertLess(pair["stem_em"], 0.08)  # every pair is lighter than Plex Regular
        self.assertEqual(floors["secondary"]["pairs"][0]["smallest_px"], 11.375)

    def test_a_block_that_cannot_reach_one_pixel_is_refused(self):
        inset = dataclasses.replace(gen.GRADE_BLOCKS[-1], name="inset",
                                    pairs=(dataclasses.replace(gen.GRADE_BLOCKS[-1].pairs[0], smallest="inset-caption"),))
        with self.assertRaises(SystemExit) as refused:
            gen.grade_floors((inset,))
        self.assertIn("inset: floor 2.2 dppx is above the 2.0 dppx cap", str(refused.exception))

    def test_css_gates_each_block_at_its_floor(self):
        css = gen.render_css(gen.grade_floors())
        self.assertEqual(css.count("@media"), 4)
        self.assertIn("(min-resolution: 1.69dppx) and (max-resolution: 2dppx) and (forced-colors: none) and (not (prefers-contrast: more))", css)
        self.assertIn(':root[data-workbench-screen-grade][data-vscode-theme-kind="vscode-dark"]', css)
        self.assertNotIn("Workbench Screen Inset", css)
```

- [ ] **Step 2: Run and see them fail.** `uv run --with fonttools==4.69.1 --with brotli==1.2.1 python -m unittest discover -s tools/typography`. Expected: `AttributeError: module 'generate' has no attribute 'grade_floors'`.
- [ ] **Step 3: Implement in `generate.py`.** `stem_em` is the bounding-box width of the glyph mapped from U+0131 over `font.getGlyphSet(location={"GRAD": grade})`, divided by units per em. Sizes come from `tools/design_tokens/tokens.json` by token name; `inset-caption` is `--line-badge * --font-body / --line-tight`. A block's floor is the largest floor of its pairs. `render_css` writes one `@media screen and (min-resolution: <floor>dppx) and (max-resolution: 2dppx) and (forced-colors: none) and (not (prefers-contrast: more))` block per entry, preceded by a comment with face, grade, stem, size and quotient; the selector is `:root[data-workbench-screen-grade]` plus `[data-vscode-theme-kind="vscode-dark"]` for a dark block. `main` writes both files with `\n` endings, compares them under `--check` with `\r\n` normalised, and no longer generates the `Semibold` face.
- [ ] **Step 4: Edit `index.css`.** Import the generated sheet after line 7. Delete both `"Workbench Screen Inset"` faces (:60-74), the dark variable block (:105-111) and the light `--workbench-screen-grade: 0` rule (:116-118). At :157 write `"GRAD" var(--workbench-screen-grade, 0)`; at :165 `"GRAD" var(--workbench-accent-grade, 0)`. The outer media query and the `GRID` block stay: pixel-grid advances do not depend on grade (`ChromeTest.test_native_advances_across_grades`), and `checkChromeAdvances` still expects them at 1x.
- [ ] **Step 5: Edit `workbenchAppearance.ts`.** Save, toggle and restore `data-workbench-screen-grade` exactly as `screenType` is; toggle with `windows && text * zoom >= 1 && text * zoom <= 1.5`, with the comment `// The grade floors assume the token sizes. Below 1 the text is smaller than they allow`.
- [ ] **Step 6: Generate and see everything pass.** `uv run tools/typography/generate.py`, then `uv run tools/typography/generate.py --check` (exit 0) and the Step 2 command (`OK`). Add that unittest command to `ci.yml` after line 21. From `web/`: `deno task check:tokens`, `deno task check:contracts`, `deno task typecheck`, `deno task lint`, `deno task test`, `deno task build`, `deno task check:ui` all pass.
- [ ] **Step 7: If `tools/design_rules/profile_inputs.yaml` exists** (the design-rules gate has landed): remove its `screen_chrome`, `screen_regular` and `screen_semibold` faces (that gate measures a face's default instance at `dpr_min` and cannot see a gated activation; `generate.py --check` now asserts these floors), update the test rows that name them, regenerate the profile, delete the two `fix-planned` `type-stem-floor` baseline entries, and run `uv run tools/design_rules/check.py`. Expected: `design rules: PASS` with two fewer known disagreements.
- [ ] **Step 8: Commit** (only if asked): stage the files above; message `Activate each graded face only at its stem floor`.

### Task 8: Browser check that no graded face renders below its floor

**Files:**
- Modify: `web/scripts/workbenchTypeGrades.tsx`, `web/scripts/workbenchUiContract.tsx:300-309`, `web/scripts/workbenchAppearanceContract.tsx:94-126`

**Interfaces:**
- Consumes: `mountGradeSpecimen` (Task 1), `SCREEN_GRADE_BLOCKS` and `data-workbench-screen-grade` (Task 7).
- Produces: `checkTypeGrades(): Promise<void>`, registered in the run list as `grades`.

- [ ] **Step 1: Write the check.** `checkTypeGrades` mounts the specimen, sets `data-workbench-screen-grade` itself (so it runs on any OS), and for `dpr` in `[1, 1.25, 1.5, 1.75, 2]` calls `viewport(1280, 800, dpr)` and asserts, for every block and every `[data-grade-use="<name>"]` text element:
  - at `dpr >= minDppx`: the first computed family is one of the `families` of the row's pair (`pairs[data-grade-pair ?? 0]`), the `"GRAD"` value in `font-variation-settings`, when one is present, equals the pair's `grade`, and `parseFloat(fontSize) >= smallestPx - 0.01`. For `accent-label` the `"GRAD" -0.72` setting must be present and the family is not checked;
  - below it: the first family does not start with `Workbench Screen`, or its `"GRAD"` is `0`;
  - the `inset` rows never use a `Workbench Screen` family.
  Errors read `Web type grades: <use> at <dpr>x: expected <state>, got <family> <fontVariationSettings> <px>px`. Restore the viewport in `finally`.
- [ ] **Step 2: Pin the zoom condition** in `checkChromeAdvances` (it already returns early off Windows): with zoom 1 the root has both `data-workbench-screen-type` and `data-workbench-screen-grade`; after `prefs.set("zoom", 0.9)` it keeps the first and loses the second; after `prefs.set("zoom", 1.5)` it has both.
- [ ] **Step 3: See it fail against a wrong floor.** In the generated CSS change `min-resolution: 1.69dppx` to `1dppx` by hand and run `deno task check:ui`. Expected: `web grades: ... Web type grades: chrome at 1x: expected ungraded, got "Workbench Screen" ...`. Restore with `uv run tools/typography/generate.py`; `--check` exits 0.
- [ ] **Step 4: Run and see it pass.** `deno task check:ui` prints `Chromium workbench UI parity passed`. If a row renders smaller than its pair's `smallestPx`, the table is wrong, not the row: lower that pair's `smallest` in `GRADE_BLOCKS` to the token that produces the size, regenerate, and update the expected floors in Task 7's test. Then delete the `after` emulation style from `captureTypeGrades` (the sheet is now the real thing) and keep one capture per `dpr` and layer.
- [ ] **Step 5: Prove Studio as shipped did not move at 1x.** `deno task build`, then the Task 3 Step 1 command with `--output ../build-dawn/render-gallery/weights-floor`. Expected: every `changed` count equals the one in Task 3's `weights-after` report.
- [ ] **Step 6: Commit** (only if asked): stage the three files; message `Check graded faces against their floors in the browser`.
