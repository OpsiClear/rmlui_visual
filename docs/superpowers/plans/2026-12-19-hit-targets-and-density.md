# Hit Targets and Density on the Grid Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Every audited pointer target is hittable over at least 24 x 24 dp (44 for a coarse pointer on web) without moving what is drawn, every sash has one 8 dp grab strip on both frontends, and compact density steps spacing down the named 4 dp scale instead of multiplying by 0.8.

**Architecture:** The hit area is separated from the visual box. One token, `--size-target-min`, sizes a transparent overlay centred on each small control: `::after` on web, a `.hit-pad` child element in RmlUi. Tree twisties use the row's leading column in the click handler; sashes use one shared grab constant. Compact density becomes three pure functions mirrored in `design_tokens.cpp` and `web/src/workbench/density.ts`, pinned by one parity fixture. A second fixture declares each archetype's minimum hit size, and both frontends' harnesses probe it at default and compact density.

**Tech Stack:** C++17 with RmlUi (RCSS), SolidJS with CSS custom properties, Deno, CMake/CTest, the `uv run` token generator, headless Chromium (`deno task check:ui`).

**Spec:** `docs/superpowers/specs/2026-12-19-design-rules-audit.md`, section "I7 Hit areas and density on the grid"

**Rules closed (both `must`, check: auto):**
- state-target-size: "Pointer targets are at least 24 x 24 CSS px (28-32 preferred); touch targets at least 44-48."
- space-grid: "Spacing, component sizes and line boxes are multiples of the grid unit (4 px)."

**Open decision for the user (Tasks 1-7 are complete either way):** rows keep VS Code's 22 dp pitch (20 dp compact; timeline rows are 20 dp) and stack with no gap. A row, and anything nested in one (tree twisty, timeline toggle), is therefore at most that tall; 22 dp form fields and text buttons are in the same position. Tasks 1-7 keep 22 and record this as the `row-height` waiver in `tests/parity/hit_targets.json`, where the gate still holds the 22/20 floor. Task 8 is the alternative (rows and controls move to 24) and runs only if the user chooses it.

**Known limits:** native RmlUi has no touch path, so the 44 dp minimum is web only. On web a coarse pointer grows rows, controls, menu items, inputs and toolbar buttons; tabs, headers, tab close, twisties and sashes keep their pointer sizes. Zero-gap 22 px icon groups outside the audit list (title bar actions, view header actions) are not changed.

## Global Constraints

- "Preserve public C++ APIs and Layer 1 protocol compatibility for downstream hosts." Changes are additive and defaulted; a new protocol field is optional and old peers keep working. This plan adds no protocol field.
- Layering: `model`, `extensions`, `operators`, the headless domain models, `web_bridge` and `session` stay independent of the RmlUi/GLFW workbench and its renderer modules; `checkWebLayerBoundaries` in `web/scripts/checkRepoContracts.ts` enforces the web layering.
- Strict design tokens: no literal colours or lengths in linted sheets (`deno task check:tokens`, `cmake/CheckDesignTokens.cmake`). New numbers go into `tools/design_tokens/tokens.json` and are regenerated, never typed into a sheet.
- Native and web stay in parity; shared C++, TypeScript and Python fixtures live in `tests/parity/`.
- Conventions: sparse `//` comments that explain a non-obvious why; `PascalCase` types, `snake_case` functions and fields, trailing `_` for private C++ members; `std::string_view` parameters; short error-string fragments without trailing periods.
- From the design rules (`C:\Users\HEQ\Projects\design_rules\README.md`): "Fix causes, not instances. When a rule fails, fix the shared layout, token or renderer logic, not one component with an offset." and "Numbers say what they depend on. A number either follows from profile values through a stated formula, or is marked `chosen: true`."
- The working tree carries a large amount of uncommitted work on `main`. A commit step stages only the files its task names, and is run only if the user has asked for commits.
- Out of scope: the default value of any off-grid parity token, node graph and canvas hit slop (`canvas_hit_slop`), type sizes.
- Default-density layout must not move: `tests/parity/screenshots/` requires zero differing pixels between frontends. Tasks 1-7 update no baseline.
- Native commands need a build directory configured with workbench, modules and tests. This checkout has `build-dawn` (README.md:1529-1533); the headless `_b` build in CLAUDE.md does not build these tests. Web commands run from `web/`.
- Two rules for a failing gate. A compact spacing number that another test pinned came from 0.8: re-derive it from `tests/parity/density_cases.json`, do not widen a tolerance. An overlay or grab strip that an ancestor clips short of its fixture minimum: give that ancestor the room (padding or `overflow`), do not offset the control.

## Review Focus

1. Fractional device scale (1.5): overlays and grab strips land between device pixels. A probe 1 dp inside the declared minimum still hits. Pinned by `scales` in Tasks 4 and 5.
2. Enlarged text with compact density: `--space-control` must not go negative and a 24 dp item must not shrink. Pinned by `compactEnlarged` in Tasks 1 and 2.
3. A small target beside another target: a click 14 dp right of a twisty's centre selects the row (Tasks 4 and 5), and two adjacent toolbar buttons each answer over their own 24 dp (Tasks 4 and 6).
4. A twisty that must not toggle (a leaf row, or a tree that is filtering): a click in the leading column never toggles. Pinned in Tasks 4 and 5.
5. A split narrower than the grab strip: the strip stays inside the split and takes at most half of each neighbouring pane. Pinned in Task 3.

---

### Task 1: Target tokens and compact density on the scale (native)

**Files:**
- Create: `tests/parity/density_cases.json`
- Modify: `tools/design_tokens/tokens.json` (append to `metrics`); regenerated: `core/workbench/src/design_tokens_table.inc`, `web/src/theme/generated/designTokens.generated.ts`, `web/src/theme/generated/designTokens.generated.css`
- Modify: `core/workbench/src/design_tokens.cpp:45-71`
- Test: `tests/workbench_views_test.cpp` (new case after `read_fixture`, :2022; register in `main`, :2644)

**Interfaces:**
- Produces: tokens `--size-target-min` (24dp), `--size-target-touch` (44dp), `--size-sash-grab` (8dp), `--space-control` (2dp); the fixture below; file-local `compact_space`, `compact_reduction`, `control_gap`, which Task 2 mirrors.

- [ ] **Step 1: Create `tests/parity/density_cases.json`**

```json
{
  "stops": ["--space-1", "--space-2", "--space-3", "--space-4", "--space-5", "--space-6"],
  "compactSpace": { "2": 2, "3": 2, "4": 2, "5": 4, "6": 4, "7": 4, "8": 4, "9": 8, "10": 8, "12": 8, "16": 12, "24": 16 },
  "unscaled": ["--space-menu-separator"],
  "derived": ["--space-control"],
  "compact": {
    "--size-row": 20, "--line-row": 18, "--size-control": 20, "--line-control": 18,
    "--size-menu-item": 24, "--line-menu-item": 22, "--size-input": 24,
    "--size-header": 30, "--size-view-header": 28, "--size-quick-pick-separator": 26,
    "--size-target-min": 24, "--size-sash-grab": 8, "--space-control": 4
  },
  "compactEnlarged": { "textSize": 1.2, "--size-control": 24, "--size-menu-item": 28, "--space-control": 2 },
  "coarse": { "--size-target-min": 44, "--size-row": 44, "--size-control": 44, "--size-menu-item": 44, "--size-input": 44, "--space-control": 2 }
}
```

- [ ] **Step 2: Add the four tokens after `--size-toolbar-separator` and regenerate**

`generate.py` reads only `name` and `value` (lines 38, 55, 76), so `description` and `chosen` are provenance that the generator ignores.

```json
{ "name": "--size-target-min", "value": "24dp", "description": "Minimum pointer target on both axes: design rule state-target-size (WCAG 2.2 SC 2.5.8). Never reduced by density" },
{ "name": "--size-target-touch", "value": "44dp", "description": "Minimum touch target: design rule state-target-size. Web resolves --size-target-min to it for a coarse pointer" },
{ "name": "--size-sash-grab", "value": "8dp", "chosen": true, "description": "Pointer strip across a sash, centred on its line: 2 x the 4 dp grid unit. Equals sash_grab_size in split_view.hpp and sashHitWidth in tests/parity/workbench_chrome.json" },
{ "name": "--space-control", "value": "2dp", "description": "Gap between adjacent icon controls: max(--space-1, --size-target-min - --size-control), recomputed per appearance" }
```

Run: `uv run tools/design_tokens/generate.py`, then `uv run tools/design_tokens/generate.py --check`. Expected: the check prints nothing and exits 0.

- [ ] **Step 3: Write the failing test `density_tokens_follow_fixture`**

Add a helper `std::map<std::string, float> dp_metrics(const WorkbenchAppearance& appearance)` that calls `design_tokens_stylesheet({}, ColorThemeType::Dark, false, appearance)` and reads every `--name: <number>dp;` line. Register the case as `{"density tokens follow fixture", density_tokens_follow_fixture}`. With `base = dp_metrics({})`, `dense` from `compact = true` and `large` from `compact = true, text_size = compactEnlarged.textSize`, it asserts with the file's `expect` (:1054):

```cpp
for (const auto& [name, value] : base) {  // every dp token named --space-*, minus "unscaled" and "derived"
    expect(name + " compact", fixture.at("compactSpace").at(std::to_string(int(value))).get<float>(), dense.at(name));
    expect(name + " compact is a named stop", std::size_t(1), stops.count(dense.at(name)));  // stops: base values of "stops"
}
for (const auto& [name, value] : fixture.at("compact").items()) expect(name + " compact", value.get<float>(), dense.at(name));
for (const auto& [name, value] : fixture.at("compactEnlarged").items())
    if (name != "textSize") expect(name + " compact, enlarged text", value.get<float>(), large.at(name));
```

- [ ] **Step 4: Run it and see it fail.** Run: `cmake --build build-dawn --config Release --target workbench_views_test`, then `ctest --test-dir build-dawn -C Release -R "^workbench_views$" --output-on-failure`. Expected: FAIL, `workbench_views_test.cpp: density tokens follow fixture failed: --space-2 compact: expected 2.0, got 3.0`.

- [ ] **Step 5: Implement in `scaled_length` (`design_tokens.cpp:47-71`)**

Add three file-local functions and use them; the rest of the function stays.
- `float compact_space(float base)`: the largest base value of `--space-1` .. `--space-6` (read from `metric_tokens`, not from a second list) strictly below `base`, or the smallest stop when none is below. It replaces `std::round(base * .8f)` at :68-69.
- `float compact_reduction(float size_base, float amount)`: `size_base < target_min ? amount : std::min(amount, size_base - target_min)`, where `target_min` is the base of `--size-target-min`. A size already under the minimum is the `row-height` waiver and keeps its reduction. Each name at :53-62 passes the base of its own size token (`--size-row` for the row lines, `--line-detail` and `--line-body`; `--size-control`, `--size-menu-item`, `--size-header`, `--size-view-header`, `--size-input`, `--size-quick-pick-separator` for theirs). The amounts 2, 5 and 4 stay.
- `float control_gap(float space_1, float control, float target_min)`: `std::max(space_1, target_min - control)`. A new branch for `--space-control`, before the `--space-` prefix rule, passes the scaled `--space-1` and the scaled `--size-control`.

- [ ] **Step 6: Run and see it pass.** Run: the commands of Step 4, then `cmake -DROOT=. -P cmake/CheckDesignTokens.cmake`, then `ctest --test-dir build-dawn -C Release --output-on-failure`. Expected: `workbench_views_test.cpp: ... cases passed`; the token check prints nothing; `100% tests passed`.

- [ ] **Step 7: Commit (only if the user asked for commits)**, staging exactly this task's files: `git commit -m "Add target-size tokens and step compact spacing down the named scale"`

### Task 2: Compact density on the scale (web)

**Files:**
- Create: `web/src/workbench/density.ts`, `web/src/workbench/density.test.ts`
- Modify: `web/src/workbench/workbenchAppearance.ts:19-28, 125-178`

**Interfaces:**
- Consumes: `tests/parity/density_cases.json` and the Task 1 tokens.
- Produces (pure, no DOM):

```ts
export const COMPACT_REDUCTION: Readonly<Record<string, number>>; // the table at workbenchAppearance.ts:20-28, values unchanged
export function spaceStops(px: Readonly<Record<string, number>>): number[]; // --space-1..--space-6, ascending
export function compactSpace(px: number, stops: readonly number[]): number;
export function compactReduction(sizeBase: number, amount: number, targetMin: number): number;
export function controlGap(space1: number, control: number, targetMin: number): number;
```

- [ ] **Step 1: Write the failing test `density.test.ts`**

Use the assertion import of `web/src/workbench/workbenchPreferences.test.ts:1`. `px` is `DESIGN_METRIC_TOKENS` reduced to its `px` entries as numbers; `cases` and `compact` are `fixture.compactSpace` and `fixture.compact` as `Record<string, number>`; `min` is `px["--size-target-min"]`.

```ts
Deno.test("compact spacing steps down the named scale", () => {
  const stops = spaceStops(px);
  assertEquals(stops, fixture.stops.map((name) => px[name]));
  for (const [name, base] of Object.entries(px)) {
    if (!name.startsWith("--space-") || fixture.unscaled.includes(name) || fixture.derived.includes(name)) continue;
    assertEquals(compactSpace(base, stops), cases[String(base)], name);
  }
});
Deno.test("compact heights stay at or above the minimum target", () => {
  const space1 = compactSpace(px["--space-1"], spaceStops(px));
  for (const [box, amount] of Object.entries(COMPACT_REDUCTION)) {
    assertEquals(px[box] - compactReduction(px[box], amount, min), compact[box], box);
  }
  assertEquals(controlGap(space1, compact["--size-control"], min), compact["--space-control"]);
  assertEquals(controlGap(space1, fixture.compactEnlarged["--size-control"], min), fixture.compactEnlarged["--space-control"]);
});
```

- [ ] **Step 2: Run it and see it fail.** Run: `deno test --allow-read --allow-env src/workbench/density.test.ts`. Expected: FAIL, module `./density.ts` not found.

- [ ] **Step 3: Implement `density.ts` with the three rules of Task 1 Step 5, then use it in `workbenchAppearance.ts`**

- Move the table at :20-28 to `COMPACT_REDUCTION`.
- :130 and :171: when compact, the reduction is `compactReduction(pixels[box], COMPACT_REDUCTION[box], pixels["--size-target-min"])` (`box` is `--size-row` at :171).
- :174-175: `compactSpace(base, stops) * zoom`.
- A new branch before it for `--space-control`: `controlGap(space1, controlHeight, pixels["--size-target-min"]) * zoom`, where `space1` is `--space-1` after the compact rule and `controlHeight` is the `--size-control` height that :130 computes before zoom.

- [ ] **Step 4: Run and see it pass.** Run: the command of Step 2, then `deno task test`, `deno task typecheck`, `deno task lint`, `deno task check:contracts`, `deno task check:ui`. Expected: `ok | 2 passed | 0 failed`; the last prints `Chromium workbench UI parity passed`.

- [ ] **Step 5: Commit (only if asked)**, staging exactly this task's files: `git commit -m "Mirror the compact density scale on web"`

### Task 3: One 8 dp sash grab on both frontends

**Files:**
- Modify: `tests/parity/workbench_chrome.json:16`
- Modify: `core/model/include/rmlui_visual/split_view.hpp`, `core/model/src/split_view.cpp:75-77`, `core/model/src/grid.cpp:54, 115-117`, `core/model/src/workbench_layout.cpp:253-264`, `core/workbench/src/view_stack.cpp:64`
- Modify: `web/src/workbench/workbenchChrome.css:871-927`, `web/src/workbench/components/editorArea.css:305-320`, `web/src/workbench/components/sidebarHeading.css:66-73`, `web/src/workbench/views/collectionViews.css:215-219`, `web/src/workbench/layout/layoutControls.css:35-38`
- Test: `tests/editor_views_test.cpp` (new case), `tests/ui_config_test.cpp:300`, `tests/workbench_views_test.cpp:2285`, `web/scripts/workbenchLayoutGeometry.tsx:257, 448`. The existing `tests/workbench_chrome.hpp:387-398` and `web/scripts/workbench_chrome.tsx:305-316` read the fixture.

**Interfaces:**
- Consumes: `--size-sash-grab`.
- Produces, in `split_view.hpp` (additive; add `#include <limits>`), and on web the custom property `--sash-line` (default 50%):

```cpp
// Pointer strip across a sash, centred on its line: two 4 dp grid units (--size-sash-grab)
inline constexpr float sash_grab_size = 8.f;
// `line` widened across the sash to min(sash_grab_size * scale, room), centred on the line and never narrower than it.
// `orientation` is the sash's own: Vertical widens in x
Rect sash_grab_rect(const Rect& line, Orientation orientation, float scale,
    float room = std::numeric_limits<float>::max());
```

- [ ] **Step 1: Write the failing tests**

Set `"sashHitWidth": 8`. Add `editor_sash_grab_is_wider_than_its_gutter` to `tests/editor_views_test.cpp`, registered like its neighbours:

```cpp
EditorGroups<std::string> editors;
editors.open_background("a");
editors.open_background("b");
editors.split_group(0, SplitDirection::Right, "b");
std::vector<SashDescriptor> sashes;
auto panes = editors.layout_groups({0, 0, 600, 400}, 1, &sashes);
const auto wide = sashes.at(0);
check(wide.hit_rect.width == sash_grab_size, "editor sash grab is not 8 dp");
check(wide.hit_rect.x + wide.hit_rect.width / 2 == wide.line_rect.x + wide.line_rect.width / 2, "grab is not centred on its line");
check(panes[1].second.x - (panes[0].second.x + panes[0].second.width) == 6, "widening the grab moved the editor panes");
panes = editors.layout_groups({0, 0, 12, 400}, 1, &sashes);
const auto narrow = sashes.at(0).hit_rect;
check(narrow.x >= 0 && narrow.x + narrow.width <= 12 &&
    narrow.width <= 3 + (panes[0].second.width + panes[1].second.width) / 2,
    "a narrow split's grab left the split or covered more than half a pane");
```

- `tests/ui_config_test.cpp:300`: extend the condition with `sash->hit_rect.height == sash_grab_size * 1.5f`.
- `tests/workbench_views_test.cpp:2285`: add `check(std::any_of(stack_sections.begin(), stack_sections.end(), [](const auto& s) { return s.sash.height == sash_grab_size; }), "ViewStack sash grab is not 8 dp");`
- `web/scripts/workbenchLayoutGeometry.tsx`: add `sashStraddles(edge: number)`, which throws `Web W08: sash grab does not straddle the panel edge` unless `document.elementFromPoint(x, edge + side * 3)` is the `.workbench-panel-sash` for `side` -1 and 1, with `x` at the sash's centre. Call it at :257 with `panel.bottom` (top panel) and at :448 with the panel edge that sash sits on.

- [ ] **Step 2: Run and see them fail.** Run: `cmake --build build-dawn --config Release --target workbench_views_test editor_views_test ui_config_test`, then `ctest --test-dir build-dawn -C Release -R "^(workbench_views|editor_views|ui_config)$" --output-on-failure`; from `web/`: `deno task check:ui`. Expected: `editor_views_test` and `ui_config_test` do not compile (`sash_grab_size` undeclared); `workbench_views` fails with `native chrome ... inside sash hit: expected true, actual false` and `ViewStack sash grab is not 8 dp`; web fails with `sash hit 3px from center` and the W08 message.

- [ ] **Step 3: Implement natively**

Define `sash_grab_rect` in `split_view.cpp`. The 6 dp in `grid.cpp` and `SplitView` is a layout gutter that panes are placed around, so it stays (rename `sash_hit_width` to `sash_gutter_width`; `SplitView`'s default stays 6) and only `hit_rect` changes: `sash_grab_rect(visual, orientation, scale, gap + (sizes[i] + sizes[i + 1]) * .5f)` at `grid.cpp:115-117` and `split_view.cpp:75-77`. `workbench_layout.cpp:253-264` builds each `hit_rect` as `sash_grab_rect(line_rect, orientation, scale)` and drops `hit`. `view_stack.cpp:64` becomes `std::min(sash_grab_size * scale, room / (2 * gaps))`.

- [ ] **Step 4: Implement on web**

Add one rule after `workbenchChrome.css:888` and delete the four per-component strips (`editorArea.css:305-320`, `workbenchChrome.css:901-908`, `sidebarHeading.css:66-73`, `collectionViews.css:215-219`):

```css
:where(.workbench-sash) { position: relative; }
.workbench-sash::before { content: ""; position: absolute; }
.workbench-sash--vertical::before { inset-block: 0; left: var(--sash-line, 50%); width: var(--size-sash-grab); transform: translateX(-50%); }
.workbench-sash--horizontal::before { inset-inline: 0; top: var(--sash-line, 50%); height: var(--size-sash-grab); transform: translateY(-50%); }
```

The panel sash is a `--space-2` element inside the panel, beside its line, so it sets `--sash-line` to the panel's outer edge: `0%` for `--bottom` (:909) and `--right` (:924), `100%` for `--left` (:920) and `--top` (`layoutControls.css:35`). Its element size stays.

- [ ] **Step 5: Run and see them pass.** Run: the commands of Step 2, plus `deno task check:tokens`. Expected: the three native tests pass; `Chromium workbench UI parity passed`; the token check prints nothing.

- [ ] **Step 6: Commit (only if asked)**, staging exactly this task's files: `git commit -m "Give every sash one 8 dp grab strip centred on its line"`

### Task 4: Hit-target fixture, web overlay and web gate

**Files:**
- Create: `tests/parity/hit_targets.json`, `web/scripts/workbench_hit_targets.tsx`
- Modify: `web/scripts/workbenchUiContract.tsx:20-27, 300-309` (import it and add `targets: check_hit_targets`)
- Modify: `web/src/workbench/workbenchChrome.css` (after :306), `web/src/workbench/components/titleBar.css:16, 39, 112`, `web/src/workbench/views/viewControls.css:845-853`
- Modify: `web/src/modules/scene/CollectionView.tsx:893`, `web/src/modules/timeline/AnimationTracks.tsx:493, 518`, `web/src/workbench/views/TableView.tsx` (the clear button inside `.wb-table-search`, :626)

**Interfaces:**
- Consumes: `--size-target-min`, `--space-control`, the Task 3 sash rule.
- Produces: the fixture (Tasks 5-7 read it) and the class `workbench-hit-target`.

- [ ] **Step 1: Create `tests/parity/hit_targets.json`**

```json
{
  "scales": [1, 1.5],
  "densities": ["default", "compact"],
  "neighborOffset": 14,
  "targets": {
    "toolbarButton": { "min": [24, 24] },
    "tabClose": { "min": [24, 24] },
    "filterClear": { "min": [24, 24] },
    "swatch": { "min": [24, 24], "frontends": ["web"] },
    "dropdownOption": { "min": [24, 24], "frontends": ["native"] },
    "sash": { "min": [8, 24], "waiver": "sash-strip" },
    "row": { "min": [24, 22], "compactMin": [24, 20], "waiver": "row-height" },
    "treeTwisty": { "min": [24, 22], "compactMin": [24, 20], "waiver": "row-height" },
    "timelineToggle": { "min": [24, 18], "waiver": "row-height" }
  },
  "waivers": {
    "row-height": "Rows keep VS Code's 22 dp height (20 dp compact; timeline rows 20 dp less their 1 dp rule) with no gap. See the open decision in docs/superpowers/plans/2026-12-19-hit-targets-and-density.md",
    "sash-strip": "A sash is a line: --size-sash-grab across, its full length along"
  },
  "coarse": { "targets": ["toolbarButton", "row"], "min": [44, 44] }
}
```

- [ ] **Step 2: Write the failing gate `check_hit_targets` in `workbench_hit_targets.tsx`**

Mount one scene with the providers of `workbench_chrome.tsx:283-287` and the setup of `workbench_chrome.tsx:31-120` at the split width, changed in two ways: a second `toolbar` action beside `edit.undo`, and the primary side bar left expanded so its stacked `files` and `tags` views show their sash. Beside it mount a tree `CollectionView` (`workbenchAppearanceContract.tsx:241-247` plus `tree: true`, one branch with a child and one leaf), a `TableView` (`workbenchUiContract.tsx:154-186`) with `filterText: "rec"`, a colour `PropertyPanelView` field, and `AnimationTracks` with one track. First validate the fixture: every target has `min >= [24, 24]` or names a key of `waivers`, and `compactMin` appears only with a waiver.

| Target | Selector |
|---|---|
| toolbarButton | `.workbench-toolbar-command-list .workbench-icon-button` (both) |
| tabClose | `.workbench-editor-tab-close` |
| filterClear | `.wb-table-search > .workbench-icon-button` |
| swatch | `.workbench-property-swatch input` |
| sash | every `.workbench-sash` shown; `min` is across then along, so swap it for a horizontal sash |
| row | `.workbench-list-row` |
| treeTwisty | the branch row's `.workbench-collection-disclosure` |
| timelineToggle | `.rvis-animation-heading button.rvis-animation-icon` (both) |

`probe(name, target, [w, h])` throws `${name}: (dx, dy) from centre hit <tag.class>` unless `target.contains(document.elementFromPoint(x, y))` at the centre of the target's box and at the four corners `(±(w / 2 - 1), ±(h / 2 - 1))` from that centre. For each of `scales` (the device scale, through `viewport` as `workbench_chrome.tsx:660-667` does) and each density (`store.preferences.set("density", ...)`), probe every web target, with `compactMin ?? min` in compact. In each pass also: a `click` (from `workbenchBrowser.ts`) `neighborOffset` px right of the branch twisty's centre selects the row and leaves `aria-expanded` unchanged; a click 11 px left of the leaf twisty's centre selects the leaf.

- [ ] **Step 3: Run it and see it fail.** Run: `deno task check:ui`. Expected: FAIL, `web targets: ... toolbarButton: (...) from centre hit ...`.

- [ ] **Step 4: Implement the overlay**

In `workbenchChrome.css` after the `.workbench-icon-button` rule:

```css
/* A control under the minimum pointer target is hit over a centred transparent overlay. What is drawn and laid out does not change. */
:where(.workbench-hit-target, .workbench-toolbar-command-list .workbench-icon-button, .workbench-property-swatch) { position: relative; }
:is(.workbench-hit-target, .workbench-toolbar-command-list .workbench-icon-button)::after {
  content: "";
  position: absolute;
  inset: 50% auto auto 50%;
  width: max(100%, var(--size-target-min));
  height: max(100%, var(--size-target-min));
  transform: translate(-50%, -50%);
}
```

- Add the class `workbench-hit-target` to the collection disclosure span, both animation icon buttons and the table clear button.
- A pseudo-element cannot sit on an `<input>`, so the swatch's transparent colour input is itself the overlay: in `viewControls.css:845-853` replace `display`, `width` and `height` with the five geometry declarations above (`position` through `transform`).
- Adjacent 20 px compact buttons must keep a 24 px pitch: `titleBar.css:16` becomes `gap: max(var(--space-2), var(--space-control))`, and `--space-1` becomes `--space-control` at :39 and :112.

- [ ] **Step 5: Run and see it pass.** Run: `deno task check:ui`, `deno task check:tokens`, `deno task typecheck`, `deno task lint`. Expected: `Chromium workbench UI parity passed`; the others report no errors.

- [ ] **Step 6: Commit (only if asked)**, staging exactly this task's files: `git commit -m "Separate web hit areas from visual boxes and gate minimum target sizes"`

### Task 5: Native hit pads, twisty column and core gate

**Files:**
- Create: `tests/hit_probe.hpp`, `tests/workbench_hit_targets.hpp`
- Modify: `core/workbench/include/rmlui_visual/icons.hpp` (beside `glyph_markup`, :21), `core/workbench/src/default_stylesheet.hpp:8-17, 439`, `core/workbench/src/workbench_runtime.cpp:73-81`, `core/workbench/src/workbench.cpp:416`, `core/workbench/src/table_view.cpp:85`, `core/workbench/src/collection_view.cpp:463`
- Test: `tests/workbench_views_test.cpp` (include beside :16, register in `main`, :2644)

**Interfaces:**
- Consumes: `tests/parity/hit_targets.json`, `--size-target-min`, `--space-control`.
- Produces:

```cpp
// icons.hpp. A transparent child that widens its control's hit area to --size-target-min
inline constexpr char hit_pad_markup[] = "<span class=\"hit-pad\" aria-hidden=\"true\"></span>";
// tests/hit_probe.hpp, namespace rmlui_visual::parity. Throws "<name> hit ..." unless `target` or a descendant is the
// element at the centre and at the four corners of a (min_w - 2) x (min_h - 2) dp box centred on its border box.
// `ratio` is the context's device px per dp
void expect_hit(const std::string& name, Rml::Element& target, float min_w, float min_h, float ratio);
```

- [ ] **Step 1: Write the failing gate**

`tests/hit_probe.hpp` holds `expect_hit` (the probe and ancestor walk of `tests/workbench_chrome.hpp:64-78`). `tests/workbench_hit_targets.hpp` defines `rmlui_visual::parity::hit_targets::check_hit_targets(const Json& fixture)`, registered as `{"native hit targets", [] { parity::hit_targets::check_hit_targets(read_fixture(RMLUI_VISUAL_PARITY_DIR "/hit_targets.json")); }}`. It skips targets whose `frontends` omits `native`. For each of `scales` (as `frame.framebuffer_scale` at zoom 1, set up as `workbench_chrome.hpp:277-288`) and each density (`frame.appearance.compact`, then `wb.reload()` and `wb.update(frame, {})`, as at `workbench_views_test.cpp:1811, 1879`), it draws the 920 px split-editor scene of `workbench_chrome.hpp:289-331`, a `TableView` with filter text (mounted as at `workbench_views_test.cpp:1988-1999`) and a tree collection with one branch, its child and one leaf (the controller, click and `interactions` pattern of `workbench_views_test.cpp:2602-2637`, with `tree` set), then:

- `expect_hit` on `toolbarButton` (`doc->GetElementById(toolbar_overflow_id)`), `tabClose` (the `EditorClose` control of `workbench_chrome.hpp:357`), `row` (`.collection-row`) and `filterClear` (`.rv-table-clear`), with `compactMin` when compact.
- `sash`: with `x, y` at the editor sash line's centre, `wb.input({x + side * 3, y})` gives `wb.sash_cursor() == SashCursor::ResizeEW` for both sides.
- `treeTwisty`: a click at the branch twisty's centre and at each `expect_hit` corner offset yields one `CollectionAction::ToggleBranch` each; a click `neighborOffset` dp right of the centre yields `Select`; a click 11 dp left of where the leaf's twisty would be yields `Select`; with `snapshot.filtering` set, a click in the branch's column yields no `ToggleBranch`.

- [ ] **Step 2: Run it and see it fail.** Run: `cmake --build build-dawn --config Release --target workbench_views_test`, then `ctest --test-dir build-dawn -C Release -R "^workbench_views$" --output-on-failure`. Expected: FAIL, `workbench_views_test.cpp: native hit targets failed: toolbarButton hit ...`.

- [ ] **Step 3: Implement**

- `icon_stylesheet` (every document gets it through `Workbench::theme_stylesheet()`, `workbench.cpp:187`): `.hit-pad { display: block; position: absolute; left: 50%; top: 50%; width: var(--size-target-min); height: var(--size-target-min); transform: translate(-50%, -50%); pointer-events: auto; focus: none; }`. `focus: none` matters: RmlUi focuses and clicks the first ancestor of the hit element that can take focus, so the control, not the pad, gets both.
- Append `hit_pad_markup` to: `Section::Toolbar` controls only in the `button` lambda at `workbench_runtime.cpp:73-81` (rail buttons are 48 dp); the overflow button's inner RML at `workbench.cpp:416`; the clear button at `table_view.cpp:85`.
- `default_stylesheet.hpp:439`: `.toolbar button { margin: 0 var(--space-control) 0 0; }`.
- `collection_view.cpp:463`: the condition becomes `disclosure && (belongs_to(target, disclosure) || in_disclosure_column(*disclosure, event.GetParameter<float>("mouse_x", 0)))`. `in_disclosure_column(Rml::Element& disclosure, float x)` is file-local: true when `x` is within half of `design_metric(disclosure, "--size-target-min")`, in device px, of the disclosure's border-box centre. The row gives the column its full height. Only a branch row has a disclosure (:306), and that does not change.

- [ ] **Step 4: Run and see it pass.** Run: the commands of Step 2, then `cmake -DROOT=. -P cmake/CheckDesignTokens.cmake` and `ctest --test-dir build-dawn -C Release --output-on-failure`. Expected: `cases passed`; `100% tests passed`, including `native screenshot` with no baseline change.

- [ ] **Step 5: Commit (only if asked)**, staging exactly this task's files: `git commit -m "Widen native hit areas with pads and the twisty column, and gate them"`

### Task 6: Native timeline and inspector targets

**Files:**
- Modify: `modules/timeline/include/rmlui_visual/timeline_stylesheet.hpp:21, 27, 45, 118`, `modules/timeline/src/timeline_view.cpp:86-87, 1444-1447, 1459-1462`, `modules/inspector/include/rmlui_visual/inspector_stylesheet.hpp:106`
- Modify: `tests/CMakeLists.txt:176-181, 188-195` (link `nlohmann_json::nlohmann_json`; define `RMLUI_VISUAL_PARITY_DIR` as at :98-100)
- Test: `tests/timeline_test.cpp` (register before :6580), `tests/inspector_pane_test.cpp` (register at :590)

**Interfaces:**
- Consumes: `hit_pad_markup`, `expect_hit`, the fixture, `--space-control`, and `--size-menu-item` (24 dp in both densities after Task 1).

- [ ] **Step 1: Write the failing tests**

`timeline_small_targets_meet_the_fixture` (a `ViewFixture` with one expandable track): `expect_hit` with `toolbarButton` on the first two `.timeline-button` elements and with `timelineToggle` on `button.timeline-disclosure` and `.timeline-mute`; the second toolbar button's left edge minus the first's right edge equals `design_metric` of `--space-control` on the timeline pane, in dp. `dropdown_options_meet_the_fixture` (a `PaneFixture` with one dropdown control, opened with `ShowSelectBox()`): `expect_hit` with `dropdownOption` on its first two `option` elements. Both read `RMLUI_VISUAL_PARITY_DIR "/hit_targets.json"` and run at default and at compact density.

- [ ] **Step 2: Run and see them fail.** Run: `cmake --build build-dawn --config Release --target timeline_test inspector_pane_test`, then `ctest --test-dir build-dawn -C Release -R "^(timeline|inspector_pane)$" --output-on-failure`. Expected: FAIL, `timeline_small_targets_meet_the_fixture failed: toolbarButton hit ...` and `dropdown_options_meet_the_fixture failed: dropdownOption hit ...`.

- [ ] **Step 3: Implement**

- `timeline_stylesheet.hpp:21`: `.timeline button` gains `position: relative`. `:27`: `.timeline-button` gains `margin-right: var(--space-control)`, the main toolbar's gap.
- `timeline_view.cpp`: append `hit_pad_markup` inside the buttons built at :86-87, :1444-1447 and :1459-1462. The handler at :594 already walks from the event target up to the element with `data-command`. `.timeline-row` clips a toggle's pad to the row, which is the `row-height` waiver.
- Dropdown options are stacked, so their box itself grows: `line-height: var(--line-row)` becomes `var(--size-menu-item)` at `inspector_stylesheet.hpp:106` and `timeline_stylesheet.hpp:45, 118`.

- [ ] **Step 4: Run and see them pass.** Run: the commands of Step 2, then `cmake -DROOT=. -P cmake/CheckDesignTokens.cmake` and `ctest --test-dir build-dawn -C Release --output-on-failure`. Expected: both pass; `100% tests passed`. A timeline test that pinned a toolbar x position moves by `--space-control` per preceding button: update the expected number, not a tolerance.

- [ ] **Step 5: Commit (only if asked)**, staging exactly this task's files: `git commit -m "Give native timeline controls and dropdown options a 24 dp target"`

### Task 7: Coarse pointers on web, and the record

**Files:**
- Create: `web/src/workbench/pointerKind.ts`, `web/src/workbench/pointerKind.test.ts`
- Modify: `web/src/workbench/workbenchAppearance.ts:58, 73-76, 116-131`, `web/scripts/workbench_hit_targets.tsx`, `README.md:3983-4000`

**Interfaces:**
- Consumes: `--size-target-touch`, and `coarse` in both fixtures.
- Produces:

```ts
// pointerKind.ts. Reports the current value at once and on every change; returns the unsubscribe
export function watchCoarsePointer(view: Pick<Window, "matchMedia">, onChange: (coarse: boolean) => void): () => void;
// workbenchAppearance.ts. `coarsePointer` defaults to the "(pointer: coarse)" media query
export function useWorkbenchAppearance(store: WorkbenchStore, options?: { coarsePointer?: Accessor<boolean> }): void;
```

- [ ] **Step 1: Write the failing tests**

`pointerKind.test.ts`: with a stub `matchMedia` that records its query and listener, `watchCoarsePointer` asks for `"(pointer: coarse)"`, reports `false`, reports `true` when the stub fires a change, and its return value removes the listener. In `workbench_hit_targets.tsx` add a third pass: mount with `useWorkbenchAppearance(store, { coarsePointer: () => true })`; every name in `coarse.targets` passes `probe` with `coarse.min`, and each entry of `density_cases.json` `coarse` equals the computed `:root` value in px. The browser driver cannot emulate a coarse pointer, which is why the option exists.

- [ ] **Step 2: Run and see them fail.** Run: `deno test --allow-read --allow-env src/workbench/pointerKind.test.ts`, then `deno task check:ui`. Expected: module not found; then `web targets: ... toolbarButton: (...) from centre hit ...` from the coarse pass.

- [ ] **Step 3: Implement**

`useWorkbenchAppearance` reads `options.coarsePointer`, or a signal fed by `watchCoarsePointer(window, ...)` and unsubscribed in `onCleanup`, and toggles the root attribute `data-workbench-pointer="coarse"` beside the attributes at :73-76. In the loop, when coarse: `--size-target-min` takes `pixels["--size-target-touch"] * zoom`, and the heights of the boxes `--size-row`, `--size-control`, `--size-menu-item` and `--size-input` are `Math.max(height, pixels["--size-target-touch"])` before zoom at :130, which `--space-control` then follows. Add three sentences to `README.md:3983-4000`: the two new fixtures and what each pins; that a coarse pointer raises the minimum to 44 dp on web only; that native has no touch path.

- [ ] **Step 4: Run and see them pass.** Run: `deno task test`, `deno task typecheck`, `deno task lint`, `deno task check:contracts`, `deno task check:ui`, `deno task build`. Expected: all pass; `Chromium workbench UI parity passed`.

- [ ] **Step 5: Commit (only if asked)**, staging exactly this task's files: `git commit -m "Raise web targets to 44 dp for a coarse pointer"`

### Task 8 (only if the user chooses 24 dp rows): remove the `row-height` waiver

**Not run.** Decided 2026-12-19 (spec section 6.1, D3): rows and controls stay 22 dp. The task stays here in case that changes.

**Files:**
- Modify: `tools/design_tokens/tokens.json` (`--size-row` 24dp, `--line-row` 22dp, `--size-control` 24dp, `--line-control` 22dp, `--line-detail` 24dp) and the three generated files
- Modify: `modules/timeline/include/rmlui_visual/timeline_scene.hpp:21` (`timeline_row_height = 24`)
- Modify: `tests/parity/hit_targets.json`, `tests/parity/density_cases.json`, `tests/parity/workbench_chrome.json:10, 14`, `VSCODE_PARITY_CHECKLIST.md`, `tests/parity/screenshots/`

**Interfaces:**
- Consumes: `compact_reduction` and `compactReduction`, which already return 0 for a 24 dp base, so rows and controls stop shrinking in compact with no code change.

- [ ] **Step 1: Make the fixtures fail first.** In `hit_targets.json` delete the `row-height` waiver and set `row`, `treeTwisty` and `timelineToggle` to `"min": [24, 24]` with no `compactMin`. In `density_cases.json` `compact`, set `--size-row` and `--size-control` to 24, `--line-row` and `--line-control` to 22, `--space-control` to 2; in `compactEnlarged` set `--size-control` to 28. In `workbench_chrome.json` set `toolbarButton` and `statusHeight` to 24 (`standard`) and 33.6 (`enlarged`).
- [ ] **Step 2: Run** `ctest --test-dir build-dawn -C Release -R "^(workbench_views|timeline)$" --output-on-failure` and `deno task check:ui`. Expected: FAIL on `row` and on `--size-row compact`.
- [ ] **Step 3: Change the tokens, regenerate** (`uv run tools/design_tokens/generate.py`) and set `timeline_row_height`.
- [ ] **Step 4: Run** the full native and web suites. Review every changed region, then update both baselines in `tests/parity/screenshots/` as README.md:4008-4018 describes, and record the departure from VS Code's 22 px row in `VSCODE_PARITY_CHECKLIST.md`.
- [ ] **Step 5: Commit (only if asked)**, staging exactly this task's files.
