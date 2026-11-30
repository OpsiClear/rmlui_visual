# Platform Foundation Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Lay the headless foundation of the approved platform architecture:
finish the design tokens, move the code into enforced `core/` targets (with the
coordinated downstream-host change), and add the `operators` (data, operators, undo)
and `jobs` targets with tests.

**Architecture:** Today's three libraries move unchanged into
`core/<target>/{include,src}`. A CMake-script test enforces which target may
include which. Two new headless C++17 targets join them. `operators` registers
every operator into the existing `ActionRegistry`, so the palette, shortcuts
and menus need no new machinery. `jobs` runs work on a fixed pool and delivers
completions only through `drain()` on the UI thread. The GPU half of the design
(render backend, `gpu_dawn`, `viewport`, `inspector`, `studio`) is a separate
plan written after this one lands.

**Tech Stack:** C++17, CMake ≥ 3.22, RmlUi (pinned), GLFW, MSVC 2022 on
Windows; CTest for the new tests.

**Spec:** `docs/superpowers/specs/2026-11-29-platform-architecture-design.md`

## Global Constraints

- C++17 for every target in this plan. No new third-party dependencies.
- Public include paths stay `#include <rmlui_visual/<name>.hpp>`. Target and
  package component names `rmlui_visual::model`, `::extensions` and
  `::workbench` keep their names and contents.
- `rmlui_visual_example --check` and `workbench_notes --check` pass after every
  task. Use the font `examples/notes/resources/IBMPlexSans-Regular.ttf`.
- `operators` and `jobs` must not include RmlUi, GLFW or Dawn headers. `jobs`
  uses only the standard library.
- No compatibility shims or forwarding headers in this repository. The downstream host
  gets a coordinated CMake change (decided by the user).
- Embedded RCSS contains no literal colors or `dp` lengths outside the token
  table in `design_tokens.cpp`. Colors switch per theme only through
  `body.light` token values, never through `.light …` override rules. One
  accent color (`--color-accent`) marks selection, focus and progress. New
  colors are role tokens named `--color-*`.
- Code style follows `CLAUDE.md` "Code style": 4-space indent, snake_case,
  trailing `_` on private members, `std::invalid_argument` for contract
  violations, and messages without a trailing period.
- Commit messages carry no co-author trailers.

Shell variables used in commands (Git Bash):

```bash
CM="/c/Program Files/Microsoft Visual Studio/2022/Community/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe"
CT="/c/Program Files/Microsoft Visual Studio/2022/Community/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/ctest.exe"
F=examples/notes/resources/IBMPlexSans-Regular.ttf
```

Full verification (`VERIFY`), used at the end of each task:

```bash
"$CM" --build build --config Release -- -m -v:minimal && \
"$CM" --build build-notes --config Release -- -m -v:minimal && \
./build/Release/rmlui_visual_example.exe $F --check && \
./build-notes/Release/workbench_notes.exe $F --extensions examples/notes/extensions --check && \
"$CT" --test-dir build -C Release --output-on-failure
```
Expected: both checks print their pass lines and exit 0, and CTest reports 100%
of tests passed. Before Task 1 adds tests, the CTest step reports "No tests
were found", which is acceptable.

## Review Focus

1. **A host stylesheet redefines a token** (for example
   `body { --size-control: 40dp; }` in `DocumentFiles`). The workbench must
   honour it, because the token sheet is prepended before host CSS. Test:
   Task 1, `verify_token_override`.
2. **Switching light, dark and high contrast at runtime** must recolour
   already-built elements, not only new ones. Test: Task 1,
   `verify_theme_pixels`.
3. **Undoing the removal of an object** must restore every property it had,
   and redo must remove it again. Test: Task 4, `undo_restores_removed_object`.
4. **An operator that throws** must leave the document unchanged and add no
   undo step, and the exception reaches the caller. Test: Task 4,
   `throwing_operator_changes_nothing`.
5. **A completion that submits another job, or a job cancelled after its work
   finished,** must neither deadlock nor deliver a stale value. Tests: Task 5,
   `completion_can_submit` and `cancel_after_finish_reports_cancelled`.

---

### Task 1: Finish the design tokens

**Files:**
- Modify: `src/quick_pick_view.cpp` (the `styles` RCSS block and the menu
  geometry at about lines 428–440)
- Modify: `src/status_bar_view.hpp` (`status_bar_stylesheet`)
- Modify: `src/contrast_stylesheet.hpp`
- Modify: `src/design_tokens.hpp`, `src/design_tokens.cpp`
- Modify: `src/workbench.cpp` (`fit_labels` minimum tab width at about line
  413; toolbar title padding `8 * frame.scale…` at about line 840)
- Modify: `src/media_widgets.cpp:70` (`"22dp"`)
- Modify: `examples/notes/notes.cpp:47` (`status_height`)
- Modify: `examples/workbench.cpp` (new checks)
- Create: `cmake/CheckDesignTokens.cmake`
- Modify: `CMakeLists.txt` (testing block), `CLAUDE.md` (Code style section)

**Interfaces:**
- Produces: `float design_metric(Rml::Element& element, std::string_view name)`
  in `design_tokens.hpp`. It returns the dp number of the custom property
  `name` as resolved on `element` (so host overrides apply). It falls back to
  the token table's default. It throws `std::invalid_argument("Unknown design
  token: " + name)` when the table has no such token.
- Produces: tokens `--size-tab-min` (`36dp`) and `--size-menu-min` (`120dp`).
- Produces: CTest test `design_tokens_literals`.

- [ ] **Step 1: Write the failing checks in `examples/workbench.cpp`**

Add `verify_theme_pixels(Workbench&)`, called from `verify()`. Render a frame
with `frame.light = false`, read one pixel in the toolbar background, and
expect it within ±2 per channel of `#252526`. Repeat with `frame.light = true`
and expect `#f3f3f3`. Then set `frame.contrast = ContrastColors{0x101010,
0xffff00, 0x00ffff, 0x000000, 0x808080}` (window, text, highlight,
highlight_text, disabled_text) and expect `#101010`. Use `glReadPixels` the way
`examples/notes/notes.cpp:1700-1715` does.

Add `verify_token_override(GLFWwindow*, const std::vector<unsigned char>& font)`,
called from `main` after `verify_editor_context`. Write a markup file to a
temporary directory with a `workspace` body (schema 1), `activity`, `toolbar`
and `tooltip`, and one button per sample control in its region. Write a
stylesheet file that contains the default rules plus
`body { --size-control: 40dp; }`. Construct a `Workbench` with
`Options::document = DocumentFiles{markup, stylesheet}`, update at scale 1, and
`check(workbench.bounds("reset").height == 40, "A host stylesheet could not
redefine a design token")`.

- [ ] **Step 2: Write `cmake/CheckDesignTokens.cmake` and register it**

The script takes `-DROOT=<repo>`. It reads `src/default_stylesheet.hpp`,
`src/status_bar_view.hpp`, `src/quick_pick_view.cpp` and
`src/contrast_stylesheet.hpp`, and extracts every `R"rcss(` … `)rcss"` block.
It fails with `FATAL_ERROR` naming the file and the offending text for any
`#` hex color, any `rgb(` or `rgba(`, any number followed by `dp`, and any
selector starting with `.light`. Percentages, `0`, `z-index` integers and
keywords are allowed.

In `CMakeLists.txt`, add `option(RMLUI_VISUAL_BUILD_TESTS "Build and register
the workbench tests" ${PROJECT_IS_TOP_LEVEL})`. When it is ON, add
`enable_testing()` and
`add_test(NAME design_tokens_literals COMMAND ${CMAKE_COMMAND} -DROOT=${CMAKE_CURRENT_SOURCE_DIR} -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckDesignTokens.cmake)`.

- [ ] **Step 3: Run to verify they fail**

Run: `VERIFY`
Expected: the example fails at the light-theme or contrast pixel, or at the
token override, and CTest fails `design_tokens_literals`, listing the literals
in `quick_pick_view.cpp`, `status_bar_view.hpp` and `contrast_stylesheet.hpp`.

- [ ] **Step 4: Convert the three stylesheets**

Rewrite the Quick Pick and status bar sheets on the tokens, following the
conventions already used in `src/default_stylesheet.hpp`:
- Popup padding is `--space-3`, the border is `--color-border-strong`, and the
  radius is `--radius-l`.
- The search field is `--size-control` tall with padding
  `--space-2 --space-3`.
- Rows have `line-height: var(--line-row)`, horizontal padding `--space-3`, and
  a 1dp top and bottom border, so a one-line row is `--size-row`.
- The shortcut chip uses `--font-caption` and `--radius-s`.
- The check box is `--size-check`.
- Status items have padding `--space-1 --space-3` and
  `line-height: var(--line-tight)`.
- Warning text uses `--color-warning`.
- Delete every `.light …` rule; the tokens now carry the theme.

In `contrast_stylesheet.hpp`, add at the top
`body.contrast { --color-bg: var(--workbench-contrast-window); --color-surface: …;
--color-surface-rail: …; --color-hover: var(--workbench-contrast-highlight);
--color-border: var(--workbench-contrast-text); --color-border-strong: …;
--color-fg: var(--workbench-contrast-text); --color-fg-muted: …;
--color-accent: var(--workbench-contrast-highlight); }`. Replace its `1dp` and
`2dp` literals with `--border-width` and `--border-indicator`.

Fix the Quick Pick category separator. A rounded row with a top border draws
corner arcs at the right edge. Give `.category-start` rows `border-radius: 0`.

- [ ] **Step 5: Replace C++ literals that mirror stylesheet sizes**

Implement `design_metric` in `design_tokens.cpp`. Then replace:
- `36 * scale` in `fit_labels` with `design_metric(*root, "--size-tab-min") * scale`;
- the toolbar title's `8 * …` with `--space-3`;
- `media_widgets.cpp`'s `"22dp"` with `"var(--size-row)"`;
- in the Quick Pick menu geometry: `120.f` with `--size-menu-min`, `320.f`
  with `--size-popup-max`, `12.f` with `--space-4`, and the anchor gap `3.f`
  with `--space-2`. The `36.f` row chrome becomes the measured horizontal
  padding plus border of a row and of `#quick-pick`, taken from `GetBox()`,
  not a token.

Set Notes' `status_height` to `22` so it matches `--size-row`. Constants that
exist only in C++ policy, such as the 180dp title cap, stay as named
`constexpr` values with a `// dp` comment.

- [ ] **Step 6: Run to verify everything passes**

Run: `VERIFY`
Expected: all green, including `design_tokens_literals`.

- [ ] **Step 7: Document the token rules in `CLAUDE.md`**

Add a **Design tokens** subsection under "Code style" covering:
- where tokens live (`design_tokens.cpp`);
- the four rules from Global Constraints;
- `design_metric()` for C++ geometry that mirrors a stylesheet size;
- `refresh_design_metrics()` after a dp-ratio change, and why it's needed;
- host overrides use `body { … }` and `body.light { … }`.

- [ ] **Step 8: Commit**

```bash
git add -A src examples CMakeLists.txt cmake/CheckDesignTokens.cmake CLAUDE.md
git commit -m "Design tokens: Quick Pick, status bar and contrast on tokens; enforce no literals"
```

---

### Task 2: Move the libraries into enforced `core/` targets

**Files:**
- Move (`git mv`): headers and sources into `core/<target>/include/rmlui_visual/`
  and `core/<target>/src/` according to the map below
- Create: `core/model/CMakeLists.txt`, `core/extensions/CMakeLists.txt`,
  `core/workbench/CMakeLists.txt`
- Modify: `CMakeLists.txt`, `cmake/InstallPackage.cmake`,
  `examples/notes/CMakeLists.txt`, `cmake/CheckDesignTokens.cmake` (paths)
- Create: `cmake/CheckBoundaries.cmake`, `tests/boundary_fixture/` (a violating tree)
- Modify: `README.md` (links to `provider_plugin.h`), `CLAUDE.md` (paths, layout, commands)

**Interfaces:**
- Consumes: Task 1's CTest block (`RMLUI_VISUAL_BUILD_TESTS`).
- Produces: per-target directories `core/model`, `core/extensions` and
  `core/workbench`, each with its own `CMakeLists.txt` that the root adds with
  `add_subdirectory`.
- Produces: CTest tests `boundaries` and `boundaries_detect_violation`
  (`WILL_FAIL`).
- Produces: the dependency map that later tasks extend: `model: {model}`,
  `extensions: {model, extensions}`, `workbench: {model, extensions, workbench}`.

Header and source map. A file not listed stays where it is.

| Target | Public headers (`include/rmlui_visual/…`) | Sources and private headers (`src/…`) |
|---|---|---|
| model | accessibility, actions, activity_bar, collection, context_keys, editor_groups, editor_tabs, grid, quick_pick, search_text, settings, shortcuts, split_view, view_header, views, workbench_layout | actions, activity_bar, collection, context_keys, editor_tabs, grid, quick_pick, search_text (.cpp and private .hpp), settings, shortcuts, split_view, view_header, views, workbench_layout |
| extensions | extensions, provider_plugin.h | extension_store (.cpp/.hpp), extensions, native_provider (.cpp/.hpp) |
| workbench | contrast, extension_manager, glfw_input, media_widgets, preferences_editor, property_panel, rml_panes, status_bar, view_stack, widget_manager, widgets, workbench | every remaining `src/` file, including design_tokens, the stylesheets, collection_view, quick_pick_view, status_bar_view, window_accessibility and rml_document |

`third_party/utf8proc` stays at the root, and the model target keeps using it
privately.

- [ ] **Step 1: Write the boundary check and its violating fixture**

`cmake/CheckBoundaries.cmake` takes `-DROOT=<dir>`. It maps each header under
`ROOT/core/*/include/rmlui_visual/` to its target, then scans every file under
`ROOT/core/<t>/{include,src}`, and fails with `FATAL_ERROR "<file>:<line>:
<target> may not include <what>"` when any of these hold:
- an `#include <rmlui_visual/X>` resolves to a target not in `<t>`'s allowed
  set (see Interfaces);
- an `#include "…"` reaches outside `core/<t>/src` or `core/<t>/include`;
- `model` or `extensions` includes `<RmlUi/`, `<GLFW/` or `RmlUi_`.

The allowed map is a CMake list at the top of the script. Later tasks append
to it.

`tests/boundary_fixture/core/model/src/bad.cpp` includes
`<rmlui_visual/workbench.hpp>`, and
`tests/boundary_fixture/core/workbench/include/rmlui_visual/workbench.hpp` is
an empty file. Register `boundaries` (`ROOT` = repository root) and
`boundaries_detect_violation` (`ROOT` = the fixture,
`WILL_FAIL TRUE`).

- [ ] **Step 2: Run to verify the new tests fail**

Run: `"$CM" --build build --config Release -- -m -v:minimal && "$CT" --test-dir build -C Release -R boundaries --output-on-failure`
Expected: `boundaries` fails because `core/` does not exist yet ("no targets
found"). `boundaries_detect_violation` passes, since it is expected to fail.

- [ ] **Step 3: Move the files and split the CMake**

`git mv` every file per the map. Each `core/<t>/CMakeLists.txt` defines its
target with the same name, alias, `EXPORT_NAME`, compile definitions and link
libraries as today:
- `PUBLIC` `$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>` plus the
  existing `INSTALL_INTERFACE`;
- `PRIVATE` `src`.

The root `CMakeLists.txt` keeps the options, the dependency fetching,
`rmlui_visual_dependency_source` and the install and notice logic. It adds the
three subdirectories in dependency order. The workbench target still compiles
the RmlUi GL3 and GLFW backend sources from `${rmlui_source}/Backends`.

In `cmake/InstallPackage.cmake`, install `core/model/include/rmlui_visual`
always, and the extensions and workbench include directories only when
`RMLUI_VISUAL_BUILD_WORKBENCH` is ON. All go to the same
`${CMAKE_INSTALL_INCLUDEDIR}`.

In `examples/notes/CMakeLists.txt`, the source-tree detection checks
`../../core/workbench/include/rmlui_visual/workbench.hpp`. Update the paths in
`cmake/CheckDesignTokens.cmake` to `core/workbench/src/…`.

- [ ] **Step 4: Run full verification**

Run: `VERIFY`
Expected: all green, including `boundaries` and `boundaries_detect_violation`.

- [ ] **Step 5: Verify the installed SDK path (the README "Embed" flow)**

Run:
```bash
S=$(mktemp -d)
"$CM" -S . -B "$S/sdk" -DRMLUI_VISUAL_BUILD_EXAMPLE=OFF && "$CM" --build "$S/sdk" --config Release -- -m -v:minimal && \
"$CM" --install "$S/sdk" --config Release --prefix "$S/prefix" && \
"$CM" -S "$S/prefix/share/rmlui_visual/examples/notes" -B "$S/notes" -DCMAKE_PREFIX_PATH="$S/prefix" && \
"$CM" --build "$S/notes" --config Release -- -m -v:minimal && "$CT" --test-dir "$S/notes" -C Release --output-on-failure
```
Expected: `workbench_notes_installed` passes. Then delete `$S`.

- [ ] **Step 6: Update docs**

In `README.md`, fix the `include/rmlui_visual/provider_plugin.h` link. In
`CLAUDE.md`, update every `src/…` path, describe the `core/` layout and the
boundary rule, and add the CTest command.

- [ ] **Step 7: Commit**

```bash
git add -A
git commit -m "Layout: move model, extensions and workbench into enforced core/ targets"
```

---

### Task 3: Coordinated downstream-host change

**Files:**
- Modify: `<host>/cmake/RmlUiVisual.cmake:27-28`

**Interfaces:**
- Consumes: Task 2's layout (`core/workbench/include/rmlui_visual/workbench.hpp`).

- [ ] **Step 1: Branch in the downstream host**

Run: `git -C ../host switch -c rmlui-visual-core-layout`
Expected: a new branch. Do not push.

- [ ] **Step 2: Accept both layouts**

The pinned archive still has the old layout. Replace the single `EXISTS` check
with one that accepts either
`${workbench_source}/core/workbench/include/rmlui_visual/workbench.hpp` or
`${workbench_source}/include/rmlui_visual/workbench.hpp`, keeping the same
`FATAL_ERROR` text. The `examples/notes/extensions/*.rvis.json` paths are
unchanged.

- [ ] **Step 3: Verify both layouts configure**

Run the downstream host's configure twice in a scratch build directory:
- once with `-DHOST_RMLUI_VISUAL_SOURCE_DIR` set to this checkout;
- once with the cache variable empty, which uses the pinned archive.

Expected: neither run stops at `RmlUiVisual.cmake`. If configure fails later for
an unrelated reason, such as a missing optional dependency or network access,
record the exact message and the last configured component in the task report.
That failure doesn't block this task. Delete the scratch directory.

- [ ] **Step 4: Commit in the downstream host**

```bash
git -C ../host add cmake/RmlUiVisual.cmake
git -C ../host commit -m "Accept rmlui_visual's core/ header layout"
```

---

### Task 4: `operators`: data, operators and undo

**Files:**
- Create: `core/operators/CMakeLists.txt`
- Create: `core/operators/include/rmlui_visual/document.hpp`,
  `core/operators/include/rmlui_visual/operators.hpp`
- Create: `core/operators/src/document.cpp`, `core/operators/src/undo.cpp`,
  `core/operators/src/operators.cpp`
- Create: `tests/check.hpp`, `tests/operators_test.cpp`, `tests/CMakeLists.txt`
- Modify: `CMakeLists.txt` (add `core/operators` and, when tests are on,
  `tests`), `cmake/CheckBoundaries.cmake` (`operators: {model, operators}`;
  forbid RmlUi, GLFW and Dawn), `CLAUDE.md` (architecture)

**Interfaces:**
- Consumes: `ActionRegistry`, `ActionDefinition`, `ActionStatus` and
  `ActionContext` from `<rmlui_visual/actions.hpp>`.
- Produces (`document.hpp`, namespace `rmlui_visual`):
```cpp
struct Vec3 { double x = 0, y = 0, z = 0; };          // with operator== and !=
struct Transform { Vec3 translation, rotation_degrees, scale{1, 1, 1}; };  // ==, !=
using PropertyValue = std::variant<bool, std::int64_t, double, std::string, Vec3, Transform>;
using Properties = std::map<std::string, PropertyValue, std::less<>>;
struct DocumentChange { std::vector<std::string> objects, properties; };
class Change {                       // an ordered list of edits; builder methods return *this
public:
    Change& create(std::string id, std::string type, Properties properties = {});
    Change& remove(std::string id);
    Change& set(std::string id, std::string property, PropertyValue value);
    bool empty() const;
};
class Document {
public:
    bool contains(std::string_view id) const;
    std::string_view type(std::string_view id) const;          // throws invalid_argument for unknown id
    std::vector<std::string> objects() const;                  // creation order
    const PropertyValue* get(std::string_view id, std::string_view property) const;  // nullptr when absent
    Change apply(const Change& change);   // validates all edits first; applies all or none; returns the inverse
    std::size_t subscribe(std::function<void(const DocumentChange&)> listener);
    void unsubscribe(std::size_t token);
};
```
- Produces (`operators.hpp`):
```cpp
class UndoStack {
public:
    explicit UndoStack(Document& document, std::size_t limit = 256);
    void commit(std::string label, const Change& change, std::string_view merge_key = {});
    void begin_group(std::string label);
    void end_group();                     // throws std::logic_error without a matching begin
    bool can_undo() const; bool can_redo() const;
    std::string_view undo_label() const; std::string_view redo_label() const;
    bool undo(); bool redo();             // throw std::logic_error while a group is open
    void clear();
};
using OperatorParams = std::map<std::string, PropertyValue, std::less<>>;
class OperatorRegistry {
public:
    using Execute = std::function<Change(const Document&, const OperatorParams&, const ActionContext&)>;
    using Poll = std::function<ActionStatus(const Document&, const ActionContext&)>;
    using MergeKey = std::function<std::string(const OperatorParams&, const ActionContext&)>;
    OperatorRegistry(Document& document, UndoStack& undo, ActionRegistry& actions);
    ~OperatorRegistry();                  // removes its actions, including edit.undo and edit.redo
    void add(ActionDefinition definition, Execute execute, Poll poll = {}, MergeKey merge_key = {});
    bool remove(std::string_view id);
    bool run(std::string_view id, const OperatorParams& params = {}, const ActionContext& context = {});
};
```
- Behaviour pinned by the spec and the tests:
  - `run` returns false when the operator is unknown or its poll says disabled.
    An empty `Change` returns true and records no undo step.
  - The undo label is the operator's `definition.title`.
  - Merging: a commit whose non-empty `merge_key` equals the previous step's
    key, with no undo or redo since, replaces that step's change while keeping
    its original inverse.
  - Grouping: commits between `begin_group` and the matching `end_group`
    become one step labelled with the outermost group's label. A group with no
    commits adds no step.
  - The constructor registers the actions `edit.undo` and `edit.redo` (title
    "Undo"/"Redo", category "Edit", shortcuts "Ctrl+Z"/"Ctrl+Shift+Z"). When
    unavailable, their status is disabled with the reason "Nothing to undo."
    or "Nothing to redo.".
  - The `limit` drops the oldest steps.
  - View state is never put into the document.

- [ ] **Step 1: Write `tests/check.hpp` and the failing tests**

`check.hpp` defines `inline void check(bool, const char*)`, which throws
`std::runtime_error`. Each test file has a `main` that runs its cases and
prints `"<file>: N cases passed"`. In `tests/operators_test.cpp`:
- `apply_returns_inverse`: create `"cube"` (type `"mesh"`, `name="Cube"`),
  then set `transform`. Applying the inverse restores the previous value.
- `apply_is_all_or_none`: a change that sets `"cube"` and then sets
  `"missing"` throws `std::invalid_argument`, and `"cube"` is unchanged.
- `listeners_get_ids_and_properties`: the listener receives
  `{objects: {"cube"}, properties: {"transform"}}`.
- `undo_restores_removed_object`: create with three properties, remove, undo.
  All three values are back. Redo removes the object again.
- `drag_merges_into_one_step`: three commits with key `"drag:cube"`, then
  `undo()`. The transform equals its value before the first commit, and
  `can_undo()` is false.
- `group_is_one_step`, `empty_group_adds_nothing`, and
  `undo_inside_open_group_throws` (`std::logic_error`).
- `limit_drops_oldest`: limit 2 with three commits leaves two undo steps.
- `operator_registers_action`: after `add({"scene.rename", "Rename", "Scene"},
  …)`, `actions.invoke("scene.rename")` runs it, and the undo label is
  `"Rename"`.
- `poll_disables_run_and_action`: when the poll returns disabled, `run` is
  false and `actions.status(id).enabled` is false.
- `throwing_operator_changes_nothing`: `execute` throws `std::runtime_error`.
  `run` rethrows it, the document is unchanged and `can_undo()` is false.
- `undo_redo_actions`: `actions.status("edit.undo").disabled_reason ==
  "Nothing to undo."` initially. After one run, `actions.invoke("edit.undo")`
  reverts it.
- `destructor_removes_actions`: after the registry is destroyed,
  `actions.describe("edit.undo")` is empty.

- [ ] **Step 2: Create the target and test wiring, then run to verify the tests fail**

`core/operators/CMakeLists.txt` declares `rmlui_visual_operators` (alias
`rmlui_visual::operators`, `EXPORT_NAME operators`, C++17,
`POSITION_INDEPENDENT_CODE ON`) linking `PUBLIC rmlui_visual::model`. It
builds even when `RMLUI_VISUAL_BUILD_WORKBENCH` is OFF. `tests/CMakeLists.txt`
adds the executable `operators_test` and registers it as the test
`operators`. Add the boundary map entry.

Run: `"$CM" --build build --config Release --target operators_test -- -m -v:minimal`
Expected: link errors for the undefined `Document`, `UndoStack` and
`OperatorRegistry` members.

- [ ] **Step 3: Implement `document.cpp`, `undo.cpp` and `operators.cpp`**

`Document` keeps objects in an `std::map<std::string, Object, std::less<>>`
plus a creation-order vector. `apply` validates against a working copy of the
touched objects before mutating. It notifies listeners once per `apply`, after
mutation.

- [ ] **Step 4: Run to verify they pass**

Run: `VERIFY`
Expected: all green, and `operators_test.cpp: 14 cases passed` appears in the
CTest output.

- [ ] **Step 5: Document and commit**

Add an `operators` bullet to `CLAUDE.md`'s Architecture section. It should
cover: data in `Document`, every change through an operator, undo by inverse
`Change`, operators registered in `ActionRegistry`, and view state never in
the document.

```bash
git add -A core/operators tests CMakeLists.txt cmake/CheckBoundaries.cmake CLAUDE.md
git commit -m "operators: document, undoable operators and undo stack"
```

---

### Task 5: `jobs`: background work with UI-thread completion

**Files:**
- Create: `core/jobs/CMakeLists.txt`, `core/jobs/include/rmlui_visual/jobs.hpp`,
  `core/jobs/src/jobs.cpp`
- Create: `tests/jobs_test.cpp`; modify `tests/CMakeLists.txt`
- Modify: `CMakeLists.txt`, `cmake/CheckBoundaries.cmake`
  (`jobs: {jobs}`, standard library only), `examples/notes/CMakeLists.txt`
  (link `rmlui_visual::jobs`), `examples/notes/notes.cpp` (`OutlineCheck`,
  lines 131–189, and the waits at about lines 1670 and 1691), `CLAUDE.md`

**Interfaces:**
- Produces (`jobs.hpp`, namespace `rmlui_visual`):
```cpp
struct JobStatus { double fraction = 0; std::string phase; bool running = false, cancelled = false; };
class JobProgress {                    // handed to the work function on a worker thread
public:
    void report(double fraction, std::string phase);   // fraction clamped to [0, 1]
    bool cancelled() const;
};
class JobHandle {
public:
    std::uint64_t id() const;
    void cancel();
    JobStatus status() const;
    bool finished() const;             // the work function returned or threw
    void wait() const;                 // blocks until finished(); does not run completions
};
template <class T> struct JobResult { std::optional<T> value; std::string error; bool cancelled = false; };
class JobSystem {
public:
    explicit JobSystem(unsigned workers = 0);  // 0 = max(1, hardware_concurrency() - 1)
    ~JobSystem();                              // cancels, joins; never runs pending completions
    template <class T>
    JobHandle submit(std::function<T(JobProgress&)> work, std::function<void(JobResult<T>)> on_complete);
    std::size_t drain();                       // runs ready completions on the calling thread; returns the count
};
```
- Behaviour:
  - Exceptions thrown by the work become `JobResult::error` (from `what()`).
  - A job cancelled at any time before its completion is drained is delivered
    with `cancelled = true` and an empty `value`.
  - Completions run only inside `drain()`. A completion may call `submit`; the
    new job's completion arrives in a later `drain()`.
  - `submit` after destruction starts is undefined; the destructor is the end
    of the system's life.

- [ ] **Step 1: Write failing tests in `tests/jobs_test.cpp`**

- `completion_runs_only_in_drain`: submit work returning 7, then `wait()`. No
  completion has run yet. `drain() == 1` and the value is 7.
- `progress_is_visible`: the work reports `(0.5, "half")` and waits on a latch
  that the test releases. `status().fraction == 0.5` and `phase == "half"`.
- `work_exception_becomes_error`: the work throws `std::runtime_error("bad")`,
  so `error == "bad"`.
- `cancel_before_start_or_during`: the work polls `cancelled()` and returns.
  The result is `cancelled == true` with an empty value.
- `cancel_after_finish_reports_cancelled`: `wait()`, then `cancel()`, then
  `drain()`. The result is cancelled, with an empty value.
- `completion_can_submit`: the first completion submits a second job. The
  first `drain()` returns 1. After `wait` on the second, the next `drain()`
  returns 1.
- `destructor_cancels_and_joins`: a running job blocked on `cancelled()`
  returns once the system is destroyed, and its completion never runs.

- [ ] **Step 2: Create the target and test wiring, then run to verify the tests fail**

`rmlui_visual_jobs` (alias `rmlui_visual::jobs`) has no library dependencies
beyond `Threads::Threads` (`find_package(Threads REQUIRED)`). It builds even
when the workbench is OFF.

Run: `"$CM" --build build --config Release --target jobs_test -- -m -v:minimal`
Expected: link errors for undefined `JobSystem` members.

- [ ] **Step 3: Implement `jobs.cpp`**

Use a type-erased job record (`std::function<void()>` run on the worker, which
stores the outcome in the record) and a mutex-guarded ready queue that
`drain()` swaps out before running completions, so a completion's `submit`
never deadlocks. Worker threads wait on a condition variable.

- [ ] **Step 4: Run to verify they pass**

Run: `"$CM" --build build --config Release --target jobs_test -- -m -v:minimal && "$CT" --test-dir build -C Release -R jobs --output-on-failure`
Expected: `jobs_test.cpp: 7 cases passed`.

- [ ] **Step 5: Migrate Notes' Outline Checks**

`Notes` owns a `JobSystem jobs{1}`, and `OutlineCheck` holds
`std::optional<JobHandle> handle` plus a `bool delivered`. `OutlineCheck::start`
submits the validation as a `JobResult<Result>` job:
- The work reports `(done / total, "<done> / <total> drafts")` after each
  draft.
- The completion stores `result`.
- `poll()` becomes `jobs.drain()`.
- `active()` is "a handle exists and its completion has not run".
- `snapshot()` takes the detail from `status().phase`, and its progress from
  `llround(fraction * total)` over `total`.
- The test waits at about lines 1670 and 1691 become
  `notes.outline_check.handle->wait(); notes.jobs.drain();`.

Delete `std::future`, `std::async` and the atomic counter.

- [ ] **Step 6: Run full verification**

Run: `VERIFY`
Expected: all green. The Notes output still includes the Outline Checks pass
lines, and CTest includes `jobs`.

- [ ] **Step 7: Document and commit**

Add a `jobs` bullet to `CLAUDE.md`'s Architecture section. It should cover:
completions only on the UI thread via `drain()`, and workers never touching
the document, RmlUi or the GPU.

```bash
git add -A core/jobs tests CMakeLists.txt cmake/CheckBoundaries.cmake examples/notes CLAUDE.md
git commit -m "jobs: background work with UI-thread completion; Notes Outline Checks use it"
```
