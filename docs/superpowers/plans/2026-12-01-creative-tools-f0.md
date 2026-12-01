# Creative tools F0: foundation — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Give the document hierarchy, colors, files and a saved marker, give selection, operators, modules and
the viewport what the later creative-tool phases need, and prove each piece with a feature in the studio.

**Architecture:** `core/operators` grows a hierarchical `Document` whose `apply` costs what it touches, a
`Color` value, `replace()`, operator schemas and `OperatorResult`. A new headless `core/project` target reads and
writes versioned JSON. `module` lends actions, context keys and translation, gains `Module::tick` and a palette
parameter prompt. The workbench controller presents editor-area views, and the studio uses all of it with
multi-selection, a splittable viewport tab, file commands and on-demand redraw.

**Tech Stack:** C++17 (C++20 inside `gpu_dawn` and `viewport` sources), CMake ≥ 3.22, RmlUi (pinned), GLFW,
nlohmann_json (private, already fetched for `extensions`), Dawn from the staged native SDK, MSVC 2022 x64 Release,
CTest.

**Spec:** `docs/superpowers/specs/2026-12-01-creative-tools-design.md`, section "F0. Foundation", plus
"Where things live" and "Cross-cutting rules". The platform rules come from
`docs/superpowers/specs/2026-11-29-platform-architecture-design.md`.

## Decisions

The design leaves these to F0, or the code forces them. Reviewers hold tasks to them.

1. **Project file layout.** One JSON object per file. The extension is `.rvis-project`.

   ```json
   {
     "format": "rmlui-visual-project",
     "version": 1,
     "objects": [
       {
         "id": "cube-1",
         "type": "cube",
         "properties": {
           "color": {"color": [0.78, 0.78, 0.78, 1]},
           "name": {"string": "Cube 1"},
           "transform": {"transform": {"translation": [0, 0, 0], "rotation_degrees": [0, 0, 0],
             "scale": [1, 1, 1]}}
         },
         "children": []
       }
     ]
   }
   ```

   - Objects nest in `children`, and array order is sibling order. Properties are sorted by name, so the same
     document always writes the same bytes.
   - Every value is an object with one key, its tag: `bool`, `int` (a JSON integer), `double`, `string`, `vec3`
     (`[x, y, z]`), `transform` and `color` (`[r, g, b, a]`). Tags keep `int` and `double` apart, which JSON
     numbers do not.
   - Reading is strict. An unknown key, an unknown tag, a wrong JSON type or a duplicate ID fails the whole
     load, and the caller's document is untouched. Strictness keeps a load-and-save round trip lossless.
   - A non-finite number fails the save, because JSON cannot hold it.
2. **Migration rules.**
   - `version` is an integer. A file with a higher version is refused with "The project needs a newer
     version: N". A file with no version or a version below 1 is refused as unsupported.
   - Each later format change bumps the version and adds one step `migrate_N` that rewrites version-N JSON as
     N+1 JSON before reading. Steps run in sequence.
   - Each such change also adds a fixture of the previous version under `tests/project_fixtures/`, which
     must load forever.
   - F0 is version 1, so its migration table is empty. The design's "migrates older ones" has no older
     version to migrate yet, and adding one would be a placeholder.
3. **Multi-object editing in Properties.**
   - The pane shows the fields of the primary object.
   - A value that differs across the selection shows an empty draft with the placeholder "Mixed".
   - Committing a field or vector component sets that value on every selected object, keeps each object's
     other components, and makes one undo step.
   - The name field is disabled with the placeholder "Multiple objects" when more than one object is
     selected, because giving several objects one name is rarely meant.
4. **Hierarchy semantics.**
   - Transforms are local to the parent. The renderer and picking compose them.
   - Reparenting keeps the local transform, so the object moves with its new parent.
   - `Document::objects()` returns every ID in pre-order, roots first in their order. A flat document gives
     today's creation order.
5. **Saved marker.**
   - Each undo step carries a serial, and `UndoStack::state()` is the serial at the cursor.
   - `mark_saved(state)` records the state a save wrote, so a save that finishes after more edits does not mark
     them as saved.
   - A commit that merges into a step gives that step a new serial.
6. **Copies.** Copying a `Document` copies its objects and revision but not its listeners. The studio's save
   job receives such a copy, taken on the UI thread. A load job builds a fresh, unshared `Document`, and the
   completion passes it to `replace()`.
7. **Selection.**
   - `Selection` holds an ordered list of unique IDs and a primary, which is the last one chosen.
   - Pruning drops missing IDs. A removed primary passes to the last remaining ID.
8. **Multi-object operators without list values.** The design has no list value, so an operator runs on one
   object given by parameters. From a palette, menu or shortcut (no parameters), `SceneModule`'s operators use
   the whole selection:
   - `object.delete` removes every selected object whose ancestor is not also selected, in one change.
   - `object.set_parent` parents the other selected objects to the primary.
   - The `object.set_transform` merge key drops the object ID (`"object.set_transform:" + gesture`), so a
     Ctrl+drag that moves every selected object is one undo step.
9. **Operator groups.** `OperatorRegistry` gains `begin_group` and `end_group`, which forward to its
   `UndoStack`. Modules hold the registry, not the stack, and multi-object edits need a group.
10. **`module` becomes a static library.** The parameter prompt needs a source file. It was header-only
    (`core/module/CMakeLists.txt`, `INTERFACE`).
11. **ModuleContext fields.**
    - F0 adds `actions`, `keys` and `translate`, each with a consumer:
      - `SceneModule` registers Select All and Clear Selection through `actions`.
      - `SceneModule` publishes `scene.selectionCount` through `keys`.
      - The prompt and the inspector's new strings use `translate`.
    - `jobs` and `settings` have no module consumer in F0, because the save and load jobs belong to the host.
      They wait for F1 under principle 7. See "Disagreements with the design".
12. **`Translate`.** No namespace-level `Translate` exists, and the nested aliases differ:
    `Settings::Translate` takes `const std::string&`, while `ViewHeader::Translate` and
    `PreferencesEditor::Translate` take `std::string_view`. `module.hpp` declares
    `using Translate = std::function<std::string(std::string_view)>;`, matching the majority.
13. **Editor-area views.**
    - They stay out of `ViewLayout` (no container, no activity bar entry). Their tabs live in an
      `EditorGroups<std::string>` inside `WorkbenchController`, and F0 does not persist that tab state, because
      pages change the layout format in F1.
    - A view with one tab splits through a new `ViewPaneDescriptor::duplicate` callback, because `EditorGroups`
      holds each ID once (`editor_groups.hpp:18`) and splits only a group with more than one tab.
14. **Viewport gestures.**
    - Click selects. Ctrl+click toggles, and Shift+click adds.
    - `B` arms box selection for the next drag; Shift adds to the selection, and Escape disarms.
    - Drag, Shift+drag and Ctrl+drag keep their meanings.
    - Move and hover events are not added in F0, because nothing consumes them before F3.
15. **Idle.** The studio waits for events when no module asks for a frame, no job has a ready completion,
    and RmlUi's `Context::GetNextUpdateDelay()` (`RmlUi/Core/Context.h:294`) is infinite. A finite delay
    becomes the wait's timeout, so caret blink and transitions keep running.
16. **File names come from a Quick Pick prompt.**
    - The library has no file dialog, and checks never show windows.
    - Open and Save As ask for a path in the Quick Pick, and a relative path resolves against the working
      directory.
    - The check calls `Studio::open(path)` and `Studio::save_as(path)` directly. A native dialog is a
      follow-up.
17. **Unsaved marker.** `TitleBarContent` has no title text (`workbench.hpp:61-71`). The studio puts
    `"● " + name` or `name` into the command center's `quick_open` and `compact_search` labels, where VS Code
    shows the workspace name, and sets the same text as the window title.
18. **Unsaved changes on New and Open.** A Quick Pick menu offers "Save", "Don't Save" and "Cancel".
19. **File jobs run one at a time.** While a save or load job runs, New, Open, Save and Save As are disabled
    with "A file operation is in progress."

## Global Constraints

- **Language level:** C++17 everywhere except `gpu_dawn` and `viewport` sources (C++20). Public headers stay
  C++17, and Dawn appears in them only as `<webgpu/webgpu.h>` C handles.
- **Layering:**
  - Every target obeys the allowed-dependency list in `cmake/CheckBoundaries.cmake`. Task 5 adds
    `project=model+operators+project` to the list and `project` to `headless_targets`.
  - `workbench` never includes `operators`, `module` or `project` headers.
  - Only `gpu_dawn` and `viewport` include `webgpu/` or `dawn/`.
- **Headless build:** `RMLUI_VISUAL_BUILD_WORKBENCH=OFF` still fetches nothing but vendored utf8proc. `project`
  builds only with `RMLUI_VISUAL_BUILD_MODULES=ON`.
- **Installed components** (`model`, `jobs`, `extensions`, `workbench`) change by addition only: new functions,
  new trailing struct fields, new enum values. `operators`, `module`, `project` and the modules are not
  installed, and each task lists the in-tree call sites its breaking changes touch.
- **Platform rules:**
  - Every document change goes through an operator. The single exception is `Document::replace`.
  - View state (selection, cameras, editor tabs) never enters the document and is never undoable.
  - Workers never touch the live `Document`, RmlUi or the GPU, and completions run in `drain()`.
  - A GPU module contributes nothing when `ModuleContext::gpu` is null.
  - Modules are linked statically.
- **Design tokens:** embedded RCSS has no literal colors, `rgb(`, `rgba(`, `dp` lengths or `.light`
  selectors. New rules go into a sheet that `cmake/CheckDesignTokens.cmake` lists. Module and studio sheets use
  no `box-shadow`, gradients or filters, so Dawn logs nothing.
- **Code style:** `CLAUDE.md` "Code style":
  - snake_case, `struct` for data, a trailing `_` on private members;
  - `place_*`, `take_*`, `set_*` and `register_*` verbs;
  - `std::invalid_argument` for contract violations at registration or construction, and
    `std::runtime_error` for I/O;
  - messages are fragments without a final period, while user-visible reasons are full sentences.
- **Built-in labels:** new built-in labels in modules go through `ModuleContext::translate` with a local
  `text("...")` lambda, as in `preferences_editor.cpp`.
- **Checks:**
  - Every check runs in a hidden window and never shows a window or a native dialog.
  - The studio check's `Options::log` collector fails on any RmlUi warning.
- **Public repository:**
  - no personal absolute paths;
  - no downstream host names;
  - no AI co-author trailers;
  - commit messages read `<area>: <summary>`.

Shell variables (Git Bash, repository root):

```bash
CM="/c/Program Files/Microsoft Visual Studio/2022/Community/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe"
CT="/c/Program Files/Microsoft Visual Studio/2022/Community/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/ctest.exe"
F=examples/notes/resources/IBMPlexSans-Regular.ttf
```

`VERIFY` runs after every task:

```bash
"$CM" --build build --config Release -- -m -v:minimal && \
"$CM" --build build-notes --config Release -- -m -v:minimal && \
"$CM" --build build-dawn --config Release -- -m -v:minimal && \
./build/Release/rmlui_visual_example.exe $F --check && \
./build-notes/Release/workbench_notes.exe $F --extensions examples/notes/extensions --check && \
./build-dawn/Release/rmlui_visual_example.exe $F --check && \
./build-dawn/Release/rmlui_visual_studio.exe $F --check && \
"$CT" --test-dir build -C Release --output-on-failure && \
"$CT" --test-dir build-dawn -C Release --output-on-failure
```

Expected: every check prints its pass line and exits 0. Both CTest runs report 100% passed with no test
skipped. A skip in `build-dawn/` counts as a failure on this machine.

## Review Focus

1. **Undo across a parent and child removal.**
   - Removing a parent removes its subtree in one change. One undo restores every object, property, parent and
     sibling position.
   - Deleting a selection that holds both a parent and its child must not fail on the already-removed child.
   - Tests: Task 1 `remove_cascades_and_undoes_in_one_step` and `remove_of_a_removed_descendant_is_refused`;
     Task 12 `delete_skips_selected_descendants`.
2. **A file written by a newer version, or a damaged one.** The load is refused with a reason. The open
   document, its undo history and its saved marker stay as they were.
   - Tests: Task 5 `newer_version_is_refused` and `damaged_files_change_nothing`; Task 19 check step "Open a
     newer file".
3. **A load or save completing while the user keeps working.**
   - A save that finishes after further edits leaves the document marked modified.
   - An Open requested while a save runs is refused, so a stale save can never mark the opened document.
   - A load that lands during a Ctrl+drag ends the drag, so the new document's object with the same ID does not
     move.
   - A load that lands while an undo group is open discards the group.
   - Tests: Task 2 `save_then_edit_stays_modified` and `merge_into_saved_step_is_modified`; Task 4
     `replace_discards_an_open_group`; Task 14 `replace_ends_the_object_drag`; Task 19 check step "Stale save".
4. **A multi-selection that contains a removed object**, after a delete, an undo of an add, or an Open.
   - The selection prunes it, and a removed primary passes to the last remaining ID.
   - Properties, the viewport tint and the palette's `ActionContext::item` follow.
   - Tests: Task 10 `prune_passes_the_primary_on`; Task 15 `commit_skips_a_removed_member`.
5. **A prompt cancelled midway, or whose target vanishes.**
   - Escape on the second of two questions runs nothing and records no undo step.
   - An object removed while the prompt is open makes the run refuse with a reason instead of throwing.
   - Tests: Task 16 `cancel_on_the_second_question_runs_nothing` and `removed_target_is_refused`.

## Task graph and lanes

```
Lane A (document)      T1 ─► T2 ─► T3 ─► T4 ─► T5
Lane B (operators)     T6                               (after T3: ParameterType::Color)
Lane C (workbench)     T7      T8      T9               (independent of each other)
Lane D (modules, app)  T10 ─► T11 ─► T12 ─► T13 ─► T14 ─► T15 ─► T16 ─► T17 ─► T18 ─► T19 ─► T20
```

| Task | Title | Lane | Depends on |
|---|---|---|---|
| 1 | Document hierarchy and cascade removal | A | — |
| 2 | Apply cost, change detail, revision and saved marker | A | 1 |
| 3 | `Color` value | A | 2 |
| 4 | `Document::replace` | A | 3 |
| 5 | `project` target: versioned JSON | A | 4 |
| 6 | Operator schemas, listing, `OperatorResult` and groups | B | 3 |
| 7 | Vector and color property fields | C | — |
| 8 | Controller-presented editor-area views | C | — |
| 9 | Job wake callback and RmlUi update delay | C | — |
| 10 | Multi-selection | D | — |
| 11 | Module services and `Module::tick` | D | 10 |
| 12 | Parenting in `scene` and the Outliner tree | D | 1, 6, 11 |
| 13 | Object color in `scene` and the renderer | D | 3, 12 |
| 14 | Viewport click and box selection, render on change | D | 2, 4, 13 |
| 15 | Properties multi-edit with vector and color fields | D | 6, 7, 14 |
| 16 | Palette parameter prompting | D | 6, 15 |
| 17 | The viewport as a splittable editor tab | D | 8, 16 |
| 18 | On-demand redraw in the studio | D | 9, 17 |
| 19 | Studio New, Open, Save and Save As | D | 5, 18 |
| 20 | Documentation and coverage | D | all |

**Running lanes in parallel.**
- Lanes A, B and C each run in their own worktree.
- Lane D's first two tasks start at once. Task 12 waits for T1, T6 and T11 to merge, and Task 13 waits for T3.
- After each merge, the merger runs `VERIFY` on the result.

**Files touched by more than one lane.**
- `core/operators/include/rmlui_visual/operators.hpp`:
  - T2 and T4 edit the `UndoStack` class, and T6 the `OperatorRegistry` section. T16 edits it after both.
  - Hunks are disjoint, but the merger checks them.
- `tests/CMakeLists.txt` and `CMakeLists.txt`: additive blocks in T1, T5, T7, T8 and T9.
- `cmake/CheckBoundaries.cmake`: T5 only.
- `modules/inspector/src/inspector_model.cpp`: T6 (`run` call sites) and T15. T15 runs after T6.
- `tests/scene_test.cpp`: T6 (one call site), then T10, T12 and T13 in lane D order.
- `README.md`, `CLAUDE.md` and `docs/feature-coverage.md`: Task 20 only.

---

### Task 1: Document hierarchy and cascade removal

**Files:**
- Modify: `core/operators/include/rmlui_visual/document.hpp`, `core/operators/src/document.cpp`,
  `tests/CMakeLists.txt`
- Create: `tests/document_test.cpp`

**Interfaces:**
- Consumes (today): `Change& create(std::string id, std::string type, Properties properties = {},
  std::size_t position = static_cast<std::size_t>(-1));`, `Change& remove(std::string id);`,
  `Change apply(const Change& change);`, `std::vector<std::string> objects() const;`.
- Produces:

```cpp
class Change {
public:
    enum class Kind { Create, Remove, Set, Unset, Move };
    struct Edit {
        Kind kind = Kind::Set;
        std::string id, type, property;
        std::string parent;   // Create and Move: empty for a root
        Properties properties;
        DocumentValue value;
        std::size_t position = static_cast<std::size_t>(-1);  // among the parent's children; npos appends
    };
    Change& create_child(std::string parent, std::string id, std::string type, Properties properties = {},
        std::size_t position = static_cast<std::size_t>(-1));
    // Moves an object under another parent, or to the roots with an empty parent.
    Change& move(std::string id, std::string parent, std::size_t position = static_cast<std::size_t>(-1));
    // remove(id) now removes the object and every descendant.
};

class Document {
public:
    std::string_view parent(std::string_view id) const;                     // throws for an unknown ID
    const std::vector<std::string>& children(std::string_view id) const;    // throws for an unknown ID
    const std::vector<std::string>& roots() const;
    bool is_ancestor(std::string_view ancestor, std::string_view id) const; // false for unknown IDs
    std::vector<std::string> objects() const;                               // pre-order, roots in order
};
```

Validation throws `std::invalid_argument`, and the document stays untouched:
- `"Object ID cannot be empty"`;
- `"Duplicate object ID: " + id`;
- `"Unknown object ID: " + id`;
- `"Unknown parent ID: " + id`;
- `"Cannot move an object under itself: " + id`.

`remove` of an object that an earlier edit in the same change already removed is `"Unknown object ID: "`.

The inverse of a cascaded remove recreates the subtree in pre-order with each original position. The inverse of
a move moves the object back to its old parent and position.

- [ ] **Step 1: Write the failing tests**

`tests/document_test.cpp`:

```cpp
#include <rmlui_visual/document.hpp>

#include "check.hpp"

#include <stdexcept>
#include <string>

using namespace rmlui_visual;

namespace {

Document tree() {
    // a { b { c }, d }, e
    Document document;
    Change change;
    change.create("a", "group").create_child("a", "b", "group").create_child("b", "c", "cube")
        .create_child("a", "d", "cube").create("e", "cube");
    document.apply(change);
    return document;
}

bool throws(Document& document, const Change& change) {
    try { document.apply(change); } catch (const std::invalid_argument&) { return true; }
    return false;
}

}

int main() {
    return run_cases("document_test.cpp", {
        {"children_keep_order_and_objects_is_preorder", [] {
            auto document = tree();
            check(document.objects() == std::vector<std::string>{"a", "b", "c", "d", "e"}, "pre-order");
            check(document.children("a") == std::vector<std::string>{"b", "d"}, "children of a");
            check(document.parent("c") == "b" && document.parent("a").empty(), "parents");
            check(document.is_ancestor("a", "c") && !document.is_ancestor("c", "a"), "ancestry");
        }},
        {"remove_cascades_and_undoes_in_one_step", [] {
            auto document = tree();
            Change color;
            color.set("c", "name", std::string("C"));
            document.apply(color);
            Change remove;
            remove.remove("a");
            const auto inverse = document.apply(remove);
            check(document.objects() == std::vector<std::string>{"e"}, "subtree left behind");
            document.apply(inverse);
            check(document.objects() == std::vector<std::string>{"a", "b", "c", "d", "e"}, "order not restored");
            check(std::get<std::string>(*document.get("c", "name")) == "C", "property not restored");
        }},
        {"remove_of_a_removed_descendant_is_refused", [] {
            auto document = tree();
            Change change;
            change.remove("a").remove("c");
            check(throws(document, change) && document.contains("c"), "a failed change touched the document");
        }},
        {"move_reparents_and_undoes", [] {
            auto document = tree();
            Change move;
            move.move("e", "b", 0);
            const auto inverse = document.apply(move);
            check(document.children("b") == std::vector<std::string>{"e", "c"}, "move position");
            document.apply(inverse);
            check(document.roots() == std::vector<std::string>{"a", "e"}, "move not undone");
        }},
        {"invalid_edits_leave_the_document_untouched", [] {
            auto document = tree();
            Change cycle, orphan, empty;
            cycle.set("e", "name", std::string("E")).move("a", "c");
            orphan.create_child("missing", "x", "cube");
            empty.create("", "cube");
            check(throws(document, cycle) && !document.get("e", "name"), "cycle applied partly");
            check(throws(document, orphan) && !document.contains("x"), "orphan created");
            check(throws(document, empty), "empty ID accepted");
        }},
    });
}
```

Register it in `tests/CMakeLists.txt` beside `operators_test`:

```cmake
add_executable(document_test document_test.cpp)
target_link_libraries(document_test PRIVATE rmlui_visual::operators)
add_test(NAME document COMMAND document_test)
```

- [ ] **Step 2: Build and confirm the failure**

Run: `"$CM" --build build --config Release --target document_test -- -v:minimal`
Expected: compile errors, because `create_child`, `move`, `children`, `roots` and `is_ancestor` are not
members.

- [ ] **Step 3: Implement**

- `Document::Object` gains `std::string parent; std::vector<std::string> children;`, and `order_` becomes
  `roots_`.
- `apply` runs in two passes.
  1. **Validation**, over an overlay `std::map<std::string, Overlay, std::less<>>` that records, for each
     touched ID, whether it exists and its parent. Cascaded removals mark the descendants. Cycle checks walk
     parents through the overlay.
  2. **Mutation**, which cannot throw. It builds one inverse segment per edit, then prepends the segments in
     reverse edit order. A cascaded remove's segment holds the subtree's creates in pre-order.
- The old copy of the touched objects and of the order list goes away in Task 2. This task keeps whatever
  copying is simplest that passes the tests.
- `objects()` walks `roots_` depth-first.

- [ ] **Step 4: Verify**

Run: `VERIFY`
Expected: `document` passes 5 cases. `operators`, `scene`, `inspector` and the studio check are unchanged, since
a flat document behaves as before.

- [ ] **Step 5: Commit**

```bash
git add core/operators tests/document_test.cpp tests/CMakeLists.txt
git commit -m "operators: object hierarchy with cascading removal"
```

---

### Task 2: Apply cost, change detail, revision and saved marker

**Files:**
- Modify: `core/operators/include/rmlui_visual/document.hpp`, `core/operators/src/document.cpp`,
  `core/operators/include/rmlui_visual/operators.hpp` (the `UndoStack` class only),
  `core/operators/src/undo.cpp`, `tests/document_test.cpp`, `tests/operators_test.cpp`

**Interfaces:**
- Consumes: `std::size_t subscribe(std::function<void(const DocumentChange&)> listener) const;` (signature
  unchanged), `void commit(std::string label, const Change& change, std::string_view merge_key = {});`.
- Produces:

```cpp
// One touched object: the properties set or unset on it, in first-touch order, and what happened to it.
struct ObjectChange {
    std::string id;
    std::vector<std::string> properties;
    bool created = false, removed = false, moved = false;
};

struct DocumentChange {
    std::vector<std::string> objects, properties;   // unchanged meaning
    std::vector<ObjectChange> changes;              // each touched object once, in first-touch order
    std::uint64_t revision = 0;                     // the document's revision after the change
    bool replaced = false;                          // set by Document::replace (Task 4)
};

class Document {
public:
    Document() = default;
    // Copies the objects and the revision. Listeners stay with the original.
    Document(const Document& other);
    Document& operator=(const Document& other);
    std::uint64_t revision() const;   // increases on every apply that touched something
    std::size_t size() const;
};

class UndoStack {
public:
    std::uint64_t state() const;            // identifies the document state at the cursor
    void mark_saved(std::uint64_t state);   // the state a save wrote
    bool modified() const;                  // state() differs from the saved state
};
```

**Cost bound.** `apply` costs O(e · log n) plus the length of each sibling list an edit inserts into or erases
from, plus the size of each cascaded subtree. Here e is the number of edits and n the document size. It never
copies the whole document or its root list. The report deduplicates IDs and names through an
`unordered_map` index, not a linear search.

**State serials:**
- A fresh stack, and `clear()`, start a new base serial, which also becomes the saved state.
- `commit` gives a new step a new serial, and a merge renews the merged step's serial.
- `begin_group` takes a serial for the open group, so `state()` reports it while the group is open.
- Trimming steps at the limit moves the base to the newest trimmed step's serial.

- [ ] **Step 1: Write the failing tests**

Add to `tests/document_test.cpp`:

```cpp
{"observers_receive_each_object_with_its_properties", [] {
    auto document = tree();
    std::vector<ObjectChange> seen;
    std::uint64_t revision = 0;
    const auto token = document.subscribe([&](const DocumentChange& change) {
        seen = change.changes;
        revision = change.revision;
    });
    Change change;
    change.set("c", "name", std::string("C")).set("c", "size", 2.0).move("d", "").remove("e");
    document.apply(change);
    document.unsubscribe(token);
    check(seen.size() == 3 && seen[0].id == "c" && seen[0].properties.size() == 2, "c detail");
    check(seen[1].id == "d" && seen[1].moved && seen[2].id == "e" && seen[2].removed, "d and e detail");
    check(revision == document.revision() && revision > 0, "revision");
}},
{"copies_do_not_carry_listeners", [] {
    auto document = tree();
    int calls = 0;
    document.subscribe([&](const DocumentChange&) { ++calls; });
    Document copy = document;
    Change change;
    change.create("f", "cube");
    copy.apply(change);
    check(calls == 0 && copy.size() == 6 && document.size() == 5, "copy shared listeners or data");
}},
{"many_small_applies_stay_fast", [] {
    // 20 000 roots, then 4 000 single-property sets. Today each apply copies the root list, about
    // 80 million string copies. The bound allows a slow machine 10x headroom over the indexed apply.
    Document document;
    Change create;
    for (int i = 0; i < 20000; ++i) create.create("o" + std::to_string(i), "cube");
    document.apply(create);
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < 4000; ++i) {
        Change set;
        set.set("o" + std::to_string(i), "x", double(i));
        document.apply(set);
    }
    check(std::chrono::steady_clock::now() - start < std::chrono::milliseconds(500), "apply scales with n");
}},
```

Add to `tests/operators_test.cpp`, using its existing helpers `add_cube` and `move_to`:

```cpp
void save_then_edit_stays_modified() {
    Document document;
    UndoStack undo(document);
    undo.commit("Add", add_change());
    const auto saved = undo.state();
    undo.commit("Move", move_to(2));          // an edit while the save job runs
    undo.mark_saved(saved);
    check(undo.modified(), "a later edit was marked saved");
    undo.undo();
    check(!undo.modified(), "undo back to the saved state still modified");
}

void merge_into_saved_step_is_modified() {
    Document document;
    UndoStack undo(document);
    undo.commit("Move", move_to_new_cube(1), "drag:1");
    undo.mark_saved(undo.state());
    undo.commit("Move", move_to(2), "drag:1");
    check(undo.modified(), "a merge into the saved step looked saved");
}
```

`add_change()` and `move_to_new_cube(x)` are new helpers in that file that return a `Change` creating "cube".

- [ ] **Step 2: Build and confirm the failure**

Run: `"$CM" --build build --config Release --target document_test operators_test -- -v:minimal`
Expected: `ObjectChange`, `revision`, `size`, `state`, `mark_saved` and `modified` are unknown.

- [ ] **Step 3: Implement**

- `apply` edits the stored objects in place in the mutation pass. Task 1's validation pass makes that safe. It
  records `ObjectChange` entries through an index map.
- The revision increments when the report is non-empty, and listeners receive it.
- `Document` gets a user-written copy constructor and assignment that copy `objects_`, `roots_` and
  `revision_`, and start with no listeners and `next_token_ = 1`.
- `UndoStack` gets `std::uint64_t next_serial_ = 1, base_ = 0, saved_ = 0;` and `Step::serial`. The serial
  rules are listed above.

- [ ] **Step 4: Verify**

Run: `VERIFY`
Expected: `document` passes 8 cases and `operators` gains 2. `scene` and `inspector` still pass, because both
subscribers ignore the new fields (`scene.cpp:128`, `inspector_module.cpp:20`).

- [ ] **Step 5: Commit**

```bash
git add core/operators tests/document_test.cpp tests/operators_test.cpp
git commit -m "operators: proportional apply, per-object change detail, revision and saved marker"
```

---

### Task 3: `Color` value

**Files:**
- Modify: `core/operators/include/rmlui_visual/document.hpp`, `core/operators/src/document.cpp`,
  `tests/document_test.cpp`

**Interfaces:**
- Consumes: `using DocumentValue = std::variant<bool, std::int64_t, double, std::string, Vec3, Transform>;`
- Produces:

```cpp
// Straight-alpha RGBA, each channel from 0 to 1.
struct Color {
    double r = 0, g = 0, b = 0, a = 1;
    bool operator==(const Color& other) const;
    bool operator!=(const Color& other) const;
};
using DocumentValue = std::variant<bool, std::int64_t, double, std::string, Vec3, Transform, Color>;

// "#RRGGBB" or "#RRGGBBAA", either case. Returns nothing for any other text.
std::optional<Color> parse_color(std::string_view text);
// "#RRGGBBAA" in upper case, each channel rounded to the nearest of 256 steps.
std::string format_color(const Color& color);
```

No in-tree code `std::visit`s a `DocumentValue`, because every user calls `std::get_if` or `std::get`
(`scene.cpp:16-110`, `inspector_model.cpp:74-109`). So the new alternative breaks nothing. The internal `Color`
in `core/model/src/color_theme.cpp:86` sits in an anonymous namespace and does not collide.

- [ ] **Step 1: Write the failing test**

```cpp
{"colors_round_trip_as_values_and_text", [] {
    Document document;
    Change change;
    change.create("c", "cube", {{"color", Color{1, 0.5, 0, 1}}});
    document.apply(change);
    check(std::get<Color>(*document.get("c", "color")) == Color{1, 0.5, 0, 1}, "stored color");
    check(format_color(Color{1, 0, 0, 1}) == "#FF0000FF", "format");
    check(parse_color("#ff000080") && parse_color("#FF0000")->a == 1, "parse");
    check(!parse_color("red") && !parse_color("#FF00") && !parse_color("#GG0000"), "bad text parsed");
}},
```

- [ ] **Step 2: Build and confirm the failure**

Run: `"$CM" --build build --config Release --target document_test -- -v:minimal`
Expected: `Color` is not a member of `rmlui_visual`.

- [ ] **Step 3: Implement** the struct, the alternative and the two functions in `document.cpp`.

- [ ] **Step 4: Verify** — Run `VERIFY`. Expected: `document` passes 9 cases.

- [ ] **Step 5: Commit**

```bash
git add core/operators tests/document_test.cpp
git commit -m "operators: Color document value"
```

---

### Task 4: `Document::replace`

**Files:**
- Modify: `core/operators/include/rmlui_visual/document.hpp`, `core/operators/src/document.cpp`,
  `core/operators/include/rmlui_visual/operators.hpp` (`UndoStack`), `core/operators/src/undo.cpp`,
  `tests/document_test.cpp`, `tests/operators_test.cpp`

**Interfaces:**
- Consumes: `explicit UndoStack(Document& document, std::size_t limit = 256);`.
- Produces:

```cpp
class Document {
public:
    // The one change that bypasses operators, for New and Open. Takes the other document's objects, keeps this
    // document's listeners, increases the revision and notifies with DocumentChange::replaced set.
    void replace(Document&& other);
};

class UndoStack {
public:
    explicit UndoStack(Document& document, std::size_t limit = 256);   // now subscribes to the document
    ~UndoStack();                                                       // unsubscribes
    UndoStack(const UndoStack&) = delete;
    UndoStack& operator=(const UndoStack&) = delete;
};
```

On a replaced notification, the stack:
- discards every step;
- discards an open group and resets the group depth;
- starts a new base serial and makes it the saved state.

The studio declares `document` before `undo` (`studio.hpp:47-48`), so the stack unsubscribes first.

- [ ] **Step 1: Write the failing tests**

`tests/document_test.cpp`:

```cpp
{"replace_notifies_and_keeps_listeners", [] {
    auto document = tree();
    bool replaced = false;
    document.subscribe([&](const DocumentChange& change) { replaced = change.replaced; });
    const auto before = document.revision();
    Document next;
    Change change;
    change.create("z", "cube");
    next.apply(change);
    document.replace(std::move(next));
    check(replaced && document.objects() == std::vector<std::string>{"z"} && document.revision() > before,
        "replace");
}},
```

`tests/operators_test.cpp`:

```cpp
void replace_clears_undo_and_marks_saved() {
    Document document;
    UndoStack undo(document);
    undo.commit("Add", add_change());
    document.replace(Document());
    check(!undo.can_undo() && !undo.modified(), "undo survived a replace");
}

void replace_discards_an_open_group() {
    Document document;
    UndoStack undo(document);
    undo.begin_group("Turn");
    undo.commit("Add", add_change());
    document.replace(Document());
    undo.commit("Add", add_change());
    check(undo.can_undo() && undo.undo() && !undo.can_undo(), "the group stayed open after replace");
}
```

- [ ] **Step 2: Build and confirm the failure** — `replace` is not a member of `Document`.

- [ ] **Step 3: Implement.** Swap `objects_` and `roots_`, increment the revision and notify. `UndoStack`
  stores its subscription token.

- [ ] **Step 4: Verify** — Run `VERIFY`. Expected: `document` 10 cases, and `operators` gains 2.

- [ ] **Step 5: Commit**

```bash
git add core/operators tests/document_test.cpp tests/operators_test.cpp
git commit -m "operators: Document::replace clears undo and marks the document saved"
```

---

### Task 5: `project` target: versioned JSON

**Files:**
- Create:
  - `core/project/CMakeLists.txt`;
  - `core/project/include/rmlui_visual/project.hpp`;
  - `core/project/src/project.cpp`;
  - `tests/project_test.cpp`;
  - `tests/project_fixtures/version1.rvis-project`;
  - `tests/project_fixtures/version2.rvis-project`;
  - `tests/project_fixtures/damaged.rvis-project`.
- Modify:
  - `CMakeLists.txt` (`add_subdirectory(core/project)` inside `if(RMLUI_VISUAL_BUILD_MODULES)`, after the
    json fetch at line 78);
  - `cmake/CheckBoundaries.cmake` (`"project=model+operators+project"`, and `project` in `headless_targets`);
  - `tests/CMakeLists.txt`;
  - `.gitignore` (`/build-headless/`).

**Interfaces:**
- Consumes: `Document`, `Change::create`, `Change::create_child`, `Document::roots`/`children`/`get`,
  `Color` (Tasks 1–3).
- Produces:

```cpp
inline constexpr int project_version = 1;
inline constexpr auto project_extension = ".rvis-project";

// The document as project JSON (Decision 1). Throws std::runtime_error for a non-finite number:
// "Cannot save a non-finite number: <object>.<property>".
std::string write_project(const Document& document);
// A new document from project JSON. Throws std::runtime_error, and builds nothing, for a damaged, foreign,
// older-unsupported or newer file.
Document read_project(std::string_view text);
// Writes "<path>.tmp" and renames it over the path, so a failed save leaves the old file. Throws
// std::runtime_error on an I/O failure.
void save_project(const Document& document, const std::filesystem::path& path);
Document load_project(const std::filesystem::path& path);
```

The messages are fragments:
- `"Not a project file"`;
- `"The project needs a newer version: " + n`;
- `"Unsupported project version: " + n`;
- `"Unknown project key: " + key`;
- `"Unknown value tag: " + tag`;
- `"Invalid value for property: " + id + "." + name`;
- `"Cannot read the project file: " + path`;
- `"Cannot write the project file: " + path`.

A duplicate ID fails with `Document::apply`'s `std::invalid_argument`, rethrown as
`std::runtime_error("Duplicate object ID: " + id)`.

**CMake:** `rmlui_visual_project` is a static library with the alias `rmlui_visual::project`. It links
`PUBLIC rmlui_visual::operators` and `PRIVATE nlohmann_json::nlohmann_json`, and turns on
`POSITION_INDEPENDENT_CODE`. It is not installed. nlohmann_json's notice already ships with `extensions`
(`CMakeLists.txt:200`), so the notices need no change.

- [ ] **Step 1: Write the failing tests** in `tests/project_test.cpp`, which takes the fixture directory as
  `argv[1]`:

```cpp
{"round_trip_keeps_hierarchy_values_and_bytes", [] {
    Document document;
    Change change;
    change.create("a", "group", {{"flag", true}, {"count", std::int64_t(1) << 53}, {"x", 0.1}})
        .create_child("a", "b", "cube", {{"name", std::string("Bé")}, {"t", Transform{}},
            {"c", Color{0.2, 0.4, 0.6, 1}}, {"v", Vec3{1, 2, 3}}});
    document.apply(change);
    const auto text = write_project(document);
    const auto loaded = read_project(text);
    check(loaded.objects() == document.objects() && loaded.parent("b") == "a", "structure");
    check(std::get<std::int64_t>(*loaded.get("a", "count")) == std::int64_t(1) << 53, "int64 exact");
    check(std::get<double>(*loaded.get("a", "x")) == 0.1, "double exact");
    check(write_project(loaded) == text, "second write differs");
}},
{"newer_version_is_refused", [&] {
    // version2.rvis-project: {"format":"rmlui-visual-project","version":2,"objects":[]}
    check(fails_with(fixtures / "version2.rvis-project", "newer version: 2"), "newer file accepted");
}},
{"damaged_files_change_nothing", [&] {
    // damaged.rvis-project: valid JSON with an unknown value tag {"vec4": [0,0,0,0]} on the second object.
    check(fails_with(fixtures / "damaged.rvis-project", "Unknown value tag: vec4"), "damaged file accepted");
    check(throws_runtime([] { read_project("{"); }), "truncated JSON accepted");
    check(throws_runtime([] { read_project(R"({"format":"other","version":1,"objects":[]})"); }), "foreign");
}},
{"version1_fixture_loads", [&] {
    check(load_project(fixtures / "version1.rvis-project").size() == 2, "the version 1 fixture must load forever");
}},
{"non_finite_numbers_refuse_to_save", [] {
    Document document;
    Change change;
    change.create("a", "cube", {{"x", std::numeric_limits<double>::infinity()}});
    document.apply(change);
    check(throws_runtime([&] { write_project(document); }), "infinity saved");
}},
{"failed_save_leaves_the_old_file", [&] {
    // Save a document to a temp path, then save to "<temp>/missing/dir/file": it throws and creates nothing,
    // and the first file still loads.
}},
```

`fails_with(path, fragment)` loads the file and checks that the `std::runtime_error` message contains the
fragment. Register the test in `tests/CMakeLists.txt` inside `if(RMLUI_VISUAL_BUILD_MODULES)` as
`add_test(NAME project COMMAND project_test "${CMAKE_CURRENT_SOURCE_DIR}/project_fixtures")`.

- [ ] **Step 2: Build and confirm the failure**

Run: `"$CM" -S . -B build-dawn && "$CM" --build build-dawn --config Release --target project_test -- -v:minimal`
Expected: `rmlui_visual/project.hpp` is not found.

- [ ] **Step 3: Implement**
  - Writing walks `roots()` and `children()`.
  - Reading validates the whole JSON tree into a `Change` (parents before children), then applies it to a
    fresh `Document`.
  - The migration table is `std::vector<void (*)(nlohmann::json&)>`, indexed by version − 1, and empty in F0.

- [ ] **Step 4: Prove the headless build still fetches nothing**

Run:
`"$CM" -S . -B build-headless -DRMLUI_VISUAL_BUILD_WORKBENCH=OFF 2>&1 | grep -i -E "json|Populating" ; test $? -eq 1`
Expected: no line mentions json or populating a dependency.

- [ ] **Step 5: Verify** — Run `VERIFY`. Expected: `project` passes 6 cases, and `boundaries` passes with the new
  map entry.

- [ ] **Step 6: Commit**

```bash
git add core/project tests/project_test.cpp tests/project_fixtures tests/CMakeLists.txt CMakeLists.txt \
  cmake/CheckBoundaries.cmake .gitignore
git commit -m "project: versioned JSON project files"
```

---

### Task 6: Operator schemas, listing, `OperatorResult` and groups

**Files:**
- Modify:
  - `core/operators/include/rmlui_visual/operators.hpp` (the `OperatorRegistry` section);
  - `core/operators/src/operators.cpp`;
  - `tests/operators_test.cpp`.
- Call sites that break, because `return run(...)` needs an explicit `bool`:
  - `modules/inspector/src/inspector_model.cpp:104` and `:116` become `return bool(operators.run(...));`;
  - `tests/scene_test.cpp:37` becomes `return bool(operators.run(set_transform_operator, params));`.
- Unchanged, because they convert contextually or ignore the result:
  - `inspector_module.cpp:35` and `viewport_module.cpp:76`;
  - `tests/module_test.cpp:48`, `tests/inspector_test.cpp:41-111`, `tests/scene_test.cpp:45-141`;
  - `tests/operators_test.cpp:226-327`.

**Interfaces:**
- Consumes: `void add(ActionDefinition definition, Execute execute, Poll poll = {}, MergeKey merge_key = {});`,
  `bool run(std::string_view id, const OperatorParams& params = {}, const ActionContext& context = {});`.
- Produces:

```cpp
enum class ParameterType { Bool, Integer, Real, String, Vec3, Transform, Color };

struct OperatorParameter {
    std::string name, description;          // the description is one sentence
    ParameterType type = ParameterType::String;
    bool required = false;
    std::optional<DocumentValue> initial;    // used when a run omits the parameter
    std::vector<std::string> choices;        // String only: the allowed values; empty allows any text
};

struct OperatorDefinition {
    ActionDefinition action;
    std::string description;                 // one sentence
    std::vector<OperatorParameter> parameters;
};

struct OperatorDescription {
    std::string id, title, category, description;
    std::vector<OperatorParameter> parameters;
    bool declared = false;                   // false for an operator added without a definition
};

struct OperatorResult {
    bool done = false;
    std::string reason;                      // a full sentence when the run was refused
    std::vector<std::string> created;        // IDs the change created, in edit order
    explicit operator bool() const { return done; }
};

class OperatorRegistry {
public:
    // Throws std::invalid_argument for a duplicate or empty parameter name, a choice list on a non-String
    // parameter, or an initial value whose type differs from the parameter's.
    void add(OperatorDefinition definition, Execute execute, Poll poll = {}, MergeKey merge_key = {});
    void add(ActionDefinition definition, Execute execute, Poll poll = {}, MergeKey merge_key = {}); // undeclared
    std::optional<OperatorDescription> describe(std::string_view id) const;
    std::vector<OperatorDescription> list() const;   // sorted by ID
    // Exceptions from execute still reach the caller and change nothing.
    OperatorResult run(std::string_view id, const OperatorParams& params = {}, const ActionContext& context = {});
    void begin_group(std::string label);             // forwards to the UndoStack
    void end_group();
};
```

`run` refuses with these reasons, in this order:
1. `"There is no operator " + id + "."`
2. For a declared operator, a parameter it does not declare: `"The operator has no parameter named " + name + "."`
3. A wrong type: `"The parameter " + name + " has the wrong type."`
4. A value outside its choices: `"The value of " + name + " is not one of its choices."`
5. A missing required parameter: `"The parameter " + name + " is required."`
6. The poll's `disabled_reason`, or `"The operator is not available."` when that is empty.

Initial values fill the omitted parameters before the poll runs. An undeclared operator validates nothing, as
today.

- [ ] **Step 1: Write the failing tests** (`tests/operators_test.cpp`):

```cpp
void schema_validates_and_fills_initial_values() {
    Fixture f;   // Document, UndoStack, ActionRegistry, OperatorRegistry
    OperatorParameter size{"size", "The edge length.", ParameterType::Real, false, DocumentValue(1.0)};
    OperatorParameter name{"name", "The object name.", ParameterType::String, true};
    double seen = 0;
    f.operators.add(OperatorDefinition{{"test.make", "Make", "Test"}, "Makes an object.", {size, name}},
        [&](const Document&, const OperatorParams& params, const ActionContext&) {
            seen = std::get<double>(params.at("size"));
            Change change;
            change.create(std::get<std::string>(params.at("name")), "cube");
            return change;
        });
    const auto made = f.operators.run("test.make", {{"name", std::string("m")}});
    check(made && seen == 1.0 && made.created == std::vector<std::string>{"m"}, "initial and created");
    check(f.operators.run("test.make").reason == "The parameter name is required.", "missing");
    check(f.operators.run("test.make", {{"name", 3.0}}).reason == "The parameter name has the wrong type.",
        "type");
    check(f.operators.run("test.make", {{"name", std::string("n")}, {"nme", true}}).reason ==
        "The operator has no parameter named nme.", "unknown");
    check(f.operators.run("test.nothing").reason == "There is no operator test.nothing.", "unknown op");
}

void list_describes_declared_and_undeclared_operators() {
    // list() returns test.legacy (declared false) and test.make (declared true, 2 parameters), sorted.
}

void group_makes_one_undo_step() {
    // begin_group("Edit"), two runs of an operator that creates an object, end_group(): one undo removes both.
}

void bad_definitions_throw() {
    // A choice list on a Real parameter, and initial 1.0 on a String parameter, throw std::invalid_argument.
}
```

- [ ] **Step 2: Build and confirm the failure** — `OperatorDefinition` is unknown.

- [ ] **Step 3: Implement.** `Entry` gains `OperatorDescription description`. The action handler and status
  binding keep calling `run(id, {}, context)` and the poll as today (`operators.cpp:38-40`).

- [ ] **Step 4: Verify** — Run `VERIFY`. Expected: `operators` gains 4 cases, and the call-site edits compile.

- [ ] **Step 5: Commit**

```bash
git add core/operators modules/inspector/src/inspector_model.cpp tests/operators_test.cpp tests/scene_test.cpp
git commit -m "operators: parameter schemas, operator listing, run results and groups"
```

---

### Task 7: Vector and color property fields

**Files:**
- Modify:
  - `core/workbench/include/rmlui_visual/property_panel.hpp`;
  - `core/workbench/src/property_panel.cpp`;
  - `apps/studio/src/studio_stylesheet.hpp`;
  - `tests/CMakeLists.txt`.
- Create: `tests/property_panel_test.cpp`

**Interfaces:**
- Consumes: `std::string property_panel_markup(const std::vector<PropertyField>& fields);`,
  `PropertyValidation validate_property(const PropertyField& field, std::string_view draft);`.
- Produces. This is additive, because `workbench` is installed:

```cpp
enum class PropertyKind { Text, Integer, Real, Boolean, Choice, Vector, Color };

struct PropertyComponent {
    std::string suffix, label, draft, placeholder;   // the control ID is "<field id>-<suffix>"
};

struct PropertyField {
    // ...existing fields unchanged...
    std::vector<PropertyComponent> components;   // Vector only: one numeric input per component, in order
};
```

- `PropertyKind::Vector` renders one row: the field label, then one `<input type="text">` per component. Each
  input has the ID `<id>-<suffix>` and the `aria-label` "<field label> <component label>".
- `validate_property(field, draft)` on a Vector field validates one component's draft as a Real against the
  field's range. The value is `double`.
- `PropertyKind::Color` renders a text input with the ID `<id>`, plus a swatch
  `<span class="property-swatch" aria-hidden="true" style="background-color: #RRGGBBAA">` taken from the
  draft. `validate_property` accepts `#RRGGBB` or `#RRGGBBAA`, either case. Its value is the upper-case
  `#RRGGBBAA` string, so `PropertyValue` keeps its four alternatives.
- The studio sheet lays out `.property-vector` and sizes `.property-swatch` with `var(--size-...)` metric tokens
  and a `var(--vscode-...)` border. The swatch fill is data in an inline style, not a stylesheet literal.

- [ ] **Step 1: Write the failing tests** (`tests/property_panel_test.cpp`, linking `rmlui_visual::workbench`,
  registered inside `if(TARGET rmlui_visual::workbench)`):

```cpp
{"vector_markup_has_one_input_per_component", [] {
    PropertyField field;
    field.id = "inspector-location";
    field.label = "Location";
    field.kind = PropertyKind::Vector;
    field.components = {{"x", "X", "1", ""}, {"y", "Y", "", "Mixed"}, {"z", "Z", "3", ""}};
    const auto markup = property_panel_markup({field});
    for (const auto* id : {"inspector-location-x", "inspector-location-y", "inspector-location-z"})
        check(markup.find(std::string("id=\"") + id + "\"") != std::string::npos, "component input missing");
    check(markup.find("placeholder=\"Mixed\"") != std::string::npos, "component placeholder missing");
    check(markup.find("aria-label=\"Location Y\"") != std::string::npos, "component label missing");
}},
{"vector_components_validate_as_reals_in_range", [] {
    // range SettingRange{0.001, 1000}: "2" gives 2.0, "0" and "abc" fail.
}},
{"color_validates_and_normalizes", [] {
    PropertyField field;
    field.kind = PropertyKind::Color;
    check(std::get<std::string>(*validate_property(field, "#ff8000").value) == "#FF8000FF", "normalize");
    check(!validate_property(field, "orange") && !validate_property(field, "#ff80"), "bad colors accepted");
}},
{"color_markup_escapes_the_draft", [] {
    // A draft of "\"><x>" is escaped in both the value and the swatch style, which then falls back to
    // transparent.
}},
```

- [ ] **Step 2: Build and confirm the failure** — `PropertyKind::Vector` and `PropertyComponent` are unknown.

- [ ] **Step 3: Implement** with the existing `escaped()` helper from `rml_document.hpp`.

- [ ] **Step 4: Verify** — Run `VERIFY`. Expected: `property_panel` passes 4 cases in both trees, and
  `design_tokens_literals` still passes.

- [ ] **Step 5: Commit**

```bash
git add core/workbench apps/studio/src/studio_stylesheet.hpp tests/property_panel_test.cpp tests/CMakeLists.txt
git commit -m "workbench: vector and color property fields"
```

---

### Task 8: Controller-presented editor-area views

**Files:**
- Modify: `core/workbench/include/rmlui_visual/widget_manager.hpp`, `core/workbench/src/widget_manager.cpp`,
  `tests/CMakeLists.txt`
- Create: `tests/editor_views_test.cpp`

**Interfaces:**
- Consumes:
  - `void register_view(ViewPaneDescriptor view);` and `bool unregister_view(std::string_view id);`;
  - `EditorGroups<Id>` (`editor_groups.hpp`): `open`, `close`, `split_with_tab`, `layout_groups(Rect, float, …)`;
  - `editor_tab_header(...)` and `editor_tab_menu(...)` (`editor_tabs.hpp`);
  - `place_view_header`, `take_editor_tab_gestures` and `take_view_commands(mount)` (`workbench.hpp`).
- Produces. This is additive:

```cpp
struct ViewPaneDescriptor {
    // ...existing fields unchanged...
    // Editor-area views: registers a copy of this view and returns its ID, or nothing when it cannot. Split Right
    // and Split Down open the copy beside the original.
    std::function<std::optional<std::string>()> duplicate;
    // Editor-area views: runs after the view's tab closed. A copy made by duplicate unregisters itself here.
    std::function<void()> on_close;
};

class WorkbenchController {
public:
    // Lays out the editor-area views in editor groups inside area, in logical coordinates: a tab strip per group,
    // sashes between groups, and each selected view's body through on_layout. Hosts that draw their own editors
    // never call it, and then dispatch() leaves editor tab gestures to them.
    void place_editors(Workbench& workbench, const Rect& area);
    bool open_editor(std::string_view view);                       // opens or selects its tab
    bool close_editor(std::string_view view);
    bool split_editor(std::string_view view, SplitDirection direction);
    const EditorGroups<std::string>& editors() const;
};
```

Rules:
- A view registered with `default_area == ViewArea::Editor`:
  - is not added to `ViewLayout`;
  - opens in the focused group when `open_by_default` is set;
  - is selected and focused when its tab is clicked.
- `unregister_view` closes its tab.
- `split_editor`:
  - in a group with more than one tab, it uses `split_with_tab`;
  - with one tab, it calls `duplicate`, opens the copy in the same group, then splits the copy;
  - without `duplicate`, it returns false.
- Tab strips use the mounts `"workbench.editors." + std::to_string(group)`, which never collide with Notes'
  `"notes.tabs.N"` (`notes.cpp:51-54`).
- `dispatch(workbench)` drains `take_editor_tab_gestures()` and the editor mounts' view commands only on frames
  where `place_editors` ran. Notes drains them itself (`notes.cpp:907`).

- [ ] **Step 1: Write the failing tests** (`tests/editor_views_test.cpp`, headless like `module_test`'s
  controller, linking `rmlui_visual::workbench`):

```cpp
{"editor_views_open_in_groups_not_in_the_layout", [] {
    Fixture f;   // ViewLayout, ActionRegistry, ContextKeyService, WorkbenchController
    ViewPaneDescriptor view;
    view.id = "viewport";
    view.title = "Viewport";
    view.default_area = ViewArea::Editor;
    f.views.register_view(view);
    check(!f.layout.has_view("viewport") && f.views.editors().group(0).tabs.size() == 1, "editor view placement");
}},
{"a_single_tab_splits_through_its_duplicate", [] {
    // duplicate registers "viewport.2" (an Editor view) and returns it. split_editor("viewport", Right) gives two
    // groups holding "viewport" and "viewport.2". close_editor("viewport.2") calls on_close once.
}},
{"split_without_duplicate_fails", [] {
    // A single tab without a duplicate callback: split_editor returns false and the groups are unchanged.
}},
{"unregister_closes_the_tab", [] { /* ... */ }},
```

The rendered parts (tab strips, sashes and on_layout rectangles) are pinned by Task 17's studio check steps.

- [ ] **Step 2: Build and confirm the failure** — `place_editors` and `editors` are not members.

- [ ] **Step 3: Implement.**
  - `WorkbenchController` gains `EditorGroups<std::string> editors_;`, `bool editors_placed_ = false;` and the
    group rectangles from the last placement.
  - `place_editors`:
    1. calls `layout_groups(area, scale, sashes)`;
    2. places one header per group with `editor_tab_header`;
    3. places the sashes;
    4. calls `on_layout(body)` for each group's selected view;
    5. calls `on_visibility_changed(false)` for views that stopped showing.
  - Tab menu choices go through `apply_editor_tab_action`. "split-right" and "split-down" call
    `split_editor`.

- [ ] **Step 4: Verify** — Run `VERIFY`. Expected: `editor_views` passes 4 cases, and Notes' check is unchanged.

- [ ] **Step 5: Commit**

```bash
git add core/workbench tests/editor_views_test.cpp tests/CMakeLists.txt
git commit -m "workbench: controller-presented editor-area views with duplicate-based splits"
```

---

### Task 9: Job wake callback and RmlUi update delay

**Files:**
- Modify: `core/jobs/include/rmlui_visual/jobs.hpp`, `core/jobs/src/jobs.cpp`, `tests/jobs_test.cpp`,
  `core/workbench/include/rmlui_visual/workbench.hpp`, `core/workbench/src/workbench.cpp`,
  `examples/workbench.cpp`

**Interfaces:**
- Consumes: `std::size_t drain();` and `Rml::Context::GetNextUpdateDelay()`.
- Produces. Both are additive to installed components:

```cpp
class JobSystem {
public:
    // Runs on a worker thread each time a completion becomes ready for drain(). Set it before the first submit.
    // It must be thread-safe and quick, such as glfwPostEmptyEvent.
    void set_wake(std::function<void()> wake);
};

class Workbench {
public:
    // Seconds until the workbench's RmlUi context needs another update, for animations and caret blink.
    // Infinity when it needs none.
    double next_update_delay() const;
};
```

- [ ] **Step 1: Write the failing tests.**
  - `tests/jobs_test.cpp`:
    - `wake_runs_once_per_ready_completion`: an atomic counter, three jobs, `wait()` on each; the counter is 3
      before `drain()`, and `drain()` returns 3.
    - `no_wake_after_destruction`: a JobSystem destroyed with a pending job never calls wake afterwards.
  - `examples/workbench.cpp` `verify()` adds the step "Update delay":
    - with the Quick Pick open and its field focused, `next_update_delay()` is finite (caret blink);
    - after closing it and drawing two frames with no input, `next_update_delay()` is infinite.

- [ ] **Step 2: Build and confirm the failure** — `set_wake` and `next_update_delay` are not members.

- [ ] **Step 3: Implement.** The wake call happens after the completion is queued under the lock and outside
  it. `next_update_delay` returns `impl_->context->GetNextUpdateDelay()`.

- [ ] **Step 4: Verify** — Run `VERIFY`. Expected: `jobs` gains 2 cases, and the example check passes in both
  trees.

- [ ] **Step 5: Commit**

```bash
git add core/jobs core/workbench examples/workbench.cpp tests/jobs_test.cpp
git commit -m "jobs, workbench: wake callback for ready completions and RmlUi update delay"
```

---

### Task 10: Multi-selection

**Files:**
- Modify:
  - `core/module/include/rmlui_visual/module.hpp`;
  - `modules/scene/src/scene.cpp` (`:129-130`);
  - `modules/inspector/src/inspector_model.cpp`, `modules/inspector/src/inspector_module.cpp` (`:34`),
    `modules/inspector/src/properties_pane.cpp` (`:46`, `:52`), `modules/inspector/src/properties_pane.hpp`;
  - `modules/viewport/src/test_scene_renderer.cpp` (`:326`), `modules/viewport/src/viewport_module.cpp`
    (`:61`);
  - `apps/studio/src/studio.cpp` (`:191`, `:294`, `:336`), `apps/studio/src/studio_check.cpp` (`:446`,
    `:608`);
  - `tests/scene_test.cpp` (`:152-156`), `tests/viewport_test.cpp` (`:318`, `:322`, `:363`, `:376`),
    `tests/module_test.cpp`.

**Interfaces:**
- Consumes: `struct Selection { std::string object; };` (`module.hpp:20`), which is removed.
- Produces:

```cpp
// View state that modules share. It is never undoable and never stored in the Document.
struct Selection {
    std::vector<std::string> objects;   // each ID once, in the order chosen
    std::string primary;                // empty, or the last-chosen member of objects
    bool contains(std::string_view id) const;
    bool empty() const { return objects.empty(); }
    void select(std::string id);        // just this one; an empty ID clears
    void toggle(std::string id);        // Ctrl+click; a removed primary passes to the last remaining ID
    void add(std::string id);           // becomes the primary
    void clear();
    // Drops IDs the document no longer holds. Returns whether anything changed.
    bool prune(const Document& document);
    bool operator==(const Selection& other) const;
    bool operator!=(const Selection& other) const;
};
```

Each call site changes as follows:
- `scene.cpp` prunes on every notification.
- The Outliner becomes `multiple = true`. A plain click selects, Ctrl toggles, and Shift selects the
  `objects()` range from the primary to the row.
- The studio:
  - draws the rows with `select_collection_rows(selection.primary, contains, outliner_view)` in place of
    `select_collection_row`;
  - passes `selection.primary` as `ActionContext::item`.
- `TestSceneRenderer` tints every selected object.
- Ctrl+drag in `ViewportModule` starts from `primary` and moves every selected object (Decision 8). Each gets
  its own start transform, and the merge key becomes `"object.set_transform:" + gesture`.
- Properties shows the primary's fields. Task 15 adds multi-edit.

- [ ] **Step 1: Write the failing tests**

`tests/module_test.cpp`:

```cpp
{"prune_passes_the_primary_on", [] {
    Document document;
    Change change;
    change.create("a", "cube").create("b", "cube").create("c", "cube");
    document.apply(change);
    Selection selection;
    selection.select("a");
    selection.add("b");
    selection.add("c");
    Change remove;
    remove.remove("c");
    document.apply(remove);
    check(selection.prune(document) && selection.primary == "b" &&
        selection.objects == std::vector<std::string>{"a", "b"}, "primary not passed on");
}},
{"toggle_and_select", [] {
    // select("a"), toggle("b"): objects {a, b}, primary b; toggle("b"): objects {a}, primary a; select(""): empty.
}},
```

`tests/scene_test.cpp`:
- `deleting_a_selected_object_prunes_it`: select cube-1 and cube-2, delete cube-1; the selection is {cube-2},
  with cube-2 as primary.
- `one_drag_moves_every_selected_object_in_one_step`: two set_transform runs with gesture 1 on two objects, then
  one undo restores both.

`tests/viewport_test.cpp`: the existing tint cases now select through `select` and `clear`, and a new case
`two_selected_objects_are_both_tinted` reads both cubes' pixels.

`studio_check.cpp`, step "Multi-select": a Ctrl-click on the second Outliner row selects both rows, both
cubes show the selected tint, and a plain click on the first row leaves only cube-1 selected.

- [ ] **Step 2: Build and confirm the failure** — `Selection` has no member `objects`, and every listed call
  site fails to compile.

- [ ] **Step 3: Implement** the inline members in `module.hpp` and each listed call site.

- [ ] **Step 4: Verify** — Run `VERIFY`. Expected: `module`, `scene`, `viewport` and `studio` pass with the new
  cases.

- [ ] **Step 5: Commit**

```bash
git add core/module modules apps/studio tests
git commit -m "module: multi-object selection with a primary"
```

---

### Task 11: Module services and `Module::tick`

**Files:**
- Modify: `core/module/include/rmlui_visual/module.hpp`, `modules/scene/include/rmlui_visual/scene.hpp`,
  `modules/scene/src/scene.cpp`, `apps/studio/src/studio.hpp` (`:66`), `apps/studio/src/studio.cpp`,
  `apps/studio/src/studio_check.cpp`, `tests/module_test.cpp`, `tests/scene_test.cpp`

**Interfaces:**
- Consumes: the `ModuleContext` aggregate (`module.hpp:25-39`). It is initialized positionally in
  `studio.hpp:66`, `tests/module_test.cpp:45`, `tests/inspector_test.cpp:19`, `tests/scene_test.cpp` and
  `tests/viewport_test.cpp`. The new members trail with defaults, so those initializers still compile.
- Produces:

```cpp
using Translate = std::function<std::string(std::string_view)>;

struct ModuleContext {
    // ...existing members unchanged...
    // Null when the host lends none. A module registers its non-undoable commands here and removes them on detach.
    ActionRegistry* actions = nullptr;
    ContextKeyService* keys = nullptr;
    // Translates built-in English labels. Null leaves them in English.
    const Translate* translate = nullptr;
};

class Module {
public:
    // Called once per frame after the host dispatched input. Returns true to ask for another frame.
    virtual bool tick(ModuleContext& context) { return false; }
};

// scene.hpp
inline constexpr auto select_all_action = "selection.all";
inline constexpr auto clear_selection_action = "selection.clear";
inline constexpr auto selection_count_key = "scene.selectionCount";   // double
```

- `SceneModule::attach` registers two actions when `context.actions` is set:
  - "Select All" selects every object in pre-order, with the last as primary;
  - "Clear Selection" has `enablement = "scene.selectionCount > 0"`.
  Both have the category "Selection" and palette placements. `detach` removes them.
- `SceneModule::tick` writes `selection_count_key` when the count changed and returns false.
- The studio passes `&actions`, `&keys` and `nullptr` (English) as the new members. After `controller.dispatch`
  and `dispatch(*this)`, it calls `tick` on each module and keeps the OR of the results in
  `bool Studio::frame_requested`.

- [ ] **Step 1: Write the failing tests**
  - `tests/scene_test.cpp`:
    - `select_all_and_clear_are_actions`: with `context.actions = &actions`, invoking "selection.all" selects
      cube-1 and cube-2, and after `tick` the key is 2.
    - `clear_selection_is_disabled_when_empty`: `actions.status("selection.clear").enabled` is false after a
      tick with an empty selection.
    - `no_actions_without_a_registry`: with `actions` null, attach registers no selection actions.
  - `tests/module_test.cpp`, `default_tick_requests_nothing`: a probe module's `tick` returns false.

- [ ] **Step 2: Build and confirm the failure** — `ModuleContext` has no member `actions`.

- [ ] **Step 3: Implement** as specified.

- [ ] **Step 4: Verify** — Run `VERIFY`.

- [ ] **Step 5: Commit**

```bash
git add core/module modules/scene apps/studio tests
git commit -m "module: action, context key and translation services, and a per-frame tick"
```

---

### Task 12: Parenting in `scene` and the Outliner tree

**Files:**
- Modify: `modules/scene/include/rmlui_visual/scene.hpp`, `modules/scene/src/scene.cpp`,
  `modules/inspector/src/inspector_model.cpp`, `modules/viewport/src/test_scene_renderer.cpp`,
  `tests/scene_test.cpp`, `tests/inspector_test.cpp`, `tests/viewport_test.cpp`,
  `apps/studio/src/studio_check.cpp`

**Interfaces:**
- Consumes: `Change::move`, `Document::parent`/`children`/`is_ancestor` (Task 1), `OperatorDefinition`
  (Task 6), `Selection` (Task 10).
- Produces:

```cpp
inline constexpr auto set_parent_operator = "object.set_parent";
inline constexpr auto clear_parent_operator = "object.clear_parent";
```

**Schemas.** Every scene operator now registers with an `OperatorDefinition`:

| Operator | Parameters |
|---|---|
| `object.add` | `name` String, optional |
| `object.delete` | `object` String, optional |
| `object.set_transform` | `object` String, optional; `transform` Transform, required; `gesture` Integer, optional |
| `object.rename` | `object` String, optional; `name` String, required |
| `object.set_parent` | `object` String, optional; `parent` String, optional |
| `object.clear_parent` | `object` String, optional |

Each declaration carries a one-sentence description.

**Parenting behavior:**
- With parameters, `object.set_parent` moves `object` to the end of `parent`'s children.
- Without parameters, it parents every selected object except the primary to the primary, skipping those
  that already are its descendants.
- It is disabled with "Select the children, then the parent last." when fewer than two objects are
  selected. A cycle is disabled with "An object cannot become a child of its own descendant."
- `object.clear_parent` moves the object, or each selected object, to the end of the roots. It is disabled with
  "Select an object that has a parent." when none has a parent.

**Delete.** Without an `object` parameter, `object.delete` removes the selected objects whose ancestors are not
selected, in one change. It keeps the reason "Select an object to delete."

**Display.**
- The Outliner snapshot becomes `tree = true`, with `CollectionRow::parent` and `depth` set, and its rows
  expanded.
- `TestSceneRenderer` composes the parent world matrices before drawing.

- [ ] **Step 1: Write the failing tests**
  - `tests/scene_test.cpp`:
    - `set_parent_moves_under_the_primary_and_undoes`.
    - `parent_cycle_is_disabled_with_a_reason`.
    - `delete_skips_selected_descendants`: select parent and child, run delete from the palette context; one
      change, no exception, and one undo restores both with the child under the parent.
    - `clear_parent_moves_to_the_roots`.
    - `operators_are_described`: `describe("object.rename")->parameters` declares `name` required with a
      description.
  - `tests/inspector_test.cpp`, `outliner_shows_the_tree`: a child row has the parent ID and depth 1.
  - `tests/viewport_test.cpp`, `child_moves_with_its_parent`: translating the parent moves the child's pixels.
  - `studio_check.cpp`, step "Hierarchy": add two cubes, select both with the first as primary, run "Set
    Parent" from the palette; the Outliner shows the second row indented, and moving the parent moves both in
    the viewport.

- [ ] **Step 2: Build and confirm the failure** — `set_parent_operator` is unknown.

- [ ] **Step 3: Implement** as specified.

- [ ] **Step 4: Verify** — Run `VERIFY`.

- [ ] **Step 5: Commit**

```bash
git add modules apps/studio tests
git commit -m "scene: parenting operators, declared schemas and an Outliner tree"
```

---

### Task 13: Object color in `scene` and the renderer

**Files:**
- Modify: `modules/scene/include/rmlui_visual/scene.hpp`, `modules/scene/src/scene.cpp`,
  `modules/viewport/src/test_scene_renderer.cpp`, `tests/scene_test.cpp`, `tests/viewport_test.cpp`,
  `apps/studio/src/studio_check.cpp`

**Interfaces:**
- Consumes: `Color`, `parse_color` and `format_color` (Task 3).
- Produces:

```cpp
inline constexpr auto object_color_property = "color";        // Color
inline constexpr auto set_color_operator = "object.set_color";
inline constexpr Color default_object_color{0.78, 0.78, 0.78, 1};
```

- `object.add` gives new cubes `default_object_color`. Its value equals the renderer's `base_color`
  (`test_scene_renderer.cpp:32`), so existing pixel expectations hold.
- `object.set_color` declares `object` (String, optional) and `color` (Color, required). Without `object`, it
  colors every selected object in one change. An equal color changes nothing.
- The renderer draws an object's own color, or `base_color` when the object has none. A selected object keeps
  the selected tint.

- [ ] **Step 1: Write the failing tests**
  - `tests/scene_test.cpp`:
    - `set_color_on_the_selection_is_one_step`.
    - `equal_color_adds_no_step`.
  - `tests/viewport_test.cpp`, `object_color_is_drawn`: a red cube's center pixel is red-dominant under the
    test lighting, with the same tolerance as the existing tint case.

- [ ] **Step 2: Build and confirm the failure** — `set_color_operator` is unknown.

- [ ] **Step 3: Implement** as specified.

- [ ] **Step 4: Verify** — Run `VERIFY`.

- [ ] **Step 5: Commit**

```bash
git add modules tests apps/studio
git commit -m "scene: object color operator and colored rendering"
```

---

### Task 14: Viewport click and box selection, render on change

**Files:**
- Modify: `modules/viewport/include/rmlui_visual/viewport.hpp`, `modules/viewport/src/viewport_view.cpp`,
  `modules/viewport/src/viewport_module.cpp`, `modules/viewport/src/viewport_camera.cpp`,
  `modules/viewport/include/rmlui_visual/test_scene_renderer.hpp`,
  `modules/viewport/src/test_scene_renderer.cpp`, `apps/studio/src/studio_stylesheet.hpp`,
  `apps/studio/src/studio_check.cpp`, `tests/viewport_test.cpp`

**Interfaces:**
- Consumes: `virtual void render(WGPUTexture target, const ViewportCamera& camera, int width, int height) = 0;`
  and `void place(Rect bounds, float framebuffer_scale);`.
- Produces:

```cpp
struct ViewportCamera {
    // ...unchanged...
    bool operator==(const ViewportCamera& other) const;
    bool operator!=(const ViewportCamera& other) const;
};

class ViewportRenderer {
public:
    // The object under a framebuffer pixel of a width x height target, or nothing. CPU-side; never reads back.
    virtual std::optional<std::string> pick(const ViewportCamera& camera, int width, int height, float x, float y)
        const { return {}; }
    // The objects whose world-space origin projects inside rect, in framebuffer pixels.
    virtual std::vector<std::string> pick_rect(const ViewportCamera& camera, int width, int height, const Rect& rect)
        const { return {}; }
};

// A selection gesture in framebuffer pixels relative to the view's texture.
struct ViewportPointer {
    enum class Kind { Click, Box };
    Kind kind = Kind::Click;
    float x = 0, y = 0;   // Click
    Rect box;             // Box
    bool ctrl = false, shift = false;
};

class ViewportView {
public:
    void on_pointer(std::function<void(const ViewportPointer&)> pointer);
    // The next place() renders even when the size and camera are unchanged.
    void invalidate();
    // Whether place() would render: never rendered, resized, camera changed, or invalidated.
    bool needs_render() const;
};

class ViewportModule {
public:
    // Invalidates the view when the document revision or the selection changed since its last render, and
    // returns whether the view needs another frame.
    bool tick(ModuleContext& context) override;
};
```

**Gestures** (Decision 14):
- `SurfaceElement` also listens to `mousedown` and `mouseup`. A press and release with no `dragstart` between
  them is a Click.
- `B` arms box mode. The next drag shows a `div.viewport-marquee` child and reports Box on `dragend` instead of
  orbiting. Escape disarms.
- The marquee's border and fill use `var(--vscode-...)` tokens in the studio sheet.

**Selection from gestures.** `ViewportModule` maps pointers to the selection:

| Gesture | Effect |
|---|---|
| Click on an object | `select` |
| Ctrl+click | `toggle` |
| Shift+click | `add` |
| Click on empty space, no modifier | `clear` |
| Box | replaces the selection; Shift adds |

**Replace ends a drag.** The module subscribes to the document. On `replaced` it ends any object drag
(`view_gesture_` stays set until `dragend`, and `start_` resets), so later drag events edit nothing.

`TestSceneRenderer` implements `pick` with ray and oriented-box tests in world space, composing parents, and
`pick_rect` by projecting each origin.

- [ ] **Step 1: Write the failing tests** (`tests/viewport_test.cpp`):

```cpp
{"place_renders_only_on_change", [&] {
    CountingRenderer renderer;   // a ViewportRenderer that counts render() calls
    ViewportView view(gpu(), backend(), renderer);
    view.mount(parent(), "count");
    view.place({0, 0, 64, 64}, 1);
    view.place({0, 0, 64, 64}, 1);
    check(renderer.calls == 1, "rendered an unchanged view");
    view.camera().orbit(10, 0);
    view.place({0, 0, 64, 64}, 1);
    view.invalidate();
    view.place({0, 0, 64, 64}, 1);
    check(renderer.calls == 3, "missed a camera change or an invalidation");
}},
```

- `pick_finds_the_front_cube`: two cubes on the view axis, and the nearer one is picked.
- `pick_rect_selects_projected_origins`.
- `replace_ends_the_object_drag`:
  1. Start a Ctrl+drag gesture through `ViewportModule`.
  2. `replace()` with a document holding a cube of the same ID at the origin.
  3. Continue the drag.
  4. The new cube's transform is still `Transform{}`.
- `module_tick_invalidates_after_an_edit`: after `object.set_color`, `tick` returns true once, and false after
  the next place.

`studio_check.cpp` adds three steps:
- "Click select": click a cube's pixel; the selection is that cube. Click empty space; the selection is
  empty.
- "Box select": press B, drag over both cubes; both are selected.
- "Render on change": two `draw_frame` calls with no input leave the renderer's draw count unchanged.

- [ ] **Step 2: Build and confirm the failure** — `on_pointer`, `invalidate` and `pick` are not members.

- [ ] **Step 3: Implement** as specified. `ViewportView::Impl` keeps the camera and size it last rendered with.

- [ ] **Step 4: Verify** — Run `VERIFY`.

- [ ] **Step 5: Commit**

```bash
git add modules/viewport apps/studio tests/viewport_test.cpp
git commit -m "viewport: click and box selection, picking, and rendering only on change"
```

---

### Task 15: Properties multi-edit with vector and color fields

**Files:**
- Modify: `modules/inspector/include/rmlui_visual/inspector.hpp`, `modules/inspector/src/inspector_model.cpp`,
  `modules/inspector/src/properties_pane.hpp`, `modules/inspector/src/properties_pane.cpp`,
  `tests/inspector_test.cpp`, `apps/studio/src/studio_check.cpp` (`:175`)

**Interfaces:**
- Consumes:
  - `PropertyKind::Vector`/`Color` and `PropertyComponent` (Task 7);
  - `OperatorRegistry::begin_group`/`end_group` (Task 6);
  - `Selection` (Task 10), `object.set_color` (Task 13), `ModuleContext::translate` (Task 11).
- Today's signatures (`inspector.hpp:22-26`):
  - `std::vector<PropertyField> property_fields(const Document& document, std::string_view object);`
  - `bool commit_property(OperatorRegistry& operators, const Document& document, std::string_view object, std::string_view field, std::string_view draft);`
- They are replaced by:

```cpp
// The form for the selection (Decision 3): name, location, rotation and scale as Vector fields with X, Y and Z,
// then color. Empty for an empty selection. Differing values show "Mixed"; several objects disable the name.
std::vector<PropertyField> property_fields(const Document& document, const Selection& selection,
    const Translate* translate = nullptr);
// Applies one committed control ("inspector-name", "inspector-location-x", ..., "inspector-color") to every
// selected object that still exists, as one undo step. Returns false, changing nothing, for an invalid draft,
// an unknown control or an empty selection.
bool commit_property(OperatorRegistry& operators, const Document& document, const Selection& selection,
    std::string_view control, std::string_view draft);
```

Control IDs keep today's values (`inspector-location-x` and so on), so `studio_check.cpp:168-181` keeps working.

**Call sites:**
- `properties_pane.cpp:46`, `:53`, `:66` and `:99`: the pane keeps a `Selection rendered_` in place of
  `rendered_object_`.
- `studio_check.cpp:175`.
- `tests/inspector_test.cpp:72`, `:90` and `:98`.

- [ ] **Step 1: Write the failing tests** (`tests/inspector_test.cpp`):
  - `mixed_values_show_the_placeholder`: two cubes at x = 1 and x = 2. The location field's x component has an
    empty draft and the placeholder "Mixed", while y shows "0".
  - `one_commit_edits_every_selected_object_in_one_step`: commit `inspector-location-x` = "5". Both x values
    are 5, each keeps its y and z, and one undo restores both.
  - `commit_skips_a_removed_member`: select cube-1 and cube-2, delete cube-2 through an operator without
    pruning, then commit on the stale selection. Only cube-1 changes and nothing throws.
  - `name_is_disabled_for_several_objects`.
  - `color_commit_sets_every_selected_object`.
  - `translate_reaches_the_new_labels`: a translator that upper-cases gives the placeholder "MIXED".

`studio_check.cpp`, step "Multi-edit": select two cubes, type 3 into `inspector-location-x` and press Enter. Both
move in the viewport, and one Ctrl+Z moves both back.

- [ ] **Step 2: Build and confirm the failure** — `property_fields` has no overload taking a `Selection`.

- [ ] **Step 3: Implement** as specified. The color field commits through `object.set_color` with a `Color`
  from `parse_color`.

- [ ] **Step 4: Verify** — Run `VERIFY`.

- [ ] **Step 5: Commit**

```bash
git add modules/inspector apps/studio tests/inspector_test.cpp
git commit -m "inspector: multi-object Properties with vector and color fields"
```

---

### Task 16: Palette parameter prompting

**Files:**
- Modify:
  - `core/module/CMakeLists.txt` (`INTERFACE` becomes `STATIC`, with `src/parameter_prompt.cpp`, alias and
    PIC unchanged);
  - `core/operators/include/rmlui_visual/operators.hpp` and `core/operators/src/operators.cpp` (the prompt
    hook);
  - `apps/studio/src/studio.hpp` and `apps/studio/src/studio.cpp` (`place_pick` and `dispatch`);
  - `apps/studio/src/studio_check.cpp`;
  - `tests/operators_test.cpp` and `tests/module_test.cpp`.
- Create: `core/module/include/rmlui_visual/parameter_prompt.hpp`, `core/module/src/parameter_prompt.cpp`

**Interfaces:**
- Consumes:
  - `OperatorDescription` and `OperatorResult` (Task 6);
  - `QuickPickPrompt`, `QuickPickResult` and `CommandContribution` (`quick_pick.hpp:11-56`);
  - `Translate` (Task 11).
- Produces:

```cpp
// operators.hpp
class OperatorRegistry {
public:
    using Prompt = std::function<void(std::string_view id, const ActionContext& context)>;
    // With a prompt set, an operator invoked as an action whose missing required parameters are all promptable
    // (String, Integer, Real or Color) reports its poll's status and calls the prompt instead of running. Other
    // missing parameters keep it disabled with "The parameter <name> is required." when the poll allows it.
    void set_prompt(Prompt prompt);
};

// parameter_prompt.hpp (module)
// Asks for an operator's missing promptable parameters one at a time in a Quick Pick, then runs it.
class ParameterPrompt {
public:
    explicit ParameterPrompt(OperatorRegistry& operators, const Translate* translate = nullptr);
    // Starts asking. Returns false when the operator is unknown or needs nothing.
    bool begin(std::string_view id, const ActionContext& context);
    bool active() const;
    // The current question. The views point into this object and stay valid until the next call.
    QuickPickPrompt prompt() const;
    // The rows for the typed query: the choices, or one "accept" row that is disabled with its reason while the
    // query is not a valid value.
    std::vector<CommandContribution> items(std::string_view query);
    // Applies a result. A dismissed result cancels. Returns the run's result once the last answer is in.
    std::optional<OperatorResult> accept(const QuickPickResult& result, std::string_view query);
    void cancel();
};
```

**Row texts** go through `translate`:
- placeholder: `"<parameter description>"`;
- accept row: `"Use \"<query>\""`;
- reasons: `"Type a value."`, `"Type a whole number."`, `"Type a number."`, `"Type a color such as #FF8000."`.

**Studio wiring:**
- The studio owns a `ParameterPrompt` and calls `operators.set_prompt` to start it.
- `place_pick` uses `prompt.items(workbench.quick_pick_query())` while the prompt is active.
- A refused run shows its reason as an alert item in the status bar.
- The palette's `ActionContext::item` is captured when the palette opened, so a target removed meanwhile makes
  the run refuse.

- [ ] **Step 1: Write the failing tests**
  - `tests/operators_test.cpp`:
    - `prompt_replaces_a_refusal_for_promptable_parameters`: with `set_prompt` set, "test.rename" (name
      required) is enabled and invoking it calls the prompt; without the prompt, it is disabled with "The
      parameter name is required."
    - `non_promptable_parameters_stay_disabled`: a required Transform keeps its poll's reason.
  - `tests/module_test.cpp`:

```cpp
{"cancel_on_the_second_question_runs_nothing", [] {
    Fixture f;   // with an operator "test.label" requiring "text" (String) and "size" (Real)
    ParameterPrompt prompt(f.operators);
    check(prompt.begin("test.label", {}), "nothing to ask");
    prompt.items("hello");
    check(!prompt.accept({"accept"}, "hello"), "ran after one answer");
    check(!prompt.accept({}, ""), "a dismissal ran the operator");
    check(!prompt.active() && !f.undo.can_undo(), "cancelled prompt left a step");
}},
{"removed_target_is_refused", [] {
    // begin("object.rename", {item "cube-1"}), delete cube-1, answer "Box": the result is refused with the poll's
    // reason "Select an object." and nothing throws.
}},
{"invalid_text_disables_the_accept_row", [] {
    // For a Real parameter, items("abc") has one disabled row with "Type a number."; items("2.5") enables it.
}},
```

`studio_check.cpp`, step "Prompt": select cube-1, run "Rename Object" from the palette, type "Box" and press
Enter; the Outliner shows "Box". Run "Set Color", type "#FF0000" and press Enter; the cube draws red. Run "Rename
Object" again and press Escape; the undo label is unchanged.

- [ ] **Step 2: Build and confirm the failure** — `rmlui_visual/parameter_prompt.hpp` is not found.

- [ ] **Step 3: Implement** as specified.

- [ ] **Step 4: Verify** — Run `VERIFY`. Expected: `boundaries` still passes, since `module` keeps its allowed
  dependencies.

- [ ] **Step 5: Commit**

```bash
git add core/module core/operators apps/studio tests
git commit -m "module: palette prompts for missing operator parameters"
```

---

### Task 17: The viewport as a splittable editor tab

**Files:**
- Modify: `modules/viewport/include/rmlui_visual/viewport.hpp`, `modules/viewport/src/viewport_module.cpp`,
  `apps/studio/src/studio.hpp`, `apps/studio/src/studio.cpp` (`:296-299`), `apps/studio/src/studio_check.cpp`,
  `tests/viewport_test.cpp`

**Interfaces:**
- Consumes: `place_editors`, `split_editor` and `ViewPaneDescriptor::duplicate`/`on_close` (Task 8).
- Produces:

```cpp
inline constexpr auto viewport_view = "viewport";

class ViewportModule {
public:
    ViewportView* view();                    // unchanged: the first view
    std::vector<ViewportView*> views();      // the first view, then its copies in creation order
};
```

**Registration.**
- `attach` registers `viewport` as an editor-area view, with `default_area` `ViewArea::Editor` and title
  "Viewport".
  - `on_layout` places that view with `context.frame->framebuffer_scale`.
  - `on_visibility_changed(false)` hides it.
  - `duplicate` mounts a new `ViewportView` named `viewport.N`, with the smallest free N ≥ 2. The copy shares
    the renderer, starts with a copy of the source camera, and registers with the same callbacks.
  - A copy's `on_close` unregisters and destroys it.
- `detach` unregisters every view, copies first.

**Studio.**
- `draw_frame` replaces `viewport.view()->place(view_bounds, …)` (`studio.cpp:299`) with
  `controller.place_editors(workbench, view_bounds)`.
- `view_bounds` stays the editor rectangle below the toolbar, so `check_title_bar`'s use of it holds.
- The check's pixel helpers take their view from `viewport.view()->element()` bounds instead of `view_bounds`.

- [ ] **Step 1: Write the failing tests**
  - `tests/viewport_test.cpp`, `duplicate_makes_an_independent_camera`: orbiting the copy leaves the first
    view's camera unchanged, and both render the same document.
  - `studio_check.cpp`, step "Editor tab":
    1. The editor area shows a "Viewport" tab.
    2. "Split Right" from its tab menu gives two tabs side by side, each showing the cube.
    3. A drag in the right view leaves the left view's pixels unchanged.
    4. Closing the copy restores one view at full width.

- [ ] **Step 2: Build and confirm the failure** — `views()` is not a member, and the studio still places the
  view directly.

- [ ] **Step 3: Implement** as specified.

- [ ] **Step 4: Verify** — Run `VERIFY`.

- [ ] **Step 5: Commit**

```bash
git add modules/viewport apps/studio tests/viewport_test.cpp
git commit -m "viewport, studio: the viewport as a splittable editor tab"
```

---

### Task 18: On-demand redraw in the studio

**Files:**
- Modify: `apps/studio/src/studio.hpp`, `apps/studio/src/studio.cpp`, `apps/studio/src/main.cpp` (the loop
  before `:36`), `apps/studio/src/studio_check.cpp`

**Interfaces:**
- Consumes: `Module::tick` (Task 11), `JobSystem::set_wake` and `Workbench::next_update_delay` (Task 9),
  `Rml::Context::GetNextUpdateDelay`.
- Produces:

```cpp
struct Studio {
    JobSystem jobs{1};                               // declared before the modules; drained at frame start
    std::atomic<bool> woken{false};
    // Whether the next frame must be drawn without waiting: a module asked for one, a job completion is ready,
    // or RmlUi needs an update now.
    bool frame_needed() const;
    // Seconds the loop may wait for input before drawing; infinity waits for input alone.
    double idle_timeout() const;
};
```

- The constructor sets `jobs.set_wake([this] { woken = true; glfwPostEmptyEvent(); })`.
- `draw_frame` starts with `woken = false; jobs.drain();`.
- `run_studio` draws a frame, then does one of three things:
  - `glfwPollEvents()` when `frame_needed()`;
  - `glfwWaitEvents()` when `idle_timeout()` is infinite;
  - `glfwWaitEventsTimeout(idle_timeout())` otherwise.
- Input events wake the loop by themselves.

- [ ] **Step 1: Write the failing check steps** (`studio_check.cpp`):
  - "Idle": after three frames with no input, `frame_needed()` is false and `idle_timeout()` is infinite.
  - "Edit wakes": run `object.add`, then `frame_needed()` is true (the viewport's tick). After one more frame it
    is false.
  - "Job wakes": submit a job that returns at once and `wait()` on it; `frame_needed()` is true and the next
    frame drains it.
  - "Caret": with the Properties name field focused, `idle_timeout()` is finite.

- [ ] **Step 2: Build and confirm the failure** — `frame_needed` is not a member.

- [ ] **Step 3: Implement** as specified.

- [ ] **Step 4: Verify** — Run `VERIFY`. Then by hand: run the studio and see in Task Manager that it uses no
  GPU while idle, and that the caret still blinks.

- [ ] **Step 5: Commit**

```bash
git add apps/studio
git commit -m "studio: draw frames only when something changed"
```

---

### Task 19: Studio New, Open, Save and Save As

**Files:**
- Modify: `apps/studio/CMakeLists.txt` (link `rmlui_visual::project`), `apps/studio/src/studio.hpp`,
  `apps/studio/src/studio.cpp`, `apps/studio/src/studio_check.cpp`

**Interfaces:**
- Consumes: `save_project`, `load_project` and `project_extension` (Task 5); `Document::replace` (Task 4);
  `UndoStack::state`/`mark_saved`/`modified` (Task 2); `JobSystem::submit` (`jobs.hpp:67`).
- Produces:

```cpp
inline constexpr auto new_action = "studio.new";          // Ctrl+N
inline constexpr auto open_action = "studio.open";        // Ctrl+O, prompts for a path
inline constexpr auto save_action = "studio.save";        // Ctrl+S, Save As without a path
inline constexpr auto save_as_action = "studio.save_as";  // Ctrl+Shift+S, prompts for a path

struct Studio {
    std::filesystem::path path;                  // empty for an untitled document
    std::uint64_t generation = 0;                // increments on every replace
    // The check's entry points; the actions call them after their prompts.
    bool open(const std::filesystem::path& file);      // starts a load job; false while a file job runs
    bool save_as(const std::filesystem::path& file);   // starts a save job
    std::string document_title() const;                // "● scene" when modified, else "scene" or "Untitled"
};
```

**Actions.** All four have placements in `menubar.file` and `palette`, and `Studio::shortcut` handles their
keys. While a file job runs, each is disabled with "A file operation is in progress." (Decision 19).

**Save:**
1. Take `Document snapshot = document;` and `auto state = undo.state();` on the UI thread.
2. The job calls `save_project(snapshot, file)`.
3. On completion, `undo.mark_saved(state)` runs only when `generation` is unchanged.
4. A failure shows `"Could not save <file>: <reason>"` as a status alert.

**Open:**
1. The job returns `load_project(file)`.
2. On completion, `document.replace(std::move(*result.value))`, then `++generation`, set `path` and prune the
   selection.
3. A failure shows `"Could not open <file>: <reason>"` and changes nothing.

**New and Open with unsaved changes** first ask "Save", "Don't Save" or "Cancel" (Decision 18). Save then
continues after the save completes.

**Title** (Decision 17). `title_bar()` takes `document_title()` for the command center labels, and the studio
calls `glfwSetWindowTitle` when the text changes.

- [ ] **Step 1: Write the failing check steps** (`studio_check.cpp`). Files go to
  `std::filesystem::temp_directory_path() / "rvis-studio-check"`, which the check removes at the start and end.
  - "Save and reopen": a parent and child with a color are saved through `save_as`. After New the document is
    empty and unmodified. After `open`, the hierarchy, color and names are back, undo is empty, and the title
    has no "●".
  - "Unsaved marker": an edit puts "●" in `document_title()` and in the command center caption. Undo removes
    it.
  - "Stale save": start `save_as`, run `object.add` before draining, then drain. The document is still
    modified, because the save wrote the earlier state. `open` called while the save runs returns false and
    changes nothing (Decision 19). The `generation` guard stays as a defensive check behind that rule.
  - "Open a newer file": a file with version 2 shows the status alert. The document, undo state and title are
    unchanged.

- [ ] **Step 2: Build and confirm the failure** — `Studio::open` is not a member.

- [ ] **Step 3: Implement** as specified.

- [ ] **Step 4: Verify** — Run `VERIFY`.

- [ ] **Step 5: Commit**

```bash
git add apps/studio
git commit -m "studio: New, Open, Save and Save As with an unsaved marker"
```

---

### Task 20: Documentation and coverage

**Files:**
- Modify: `README.md` ("Dawn renderer and modules" › "Modules" and "Studio", plus a new "Project files"
  subsection), `CLAUDE.md`, `docs/feature-coverage.md`

**README** describes, in the house voice:
- the hierarchy, cascade removal, `DocumentChange` detail, revision and saved marker;
- `Color`, and `replace` as the one non-operator change;
- the project format and its version rules;
- operator schemas, `OperatorResult` and groups;
- `Selection`, the new `ModuleContext` members, `Module::tick` and `ParameterPrompt`;
- `place_editors` and the `duplicate` and `on_close` callbacks;
- viewport gestures and render-on-change;
- `JobSystem::set_wake` and `Workbench::next_update_delay`;
- vector and color property fields.

**CLAUDE.md:**
- adds `core/project` to the architecture list and the boundary map description;
- adds `document`, `project`, `property_panel` and `editor_views` to the test list;
- adds `build-headless/` to the build trees.

**feature-coverage.md:**
- R6 notes schemas and multi-object editing.
- "Editors" no longer lists the editor area as host-drawn only.
- The roadmap gets an F0 row marked Done.

- [ ] **Step 1:** Write the sections. Every new public name in the earlier tasks appears once.
- [ ] **Step 2: Verify** — Run `VERIFY`, and run `git diff --check`.
- [ ] **Step 3: Commit**

```bash
git add README.md CLAUDE.md docs/feature-coverage.md
git commit -m "docs: document the F0 foundation"
```

---

## Disagreements with the design

These remain in the revised design as of `6687ae0`. The plan handles each one as stated. The design text should
be amended to match.

1. **`ModuleContext::jobs` and `settings` have no module consumer in F0.** The design names "the save and load
   jobs" as the first consumer, but those jobs belong to the studio, which owns the `JobSystem`. Adding the
   fields now would break principle 7. The plan defers them to F1 (Decision 11).
2. **`const Translate* translate` names a type that does not exist** at namespace level, and the three nested
   aliases disagree on the parameter type. The plan declares one in `module.hpp` (Decision 12).
3. **"Can be split" needs more than `EditorGroups`.** One view ID holds one tab across the workbench
   (`editor_groups.hpp:18`), and a lone tab cannot split. The plan adds `duplicate` and `on_close` (Decision 13).
4. **The controller must not take editor tab gestures from hosts that draw their own editors.** Notes drains
   them (`notes.cpp:907`). The plan gates them on `place_editors` (Task 8).
5. **"Shows unsaved changes in the title bar"** has no title field to use (`workbench.hpp:61-71`). The plan
   uses the command center caption and the window title (Decision 17).
6. **"Replace clears undo"** cannot be done by `Document`, which does not know its stack. The stack observes
   `replaced` (Task 4).
7. **"Idles without redrawing"** must still blink the caret and finish transitions. The plan waits on RmlUi's
   next update delay (Decision 15).
8. **"Migrates older ones"** has no older version in F0. The plan builds the rule and an empty table
   (Decision 2).
9. **Multi-object operators** have no list value to carry the objects. The plan uses the selection when
   parameters are absent (Decision 8).
10. **"Reports click, move and hover"**: move and hover have no F0 consumer, so they are deferred
    (Decision 14).
11. **Open and Save As need file names**, and there is no dialog. The plan uses a Quick Pick path prompt
    (Decision 16).

## Self-review

**Spec coverage** (each F0 bullet of the design, and the task that delivers it):

| F0 bullet | Task |
|---|---|
| Parent and ordered children; cascade removal; one undo | 1 (model), 12 (scene, Outliner tree) |
| `apply` proportional; per-object change detail; signature unchanged; revision; saved marker | 2 |
| `Color` value; object color in `scene` | 3, 13 |
| `Document::replace` clears undo, bumps the revision, notifies | 4 |
| Project files: versioned JSON, refuse newer, migrate older | 5 (Decisions 1–2) |
| Studio New, Open, Save, Save As; unsaved changes in the title bar | 19 |
| Selection as a set with a primary; Outliner multi-select; Properties multi-edit; viewport tint | 10, 15 |
| Parameter schema, operator description, listing; `OperatorResult` converting to `bool`, reason, created IDs, catches nothing | 6 |
| Palette prompts for string, number, choice and color; others disabled; schema in `operators`, prompting in `module` | 16 |
| `ModuleContext` trailing pointers; `tick`; job wake callback; studio stops redrawing | 11, 9, 18 (jobs and settings deferred, see Disagreements) |
| Editor-area views in editor groups via `on_layout`; viewport as a splittable tab | 8, 17 |
| `ViewportView` click (move and hover deferred); render on change; click and box selection | 14 |
| Vector and color fields with workbench-neutral values | 7 |
| Done when: parents and colors, multi-select by click and multi-edit, palette prompt, save and reopen with hierarchy, splittable tab, idle | Check steps in 12, 13, 14, 15, 16, 17, 18 and 19 |
| Boundary map entries, notices, headless fetch promise | 5 |
| README, CLAUDE.md and coverage | 20 |

**Name consistency:**
- One name each:
  - `Selection::primary`/`objects`;
  - `OperatorResult::done`/`reason`/`created`;
  - `ParameterType`;
  - `object_color_property`;
  - `set_color_operator` (`"object.set_color"`) and `set_parent_operator`;
  - `place_editors`, `split_editor`, `duplicate`, `on_close`;
  - `ViewportPointer`, `pick`, `pick_rect`, `invalidate`, `needs_render`;
  - `set_wake`, `next_update_delay`, `frame_needed`, `idle_timeout`;
  - `UndoStack::state`/`mark_saved`/`modified`;
  - `write_project`/`read_project`/`save_project`/`load_project`.
- Task 15's `property_fields` and `commit_property` take a `Selection`. No task still uses the old string
  overloads after Task 15.
- The merge key change in Task 10 matches Decision 8. Task 12's schema table matches the operators Tasks 10,
  13 and 16 use.

**Review Focus coverage:**
- Item 1 → Tasks 1 and 12.
- Item 2 → Tasks 5 and 19.
- Item 3 → Tasks 2, 4, 14 and 19.
- Item 4 → Tasks 10 and 15.
- Item 5 → Task 16.

Each named test appears in its task's Step 1.

## Execution rulings

Decisions made while this plan ran, one per line with its reason. Where a ruling disagrees with the text above,
the ruling describes what was built.

- Q1: the plan author's self-review and its "Disagreements with the design" section stand in for the pre-flight conflict scan; where plan and design differ the plan is right (noted in the spec) — the same agent surveyed the code, reviewed the design and wrote the plan — cost if wrong: a conflict surfaces in a task review.
- Q2: every task runs VERIFY and VERIFY_DAWN in its own worktree; merges that combine lanes re-run both in `.worktrees/f0`.
- Q3: the Outliner's Shift range uses a fixed anchor (the last row chosen by a plain or Ctrl click), as VS Code does, not the moving primary the brief specified — click a, Shift+click c, Shift+click d must select a..d — cost if wrong: one member and a test. Carried into Task 11's dispatch.
- Q4: the fix is an additive `bool editor_menu_open() const` plus session detection — the controller records the Quick Pick session it opened and neither places nor takes a result when another picker replaced it; while the menu is open the host neither places nor takes the Quick Pick — the workbench's own menus and the menu bar already work this way — cost if wrong: one accessor.
- Q5: delete Document's copy assignment (nothing in-tree uses it; Document::replace is the one way to swap content, Task 4) instead of the brief's "assignment starts with no listeners" — a second silent way to change an observed document contradicts the Global Constraints — cost if wrong: Task 4 or 5 adds it back with replace semantics. clear() discards an open group and resets the depth. The move constructor moves content and revision and leaves listeners behind.
- Q6: JobSystem constructs results in place (emplace) so a job can return a type that is move-constructible but not assignable, such as Document — deleting Document's assignment (Q5) would otherwise make Task 19's load job fail to compile; the change is inside the existing template and adds no interface — owner: the jobs lane, with Task 9 — cost if wrong: Task 19 returns unique_ptr<Document> instead.
- Q7: the document value type is `DocumentColor` (as `DocumentValue` is named beside `PropertyValue`); wherever later briefs say `Color` for the document value they mean `DocumentColor`; `parse_color`/`format_color` keep their names — renaming the workbench alias would break installed API — cost if wrong: a rename. Carry into Tasks 5, 6, 13, 15 dispatches.
- creative-f0: merged Task 6's commit 0a50897 (brings Tasks 1, 2, 3, 6) -> c7f4428, no textual conflicts; unverified as a whole. Ruling Q8: the Task 12 implementer runs VERIFY and VERIFY_DAWN on the merge as step 0 and commits any lane reconciliation separately — the integration worktree is also lane D's worktree, so a separate controller run would race its builds — cost if wrong: the reconciliation lands inside Task 12's review.
- Q9: colors are stored in project files as four exact doubles ("color": [r, g, b, a]), as Decision 1's own example shows, not as #RRGGBBAA text (my dispatch was wrong: hex quantizes to 8 bits and breaks the lossless round trip); out-of-range finite channels are kept and only format_color clamps for display — cost if wrong: none. Carry to Tasks 19 and 20.
- Q10: the hierarchy depth cap moves into the document — `document_max_depth = 256` in document.hpp, enforced by Document::apply for Create and Move ("Hierarchy too deep: <id>"), and project reads the same constant — a document that exists must always be savable, and a cap enforced only at save time lets a user build a chain they cannot save — cost if wrong: a subtree-depth walk on each Move.
- Q11: fix the drag now with one headless helper in `scene` for an object's parent world matrix (the renderer's compose moves there; Task 14's picking reuses it); Set Parent and Clear Parent skip a selected object whose ancestor is also being moved, as Delete and Ctrl+drag do — one rule for "a selected descendant is carried by its ancestor" — cost if wrong: Blender-style flattening would need an explicit option.
- Q12: add a click threshold of 3 dp in the view (a policy constant scaled by the dp ratio) — nothing engages until the pointer travels past it; the plan's "any drag" rule followed RmlUi's zero threshold and no user expects it — cost if wrong: a constant.
- Q13: the original Viewport tab stays closable and the studio gains a "Viewport" action (View menu and palette) that reopens it with controller.open_editor — a `closable` flag would be an installed-header addition for one app's need — cost if wrong: one action. A tab click or split focuses the view's surface (VS Code focuses the editor body), through the descriptor's on_focus.
- Q14: Workbench::render updates its context before rendering, so anything restyled after the frame's last update (row selection, focus changes from flush_editor_focus, any future late restyle) is drawn in the same frame — a library fix for the whole class rather than an Update in each caller; the README already promises selection shows "in the same frame" — cost if wrong: one extra (usually no-op) Context::Update per frame for every host. The studio check gains a generic "an idle frame is pixel-stable" assertion.
- Q15 (amends Decision 18): Exit and closing the window ask Save / Don't Save / Cancel while the document is modified, through the same question as New and Open — the unsaved marker tells the user the app tracks unsaved work, and silent loss on close is a defect — cost if wrong: one more question on close.
- Q16: the file commands and their questions are plain actions, not operators — ParameterPrompt gains an entry point that asks a list of questions and calls a host callback with the answers, so nothing that is not an undoable document change enters OperatorRegistry::list() (the assistant phase derives its tools from it); continuation data travels in the callback's captures, not in ActionContext fields — cost if wrong: none; this restores the design's first principle.
- Q17: Save commits a focused field's draft first (blur the content context's focused element so the pane commits or refuses through its existing path; a refused draft aborts the save with its reason); a load whose document changed since the Open started is refused with a reason instead of discarding the edits.
- Q18: Task 20's documentation findings go into the final review's single fix wave (they are documentation edits on the same files the final review may also touch), instead of a separate fix round — cost if wrong: none; the re-review covers them.
- Q19 (final fix wave scope): I-1, I-2, I-3, I-4; M-1 (clear() keeps modified; only replace marks saved); M-2 (New and Open clear the selection in the studio; the library keeps prune semantics); M-3 (README migration note); M-4 (list() excludes undeclared operators); M-8; Task 5's Move depth skip and ASCII-only trim (both small and on hot or correctness paths); Task 20's documentation findings. Deferred to F1's first task with a 10k-object scale test: I-5 (Selection class with an index and revision), set-based scene helpers, cached world matrices. Deferred to their phase designs: M-5 (before F3), M-7 and a Quick Pick owner helper (before F1's menus), M-6, the F5 tool-generation list — cost if wrong: F1's first task grows.
- Q20: the process allows one fix wave and one re-review, but merging with a known missed-frame defect introduced by that wave is worse than a second, narrow round — dispatch one targeted fix (the stale frame, the four small items) and one scoped re-check — cost if wrong: one extra round.
- Q21: do not merge to main; the next phase branches from creative-f0 — the user asked for the phases in a queue but has not confirmed a merge, a stacked branch needs no decision from them, and main stays as they last saw it — cost if wrong: one fast-forward later.
