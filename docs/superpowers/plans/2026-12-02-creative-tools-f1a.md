# Creative tools F1a: scale pass, shared values, evaluated view and animation core — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Make selection and the scene's hot paths scale to thousands of objects, add `Ref` and `Time` document
values with reference integrity and project format version 2, layer an `EvaluatedView` between the document and
every reader, and build the headless animation core. This is the first half of F1. It leaves everything the
timeline (the second plan, F1b) needs, and proves each piece in the studio.

**Architecture:** `core/module` gets a `Selection` class with an index and a revision, and an `ObjectTypes`
registry. `core/operators` gains `Ref`, `Time`, a reverse reference index in `Document`, `remove_with_referrers()`
and `EvaluatedView`. `core/project` writes format version 2. A new headless `core/animation` holds frame rates,
component addresses, key evaluation, an `AnimationIndex` with its `EvaluationProvider`, and change builders. The
scene, inspector, viewport and studio read values through the `EvaluatedView`. Until F1b's timeline module
exists, the studio check is the animation core's consumer (Decision 12).

**Tech Stack:** C++17 (C++20 inside `gpu_dawn` and `viewport` sources), CMake ≥ 3.22, RmlUi (pinned), GLFW,
nlohmann_json (private to `project`), Dawn from the staged native SDK, MSVC 2022 x64 Release, CTest.

**Spec:** `docs/superpowers/specs/2026-12-02-creative-tools-f1-design.md`, sections 1–5 (lanes A–D) and
"Where things live", over the roadmap `docs/superpowers/specs/2026-12-01-creative-tools-design.md` ("First
principles", "Cross-cutting rules"). F0's plan, `docs/superpowers/plans/2026-12-01-creative-tools-f0.md`,
holds the conventions and execution rulings this plan inherits.

## Decisions

The F1 design leaves these to the plan, or the code forces them. Reviewers hold tasks to them.

1. **Selection revisions come from one process-wide counter.** Every effective change takes
   `++counter`, and a copy carries the revision of the state it copied. A consumer compares `revision()` with
   the one it stored, which is equivalent to comparing contents. `operator==` still compares members and
   primary, so tests read naturally.
2. **`Selection` and `ObjectTypes` get their own headers** in `core/module` (`selection.hpp`,
   `object_types.hpp`), and `module.hpp` includes both. Every existing `#include <rmlui_visual/module.hpp>`
   keeps compiling. `Selection` gains `src/selection.cpp`.
3. **The scene memoizes only polls without parameters.** That is the path a palette, menu or toolbar asks
   every frame. The key is (document revision, selection revision, `ActionContext::item`). A poll with
   parameters always computes.
4. **Batched sibling removal applies only to a pure-removal parent.** In `Document::apply`, a parent whose
   children lists are touched in this change only by `Remove` edits of its direct children compacts its list
   once. Any other mix (a create, move or re-create under that parent) takes the sequential path.
   Inverse positions stay sequential either way.
5. **References.** `struct Referrer { std::string object, property; };`. The reverse index is
   `std::unordered_map<std::string, std::unordered_set<Referrer, ReferrerHash>>` keyed by target, so a hub with
   thousands of referrers updates in O(1). The copy and move constructors and `replace()` carry it. A dangling
   reference refuses with `std::invalid_argument("Dangling reference: " + object + "." + property)`, and the
   document stays untouched. A `Ref` to the object itself is allowed.
6. **`Time` range.** The document and project files hold any `std::int64_t`. Operators and change builders refuse
   a time beyond `time_limit` (2^52 flicks) with "A time must lie within about 74 days of zero."; the evaluator
   ignores keys and clips beyond it, so its arithmetic never overflows.
7. **Project format version 2** adds the tags `ref` (a JSON string) and `time` (a JSON integer, any int64), and
   migration step 1 → 2 changes nothing but the version. The old `tests/project_fixtures/version2.rvis-project`,
   which stood for "a newer version", becomes `version3.rvis-project` (version 3); a new `version2.rvis-project`
   holds a sequence with references and times and must load forever; the studio check's newer file uses
   `project_version + 1`.
8. **`EvaluatedView` takes no document listener.** It derives its revision lazily from `Document::revision()`, so
   listener order cannot hand a reader a stale table. A provider that throws contributes nothing for that
   revision, and its message waits in `take_errors()`. Pointers from `get()` stay valid until the next document,
   time or provider change.
9. **`AnimationIndex` updates per clip, not per channel.** A change marks the clips above every touched key,
   channel or clip dirty, and only those are rebuilt. It subscribes to the document and also compares the
   document revision when it evaluates; if its listener has not seen the current revision yet, it rebuilds
   fully, which is correct in any listener order.
10. **Readers switch to the view with no `Document` overloads left behind.** `property_fields`,
    `commit_property`, `object_world_matrix`, `parent_world_matrix` and `TestSceneRenderer` take a
    `const EvaluatedView&`. Task 14 keeps the `Document` overloads of the two matrix functions so the renderer
    still builds, and Task 16 removes them. A module given no view reads through a fallback of its own
    (Task 14's `evaluated_view()`).
11. **A driven property without a commit operator refuses edits.** In F1a no provider has commit operators;
    F1b's timeline adds them. A Properties commit refuses with "The property is animated. Edit its keys
    instead.", and a viewport Ctrl+drag leaves such objects out and reports that refusal once per drag.
12. **The animation core's interim consumer is the studio check.** It registers a check-only declared operator,
    `check.key`, whose `execute` returns `key_property()`'s change, adds `animation_provider()` to the studio's
    `EvaluatedView` and the animation types to the studio's `ObjectTypes`, as F0's check registered `check.poll`.
    F1b moves the provider and types into the timeline module and deletes the check-only parts.
13. **Generated IDs are `<type>-<N>`,** with N probed upward from `document.size() + 1`, so an insert costs one or
    two lookups even among thousands of keys.
14. **Deferred to F1b, beside their first consumers:** `PropertyKind::Time` and the field key state (the key
    strip and key button), `TimeAxis` and the scrubber colors (the timeline view), every timeline operator, and
    the canvas. The installed components (`model`, `jobs`, `extensions`, `workbench`) do not change in F1a.
15. **Cost tests compare sizes.** Each runs a case at n and 2n (or 1 and m repetitions), takes the fastest of
    three runs and asserts a ratio. A case is sized so that its small run takes at least 2 ms in Release. The
    design's absolute budgets are dropped (see Self-review).

## Global Constraints

- **Language and layering.** C++17 everywhere except `gpu_dawn` and `viewport` sources (C++20); public headers
  stay C++17; MSVC builds every target with `/utf-8`. Every target obeys `cmake/CheckBoundaries.cmake` (Task 9
  adds `animation=model+operators+animation` and puts `animation` in `headless_targets`). `workbench` never
  includes `operators`, `module`, `project` or `animation` headers; only `gpu_dawn` and `viewport` include
  `webgpu/` or `dawn/`.
- **Headless build.** `RMLUI_VISUAL_BUILD_WORKBENCH=OFF` fetches nothing but vendored utf8proc. `animation` and
  `project` build only with `RMLUI_VISUAL_BUILD_MODULES=ON`; `EvaluatedView` lives in `operators` and builds
  headless.
- **Installed components** (`model`, `jobs`, `extensions`, `workbench`) change by addition only, and a behavior
  change in them is named in its task and added to README's "Migrating from earlier releases". F1a plans none.
- **Platform rules** (F0 rulings Q5, Q10, Q16). Every user-reachable document change is an operator; the one
  exception is `Document::replace`. Every operator is declared with a schema, and a test checks the schema against
  what `execute` and `poll` read. `OperatorRegistry::list()` holds only undoable document changes; a check-only
  operator is removed in the step that added it. View state (selections, cameras, the evaluated time) never
  enters the document or undo. Workers never touch the live `Document`, RmlUi or the GPU.
- **Nothing before its consumer.** Each addition names its consumer in its task; Decision 12 is the one interim
  consumer.
- **Replace.** Every holder of per-document state handles `DocumentChange::replaced` (selections, anchors,
  collapse state, drafts, drags, prompts, the reverse index, the `AnimationIndex`, the `EvaluatedView` table, any
  cache keyed by IDs), and a task that adds a holder adds a replace test.
- **Frames.** Anything that changes the picture after the frame's snapshot requests a frame (a module's `tick()`
  returns true, or `StudioShown` grows a field). The studio check's pixel-stable idle-frame guard and `idles()`
  hold after every new step (F0 ruling Q14 and the follow-up round's stale-frame fix).
- **Exceptions.** No exception reaches the frame loop: polls are guarded at the registry, runs from input go
  through `run_guarded`, provider exceptions are caught by `EvaluatedView`, and a new input path names its guard.
- **Text.** User-visible reasons are full sentences with a period, through the module's `translate`. Exception
  messages are fragments, usually ending with the offending ID; contract violations at registration throw
  `std::invalid_argument`, I/O and runtime failures `std::runtime_error`.
- **Code style.** `CLAUDE.md` "Code style": snake_case, `struct` for data and `class` for invariants, a trailing
  `_` on private members, anonymous namespaces, the `place_*`/`take_*`/`set_*`/`register_*` verbs, no
  `[[nodiscard]]` or Doxygen, rare full-sentence comments.
- **Tests.** `tests/check.hpp` cases; deterministic, with seeded generators (`std::mt19937(1)`); cost tests follow
  Decision 15; checks run in a hidden window, never show, minimize or restore one, and never open a native dialog;
  the studio check's log collector fails on any RmlUi warning.
- **Process.** Logs and scratch files go in a per-task directory under the session scratchpad, never in the tree.
  Commands report their real exit status: no unguarded pipes (`set -o pipefail`, or no pipe). Stage only the
  files a task names, never `git add -A`.
- **Public repository.** No personal absolute paths, no downstream host names, no AI or co-author trailers;
  commit messages read `<area>: <summary>`.

Shell variables (Git Bash, worktree root):

```bash
CM="/c/Program Files/Microsoft Visual Studio/2022/Community/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe"
CT="/c/Program Files/Microsoft Visual Studio/2022/Community/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/ctest.exe"
F=examples/notes/resources/IBMPlexSans-Regular.ttf
```

`VERIFY` (the first half of F0's `VERIFY`):

```bash
"$CM" --build build --config Release -- -m -v:minimal && \
"$CM" --build build-notes --config Release -- -m -v:minimal && \
./build/Release/rmlui_visual_example.exe $F --check && \
./build-notes/Release/workbench_notes.exe $F --extensions examples/notes/extensions --check && \
"$CT" --test-dir build -C Release --output-on-failure
```

`VERIFY_DAWN` (the second half; modules and the studio build only here):

```bash
"$CM" --build build-dawn --config Release -- -m -v:minimal && \
./build-dawn/Release/rmlui_visual_example.exe $F --check && \
./build-dawn/Release/rmlui_visual_studio.exe $F --check && \
"$CT" --test-dir build-dawn -C Release --output-on-failure
```

Every task ends with both. Both CTest runs report 100% passed. A skip in `build-dawn/` counts as a failure on this
machine. A task that touches the studio or the studio check runs the studio check five times in a row, and each run
must exit 0.

## Review Focus

1. **A reference to an object that undo or redo removes or restores.**
   - Delete an animated cube (the cube and its channels go in one step), then undo, redo and undo.
   - Undo a step that created a referrer whose target an earlier step created.
   - At every point the reverse index matches a rebuild from scratch, and no apply throws.
   - Tests: Task 6 `undo_and_redo_keep_references_whole`; Task 13 `deleting_an_animated_cube_undoes_whole`.
2. **A version 1 project opened and saved back.**
   - The fixture loads, `write_project` writes version 2 with the same objects and values, and the result
     reads back equal.
   - A version 2 reader still refuses version 3.
   - Test: Task 7 `version1_saves_as_version2_unchanged`.
3. **A `Time` at the limits of int64, or negative.**
   - `INT64_MIN`, `INT64_MAX` and −1 flicks round-trip through files.
   - Keys and clips beyond `time_limit` are ignored by the evaluator without overflow.
   - Negative content times evaluate like any others.
   - Tests: Task 7 `extreme_times_round_trip`; Task 11 `times_beyond_the_limit_are_ignored`.
4. **Evaluation at a time with one key, or with duplicate key times.**
   - One key is constant everywhere.
   - Two keys at one time step to the later sibling's value from that time on.
   - A bezier segment of zero length never divides by zero.
   - Test: Task 10 `single_and_duplicate_keys`.
5. **An evaluated value edited while the time moves.**
   - A draft typed for a driven property is refused at commit whatever the time is then.
   - A draft for an undriven property commits the stored value regardless of a time change between showing
     and committing.
   - A Ctrl+drag over a selection that mixes driven and undriven cubes moves only the undriven ones and
     reports one refusal.
   - Tests: Task 15 `driven_edits_refuse_at_any_time`; Task 16 studio check step "Driven drag".

## Task graph and lanes

```
Lane A (selection)     T1 ─► T2 ─► T3 ───────────────┐
Lane B (document)      T4 ─► T5 ─► T6 ─► T7 ─► T8 ───┼─► M1 ─► T13 ─► T14 ─► T15 ─► T16 ─┬─► T17 ─► T18
Lane D (animation)                       (from T8) T9 ─► T10 ─► T11 ─► T12 ──────────────── M2 ┘
```

| Task | Title | Lane | Depends on |
|---|---|---|---|
| 1 | `Selection` as a class | A | — |
| 2 | Set-based scene helpers, memoized polls, bulk selection, scale test | A | 1 |
| 3 | `ObjectTypes` and the Outliner's type filter | A | 2 |
| 4 | `Document::preorder()` and batched sibling removal | B | — |
| 5 | `Ref` and `Time` values | B | 4 |
| 6 | Reference integrity and the reverse index | B | 5 |
| 7 | Project format version 2 | B | 6 |
| 8 | `EvaluatedView` | B | 5 |
| 9 | `core/animation`: target, frame rates, addresses | D | 8 |
| 10 | Key evaluation | D | 9 |
| 11 | `AnimationIndex` and the animation provider | D | 10 |
| 12 | Change builders | D | 11 |
| 13 | `remove_with_referrers` and the scene's Delete | C | M1 |
| 14 | `ModuleContext::evaluated`, `WorldMatrices` and the scene | C | 13 |
| 15 | The inspector reads through the view | C | 14 |
| 16 | The viewport, the renderer and the studio read through the view | C | 15 |
| 17 | Studio check: animation through the core (the interim consumer) | C | 16, M2 |
| 18 | Documentation and coverage | C | 17 |

**Worktrees and merge points.**
- Lane A: `.worktrees/f1a-selection` on `creative-f1a-selection`.
- Lane B: `.worktrees/f1a-document` on `creative-f1a-document`.
- Both branch from `creative-f1` at the design commit and start at once.
- Lane D: `.worktrees/f1a-animation`, branching from lane B at Task 8's commit. Lane B ends there.
- Lane C runs in the integration worktree `.worktrees/f1` on `creative-f1`.
- **M1** merges lanes A and B into `creative-f1`. Task 13's step 0 runs `VERIFY` and `VERIFY_DAWN` on the
  merge, as F0's ruling Q8.
- **M2** merges lane D before Task 17, whose step 0 verifies it.

**Files touched by more than one lane.**
- `core/module/include/rmlui_visual/module.hpp`: lane A (Tasks 1 and 3: includes and `types`), then lane C
  (Task 14: `evaluated`).
- `modules/scene/src/scene.cpp`: lane A (Tasks 1, 2 and 3), then lane C (Tasks 13 and 14).
- `modules/inspector/*`: lane A (Tasks 1 and 3), then lane C (Task 15).
- `modules/viewport/*`: lane A (Tasks 1 and 2), then lane C (Task 16).
- `apps/studio/*`: lane A (Tasks 1 and 3), then lane C (Tasks 16 and 17).
- `tests/scale_test.cpp`: lane A (Task 2), lane C (Task 14).
- `core/operators/*`: lane B only, then lane C (Task 13: `remove_with_referrers`).
- `tests/CMakeLists.txt` and `CMakeLists.txt`: additive blocks in Tasks 2, 8 and 9. The merger keeps both
  sides.
- `README.md`, `CLAUDE.md` and `docs/feature-coverage.md`: Task 18 only.

---

### Task 1: `Selection` as a class

**Files:**
- Create: `core/module/include/rmlui_visual/selection.hpp`, `core/module/src/selection.cpp`.
- Modify: `core/module/include/rmlui_visual/module.hpp` (remove the struct and include `selection.hpp`),
  `core/module/CMakeLists.txt` (add the source).
- Modify the call sites (counts from HEAD):
  - `modules/scene/src/scene.cpp`: 5 (`selection.objects` ×3, `selection.primary`, `context.selection.objects.size()`).
  - `modules/inspector/src/inspector_model.cpp`: 2.
  - `modules/inspector/src/inspector_module.cpp`: 6, including the `selection != outliner_selection_`
    comparison and `select_outliner_row`'s `clear()`/`add()` loop.
  - `modules/inspector/src/properties_pane.cpp`/`.hpp`: 5 and 1 (`rendered_`).
  - `modules/viewport/src/viewport_module.cpp`: 7 (`seen_selection_`, `selection.primary`, `selection.objects`).
  - `modules/viewport/include/rmlui_visual/viewport.hpp`: 1 (`Selection seen_selection_`).
  - `apps/studio/src/studio.cpp`: 4, `apps/studio/src/studio.hpp`: 2 (`StudioShown::selection`, `Studio::selection`).
  - `apps/studio/src/studio_check.cpp`: 34.
  - `tests/module_test.cpp`: 16, `tests/scene_test.cpp`: 13, `tests/inspector_test.cpp`: 16,
    `tests/viewport_test.cpp`: 9.

**Interfaces:**
- Consumes (today, `module.hpp`): `struct Selection { std::vector<std::string> objects; std::string primary; }`
  with `contains`, `empty`, `select`, `toggle`, `add`, `clear`, `prune(const Document&)`, `==` and `!=`, all
  linear in the size.
- Produces (`selection.hpp`):

```cpp
class Selection {
    std::vector<std::string> order_;
    std::unordered_map<std::string, std::size_t> position_;   // ID -> index in order_
    std::string primary_;
    std::uint64_t revision_ = 0;
    void changed();                                            // revision_ = ++process-wide counter
public:
    const std::vector<std::string>& objects() const { return order_; }
    std::string_view primary() const { return primary_; }
    std::size_t size() const { return order_.size(); }
    bool empty() const { return order_.empty(); }
    bool contains(std::string_view id) const;                 // O(1)
    // Advances on every change that alters the members or the primary; a copy keeps it.
    std::uint64_t revision() const { return revision_; }
    void select(std::string id);
    void toggle(std::string id);
    void add(std::string id);
    // Empty IDs and repeats are skipped. The primary is primary when it is a member, else the last ID.
    void replace(std::vector<std::string> ids, std::string primary = {});
    // As add() for each ID in order, in O(size + ids).
    void add_all(const std::vector<std::string>& ids, std::string primary = {});
    void clear();
    bool prune(const Document& document);
    bool operator==(const Selection& other) const;            // members, order and primary
    bool operator!=(const Selection& other) const;
};
```

`position_` is rebuilt for the shifted tail when `toggle` or `add` removes from the middle, which is O(size). The
bulk forms rebuild `order_` and `position_` once. `contains` needs a string key for `unordered_map::find`; MSVC's
C++17 has no heterogeneous lookup, so it constructs one `std::string`.

Call sites move to the methods. `select_outliner_row`'s Shift range builds the vector and calls `replace(range,
row)`. The viewport's `seen_selection_` becomes `std::uint64_t seen_selection_revision_`, and the inspector's
`outliner_selection_` becomes `outliner_selection_revision_`. The pane keeps `Selection rendered_` (its IDs are
commit targets) and compares revisions. `StudioShown::selection` becomes `std::uint64_t selection_revision`, and
`same()` compares it.

- [ ] **Step 1: Write the failing tests** (`tests/module_test.cpp`, new cases):

```cpp
{"selection_revision_follows_changes_only", [] {
    Selection selection;
    const auto start = selection.revision();
    selection.add("a");
    selection.add("b");
    check(selection.contains("a") && selection.primary() == "b" && selection.size() == 2, "add");
    const auto added = selection.revision();
    check(added != start, "a change kept the revision");
    selection.add("b");
    selection.toggle("");
    check(selection.revision() == added, "a change that changed nothing advanced the revision");
    const Selection copy = selection;
    check(copy.revision() == selection.revision() && copy == selection, "a copy differs");
    selection.toggle("a");
    check(!selection.contains("a") && copy.revision() != selection.revision(), "toggle");
}},
{"bulk_forms_skip_repeats_and_empty_ids", [] {
    Selection selection;
    selection.replace({"a", "", "b", "a", "c"});
    check(selection.objects() == std::vector<std::string>{"a", "b", "c"} && selection.primary() == "c", "replace");
    selection.add_all({"b", "d"}, "b");
    check(selection.objects() == std::vector<std::string>{"a", "c", "b", "d"} && selection.primary() == "b",
        "add_all did not move b last and add d");
    selection.replace({"x"}, "missing");
    check(selection.primary() == "x", "a primary outside the members was kept");
    selection.replace({});
    check(selection.empty() && selection.primary().empty(), "an empty replace left members");
}},
{"contains_after_middle_removal", [] {
    Selection selection;
    selection.replace({"a", "b", "c", "d"});
    selection.toggle("b");
    check(selection.contains("c") && selection.contains("d") && !selection.contains("b"), "index after removal");
    selection.add("a");
    check(selection.objects() == std::vector<std::string>{"c", "d", "a"} && selection.contains("c"), "re-add");
}},
```

Every existing case that reads or assigns `objects`/`primary` moves to the methods. `prune_repairs_a_missing_primary`
(module_test.cpp) is deleted: it assigned `objects` without a primary, a state the class can no longer reach.

- [ ] **Step 2: Confirm the failure.**
  - Run: `"$CM" --build build-dawn --config Release --target module_test -- -v:minimal`
  - Expected: compile errors, because `objects()`, `primary()`, `revision()`, `replace` and `add_all` are not
    members of the struct.

- [ ] **Step 3: Implement.** Write the class and move every call site listed above. No behavior changes except
  `revision()`.

- [ ] **Step 4: Verify.**
  - Run: `VERIFY`, `VERIFY_DAWN`, and the studio check five times.
  - Expected: `module_test` passes 23 cases, and `scene`, `inspector`, `viewport` and the studio check pass
    unchanged.

- [ ] **Step 5: Commit.** `git commit -m "module: Selection as a class with an index and a revision"`

---

### Task 2: Set-based scene helpers, memoized polls, bulk selection, scale test

**Files:**
- Modify: `modules/scene/src/scene.cpp`, `modules/viewport/src/viewport_module.cpp` (box selection).
- Create: `tests/scale_test.cpp`, and register it in `tests/CMakeLists.txt` under `RMLUI_VISUAL_BUILD_MODULES`.

**Interfaces:**
- Consumes (`scene.cpp`, today):
  - `std::vector<std::string> in_document_order(const Document&, const std::vector<std::string>& ids)`, which is
    O(n·k);
  - `std::vector<std::string> topmost(const Document&, const std::vector<std::string>& objects)`, which is
    O(k²·depth);
  - the Select All action's `selected.clear(); for (...) selected.add(object);`;
  - `ViewportModule::point`'s `for (const auto& object : boxed) selection.add(object);`.
- Produces (file-local, `scene.cpp`):
  - `in_document_order` with one pass over `document.objects()` and an `std::unordered_set<std::string_view>` of
    the IDs: O(n + k). Task 4 swaps `objects()` for `preorder()` after the merge; Task 14 does that.
  - `topmost` with a set of the objects and a parent walk per object: O(k·depth).
  - `struct PollMemo { std::uint64_t document = 0, selection = 0; std::string item; std::vector<std::string>
    targets; bool valid = false; };`, held per operator in a `std::shared_ptr` that the poll lambda captures. It
    is used only when `params` is empty (Decision 3) and cleared on detach.
  - Select All calls `selected.replace(context.document.objects())`. The viewport box calls
    `selection.add_all(boxed)` with Shift and `selection.replace(boxed)` without.

- [ ] **Step 1: Write the failing tests.** `tests/scale_test.cpp` builds documents of n roots directly through a
  `Change` applied to a fresh document. That is test setup, not a user path.

```cpp
// Includes and using as tests/scene_test.cpp, plus <chrono>, <functional> and <string>.
namespace {

// The fastest of three runs, in seconds. Sizes are chosen so the small run takes at least 2 ms in Release.
double fastest(const std::function<void()>& setup, const std::function<void()>& run) {
    double best = 1e9;
    for (int i = 0; i < 3; ++i) {
        setup();
        const auto start = std::chrono::steady_clock::now();
        run();
        best = std::min(best, std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
    }
    return best;
}

// The members of tests/scene_test.cpp's Fixture, with count cubes made directly.
struct Fixture {
    /* document, undo, actions, operators, keys, layout, views, selection, context, scene, as scene_test.cpp */
    explicit Fixture(int count) {
        context.actions = &actions;
        Change cubes;
        for (int i = 1; i <= count; ++i) cubes.create("cube-" + std::to_string(i), cube_object_type);
        document.apply(cubes);
        scene.attach(context);
    }
    ~Fixture() { scene.detach(context); }
};

// Twice the size may cost at most three times as long.
void linear(const char* what, const std::function<double(int)>& cost) {
    const double small = cost(5000), large = cost(10000);
    check(large / small < 3, what);
}

}

int main() {
    return run_cases("scale_test.cpp", {
        {"select_all_is_linear", [] {
            linear("Select All is not linear", [](int n) {
                Fixture f(n);
                return fastest([&] { f.selection.clear(); }, [&] { f.actions.invoke(select_all_action); });
            });
        }},
        {"delete_of_a_tenth_is_linear", [] {
            linear("deleting a tenth of the objects is not linear", [](int n) {
                Fixture f(n);
                std::vector<std::string> chosen;
                for (int i = 1; i <= n; i += 10) chosen.push_back("cube-" + std::to_string(i));
                return fastest([&] { f.undo.undo(); f.selection.replace(chosen); },
                    [&] { f.operators.run(delete_object_operator); });
            });
        }},
        {"repeated_polls_are_memoized", [] {
            Fixture f(10000);
            f.actions.invoke(select_all_action);
            const double one = fastest([] {}, [&] { f.actions.status(delete_object_operator); });
            const double many = fastest([] {}, [&] {
                for (int i = 0; i < 1000; ++i) f.actions.status(delete_object_operator);
            });
            check(many / one < 50, "a thousand polls cost as much as a thousand computations");
        }},
    });
}
```

`undo.undo()` in the first setup of each run does nothing; the later setups restore the deleted tenth.

- [ ] **Step 2: Confirm the failure.**
  - Run: `"$CM" --build build-dawn --config Release --target scale_test -- -v:minimal && ./build-dawn/Release/scale_test.exe`
  - Expected: `select_all_is_linear failed` and `repeated_polls_are_memoized failed`, exit 1.

- [ ] **Step 3: Implement** the produced helpers. Scene tests and the studio check stay green.

- [ ] **Step 4: Verify.** Run `VERIFY` and `VERIFY_DAWN`; `scale` passes 3 cases.

- [ ] **Step 5: Commit.** `git commit -m "scene: set-based targets, memoized polls and bulk selection"`

---

### Task 3: `ObjectTypes` and the Outliner's type filter

**Files:**
- Create: `core/module/include/rmlui_visual/object_types.hpp`, `core/module/src/object_types.cpp`.
- Modify:
  - `core/module/include/rmlui_visual/module.hpp` (include the header, add a trailing `ObjectTypes* types =
    nullptr;` to `ModuleContext`);
  - `core/module/CMakeLists.txt`;
  - `modules/scene/src/scene.cpp` (register `cube` on attach, remove it on detach, Select All of shown objects);
  - `modules/inspector/src/inspector_model.cpp` and `inspector_module.cpp` (filtered rows);
  - `apps/studio/src/studio.hpp` and `studio.cpp` (own and lend `ObjectTypes types;`);
  - `tests/module_test.cpp`, `tests/inspector_test.cpp`, `tests/scene_test.cpp`.

**Interfaces:**
- Consumes: `std::vector<CollectionRow> outliner_rows(const Document& document);`, `CollectionSnapshot
  outliner_snapshot(const Document& document);`, and the inspector listener's `shows_rows()`.
- Produces:

```cpp
struct ObjectTypeInfo { std::string label; bool outliner = true; };
class ObjectTypes {
    std::map<std::string, ObjectTypeInfo, std::less<>> types_;
    std::uint64_t revision_ = 0;
public:
    void add(std::string type, ObjectTypeInfo info);           // throws std::invalid_argument for "" or a repeat
    bool remove(std::string_view type);
    const ObjectTypeInfo* find(std::string_view type) const;
    bool shown(std::string_view type) const;                   // true for an unregistered type
    std::uint64_t revision() const { return revision_; }       // advances on add and remove
};
// The rows of the objects whose type and every ancestor's type are shown; null shows every object.
std::vector<CollectionRow> outliner_rows(const Document& document, const ObjectTypes* types = nullptr);
```

The inspector rebuilds its rows when `types->revision()` differs from the one it built with, in addition to F0's
`shows_rows()` rule. It checks this in `tick()`, and a rebuild returns true so the frame shows it. Select All
selects only the objects that `outliner_rows` would list. The exception messages are "Empty object type" and
"Duplicate object type: " + type.

- [ ] **Step 1: Write the failing tests** (`tests/inspector_test.cpp`):

```cpp
void hidden_types_and_their_subtrees_leave_the_outliner() {
    Document document;
    Change change;
    change.create("cube-1", "cube").create("seq-1", "sequence").create_child("seq-1", "track-1", "track")
        .create_child("track-1", "cube-2", "cube");
    document.apply(change);
    ObjectTypes types;
    types.add("sequence", {"Sequence", true});
    types.add("track", {"Track", false});
    std::vector<std::string> ids;
    for (const auto& row : outliner_rows(document, &types)) ids.push_back(row.id);
    check(ids == std::vector<std::string>{"cube-1", "seq-1"}, "a hidden type or its subtree was listed");
    check(outliner_rows(document).size() == 4, "no registry must list every object");
}
```

The scene test `select_all_selects_shown_objects` repeats the document with the types lent, then expects
`selection.objects() == {"cube-1", "seq-1"}`. The module test `object_types_refuse_bad_registrations` expects an
`invalid_argument` for `""` and for a repeat, and checks that `revision()` advances on add and remove.

- [ ] **Step 2: Confirm the failure.**
  - Run: `"$CM" --build build-dawn --config Release --target inspector_test scene_test module_test -- -v:minimal`
  - Expected: compile errors on `ObjectTypes`.

- [ ] **Step 3: Implement** as produced. The studio lends `&types` before attaching modules, and the scene
  registers `cube` as `{"Cube", true}`.

- [ ] **Step 4: Verify.** Run `VERIFY`, `VERIFY_DAWN`, and the studio check five times.

- [ ] **Step 5: Commit.** `git commit -m "module, inspector: object types and a type-filtered Outliner"`

---

### Task 4: `Document::preorder()` and batched sibling removal

**Files:**
- Modify: `core/operators/include/rmlui_visual/document.hpp`, `core/operators/src/document.cpp`,
  `tests/document_test.cpp`.

**Interfaces:**
- Consumes: `std::vector<std::string> objects() const;` (pre-order, a new vector per call), and
  `apply`'s `detach` lambda (`std::find` plus `erase` per removal).
- Produces:

```cpp
// Every ID in pre-order, roots first. Valid until the next apply() that changes the document, a replace() or a
// move from it. objects() returns a copy of it.
const std::vector<std::string>& preorder() const;
```

The cache is `mutable std::vector<std::string> preorder_; mutable bool preorder_valid_ = false;`. `apply`
invalidates it when the report has a created, removed or moved object, and `replace` and both constructors always
do.

**Batched removal (Decision 4).**
- Before mutation, `apply` scans the change once. For each parent ID (empty for the roots) it records whether
  every edit that touches its children list is a `Remove` of a direct child; those are the "pure" parents.
- For a pure parent, each removal's inverse position is its original index minus the number of earlier
  removals in this change from that parent with a smaller original index.
  - The original indices come from one map built per pure parent: `std::unordered_map<std::string_view,
    std::size_t>` over its children.
  - The earlier-smaller count comes from a Fenwick tree over the parent's original indices, which is
    O(log n) per removal.
- The children list is compacted once with `std::remove_if` after all edits.
- The inverse segments are the same as on the sequential path.

- [ ] **Step 1: Write the failing tests:**

```cpp
{"preorder_is_cached_and_follows_changes", [] {
    auto document = tree();                         // a { b { c }, d }, e
    const auto* first = &document.preorder();
    check(&document.preorder() == first, "preorder is rebuilt without a change");
    Change move;
    move.move("e", "b", 0);
    document.apply(move);
    check(document.preorder() == std::vector<std::string>{"a", "b", "e", "c", "d"}, "stale preorder");
}},
{"batched_removal_undoes_to_the_same_positions", [] {
    Document document;
    Change make;
    for (const char* id : {"p", "q"}) make.create(id, "group");
    for (int i = 0; i < 8; ++i) make.create_child("p", "c" + std::to_string(i), "cube");
    document.apply(make);
    const auto before = document.children("p");
    Change remove;
    remove.remove("c5").remove("c1").remove("c6").remove("c0");
    const auto inverse = document.apply(remove);
    check(document.children("p") == std::vector<std::string>{"c2", "c3", "c4", "c7"}, "compaction");
    document.apply(inverse);
    check(document.children("p") == before, "positions not restored");
}},
{"removing_a_tenth_of_many_siblings_is_linear", [] {
    const auto cost = [](int n) {
        Document document;
        Change make, remove;
        for (int i = 0; i < n; ++i) make.create("r" + std::to_string(i), "cube");
        for (int i = 0; i < n; i += 10) remove.remove("r" + std::to_string(i));
        document.apply(make);
        Change inverse;
        return fastest([&] { if (!inverse.empty()) document.apply(inverse); },
            [&] { inverse = document.apply(remove); });
    };
    check(cost(20000) / cost(10000) < 3, "removing siblings is quadratic");
}},
```

`fastest()` is copied from `tests/scale_test.cpp` (Task 2) into `document_test.cpp`; lanes A and B run in parallel,
so neither includes the other's file.

- [ ] **Step 2: Confirm the failure.**
  - Run: `"$CM" --build build --config Release --target document_test -- -v:minimal`
  - Expected: a compile error on `preorder`. Then, with `preorder()` only, `removing_a_tenth...` fails.

- [ ] **Step 3: Implement** as produced.

- [ ] **Step 4: Verify.** Run `VERIFY` and `VERIFY_DAWN`.

- [ ] **Step 5: Commit.** `git commit -m "operators: a cached pre-order and batched sibling removal"`

---

### Task 5: `Ref` and `Time` values

**Files:**
- Modify: `core/operators/include/rmlui_visual/document.hpp`, `core/operators/src/document.cpp`,
  `core/operators/include/rmlui_visual/operators.hpp`, `core/operators/src/operators.cpp`,
  `tests/operators_test.cpp`, `tests/document_test.cpp`.
- Every `std::visit` over `DocumentValue` gains cases. At HEAD that is `core/project/src/project.cpp`'s
  `value_json` and `finite`. This task makes them throw `std::runtime_error("Cannot save a reference or a time
  yet")`; Task 7 replaces that.

**Interfaces:**
- Consumes: `using DocumentValue = std::variant<bool, std::int64_t, double, std::string, Vec3, Transform,
  DocumentColor>;`, `enum class ParameterType { Bool, Integer, Real, String, Vec3, Transform, Color };` and
  `static_assert(std::variant_size_v<DocumentValue> == 7, ...)`.
- Produces (`document.hpp`):

```cpp
struct Ref {
    std::string id;
    bool operator==(const Ref& other) const { return id == other.id; }
    bool operator!=(const Ref& other) const { return id != other.id; }
};
struct Time {
    std::int64_t flicks = 0;
    // ==, !=, <, <=, >, >=; Time + Time, Time - Time, Time * std::int64_t. Overflow is the caller's to avoid:
    // every value inside time_limit stays far from it.
};
inline constexpr std::int64_t flicks_per_second = 705'600'000;
// Operators refuse a time beyond it; the evaluator ignores one. 2^52 flicks is about 74 days.
inline constexpr std::int64_t time_limit = std::int64_t(1) << 52;
bool within_time_limit(Time time);
using DocumentValue = std::variant<bool, std::int64_t, double, std::string, Vec3, Transform, DocumentColor, Ref,
    Time>;
```

In `operators.hpp`, `ParameterType` gains `Ref` and `Time`, the `static_assert` becomes 9, and `has_type` covers
both. `is_promptable` is unchanged (neither type is promptable). The comment above `ParameterType` names the new
pairs.

- [ ] **Step 1: Write the failing tests:**

```cpp
// operators_test.cpp
{"ref_and_time_parameters_are_typed", [] {
    Fixture f;
    f.operators.add(OperatorDefinition({"check.at", "At", "Check"}, "Sets a time and a target.",
            {{"at", "The time.", ParameterType::Time, true}, {"target", "The target.", ParameterType::Ref, true}}),
        [](const Document&, const OperatorParams& params, const ActionContext&) {
            Change change;
            change.set("cube", "at", params.at("at")).set("cube", "target", params.at("target"));
            return change;
        });
    check(!f.operators.run("check.at", {{"at", std::int64_t(5)}, {"target", Ref{"cube"}}}), "an int passed as Time");
    check(bool(f.operators.run("check.at", {{"at", Time{5}}, {"target", Ref{"cube"}}})), "a Time was refused");
    check(std::get<Time>(*f.document.get("cube", "at")) == Time{5}, "time not stored");
    check(!is_promptable(ParameterType::Time) && !is_promptable(ParameterType::Ref), "promptable");
}},
// document_test.cpp
{"equal_ref_and_time_sets_are_no_ops", [] {
    Document document;
    Change make;
    make.create("a", "x", {{"at", Time{3}}, {"to", Ref{"a"}}});
    document.apply(make);
    const auto revision = document.revision();
    Change same;
    same.set("a", "at", Time{3}).set("a", "to", Ref{"a"});
    check(document.apply(same).empty() && document.revision() == revision, "an equal set changed the document");
}},
```

`Fixture` in `operators_test.cpp` gets a "cube" object if it has none.

- [ ] **Step 2: Confirm the failure.** Compile errors on `Time`, `Ref` and `ParameterType::Time`.

- [ ] **Step 3: Implement.** No integrity checking yet; that is Task 6.

- [ ] **Step 4: Verify.** Run `VERIFY` and `VERIFY_DAWN`.

- [ ] **Step 5: Commit.** `git commit -m "operators: Ref and Time document values and parameter types"`

---

### Task 6: Reference integrity and the reverse index

**Files:**
- Modify: `core/operators/include/rmlui_visual/document.hpp`, `core/operators/src/document.cpp`,
  `tests/document_test.cpp`.

**Interfaces:**
- Consumes: `Document::validate(const Change&) const` (the overlay replay), `apply`'s mutation pass, the copy and
  move constructors, and `replace(Document&&)`.
- Produces:

```cpp
struct Referrer {
    std::string object, property;
    bool operator==(const Referrer& other) const;
};
class Document {
    // ...
    // target -> who refers to it; ReferrerHash combines std::hash of both strings
    std::unordered_map<std::string, std::unordered_set<Referrer, ReferrerHash>> referrers_;
public:
    // The objects and properties whose Ref names the ID, in no set order. Empty for an unreferenced ID.
    std::vector<Referrer> referrers(std::string_view id) const;
};
```

**Validation (the algorithm).** After the structural replay, `validate` checks references with two lists:

1. Every `Ref` that the change writes: each `Create`'s `Ref` properties and each `Set` of a `Ref`. Record
   (object, property, target). The last write per (object, property) wins, and a later `Unset` or non-`Ref` `Set`
   of the pair drops it. A record whose object no longer exists at the end is dropped too.
2. Every object that the change removes, cascades included, which the overlay already marks.

The change is refused if:
- a record from list 1 names a target that does not exist at the end of the replay; or
- an ID from list 2 does not exist at the end and has a referrer in `referrers_` that:
  - still exists at the end;
  - is not overwritten by list 1 or an unset; and
  - still holds a `Ref` to it (the stored value, because the change did not touch that pair).

The message is `"Dangling reference: " + object + "." + property`.

**Maintenance.** In the mutation pass:
- `Create` adds an entry per `Ref` property.
- `Remove` erases the entries of every extracted object's own `Ref` properties.
- `Set` erases the old value's entry when it was a `Ref` and adds the new value's entry when it is one.
- `Unset` erases the old one.
- An erase finds the target's set and erases the matching `Referrer`, then erases an empty set.
- The copy constructor copies `referrers_`, the move constructor moves it, and `replace` takes the other
  document's index.

- [ ] **Step 1: Write the failing tests:**

```cpp
{"dangling_references_are_refused", [] {
    Document document;
    Change make;
    make.create("cube", "cube").create("chan", "channel", {{"target", Ref{"cube"}}});
    document.apply(make);
    Change remove_target, point_away, both;
    remove_target.remove("cube");
    point_away.set("chan", "target", Ref{"missing"});
    both.remove("chan").remove("cube");
    check(throws(document, remove_target) && document.contains("cube"), "a referenced object was removed");
    check(throws(document, point_away), "a Ref to a missing object was set");
    check(document.referrers("cube") == std::vector<Referrer>{{"chan", "target"}}, "index");
    document.apply(both);
    check(document.referrers("cube").empty(), "the index kept a removed referrer");
}},
{"undo_and_redo_keep_references_whole", [] {
    Document document;
    UndoStack undo(document);
    undo.commit("Make", Change().create("cube", "cube"));
    undo.commit("Channel", Change().create("chan", "channel", {{"target", Ref{"cube"}}}));
    undo.commit("Delete", Change().remove("chan").remove("cube"));
    for (int i = 0; i < 3; ++i) {
        check(undo.undo(), "undo");
        for (const char* id : {"cube", "chan"})
            check(sorted(document.referrers(id)) == oracle(document, id), "the index differs from a rebuild");
    }
    check(!document.contains("cube") && document.referrers("cube").empty(), "after three undos");
    for (int i = 0; i < 3; ++i) check(undo.redo(), "redo");
    check(!document.contains("cube") && !document.contains("chan"), "after three redos");
}},
{"replace_and_copies_carry_the_index", [] {
    Document document, other;
    other.apply(Change().create("a", "x").create("b", "x", {{"to", Ref{"a"}}}));
    document.replace(std::move(other));
    const Document copy(document);
    check(document.referrers("a") == std::vector<Referrer>{{"b", "to"}} &&
        copy.referrers("a") == document.referrers("a"), "replace or a copy lost the index");
}},
{"referrer_lookup_does_not_scan", [] {
    const auto cost = [](int n) {
        Document document;
        Change make;
        make.create("hub", "x").create("other", "x");
        for (int i = 0; i < n; ++i) make.create("r" + std::to_string(i), "x", {{"to", Ref{"hub"}}});
        document.apply(make);
        return fastest([] {}, [&] {
            for (int i = 0; i < 2000; ++i)
                document.apply(Change().set("r0", "to", Ref{i % 2 ? "hub" : "other"}));
        });
    };
    check(cost(20000) / cost(10000) < 3, "a reference edit scans the referrers");
}},
```

`oracle(document, id)` is a test helper that rebuilds the referrers by walking `objects()` and `properties()`;
`sorted()` orders a `std::vector<Referrer>` by (object, property). With a vector per target, erasing one of 20,000
referrers is O(referrers) and this test fails; the set of Decision 5 passes it.

- [ ] **Step 2: Confirm the failure.** A compile error on `referrers` and `Referrer`.

- [ ] **Step 3: Implement** as described.

- [ ] **Step 4: Verify.** Run `VERIFY` and `VERIFY_DAWN`.

- [ ] **Step 5: Commit.** `git commit -m "operators: reference integrity with a reverse index"`

---

### Task 7: Project format version 2

**Files:**
- Modify: `core/project/include/rmlui_visual/project.hpp` (`project_version = 2`),
  `core/project/src/project.cpp`, `tests/project_test.cpp`.
- Rename: `tests/project_fixtures/version2.rvis-project` to `version3.rvis-project`, with its version set to 3.
- Create: a new `tests/project_fixtures/version2.rvis-project`.
- Modify: `apps/studio/src/studio_check.cpp` (lines 2188 and 2210 at HEAD: the newer file and its alert use
  `project_version + 1`).

**Interfaces:**
- Consumes: `std::string write_project(const Document&)`, `Document read_project(std::string_view text)`,
  `value_json(const DocumentValue&)`, `read_value(const Json&, const std::string& id, const std::string& name)`
  and `const std::vector<void (*)(Json&)> migrations;` (empty).
- Produces:
  - The tags `{"ref": "<id>"}` (string, valid UTF-8 or "Cannot save text that is not UTF-8: <id>.<name>") and
    `{"time": <integer>}`, which reads any JSON integer within int64. An unsigned one above `INT64_MAX` is "Invalid
    value for property".
  - `migrations = {&migrate_1}`, where `void migrate_1(Json& root) { root["version"] = 2; }`.
  - `read_project` turns `Document::apply`'s `invalid_argument` (a dangling reference included) into
    `std::runtime_error` with the same message, as it already does for other refusals.

- [ ] **Step 1: Write the failing tests:**

```cpp
{"version1_saves_as_version2_unchanged", [&] {
    const auto document = load_project(fixtures / "version1.rvis-project");
    const auto text = write_project(document);
    check(text.find("\"version\": 2") != std::string::npos, "a version 1 file was not written as version 2");
    const auto again = read_project(text);
    check(again.objects() == document.objects(), "objects changed");
    for (const auto& id : document.objects())
        check(again.properties(id) == document.properties(id) && again.parent(id) == document.parent(id),
            "values or hierarchy changed");
}},
{"extreme_times_round_trip", [] {
    Document document;
    document.apply(Change().create("k", "key", {{"min", Time{std::numeric_limits<std::int64_t>::min()}},
        {"max", Time{std::numeric_limits<std::int64_t>::max()}}, {"neg", Time{-1}}, {"self", Ref{"k"}}}));
    const auto loaded = read_project(write_project(document));
    check(loaded.properties("k") == document.properties("k"), "a time or a reference changed");
}},
{"a_dangling_reference_refuses_the_load", [] {
    check(fails_with_text(R"({"format": "rmlui-visual-project", "version": 2, "objects": [{"id": "c", "type": "x",
        "properties": {"to": {"ref": "gone"}}, "children": []}]})", "Dangling reference: c.to"), "loaded");
}},
{"version2_fixture_loads", [&] {
    const auto document = load_project(fixtures / "version2.rvis-project");
    check(document.referrers("cube-1").size() == 1, "the fixture's channel does not refer to cube-1");
    check(std::get<Time>(*document.get("key-1", "time")) == Time{705600000}, "the fixture's key time");
}},
```

- `newer_version_is_refused` reads `version3.rvis-project` and expects "newer version: 3".
- The byte-layout case expects `"version": 2`.
- `fails_with_text` is a helper beside `fails_with` that reads text instead of a file.
- The new `version2.rvis-project` holds `cube-1`, `sequence-1 > track-1 > clip-1 > channel-1 > key-1`, with
  `channel-1.target = {"ref": "cube-1"}` and `key-1.time = {"time": 705600000}`.

- [ ] **Step 2: Confirm the failure.** `version1_saves_as_version2_unchanged` fails (it writes version 1), and
  `extreme_times_round_trip` throws Task 5's "Cannot save a reference or a time yet".

- [ ] **Step 3: Implement** as produced.

- [ ] **Step 4: Verify.** Run `VERIFY`, `VERIFY_DAWN`, and the studio check five times (its newer-file step
  changed).

- [ ] **Step 5: Commit.** `git commit -m "project: format version 2 with references and times"`

---

### Task 8: `EvaluatedView`

**Files:**
- Create: `core/operators/include/rmlui_visual/evaluated_view.hpp`, `core/operators/src/evaluated_view.cpp`,
  `tests/evaluated_view_test.cpp`.
- Modify: `core/operators/CMakeLists.txt`, `tests/CMakeLists.txt` (top level, beside `operators_test`:
  `add_test(NAME evaluated_view ...)`).

**Interfaces:**
- Consumes: `std::uint64_t Document::revision() const;`, `const DocumentValue* Document::get(std::string_view id,
  std::string_view property) const;`.
- Produces:

```cpp
class OverrideSink {
public:
    virtual ~OverrideSink() = default;
    virtual void set(std::string_view object, std::string_view property, DocumentValue value) = 0;
};
enum class PropertyState { Stored, Animated, Keyed };
struct EvaluationProvider {
    std::string id;
    int order = 0;
    std::function<void(const Document&, Time, OverrideSink&)> evaluate;
    std::function<PropertyState(const Document&, Time, std::string_view object, std::string_view property,
        std::string_view component)> state;                                // empty: Animated where it overrides
    std::function<std::string(std::string_view property)> commit_operator;  // empty or "": edits refused
    std::string key_operator;
};
class EvaluatedView {
public:
    // The document outlives the view. The view does not subscribe to it.
    explicit EvaluatedView(const Document& document);
    const Document& document() const;
    // Throws std::invalid_argument: "Empty provider ID", "Duplicate provider: " + id,
    // "A provider needs an evaluate function: " + id.
    void add_provider(EvaluationProvider provider);
    bool remove_provider(std::string_view id);
    void set_time(Time time);                          // a different time advances the revision
    Time time() const;
    // The override of the provider with the highest order (then the latest added) that set the pair, else the
    // stored value; null when neither exists. Valid until the next revision.
    const DocumentValue* get(std::string_view object, std::string_view property) const;
    PropertyState state(std::string_view object, std::string_view property, std::string_view component = {}) const;
    const EvaluationProvider* driver(std::string_view object, std::string_view property) const;
    const EvaluationProvider* keying() const;          // the last provider, by order, with a key_operator
    std::uint64_t revision() const;
    // Messages of providers that threw, once each, for the host's log.
    std::vector<std::string> take_errors();
};
```

**Cache invalidation (the algorithm).**

```cpp
std::uint64_t EvaluatedView::revision() const {
    // The document's revision is folded in lazily, so the view needs no listener (Decision 8).
    if (document_.revision() != seen_document_) {
        seen_document_ = document_.revision();
        ++revision_;
    }
    return revision_;
}

void EvaluatedView::evaluate() const {
    const auto now = revision();
    if (evaluated_ == now) return;
    table_.clear();                                     // (object, property) -> {value, provider index}
    for (std::size_t i = 0; i < ordered_.size(); ++i) { // providers sorted by (order, insertion)
        Staging staging;                                // an OverrideSink that collects into a local map
        try {
            providers_[ordered_[i]].evaluate(document_, time_, staging);
        } catch (const std::exception& error) {
            errors_.push_back(providers_[ordered_[i]].id + ": " + error.what());
            continue;                                   // a failed provider contributes nothing
        } catch (...) {
            errors_.push_back(providers_[ordered_[i]].id + ": an exception that is not a std::exception");
            continue;
        }
        for (auto& [key, value] : staging.values) table_[key] = {std::move(value), ordered_[i]};
    }
    evaluated_ = now;
}
```

- `set_time`, `add_provider` and `remove_provider` do `++revision_`.
- `get` calls `evaluate()`, then looks up the table, then falls back to `document_.get`.
- `state` returns the driver's `state` callback when it has one, `Animated` when a provider drives the pair
  without one, and `Stored` otherwise.
- `table_` is `std::map<std::string, std::map<std::string, Entry, std::less<>>, std::less<>>`, object then
  property, so lookups by string views need no allocation. A pair key cannot be looked up heterogeneously.
  `revision_`, `seen_document_`, `evaluated_`, `table_` and `errors_` are `mutable`.

- [ ] **Step 1: Write the failing tests** (`tests/evaluated_view_test.cpp`):

```cpp
// #include <rmlui_visual/evaluated_view.hpp> and "check.hpp"; using namespace rmlui_visual.
namespace {

EvaluationProvider constant(std::string id, int order, double value, int* calls = nullptr) {
    EvaluationProvider provider;
    provider.id = std::move(id);
    provider.order = order;
    provider.evaluate = [value, calls](const Document&, Time, OverrideSink& sink) {
        if (calls) ++*calls;
        sink.set("a", "x", value);
    };
    return provider;
}

}

int main() {
    return run_cases("evaluated_view_test.cpp", {
        {"without_providers_it_reads_the_document", [] {
            Document document;
            document.apply(Change().create("a", "x", {{"x", 1.0}}));
            EvaluatedView view(document);
            check(std::get<double>(*view.get("a", "x")) == 1 && !view.get("a", "y"), "pass-through");
            check(view.state("a", "x") == PropertyState::Stored && !view.driver("a", "x"), "state");
        }},
        {"higher_order_wins_and_evaluation_is_lazy", [] {
            Document document;
            document.apply(Change().create("a", "x", {{"x", 1.0}}));
            EvaluatedView view(document);
            int calls = 0;
            view.add_provider(constant("late", 200, 3, &calls));
            view.add_provider(constant("early", 100, 2));
            check(std::get<double>(*view.get("a", "x")) == 3 && view.driver("a", "x")->id == "late", "order");
            view.get("a", "x");
            check(calls == 1, "a second read evaluated again");
            view.set_time(Time{1});
            view.get("a", "x");
            check(calls == 2, "a time change did not evaluate again");
        }},
        {"revision_follows_the_document_time_and_providers", [] {
            Document document;
            document.apply(Change().create("a", "x"));
            EvaluatedView view(document);
            auto r = view.revision();
            document.apply(Change().set("a", "x", 2.0));
            check(view.revision() != r, "document change");
            r = view.revision();
            view.set_time(Time{0});
            check(view.revision() == r, "the same time advanced it");
            view.add_provider(constant("p", 0, 1));
            check(view.revision() != r, "provider");
        }},
        {"a_throwing_provider_contributes_nothing", [] {
            Document document;
            document.apply(Change().create("a", "x", {{"x", 1.0}}));
            EvaluatedView view(document);
            EvaluationProvider bad;
            bad.id = "bad";
            bad.evaluate = [](const Document&, Time, OverrideSink& sink) {
                sink.set("a", "x", 9.0);
                throw std::runtime_error("broken");
            };
            view.add_provider(std::move(bad));
            check(std::get<double>(*view.get("a", "x")) == 1, "a partial override leaked");
            check(view.take_errors() == std::vector<std::string>{"bad: broken"} && view.take_errors().empty(),
                "errors not taken once");
        }},
        {"a_replace_reaches_the_table", [] {
            Document document, other;
            document.apply(Change().create("a", "x", {{"x", 1.0}}));
            other.apply(Change().create("a", "x", {{"x", 5.0}}));
            EvaluatedView view(document);
            view.get("a", "x");
            document.replace(std::move(other));
            check(std::get<double>(*view.get("a", "x")) == 5, "a replace left a stale value");
        }},
    });
}
```

- [ ] **Step 2: Confirm the failure.** `evaluated_view.hpp` does not exist.

- [ ] **Step 3: Implement** as produced.

- [ ] **Step 4: Verify.** Run `VERIFY` (20 tests in `build`) and `VERIFY_DAWN`.

- [ ] **Step 5: Commit.** `git commit -m "operators: EvaluatedView with ordered override providers"`

---

### Task 9: `core/animation`: target, frame rates, addresses

**Files:**
- Create: `core/animation/CMakeLists.txt`, `core/animation/include/rmlui_visual/animation.hpp`,
  `core/animation/src/animation.cpp`, `tests/animation_test.cpp`.
- Modify:
  - `CMakeLists.txt` (`add_subdirectory(core/animation)` beside `core/project` under
    `RMLUI_VISUAL_BUILD_MODULES`);
  - `cmake/CheckBoundaries.cmake` (`"animation=model+operators+animation"`, and `animation` in
    `headless_targets`);
  - `tests/CMakeLists.txt` (`animation_test` under MODULES).

**Interfaces:**
- Consumes: `Time`, `time_limit`, `within_time_limit`, `DocumentValue` (Task 5).
- Produces (`animation.hpp`):

```cpp
// Types: sequence_type, track_type, clip_type, channel_type, key_type ("sequence" ... "key").
// Properties, named <name>_property after the F1 design's schema table: frame_rate_numerator,
// frame_rate_denominator, start, duration, offset, kind, mute, target, component, time, value, interpolation,
// left_time, right_time, left_value, right_value; the channel's "property" is channel_property_property.
// animation_track_kind = "animation". All are inline constexpr const char*.

struct FrameRate { std::int64_t numerator = 24, denominator = 1; };
// True when both are positive and one frame is a whole number of flicks.
bool exact(FrameRate rate);
// The time of a frame, or nothing for an inexact rate or a time beyond time_limit.
std::optional<Time> frame_time(std::int64_t frame, FrameRate rate);
double frame_at(Time time, FrameRate rate);                     // fractional
// The components a value can animate: "" for a double; x, y, z for a Vec3; translation.x .. scale.z for a
// Transform; r, g, b, a for a DocumentColor. Empty for any other type.
std::vector<std::string> components(const DocumentValue& value);
std::optional<double> component_value(const DocumentValue& value, std::string_view component);
// False, leaving the value as it was, when the component does not fit the value's type.
bool set_component(DocumentValue& value, std::string_view component, double number);
```

- [ ] **Step 1: Write the failing tests** (`tests/animation_test.cpp`, first cases):

```cpp
{"common_rates_are_exact", [] {
    for (const auto rate : {FrameRate{24, 1}, FrameRate{25, 1}, FrameRate{30, 1}, FrameRate{60, 1},
             FrameRate{24000, 1001}, FrameRate{30000, 1001}, FrameRate{60000, 1001}})
        check(exact(rate), "a common rate is not exact");
    check(!exact(FrameRate{11, 1}), "11 fps does not divide 705,600,000 flicks");
    check(!exact(FrameRate{0, 1}) && !exact(FrameRate{24, 0}) && !exact(FrameRate{-24, 1}), "invalid rates");
    check(frame_time(1001, {24000, 1001})->flicks == 1001 * 29'429'400, "an NTSC frame drifts");
    check(!frame_time(std::int64_t(1) << 40, {24, 1}), "a frame beyond the limit");
    check(frame_at(Time{705600000 / 48}, {24, 1}) == 0.5, "half a frame");
}},
{"components_address_each_type", [] {
    DocumentValue transform = Transform{};
    check(components(transform).size() == 9 && components(DocumentValue(1.0)) == std::vector<std::string>{""},
        "component lists");
    check(set_component(transform, "scale.y", 2) && std::get<Transform>(transform).scale.y == 2, "scale.y");
    check(!set_component(transform, "w", 1) && *component_value(transform, "scale.y") == 2, "a bad component");
    DocumentValue color = DocumentColor{};
    check(set_component(color, "a", 0.5) && std::get<DocumentColor>(color).a == 0.5, "alpha");
    check(components(DocumentValue(std::string("x"))).empty(), "text is animatable");
}},
```

- [ ] **Step 2: Confirm the failure.** The target does not exist.

- [ ] **Step 3: Implement.** `exact` requires both parts positive and `denominator <=
  std::numeric_limits<std::int64_t>::max() / flicks_per_second`, so `flicks_per_second * denominator` cannot
  overflow, then checks that product `% numerator == 0`. `frame_time` computes `per_frame` and refuses a frame
  with `|frame| > time_limit / per_frame` before multiplying.

- [ ] **Step 4: Verify.** Run `VERIFY` and `VERIFY_DAWN` (`boundaries` passes with the new map entry, `animation`
  passes).

- [ ] **Step 5: Commit.** `git commit -m "animation: frame rates and component addresses"`

---

### Task 10: Key evaluation

**Files:** Modify `core/animation/include/rmlui_visual/animation.hpp`, `core/animation/src/animation.cpp` and
`tests/animation_test.cpp`.

**Interfaces:**
- Produces:

```cpp
enum class Interpolation { Constant, Linear, Bezier };
std::optional<Interpolation> parse_interpolation(std::string_view name);   // "constant", "linear", "bezier"
struct Key {
    Time time;
    double value = 0;
    Interpolation interpolation = Interpolation::Linear;
    Time left_time, right_time;              // left <= 0 <= right; out-of-range handles are clamped when used
    double left_value = 0, right_value = 0;
};
// Keys sorted by time, stable for equal times (sibling order). Nothing for no keys. Constant extrapolation.
std::optional<double> evaluate_keys(const std::vector<Key>& sorted, Time time);
```

**Segment rule.** Find the last key with `time <= t`, with `std::upper_bound` and a step back.
- Before the first key, the value is the first key's.
- At or after the last key, it is the last key's value.
- Between key i and i+1, key i's interpolation applies. Equal times have no segment between them, so they step.

**The bezier solve.**

```cpp
// The segment from (t0, v0) to (t1, v1), with t1 > t0, and the handles of key i (right) and key i+1 (left).
double bezier(double t0, double v0, double right_dt, double right_dv,
              double t1, double v1, double left_dt, double left_dv, double t) {
    const double span = t1 - t0;
    // Handle times clamped into the segment, so time is monotonic in s.
    const double x1 = std::clamp(right_dt, 0.0, span), x2 = span + std::clamp(left_dt, -span, 0.0);
    const double y0 = v0, y1 = v0 + right_dv, y2 = v1 + left_dv, y3 = v1;
    const double target = t - t0;                    // in [0, span]
    const auto x = [&](double s) {
        const double r = 1 - s;
        return 3 * r * r * s * x1 + 3 * r * s * s * x2 + s * s * s * span;
    };
    const auto dx = [&](double s) { const double r = 1 - s;
        return 3 * r * r * x1 + 6 * r * s * (x2 - x1) + 3 * s * s * (span - x2); };
    double s = target / span, low = 0, high = 1;
    for (int i = 0; i < 8; ++i) {                    // Newton, kept inside the bracket
        const double error = x(s) - target;
        if (std::abs(error) <= span * 1e-12) break;
        if (error > 0) high = s; else low = s;
        const double slope = dx(s);
        s = slope > 0 ? s - error / slope : (low + high) / 2;
        if (s <= low || s >= high) s = (low + high) / 2;
    }
    for (int i = 0; i < 64 && high - low > 1e-12; ++i) {   // bisection when Newton did not converge
        if (std::abs(x(s) - target) <= span * 1e-12) break;
        (x(s) > target ? high : low) = s;
        s = (low + high) / 2;
    }
    const double r = 1 - s;
    return r * r * r * y0 + 3 * r * r * s * y1 + 3 * r * s * s * y2 + s * s * s * y3;
}
```

Times are taken relative to `t0` as `double(t.flicks - t0.flicks)`. The evaluator never sees a time beyond
`time_limit` (Task 11), so the subtraction cannot overflow.

- [ ] **Step 1: Write the failing tests:**

```cpp
{"single_and_duplicate_keys", [] {
    check(!evaluate_keys({}, Time{0}), "no keys gave a value");
    const std::vector<Key> one{{Time{100}, 4}};
    check(*evaluate_keys(one, Time{-5}) == 4 && *evaluate_keys(one, Time{1000}) == 4, "one key is not constant");
    const std::vector<Key> twin{{Time{0}, 0}, {Time{10}, 1}, {Time{10}, 5}, {Time{20}, 5}};
    check(*evaluate_keys(twin, Time{9}) < 1 && *evaluate_keys(twin, Time{10}) == 5, "duplicates do not step");
    Key a{Time{10}, 0, Interpolation::Bezier}, b{Time{10}, 1};
    check(*evaluate_keys({a, b}, Time{10}) == 1, "a zero-length bezier segment");
}},
{"interpolations_at_ends_and_midpoint", [] {
    Key a{Time{0}, 0}, b{Time{100}, 10};
    check(*evaluate_keys({a, b}, Time{50}) == 5, "linear midpoint");
    a.interpolation = Interpolation::Constant;
    check(*evaluate_keys({a, b}, Time{99}) == 0 && *evaluate_keys({a, b}, Time{100}) == 10, "constant");
    a.interpolation = Interpolation::Bezier;
    a.right_time = Time{33};
    b.left_time = Time{-33};
    const double mid = *evaluate_keys({a, b}, Time{50});
    check(std::abs(mid - 5) < 1e-9, "a symmetric ease is not at the midpoint");
    check(*evaluate_keys({a, b}, Time{10}) < 1, "the ease does not start slowly");
}},
{"extreme_handles_stay_finite_and_hit_the_keys", [] {
    // Handles far outside the segment are clamped into it, so the solve stays defined everywhere.
    Key a{Time{0}, 0, Interpolation::Bezier, Time{0}, Time{1'000'000}, 0, 1e6};
    Key b{Time{100}, 1, Interpolation::Linear, Time{-1'000'000}, Time{0}, -1e6, 0};
    for (std::int64_t t = 0; t <= 100; ++t)
        check(std::isfinite(*evaluate_keys({a, b}, Time{t})), "a non-finite value");
    check(*evaluate_keys({a, b}, Time{0}) == 0 && *evaluate_keys({a, b}, Time{100}) == 1, "the ends moved");
}},
```

- [ ] **Step 2: Confirm the failure.** `evaluate_keys` is not declared.

- [ ] **Step 3: Implement** as produced.

- [ ] **Step 4: Verify.** Run `VERIFY` and `VERIFY_DAWN`.

- [ ] **Step 5: Commit.** `git commit -m "animation: key evaluation with constant, linear and bezier segments"`

---

### Task 11: `AnimationIndex` and the animation provider

**Files:** Modify `core/animation/include/rmlui_visual/animation.hpp`, `core/animation/src/animation.cpp`,
`tests/animation_test.cpp`; create `core/animation/src/animation_index.cpp`.

**Interfaces:**
- Consumes: `EvaluationProvider`, `OverrideSink` and `PropertyState` (Task 8); `Document::subscribe`, `DocumentChange`
  (`changes`, `replaced`), `Document::preorder()` and `children()`.
- Produces:

```cpp
// Indexes one sequence of a document for evaluation. It subscribes to the document, which outlives it, and keeps
// clip-sized parts current from each change; it rebuilds everything after a replace, or when it finds that the
// document moved past what its listener saw.
class AnimationIndex {
    struct Impl;
    std::unique_ptr<Impl> impl_;
public:
    AnimationIndex(const Document& document, std::string sequence);
    ~AnimationIndex();
    AnimationIndex(const AnimationIndex&) = delete;
    AnimationIndex& operator=(const AnimationIndex&) = delete;
    void set_sequence(std::string sequence);           // an empty or missing ID evaluates nothing
    const std::string& sequence() const;
    void evaluate(Time time, OverrideSink& out) const;
    PropertyState state(Time time, std::string_view object, std::string_view property,
        std::string_view component) const;
};
// id "animation", order 100, no commit or key operator (F1b adds them).
EvaluationProvider animation_provider(std::shared_ptr<AnimationIndex> index);
```

**The index.**
- **Tracks** are kept in sibling order with `mute`.
- **Clips** per track carry the start, the duration, the offset and the sibling index, sorted by start.
- **Channels** per clip carry the target ID, the property, the component and the keys sorted by (time, sibling
  index).
- **Exclusions.** A clip or key whose times fall outside `time_limit` is left out (Review Focus 3), and so is a
  clip whose end would pass it. A channel with a malformed address or a missing target is left out.

**Dirty clips.** The listener maps each `ObjectChange` to its clip through the parents (key → channel → clip;
a channel or clip maps to itself), marks that clip dirty, and stores the revision it saw. A touched track or
sequence, or `replaced`, marks everything dirty. `evaluate` first compares the document's revision with the
stored one and rebuilds fully when they differ (Decision 9), then rebuilds the dirty clips.

**Evaluation at t.** For each unmuted track in order, the active clip is the last sibling with `start <= t <
start + duration`. For each of its channels:
- the value is `evaluate_keys(keys, t - start + offset)`;
- it is written into a working copy of the target property, which starts from the stored value or from an
  earlier track's result for the same pair, with `set_component`;
- a property that is absent, or whose type does not fit the component, is skipped.

The working copies go to the sink at the end. `state` reports `Keyed` when a channel of the pair has a key at
exactly the content time, `Animated` when one exists in an active clip, and `Stored` otherwise.

- [ ] **Step 1: Write the failing tests.** A test helper `build()` makes cube-1 with a `transform`, and a sequence
  with one track, one clip (start 0, duration 1000, offset 0) and a `translation.x` channel with keys at 0 → 0 and
  100 → 10.

```cpp
{"a_channel_drives_one_component", [] {
    auto document = build();
    auto index = std::make_shared<AnimationIndex>(document, "sequence-1");
    EvaluatedView view(document);
    view.add_provider(animation_provider(index));
    view.set_time(Time{50});
    const auto& t = std::get<Transform>(*view.get("cube-1", "transform"));
    check(t.translation.x == 5 && t.scale == Vec3{1, 1, 1}, "the other components were not kept");
    check(view.state("cube-1", "transform", "translation.x") == PropertyState::Animated &&
        view.state("cube-1", "transform", "translation.y") == PropertyState::Stored, "state");
    view.set_time(Time{100});
    check(view.state("cube-1", "transform", "translation.x") == PropertyState::Keyed, "keyed state");
}},
{"clips_tracks_and_mute", [] {
    auto document = build();
    // A later track whose clip [40, 60) holds translation.x at 7 wins inside it.
    document.apply(Change().create_child("sequence-1", "track-2", "track", {{"mute", false}})
        .create_child("track-2", "clip-2", "clip", {{"start", Time{40}}, {"duration", Time{20}}, {"offset", Time{0}}})
        .create_child("clip-2", "channel-2", "channel", {{"target", Ref{"cube-1"}},
            {"property", std::string("transform")}, {"component", std::string("translation.x")}})
        .create_child("channel-2", "key-3", "key", {{"time", Time{0}}, {"value", 7.0}}));
    AnimationIndex index(document, "sequence-1");
    Recorder out;
    index.evaluate(Time{50}, out);
    check(out.x("cube-1") == 7, "the later track did not win");
    index.evaluate(Time{70}, out);
    check(out.x("cube-1") == 7, "outside clip-2 the first track gives 7 at t = 70");
    document.apply(Change().set("track-2", "mute", true));
    index.evaluate(Time{50}, out);
    check(out.x("cube-1") == 5, "a muted track still drove the value");
    document.apply(Change().set("clip-1", "offset", Time{50}));
    index.evaluate(Time{0}, out);
    check(out.x("cube-1") == 5, "the offset did not shift content time");
    out = Recorder();
    index.evaluate(Time{1000}, out);
    check(!out.has("cube-1"), "a time past the clip's end still drove the value");
}},
{"times_beyond_the_limit_are_ignored", [] {
    auto document = build();
    document.apply(Change().create_child("channel-1", "key-far", "key",
        {{"time", Time{std::numeric_limits<std::int64_t>::max()}}, {"value", 99.0}}));
    AnimationIndex index(document, "sequence-1");
    Recorder out;                                       // an OverrideSink that records values
    index.evaluate(Time{100}, out);
    check(out.x("cube-1") == 10, "a key beyond the limit took part");
    index.evaluate(Time{-500}, out);
    check(out.x("cube-1") == 0, "a negative content time");
}},
{"incremental_index_matches_a_rebuild", [] {
    std::mt19937 random(1);
    auto document = build();
    AnimationIndex live(document, "sequence-1");
    for (int i = 0; i < 300; ++i) {
        apply_random_edit(document, random);            // add, move, retime or delete keys, clips and channels
        AnimationIndex fresh(document, "sequence-1");
        for (const std::int64_t t : {-10, 0, 37, 100, 999})
            check(sample(live, t) == sample(fresh, t), "the incremental index diverged");
    }
}},
{"evaluation_cost_follows_channels", [] {
    const auto cost = [](int channels) {
        auto document = many_channels(channels, 8);       // one cube per channel, 8 keys each
        AnimationIndex index(document, "sequence-1");
        Recorder out;
        return fastest([] {}, [&] { for (int t = 0; t < 100; ++t) index.evaluate(Time{t * 7}, out); });
    };
    check(cost(5000) / cost(2500) < 3, "evaluation is not linear in the channels");
}},
{"a_listener_order_cannot_leave_it_stale", [] {
    Document document = build();
    double seen = -1;
    std::unique_ptr<EvaluatedView> view;
    // Subscribed before the index exists, so it runs first in every notification.
    document.subscribe([&](const DocumentChange&) { seen = std::get<Transform>(*view->get("cube-1",
        "transform")).translation.x; });
    auto index = std::make_shared<AnimationIndex>(document, "sequence-1");
    view = std::make_unique<EvaluatedView>(document);
    view->add_provider(animation_provider(index));
    view->set_time(Time{100});
    document.apply(Change().set("key-2", "value", 20.0));
    check(seen == 20, "the view read a stale index inside the notification");
}},
```

Test helpers in `animation_test.cpp`:
- `build()` makes the document described above.
- `many_channels(n, keys)` builds one clip with n channels.
- `Recorder` is an `OverrideSink` with `x(id)` (the last recorded `translation.x`) and `has(id)`; a test assigns
  `Recorder()` to start empty.
- `sample(index, t)` returns the recorded values.
- `fastest()` is copied from Task 2.
- `apply_random_edit` chooses among ten fixed edit kinds with `random() % 10`: add, retime, revalue or delete a
  key; add or delete a channel; add, move or delete a clip; mute a track.

At t = 70, track-2's clip is inactive, so the value is clip-1's at content time 70, which is 7: linear from 0 at 0
to 10 at 100.

- [ ] **Step 2: Confirm the failure.** `AnimationIndex` is not declared.

- [ ] **Step 3: Implement** as produced.

- [ ] **Step 4: Verify.** Run `VERIFY` and `VERIFY_DAWN`.

- [ ] **Step 5: Commit.** `git commit -m "animation: an incremental index and the animation provider"`

---

### Task 12: Change builders

**Files:** Modify `core/animation/include/rmlui_visual/animation.hpp`, `core/animation/src/animation.cpp` and
`tests/animation_test.cpp`.

**Interfaces:**
- Produces:

```cpp
// A change for an operator to return, or the full-sentence reason it would refuse.
struct AnimationEdit {
    Change change;
    std::string refusal;
};
struct KeyRequest {
    std::string object, property;
    std::vector<std::string> components;   // empty: every component of the property's value
    DocumentValue value;                    // the whole value to key, as the view shows it
    Time time;                              // sequence time
    std::string sequence;                   // empty: the first root sequence, or a new one
    Interpolation interpolation = Interpolation::Linear;
};
// Keys the components at the time. Creates what is missing, in one change: a sequence of 24 fps and 240 frames
// from 0, an animation track, a clip covering the sequence (or the first clip, extended to cover the time),
// and a channel per component. A key at the same content time gets the new value.
AnimationEdit key_property(const Document& document, const KeyRequest& request);
```

**Refusals,** in this order:
1. "The object does not exist."
2. "The property cannot be animated." (absent, or a type without components)
3. "The component does not fit the property."
4. "A value must be a finite number."
5. "A time must lie within about 74 days of zero."
6. "The sequence does not exist."

IDs follow Decision 13.

- [ ] **Step 1: Write the failing tests:**

```cpp
{"key_property_builds_once_and_replaces_at_equal_times", [] {
    Document document;
    document.apply(Change().create("cube-1", "cube", {{"transform", Transform{}}}));
    KeyRequest request{"cube-1", "transform", {"translation.x"}, Transform{}, Time{0}};
    auto edit = key_property(document, request);
    check(edit.refusal.empty(), "refused");
    document.apply(edit.change);
    const auto sequences = document.roots().size();
    Transform moved;
    moved.translation.x = 4;
    request.value = moved;
    request.time = *frame_time(48, {24, 1});
    document.apply(key_property(document, request).change);
    request.value = Transform{};                        // the same time again replaces the value
    document.apply(key_property(document, request).change);
    check(document.roots().size() == sequences, "a second sequence was made");
    AnimationIndex index(document, document.roots().back());
    Recorder out;                                       // Task 11's test sink
    index.evaluate(*frame_time(48, {24, 1}), out);
    check(out.x("cube-1") == 0, "a key at an equal time was added instead of replaced");
}},
{"key_property_refuses_with_reasons", [] {
    Document document;
    document.apply(Change().create("cube-1", "cube", {{"name", std::string("A")}, {"transform", Transform{}}}));
    check(key_property(document, {"gone", "transform", {}, Transform{}, Time{0}}).refusal ==
        "The object does not exist.", "missing object");
    check(key_property(document, {"cube-1", "name", {}, std::string("A"), Time{0}}).refusal ==
        "The property cannot be animated.", "text");
    check(key_property(document, {"cube-1", "transform", {"w"}, Transform{}, Time{0}}).refusal ==
        "The component does not fit the property.", "component");
    Transform bad;
    bad.translation.x = std::nan("");
    check(key_property(document, {"cube-1", "transform", {}, bad, Time{0}}).refusal ==
        "A value must be a finite number.", "NaN");
    check(key_property(document, {"cube-1", "transform", {}, Transform{}, Time{time_limit + 1}}).refusal ==
        "A time must lie within about 74 days of zero.", "time");
}},
```

- [ ] **Step 2: Confirm the failure.** `key_property` is not declared.

- [ ] **Step 3: Implement.** It is a pure function of the document. Every change it returns passes
  `Document::apply`, which the tests prove by applying it.

- [ ] **Step 4: Verify.** Run `VERIFY` and `VERIFY_DAWN`.

- [ ] **Step 5: Commit.** `git commit -m "animation: a change builder that keys a property"`

---

### Task 13: `remove_with_referrers` and the scene's Delete

**Step 0:** merge lanes A and B (M1) into `creative-f1`, then run `VERIFY`, `VERIFY_DAWN` and the studio check five
times. Commit any reconciliation separately as `build: reconcile the selection and document lanes`.

**Files:** Modify `core/operators/include/rmlui_visual/document.hpp`, `core/operators/src/document.cpp`,
`modules/scene/src/scene.cpp`, `modules/scene/include/rmlui_visual/scene.hpp` (the operator table comment),
`tests/document_test.cpp` and `tests/scene_test.cpp`.

**Interfaces:**
- Consumes: the scene's `object.delete` execute, `for (const auto& object : deletions(...)) change.remove(object);`,
  and `Document::referrers()`.
- Produces:

```cpp
// Removes the objects and every object that refers to one of them, transitively, in one change. A referrer that
// is a descendant of a removed object is left to the cascade. Unknown IDs are skipped.
Change remove_with_referrers(const Document& document, const std::vector<std::string>& ids);
```

The order is: referrers first, in discovery order, then the IDs in the given order. Validation checks the end
state, so the order only matters for readable inverses. The scene's Delete builds its change with this helper, and
its poll is unchanged.

- [ ] **Step 1: Write the failing tests:**

```cpp
// document_test.cpp
{"remove_with_referrers_takes_chains", [] {
    Document document;
    document.apply(Change().create("a", "x").create("b", "x", {{"to", Ref{"a"}}})
        .create("c", "x", {{"to", Ref{"b"}}}).create("g", "x").create_child("g", "d", "x", {{"to", Ref{"a"}}}));
    document.apply(remove_with_referrers(document, {"a"}));
    check(document.objects() == std::vector<std::string>{"g"}, "a chain or a child referrer was left");
}},
// scene_test.cpp
void deleting_an_animated_cube_undoes_whole() {
    Fixture f;
    f.add(1);
    f.document.apply(Change().create("seq", "sequence").create_child("seq", "chan", "channel",
        {{"target", Ref{"cube-1"}}}));                // setup outside undo, as Fixture::add clears undo
    f.selection.select("cube-1");
    check(bool(f.operators.run(delete_object_operator)), "Delete refused an animated cube");
    check(!f.document.contains("chan"), "the channel outlived its cube");
    check(f.undo.undo() && f.document.referrers("cube-1").size() == 1, "undo");
    check(f.undo.redo() && f.undo.undo() && f.document.contains("chan"), "redo then undo");
}
```

- [ ] **Step 2: Confirm the failure.** A compile error on `remove_with_referrers`. With a stub, Delete throws
  "Dangling reference: chan.target".

- [ ] **Step 3: Implement** as produced.

- [ ] **Step 4: Verify.** Run `VERIFY` and `VERIFY_DAWN`.

- [ ] **Step 5: Commit.** `git commit -m "operators, scene: Delete takes the objects that refer to the deleted"`

---

### Task 14: `ModuleContext::evaluated`, `WorldMatrices` and the scene

**Files:**
- Modify: `core/module/include/rmlui_visual/module.hpp` (trailing `EvaluatedView* evaluated = nullptr;`),
  `modules/scene/include/rmlui_visual/scene.hpp`, `modules/scene/src/world_matrix.cpp`,
  `modules/scene/src/scene.cpp` (`in_document_order` over `preorder()`), `tests/scene_test.cpp` (7 call sites
  of the matrix functions), `tests/scale_test.cpp`.

**Interfaces:**
- Consumes: `Matrix4 object_world_matrix(const Document& document, std::string_view object);` and
  `Matrix4 parent_world_matrix(const Document& document, std::string_view object);`.
- Produces:

```cpp
// ModuleContext
// Values as shown at the host's time. Null: each module reads through a pass-through view of its own.
EvaluatedView* evaluated = nullptr;

// scene.hpp
Matrix4 object_world_matrix(const EvaluatedView& view, std::string_view object);
Matrix4 parent_world_matrix(const EvaluatedView& view, std::string_view object);
// World matrices cached until the view's revision changes, each computed once from its parent's.
class WorldMatrices {
    const EvaluatedView& view_;
    mutable std::uint64_t revision_ = 0;
    mutable std::unordered_map<std::string, Matrix4> cache_;
public:
    explicit WorldMatrices(const EvaluatedView& view);
    const Matrix4& world(std::string_view object) const;     // the identity for an unknown ID
    Matrix4 parent_world(std::string_view object) const;
};
```

- Transforms are read with `view.get(object, object_transform_property)`.
- The `Document` overloads stay until Task 16 (Decision 10), and they delegate to a temporary pass-through view.
- A module that reads values and finds `context.evaluated` null reads through a fallback view of its own, which
  `module.hpp` gives one helper for:

```cpp
// The context's view, or else fallback, created over context.document on first use. A module keeps fallback as a
// member and resets it on detach.
const EvaluatedView& evaluated_view(const ModuleContext& context, std::unique_ptr<EvaluatedView>& fallback);
```

  The scene, inspector and viewport each hold a `std::unique_ptr<EvaluatedView> fallback_view_`. Because a
  fallback view has no providers, existing tests that lend no view keep their behavior.

- [ ] **Step 1: Write the failing tests.**
  - `scene_test` `world_matrices_read_the_view`: a provider overrides cube-1's transform with a translation of
    (3, 0, 0). Expect `object_world_matrix(view, "cube-2")[12] == 3` for cube-2, a child of cube-1, and
    `WorldMatrices(view).world("cube-2")` equal to it. After `view.set_time` with a provider that reads the time,
    the cache gives the new value.
  - `scale_test` `world_matrices_are_linear`: a chain of 64-deep subtrees totalling n objects; time `world()` of
    every object at n and 2n; ratio < 3.

- [ ] **Step 2: Confirm the failure.** Compile errors on the new overloads.

- [ ] **Step 3: Implement** as produced.

- [ ] **Step 4: Verify.** Run `VERIFY` and `VERIFY_DAWN`.

- [ ] **Step 5: Commit.** `git commit -m "module, scene: an evaluated view in the context and cached world matrices"`

---

### Task 15: The inspector reads through the view

**Files:** Modify `modules/inspector/include/rmlui_visual/inspector.hpp`,
`modules/inspector/src/inspector_model.cpp`, `modules/inspector/src/properties_pane.cpp`/`.hpp` and
`tests/inspector_test.cpp` (36 call sites of `property_fields`/`commit_property`; the fixture gains `EvaluatedView
view{document};`).

**Interfaces:**
- Consumes (today):

```cpp
std::vector<PropertyField> property_fields(const Document& document, const Selection& selection,
    const Translate* translate = nullptr);
OperatorResult commit_property(OperatorRegistry& operators, const Document& document, const Selection& selection,
    std::string_view control, std::string_view draft, const Translate* translate = nullptr);
```

- Produces:

```cpp
std::vector<PropertyField> property_fields(const EvaluatedView& view, const Selection& selection,
    const Translate* translate = nullptr);
// As before, plus: when a selected object's property is driven, the commit runs the driver's commit operator for
// that property with {"object", <the property's parameter>: the whole new value, "time": view.time()}; when the
// driver has none, nothing changes and the reason is "The property is animated. Edit its keys instead."
OperatorResult commit_property(OperatorRegistry& operators, const EvaluatedView& view, const Selection& selection,
    std::string_view control, std::string_view draft, const Translate* translate = nullptr);
```

- The pane builds from `evaluated_view(context_, fallback_view_)`, the inspector's fallback.
- `place()` refreshes values when the view's revision differs from the one it showed. A rebuild still happens
  only for a new selection or form shape.
- A refresh during `place()` changes no document, so it requests no frame. The inspector's `tick()` returns true
  when the view's revision moved since the last placement, so a time change that happens after the side bars were
  placed still reaches the pane next frame.

- [ ] **Step 1: Write the failing tests** (`tests/inspector_test.cpp`):

```cpp
void driven_edits_refuse_at_any_time() {
    Fixture f;
    f.add(1);
    double x = 3;
    EvaluationProvider provider;
    provider.id = "drive";
    provider.evaluate = [&x](const Document&, Time, OverrideSink& sink) {
        Transform t;
        t.translation.x = x;
        sink.set("cube-1", object_transform_property, t);
    };
    f.view.add_provider(provider);
    f.selection.select("cube-1");
    check(property_fields(f.view, f.selection)[1].components[0].draft == "3", "the field does not show the evaluated value");
    for (const std::int64_t t : {0, 10, -10}) {
        f.view.set_time(Time{t});
        x = double(t);
        const auto result = commit_property(f.operators, f.view, f.selection, "inspector-location-x", "8");
        check(!result && result.reason == "The property is animated. Edit its keys instead.", "a driven edit ran");
    }
    check(!f.undo.can_undo(), "a refused edit left a step");
}

void an_undriven_commit_ignores_the_time() {
    Fixture f;
    f.add(1);
    f.selection.select("cube-1");
    const auto shown = property_fields(f.view, f.selection);
    f.view.set_time(Time{1000});                          // the time moves between showing and committing
    check(bool(commit_property(f.operators, f.view, f.selection, "inspector-location-x", "2")), "refused");
    check(f.transform("cube-1").translation.x == 2 && f.transform("cube-1").scale == Vec3{1, 1, 1}, "value");
}
```

- [ ] **Step 2: Confirm the failure.** Compile errors on the new signatures.

- [ ] **Step 3: Implement** as produced. All 36 test call sites move to `f.view`.

- [ ] **Step 4: Verify.** Run `VERIFY`, `VERIFY_DAWN`, and the studio check five times.

- [ ] **Step 5: Commit.** `git commit -m "inspector: fields and commits read through the evaluated view"`

---

### Task 16: The viewport, the renderer and the studio read through the view

**Files:**
- Modify:
  - `modules/viewport/include/rmlui_visual/test_scene_renderer.hpp` and `src/test_scene_renderer.cpp`;
  - `modules/viewport/include/rmlui_visual/viewport.hpp` and `src/viewport_module.cpp`;
  - `modules/scene/include/rmlui_visual/scene.hpp` and `src/world_matrix.cpp` (remove the `Document` overloads);
  - `apps/studio/src/studio.hpp` and `studio.cpp` (an `EvaluatedView evaluated{document};` declared after `undo`,
    lent as `context.evaluated`; `StudioShown::evaluated`, a revision, compared in `same()`);
  - `apps/studio/src/studio_check.cpp`;
  - `tests/viewport_test.cpp` (3 renderer constructions).

**Interfaces:**
- Consumes: `TestSceneRenderer(GpuDevice& gpu, const Document& document, const Selection& selection, const
  std::array<double, 4>& clear_color = test_scene_clear_color);`, `ViewportModule::tick` (compares
  `document.revision()` with `seen_revision_` and the selection), and `drag_object`'s start loop.
- Produces:
  - `TestSceneRenderer(GpuDevice& gpu, const EvaluatedView& view, const Selection& selection, const
    std::array<double, 4>& clear_color = test_scene_clear_color);`. Drawing and picking read transforms and
    colors through the view and its `WorldMatrices`.
  - `ViewportModule::tick` compares `view.revision()` and the selection revision.
  - The drag's start loop leaves out an object whose transform has a driver whose `commit_operator(transform)`
    is empty. If it left any out, it pushes one refusal, "The property is animated. Edit its keys instead.",
    per drag.
  - The studio check's "Throw in the Check" family is untouched. A new step, "Driven drag", is added (below).

- [ ] **Step 1: Write the failing check steps:**
  - `viewport_test` `the_renderer_draws_evaluated_transforms`: a provider moves cube-1 to x = 3. The tint's
    centroid, read with `GpuDevice::read_pixels()`, lies where x = 3 projects, not where x = 0 does.
  - The studio check step "Driven drag" adds a provider that drives cube-1 to its stored transform, keeping its
    position but making it driven. A Ctrl+drag over cube-1 and cube-2 then:
    - moves cube-2 and not cube-1;
    - records one undo step;
    - shows the alert "The property is animated. Edit its keys instead." once;
    - is followed by `idles()` and the idle-frame guard.

    The step removes the provider at the end.
  - Studio check step "Time redraws": `studio.evaluated.set_time(Time{1})` between frames makes `frame_needed()`
    true, and after one frame `idles()` holds.

- [ ] **Step 2: Confirm the failure.** Compile errors on the renderer constructor. Then, with only the constructor
  changed, "Time redraws" fails ("a time change did not ask for a frame").

- [ ] **Step 3: Implement** as produced. Remove the `Document` overloads of `object_world_matrix` and
  `parent_world_matrix` and confirm nothing calls them.

- [ ] **Step 4: Verify.** Run `VERIFY`, `VERIFY_DAWN`, and the studio check five times.

- [ ] **Step 5: Commit.** `git commit -m "viewport, studio: render, pick and drag through the evaluated view"`

---

### Task 17: Studio check: animation through the core (the interim consumer)

**Step 0:** merge lane D (M2) into `creative-f1`, then run `VERIFY`, `VERIFY_DAWN` and the studio check five
times.

**Files:** Modify `apps/studio/CMakeLists.txt` (link `rmlui_visual::animation`) and
`apps/studio/src/studio_check.cpp` (a new step, "Animation", run before "Files").

This task is Decision 12's interim consumer. It adds no studio feature. F1b replaces the check-only operator and the
provider registration with the timeline module, and keeps the assertions.

**Interfaces:**
- Consumes: `key_property`, `AnimationIndex`, `animation_provider` (Tasks 11 and 12); `Studio::evaluated` and
  `Studio::types` (Tasks 16 and 3).
- Produces: the check step "Animation", in this order:
  1. Register `check.key` with a declared schema (`object` String required, `x` Real required, `frame` Integer
     required). Its `execute` returns `key_property(document, {object, "transform", {"translation.x"},
     <cube's transform with translation.x = x>, *frame_time(frame, {24, 1})}).change`, and its poll refuses with
     the builder's `refusal`.
  2. Register the types `sequence` (shown) and `track`, `clip`, `channel` and `key` (hidden) in `studio.types`.
     Add `animation_provider(index)` to `studio.evaluated`, with the index on the first sequence once one exists.
  3. Run `check.key` for cube-1 at frame 0 with x = 0 and at frame 48 with x = 4: two undo steps. The Outliner
     lists cube-1 and `sequence-N` only.
  4. Set the time to frames 0, 24 and 48 in turn. Each frame reads the tint's centroid and expects x = 0, 2 and 4
     projected, within 1 px. After each, `idles()` holds and the idle frame is pixel-stable.
  5. With the time at frame 24, a Properties commit of Location X shows the alert "The property is animated. Edit
     its keys instead.".
  6. Save to a temporary file, then Open it: the file holds `"version": 2`, `"ref"` and `"time"`, and the pixels
     at frame 24 match again.
  7. Delete cube-1: its channel goes in the same step. Undo restores the channel and the animation (pixels at
     frame 48).
  8. Undo to the empty document, then redo the two keys.
  9. Remove the provider, the check operator and the types. `OperatorRegistry::list()` equals the list from
     before the step.

- [ ] **Step 1: Write the step,** then run the studio check.
  - Run: `./build-dawn/Release/rmlui_visual_studio.exe $F --check`
  - Expected before the link change: a build error. After it, the step passes.
  - Prove the step can fail: remove the provider before item 4, which fails with "Animation: the cube is not at
    x = 2 at frame 24"; then restore it.

- [ ] **Step 2: Verify.** Run `VERIFY`, `VERIFY_DAWN`, and the studio check five times.

- [ ] **Step 3: Commit.** `git commit -m "studio: check animation through the core, the evaluated view and format 2"`

---

### Task 18: Documentation and coverage

**Files:** Modify `README.md`, `CLAUDE.md` and `docs/feature-coverage.md`.

- **README.**
  - "Documents and operators": `Ref`, `Time`, `time_limit`, reference integrity, `referrers()`,
    `remove_with_referrers()` and `preorder()`.
  - "Project files": version 2, the `ref` and `time` tags, the JSON example regenerated from `write_project` with
    `"version": 2`, and "Dangling reference: <object>.<property>" in the message list.
  - A new subsection, "Evaluated values": `EvaluatedView`, providers, the revision, errors, and the refusal of
    driven edits.
  - A new subsection, "Animation core".
  - Under modules: `Selection`'s methods and revision, `ObjectTypes`, `ModuleContext::types` and `evaluated`,
    and the Outliner filter.
  - "Migrating from earlier releases" stays as it is: no installed component changed in F1a.
- **CLAUDE.md.**
  - Add `core/animation` to the target list and layering.
  - The test lists: `evaluated_view` (top level) and `animation` and `scale` (MODULES). That gives 20 tests in
    `build` and 29 in `build-dawn`.
  - The studio check's new steps.
- **`docs/feature-coverage.md`.** The F1 rows that F1a delivers, and the counts.

- [ ] **Step 1:** Write the sections, then compile-check every new code block by pasting it into a temporary test
  file and building it, as F0's documentation task did. Restore the files afterwards.
- [ ] **Step 2:** Run `VERIFY` and `VERIFY_DAWN`.
- [ ] **Step 3:** `git commit -m "docs: document the F1a scale pass, shared values, evaluated view and animation core"`

---

## Self-review

**Design coverage (lanes A–D of the F1 design):**

| Design requirement | Task |
|---|---|
| `Selection` class: index, revision, bulk forms; every call site | 1 |
| Set-based `in_document_order` and `topmost`; memoized polls | 2 (14 moves them onto `preorder()`) |
| `ObjectTypes`, `ModuleContext::types`, Outliner filter, typed Select All | 3 |
| `preorder()` cache; batched sibling removal | 4 |
| `Ref`, `Time`, `time_limit`; `ParameterType` and `has_type`; the variant-size assert | 5 |
| Reference integrity, the reverse index, `referrers()` | 6 |
| `remove_with_referrers`; the scene's Delete uses it | 13 |
| Project format 2, migration, fixtures | 7 |
| `EvaluatedView`, providers, `driver`, `keying`, `state`, laziness, revision | 8 |
| `ModuleContext::evaluated`; scene, inspector, viewport and renderer read through it; `WorldMatrices` | 14, 15, 16 |
| Edits of driven values: the commit operator path, and the refusal without one | 15, 16 (the commit operators themselves come in F1b) |
| `core/animation`: rates, addresses, interpolation, bezier, extrapolation, clips, tracks, mute | 9, 10, 11 |
| Incremental index; cost | 11 |
| Change builders (`key_property`) | 12 (the other builders arrive with their F1b operators) |
| Scale test | 2, 14 |
| Studio: a consumer for the view and the core | 16, 17 |

**Changes from the design for lanes A–D, recorded here and to be noted in the design's "as built" note:**
1. Cost tests compare sizes only. The design's absolute budgets (20 ms, 0.1 ms) are dropped (Decision 15).
2. `PropertyKind::Time`, the field key state, `TimeAxis` and the scrubber colors move to F1b, beside their first
   consumers (Decision 14). F1a changes no installed component.
3. `AnimationIndex` holds its document and indexes per clip. It checks the document revision when it evaluates,
   because the design's "updates per change" alone can be stale under another listener's read (Decision 9).
4. `EvaluatedView` takes no document listener (Decision 8), and it catches provider exceptions, which the design
   did not cover.
5. Until F1b supplies commit operators, an edit of a driven property is refused (Decision 11).
6. `frame_time` returns `std::optional<Time>`, because an inexact rate or a frame beyond the limit has no time.
7. The design's `remove_with_referrers(const Document&, std::string_view id)` takes a vector here, because
   Delete removes a selection in one change.
8. The design's `AnimationIndex::update(document, change)` became a subscription, and `evaluate` lost its document
   parameter.

**Type and name consistency, checked across tasks:**
- `Selection::objects()/primary()/revision()/replace()/add_all()` (Tasks 1–3, 14–17).
- `ObjectTypes`, `ObjectTypeInfo` and `ModuleContext::types` (3, 17).
- `Ref`, `Time`, `time_limit`, `within_time_limit` and `flicks_per_second` (5–12).
- `Referrer` and `referrers()` (6, 7, 13).
- `EvaluatedView`, `EvaluationProvider`, `OverrideSink` and `PropertyState` (8, 11, 14–17).
- `evaluated_view(const ModuleContext&, std::unique_ptr<EvaluatedView>&)` and `fallback_view_` (14–16).
- `WorldMatrices` (14, 16).
- `FrameRate`, `exact`, `frame_time`, `components`, `component_value` and `set_component` (9, 11, 12, 17).
- `Key`, `Interpolation` and `evaluate_keys` (10, 11).
- `AnimationIndex` and `animation_provider` (11, 17).
- `AnimationEdit`, `KeyRequest` and `key_property` (12, 17).
- The refusal "The property is animated. Edit its keys instead." (15, 16, 17).

**Review Focus coverage:**

| Focus | Tests |
|---|---|
| 1 | Task 6 `undo_and_redo_keep_references_whole`; Task 13 `deleting_an_animated_cube_undoes_whole` |
| 2 | Task 7 `version1_saves_as_version2_unchanged` |
| 3 | Task 7 `extreme_times_round_trip`; Task 11 `times_beyond_the_limit_are_ignored` |
| 4 | Task 10 `single_and_duplicate_keys` |
| 5 | Task 15 `driven_edits_refuse_at_any_time` and `an_undriven_commit_ignores_the_time`; Task 16 "Driven drag" |

A selection of 1,000 objects pruned by a replace is covered by Task 1's revision rules and Task 2's
`delete_of_a_tenth_is_linear`. The studio clears its selection on a replace (F0).

**Fixes made in this review:**
- `scale_test`'s delete case restores the deleted tenth by undo between runs, instead of rebuilding the fixture.
- Task 7 also changes the studio check's newer-file step, which would otherwise open version 2 as a valid file.
- Task 14 keeps the `Document` matrix overloads so lane C builds between Tasks 14 and 16.
