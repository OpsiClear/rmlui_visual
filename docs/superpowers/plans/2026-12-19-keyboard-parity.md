# Keyboard Parity Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Both frontends are tested against one shared default-binding fixture, and every drag-only or pointer-only path the audit found gains a keyboard path and an Escape cancel.

**Architecture:** `tests/parity/shortcuts.json` lists each command's default chords, focus context and frontends. A test in each frontend resolves every row against that frontend's real keymap: on the web `shortcutIndex(store, true).byKey`, natively a new Studio default-binding table that `Studio::shortcut` dispatches from. Missing paths are added behind existing mechanisms: sash deltas, undo-stack `discard`, `key.move`/`clip.move`, and the 2D selection callbacks.

**Tech Stack:** C++17 (RmlUi, GLFW, nlohmann_json, CTest), SolidJS + TypeScript on Deno with happy-dom, CMake.

**Spec:** `docs/superpowers/specs/2026-12-19-design-rules-audit.md`, section "I6 One shortcut table, complete keyboard paths"

## Global Constraints

- "Preserve public C++ APIs and Layer 1 protocol compatibility for downstream hosts." Changes are additive and defaulted; a new protocol field is optional and old peers keep working.
- Layering: `model`, `extensions`, `operators`, the headless domain models, `web_bridge` and `session` stay independent of the RmlUi/GLFW workbench and its renderer modules; `checkWebLayerBoundaries` in `web/scripts/checkRepoContracts.ts` enforces the web layering.
- Strict design tokens: no literal colours or lengths in linted sheets (`deno task check:tokens`, `cmake/CheckDesignTokens.cmake`). New numbers go into `tools/design_tokens/tokens.json` and are regenerated, never typed into a sheet.
- Native and web stay in parity; shared C++, TypeScript and Python fixtures live in `tests/parity/`.
- Conventions: sparse `//` comments that explain a non-obvious why; `PascalCase` types, `snake_case` functions and fields, trailing `_` for private C++ members; `std::string_view` parameters; short error-string fragments without trailing periods.
- From the design rules (`C:\Users\HEQ\Projects\design_rules\README.md`): "Fix causes, not instances. When a rule fails, fix the shared layout, token or renderer logic, not one component with an offset." and "Numbers say what they depend on. A number either follows from profile values through a stated formula, or is marked `chosen: true`."
- The working tree carries a large amount of uncommitted work on `main`. A commit step stages only the files its task names, and is run only if the user has asked for commits.
- Commands: native targets build in `build-dawn` (`cmake --build build-dawn --config Release --target <target>`), the bridge in `_b` (configure either as `CLAUDE.md` and `README.md:1529-1533` state if it is missing); web commands run from `web/`. The `studio` CTest exits 77 (Skipped) without a GPU: a skip is not a pass.

## Review Focus

1. A scene or timeline chord pressed while typing (inspector field, key-strip field, collection filter, quick pick or modal open): the key edits the text and runs no command. Tests in Tasks 1, 3, 6.
2. A user who rebinds or removes a default: its aliases stop working too (`Ctrl+Y` must not redo after Redo is rebound). Tests in Tasks 1, 2.
3. A held key: Delete deletes once, not the next selection after it; a nudge repeats on purpose. Tests in Tasks 3, 6.
4. Escape during a gizmo drag before any commit was sent, with a stale merge key, or against an old host: no unrelated undo step is removed. Tests in Task 5.
5. The same chord with focus elsewhere: `Ctrl+A` on the tab strip still selects tabs, Delete in the timeline still deletes timeline items, arrows in a list still move rows unless a sash has focus, Enter in a 2D path tool still finishes the path. Tests in Tasks 1, 3, 4, 7.

Not planned, by scope: browser-reserved chords the web cannot receive in a tab (`Ctrl+W`, `Ctrl+Tab`, `Ctrl+Shift+Tab`, `Ctrl+Shift+T`, `Ctrl+1`..`Ctrl+9`, `Alt+ArrowLeft`/`Alt+ArrowRight`, `F1`; see `web/src/workbench/editorController.ts:72-84,317-339`), node graph traversal, macOS Cmd mapping, the accessibility tree.

## Decisions and corrections the tasks rest on

- Chords are spelled as `core/extensions/src/portable_preferences.cpp` spells portable ones (`Ctrl+Alt+Shift+Key`, `ArrowLeft`). Native labels drop the `Arrow` prefix; that is the only spelling difference in this fixture.
- Lock hover: `Ctrl+F1` is primary on both frontends, `Ctrl+Alt+H` the alias on both. Both were documented (each frontend's help prints its own label; `README.md:3458-3459` names both), so the tie is broken by `Ctrl+Alt` being AltGr on many Windows layouts.
- Studio's sashes are dock sashes with no keyboard path in the framework. The `keyboard_resize` hook that `examples/notes` passes only resizes stacked view sections, which Studio does not have (`studio_layout.cpp:205-215`, `stacked = false`), so Task 4 adds the dock path in `core/workbench`.
- The uncancellable web drag is the TransformControls gizmo in `web/src/modules/viewport/DocumentSceneLayer.tsx:104-195`, which commits live during the drag. `viewportSelection.ts:238-245` already cancels box select and Ctrl+drag. Native timeline, web timeline, native and web 2D, native 3D and sash pointer drags already cancel on Escape; no tasks for them.
- Timeline nudge uses `,` and `.` (one frame, repeating while held). Plain, Shift, Ctrl and Alt arrows are all taken in the timeline on at least one frontend, and no snap-step quantity exists (drags snap to whole frames), so there is no Shift variant.
- 2D feature focus uses `Ctrl+Arrow`/`Ctrl+Home`/`Ctrl+End` and Enter, the timeline's existing item-focus convention; plain arrows pan and Tab must leave the viewport.
- Fit (`F`) and group (`G`) do not exist: fixture rows with `frontends: "none"`, asserted unbound.

---

### Task 1: Shared fixture and the web keymap test

**Files:**
- Create: `tests/parity/shortcuts.json`, `web/src/protocol/shortcutsFixture.test.ts`
- Modify: `web/src/workbench/shortcutKeys.ts:12-36` (`sceneShortcuts`, `defaults`, `aliases`), `web/src/protocol/layer1Shortcuts.ts:66-112` (switch)

**Interfaces:**
- Produces: the fixture schema below. `kind: "command"` rows are asserted against keymaps; `kind: "interaction"` rows are read by the behavioural test of the task that owns them. Later tasks append rows.

```json
{ "version": 1,
  "rows": [
    { "command": "undo", "ids": { "native": "edit.undo", "web": "edit.undo" }, "chords": { "default": ["Ctrl+Z"] }, "context": "global", "frontends": "both", "kind": "command", "note": "" },
    { "command": "redo", "ids": { "native": "edit.redo", "web": "edit.redo" }, "chords": { "default": ["Ctrl+Shift+Z", "Ctrl+Y"] }, "context": "global", "frontends": "both", "kind": "command", "note": "" },
    { "command": "command_palette", "ids": { "native": "studio.commands", "web": "workbench.action.showCommands" }, "chords": { "default": ["Ctrl+Shift+P", "F1"] }, "context": "global", "frontends": "both", "kind": "command", "note": "The rules' default profile lists Ctrl+P, which Studio binds to Quick Open" },
    { "command": "delete", "ids": { "native": "object.delete", "web": "object.delete" }, "chords": { "default": ["Delete", "Backspace"] }, "context": "scene", "frontends": "both", "kind": "command", "note": "" },
    { "command": "select_all", "ids": { "native": "selection.all", "web": "selection.all" }, "chords": { "default": ["Ctrl+A"] }, "context": "scene", "frontends": "both", "kind": "command", "note": "Selects tabs instead while the tab strip has focus" },
    { "command": "lock_hover", "ids": { "native": "studio.ui.focus-hover", "web": "local.lockHover" }, "chords": { "default": ["Ctrl+F1", "Ctrl+Alt+H"] }, "context": "global", "frontends": "both", "kind": "command", "note": "" },
    { "command": "accessibility_help", "ids": { "native": "studio.ui.accessibility-help", "web": "local.accessibilityHelp" }, "chords": { "default": ["Alt+F1"] }, "context": "global", "frontends": "both", "kind": "command", "note": "" },
    { "command": "accessible_view", "ids": { "native": "studio.ui.accessible-view", "web": "local.accessibleView" }, "chords": { "default": ["Alt+F2"] }, "context": "global", "frontends": "both", "kind": "command", "note": "" },
    { "command": "cancel", "ids": {}, "chords": { "default": ["Escape"] }, "context": "drag", "frontends": "both", "kind": "interaction", "note": "Ends any drag in progress and restores the state before it" },
    { "command": "fit_selection", "ids": {}, "chords": { "default": ["F"] }, "context": "scene", "frontends": "none", "kind": "command", "note": "No fit command exists; the 2D viewport fits only through the host's fit_layer_id" },
    { "command": "group", "ids": {}, "chords": { "default": ["G"] }, "context": "scene", "frontends": "none", "kind": "command", "note": "No group command exists" }
  ] }
```

- [ ] **Step 1: Write the failing tests** in `shortcutsFixture.test.ts`, with the store, live Layer 1 session and `makeKeyEvent` set up as `layer1Shortcuts.test.ts:20-60` does, the fixture read with `Deno.readTextFileSync(new URL("../../../tests/parity/shortcuts.json", import.meta.url))`, and the three accessibility actions registered from the real definitions: `store.registerLocalAction({ ...accessibilityCommands.hover, category: "Accessibility" }, () => {})` (likewise `.help`, `.view`).

```ts
Deno.test("shared parity: shortcuts.json command rows resolve in the web keymap", () => {
  const byKey = shortcutIndex(store, true).byKey;
  for (const row of fixture.rows) {
    assert(["command", "interaction"].includes(row.kind), `${row.command}: unknown kind`);
    if (row.kind !== "command" || row.frontends === "native") continue;
    for (const chord of row.chords.default) {
      if (row.frontends === "none") assertEquals(byKey.get(chord), undefined, `${chord} is bound but the fixture lists it as unbound`);
      else assert(byKey.get(chord)?.some((c) => c.id === row.ids.web), `${row.command}: web keymap has no ${chord} for ${row.ids.web}`);
    }
  }
});
Deno.test("Ctrl+A selects all scene objects once and leaves fields, handled events and rebound aliases alone", () => {
  // handleLayer1KeyDown(Ctrl+A, deps, null) === true; messages == [{ type: "WorkbenchActionInvokeMessage", id: "selection.all" }]
  // target = an <input>: returns false, wasPrevented() === false, no new message
  // event.defaultPrevented = true (the tab strip took it): returns false, no new message
  // store.preferences.keys("local.lockHover", "Ctrl+F1") deep-equals ["Ctrl+F1", "Ctrl+Alt+H"]
  // after store.preferences.setShortcut("local.lockHover", "Ctrl+Shift+F9"): keys(...) deep-equals ["Ctrl+Shift+F9"]
});
```

- [ ] **Step 2: Run** `deno test --allow-read --allow-env src/protocol/shortcutsFixture.test.ts`. Expected: FAIL with `select_all: web keymap has no Ctrl+A for selection.all`.
- [ ] **Step 3: Implement.** In `shortcutKeys.ts` add `["selection.all", "Ctrl+A"]` to `sceneShortcuts`, `["local.lockHover", "Ctrl+F1"]` to `defaults`, and `["local.lockHover", ["Ctrl+Alt+H"]]` to `aliases`. In `handleLayer1KeyDown` add `case "selection.all":` that skips on `event.repeat` and otherwise calls `deps.layer1Sender.invokeAction(id)`.
- [ ] **Step 4: Run** the same command, then `deno task test`, `deno task typecheck`, `deno task lint`, `deno task check:contracts`. Expected: `ok | 2 passed | 0 failed`, then each task exits 0.
- [ ] **Step 5: Commit** (only if the user asked for commits): `git add tests/parity/shortcuts.json web/src/protocol/shortcutsFixture.test.ts web/src/workbench/shortcutKeys.ts web/src/protocol/layer1Shortcuts.ts && git commit -m "Add the shared shortcut fixture and test the web keymap against it"`

### Task 2: Native default-binding table, global rows

**Files:**
- Create: `apps/studio/src/studio_keymap.hpp`, `apps/studio/src/studio_keymap.cpp`, `apps/studio/src/checks/check_shortcuts.cpp`
- Modify: `apps/studio/CMakeLists.txt:15-33` (sources; add `"RMLUI_VISUAL_PARITY_DIR=\"${PROJECT_SOURCE_DIR}/tests/parity\""` beside `RMLUI_VISUAL_PROJECT_FIXTURES`), `apps/studio/src/studio.cpp:1557-1581`, `apps/studio/src/studio_preference_actions.cpp:147-181`, `apps/studio/src/studio_access.cpp:216`, `apps/studio/src/checks/check_harness.hpp:238-281`, `apps/studio/src/studio_check.cpp:742`, `README.md:3458-3459`

**Interfaces:**
- Produces, in `studio_keymap.hpp`:

```cpp
enum class KeyScope { Global, Scene, Timeline };
struct DefaultBinding {
    const char* command;
    int key, mods;      // GLFW key and modifier mask
    KeyScope scope;
    bool repeats;       // false: a held key runs the command once
};
// A command's primary chord comes first and equals its registered label
const std::vector<DefaultBinding>& default_bindings();
std::string chord_label(int key, int mods);              // native spelling, "Ctrl+Shift+Z"
KeyScope default_scope(std::string_view command);         // Global when no row names the command
bool scope_focused(const Studio& studio, KeyScope scope); // Global is always true in this task
// The row this key runs now: chord matches, the command still uses its default, its scope has focus
const DefaultBinding* find_default_binding(const Studio& studio, int key, int mods);
```

- Rows in this task, all `Global`: `edit.undo` Ctrl+Z and `edit.redo` Ctrl+Shift+Z, Ctrl+Y with `repeats = true` (a held undo repeats today); with `repeats = false`, `studio.commands` Ctrl+Shift+P, F1; `studio.ui.accessibility-help` Alt+F1; `studio.ui.accessible-view` Alt+F2; `studio.ui.focus-hover` Ctrl+F1, Ctrl+Alt+H.

- [ ] **Step 1: Write the failing check** `void check_shortcuts(Studio& studio)` (declared in `check_harness.hpp`, called after `check_preferences(studio)` at `studio_check.cpp:742`). It parses `RMLUI_VISUAL_PARITY_DIR "/shortcuts.json"` and, for each `kind == "command"` row whose `context` is `"global"`:
  - `frontends` `native` or `both`: `check(studio.actions.describe(id).has_value(), "Shortcuts: <command> is not a registered action")`; `describe(id)->definition.shortcut == native(chords[0])` or `"Shortcuts: <command> label is not its first fixture chord"`; every chord has a `default_bindings()` row with that `command` and `chord_label(key, mods) == native(chord)` or `"Shortcuts: <command> has no default binding <chord>"`.
  - `frontends` `none`: no `default_bindings()` row has that label, or `"Shortcuts: <chord> is bound but the fixture lists it as unbound"`.
  - Behaviour: after `studio.actions.invoke(add_object_operator)` and `studio.shortcut(GLFW_KEY_Z, GLFW_PRESS, GLFW_MOD_CONTROL)`, `studio.shortcut(GLFW_KEY_Y, GLFW_PRESS, GLFW_MOD_CONTROL)` returns true and `studio.actions.status(redo_action).enabled` is false: `"Shortcuts: Ctrl+Y did not redo"`.
  - Review Focus 2: rebind `edit.redo` to `Ctrl+Shift+F11` the way `check_preferences.cpp` edits a shortcut; after another undo, `studio.shortcut(GLFW_KEY_Y, GLFW_PRESS, GLFW_MOD_CONTROL)` returns false: `"Shortcuts: an alias outlived its rebound default"`. Restore the binding.
- [ ] **Step 2: Run** `cmake --build build-dawn --config Release --target rmlui_visual_studio`. Expected: FAIL to compile, `default_bindings` not declared.
- [ ] **Step 3: Implement.** Add the table and helpers. In `Studio::shortcut` replace the undo, redo, palette and three accessibility branches (`studio.cpp:1557-1581`) with one lookup: `find_default_binding(*this, key, held)`, run through `run_ui_action(row->command)` on `GLFW_PRESS`, or on `GLFW_REPEAT` when `row->repeats`; a matched row always consumes the key. The palette rows keep calling `open_palette()` directly if `run_ui_action` would add the palette to its own command history. Where `preference_shortcut` matches the three accessibility commands while a picker is open, also accept `find_default_binding` so the alias works there. Change the label at `studio_access.cpp:216` to `"Ctrl+F1"`. `README.md:3458-3459`: "`Ctrl+F1` (or `Ctrl+Alt+H`) in Studio and on Web".
- [ ] **Step 4: Run** the build, then `ctest --test-dir build-dawn -C Release -R "^studio$" --output-on-failure`. Expected: `Studio check passed`, `100% tests passed`.
- [ ] **Step 5: Commit** (only if asked): `git add` the files this task names; `git commit -m "Dispatch Studio's default chords from one table checked against the shortcut fixture"`

### Task 3: Native Delete, Backspace and Ctrl+A in the scene scope

**Files:**
- Modify: `core/scene_model/src/scene_model.cpp:458,569`, `apps/studio/src/studio_keymap.cpp`, `core/workbench/include/rmlui_visual/workbench.hpp:385-386` and `core/workbench/src/workbench_regions.cpp:1211-1222`, `modules/viewport/include/rmlui_visual/viewport.hpp:135` and `modules/viewport/src/viewport_module.cpp`, `apps/studio/src/studio_preference_actions.cpp:75-103,147-181`, `apps/studio/src/studio_preferences.cpp:83-102`, `apps/studio/src/checks/check_shortcuts.cpp`

**Interfaces:**
- Consumes: `DefaultBinding`, `KeyScope`, `scope_focused`, `default_scope` from Task 2.
- Produces: `bool Workbench::text_input_focused() const` (its context's focus element is an `Rml::ElementFormControl`); `bool ViewportModule::keyboard_focused() const` (one of its surfaces holds keyboard focus). Both additive.
- Registry labels: `object.delete` gets `"Delete"`, `selection.all` gets `"Ctrl+A"` (the empty fourth field at `scene_model.cpp:458` and `:569`).
- Table rows, scope `Scene`, `repeats = false`: `object.delete` Delete, Backspace; `selection.all` Ctrl+A.
- `scope_focused(studio, KeyScope::Scene)` is true only when `!studio.frame.blocked`, no quick pick is open, no text field has focus in either context, and focus is on the Outliner (`studio.workbench.collection_focused(outliner_view) && !studio.workbench.text_input_focused()`) or on a 3D viewport surface (`!studio.workbench.keyboard_active()` and the viewport module's `keyboard_focused()`). This is how typing conflicts are prevented: a plain-key command never runs while a text field, quick pick or modal owns the keyboard, and an unmatched scope returns false so the key reaches the field.
- Recorder: `key_label(int key, int mods, bool allow_plain = false)` returns labels for unmodified and Shift-only keys (letters, digits, `Delete`, `Backspace`, `,`, `.`) only when `allow_plain`; the recorder passes `default_scope(command) != KeyScope::Global`. `assignable(std::string_view chord, bool scoped)` accepts those labels when `scoped`. `preference_shortcut` looks overrides up with `allow_plain = true` and runs a plain-chord override only when `scope_focused(studio, default_scope(id))`, otherwise returns false.

- [ ] **Step 1: Extend the failing check.** Widen the row filter in `check_shortcuts` to `context` `"global"` or `"scene"`, and add, after `add_four_cubes(studio)`:
  - 3D viewport focused: `studio.shortcut(GLFW_KEY_A, GLFW_PRESS, GLFW_MOD_CONTROL)` returns true and the selection holds four objects (`"Shortcuts: Ctrl+A did not select every object"`); `studio.shortcut(GLFW_KEY_DELETE, GLFW_PRESS, 0)` returns true and none of the four remain (`"Shortcuts: Delete did not delete the selection"`); undo, select one, `GLFW_KEY_BACKSPACE` deletes it. The same Delete with an Outliner row focused (`click_row`).
  - Review Focus 3: `studio.shortcut(GLFW_KEY_DELETE, GLFW_REPEAT, 0)` returns true and the object count is unchanged.
  - Review Focus 1: with an inspector text field focused, and again with `studio.open_palette()` open, Delete and Ctrl+A return false and the object count and selection are unchanged (`"Shortcuts: a scene key ran while typing"`).
  - Review Focus 5: with `studio.workbench.editor_header_focused()`, Ctrl+A leaves the scene selection unchanged; with the timeline rows focused, `studio.shortcut(GLFW_KEY_DELETE, GLFW_PRESS, 0)` returns false.
  - Recorder: binding `object.delete` to `X` through the preferences is accepted and binding `edit.undo` to `X` is refused; with the override, `studio.shortcut(GLFW_KEY_X, GLFW_PRESS, 0)` deletes with the viewport focused and returns false with a text field focused. Restore the binding.
- [ ] **Step 2: Run** the Studio build and `ctest --test-dir build-dawn -C Release -R "^studio$" --output-on-failure`. Expected: FAIL with `Shortcuts: delete label is not its first fixture chord`.
- [ ] **Step 3: Implement** the labels, rows, the two predicates, the `Scene` branch of `scope_focused`, and the recorder rule. Update any test that pins the old empty labels (`grep -rn "Delete Object" tests bindings web/src`).
- [ ] **Step 4: Run** the Studio build and test, then `ctest --test-dir build-dawn -C Release -R "^(scene|operators|workbench_views|boundaries|code_style)$" --output-on-failure` and, from `web/`, `deno task test`. Expected: `Studio check passed`; `100% tests passed`; Deno reports 0 failed.
- [ ] **Step 5: Commit** (only if asked): `git add` the files this task names; `git commit -m "Bind Delete, Backspace and Ctrl+A natively in the scene focus scope"`

### Task 4: Keyboard-operable dock sashes natively

**Files:**
- Create: `web/src/workbench/sashKeys.ts`
- Modify: `core/workbench/include/rmlui_visual/widgets.hpp:78-96`, `core/workbench/src/widgets.cpp:46-89`, `core/workbench/src/workbench_regions.cpp:704-744`, `core/workbench/src/workbench_input.cpp:1049-1117`, `core/workbench/src/default_stylesheet.hpp:211-216`, `web/src/workbench/components/Panel.tsx:147-167`, `tests/parity/shortcuts.json`, `tests/workbench_views_test.cpp`, `apps/studio/src/checks/check_layout.cpp`, `web/src/protocol/shortcutsFixture.test.ts`

**Interfaces:**
- Fixture adds `"steps": { "sash": { "coarse": 10, "fine": 1, "unit": "dp", "chosen": true } }` (the values `Panel.tsx:147-167` already uses) and the row `{ "command": "sash_resize", "ids": {}, "chords": { "default": ["ArrowLeft", "ArrowRight", "ArrowUp", "ArrowDown", "Home", "End"] }, "context": "sash", "frontends": "both", "kind": "interaction", "note": "Arrows along the sash's axis move it one coarse step, with Shift one fine step; Home and End move it to its limits" }`.
- Produces: `void SashController::nudge(std::string_view id, float delta)`, which queues `SashDelta{id, delta, false, false}` for `take_sash_deltas()`; unknown ids are ignored. `web/src/workbench/sashKeys.ts` exports `sashKeyStep = { coarse: 10, fine: 1 } as const`, used by `Panel.tsx`.
- Each `.workbench-sash` element carries `data-sash="<descriptor id>"` and `tab-index: auto`. Focus style, existing token only: `.keyboard-navigation .workbench-sash:focus { background-color: var(--vscode-focusBorder); }`.
- In `Workbench::input`, when the focused element is a sash: `CollectionNavigation::Left`/`Right` on a vertical sash and `Previous`/`Next` on a horizontal one nudge by `step * scale` in the arrow's direction, with the sign a pointer drag that way has; `step` is 10 dp, 1 dp with `input.shift`. `First`/`Last` nudge by minus/plus the frame's extent on that axis and rely on the layout's clamp. Arrows across the axis do nothing. Each press is committed; there is no drag state.

- [ ] **Step 1: Write the failing tests.** In `tests/workbench_views_test.cpp` add case `{"dock sash keyboard resize", dock_sashes_resize_from_the_keyboard}` on the setup of `docked_editors_share_pixel_edges` (`left.width == 152`), steps read from `RMLUI_VISUAL_PARITY_DIR "/shortcuts.json"`: focus the element whose `data-sash` is `sash.primary`; `Right` then `views.dispatch(wb); draw();` gives `left.width == 162` ("an arrow did not move the focused sash one coarse step"); Shift+`Left` gives `161`; `First` then `Left` leaves the width unchanged and above zero ("Home did not stop at the sash's minimum"); `!wb.sash_active()` throughout; `layout.serialize() != saved`. Review Focus 5: with a collection row focused instead, `Right` leaves `left.width` unchanged. In `check_layout.cpp`: focus the primary sash, `press_key(window, GLFW_KEY_RIGHT, 0)`, `draw(studio)`, the primary side bar is 10 dp times scale wider ("Layout: the focused sash ignored the arrow key"). In `shortcutsFixture.test.ts`, a third test `"shared parity: sash key steps match shortcuts.json"`: `assertEquals(sashKeyStep, { coarse: fixture.steps.sash.coarse, fine: fixture.steps.sash.fine })`.
- [ ] **Step 2: Run** `cmake --build build-dawn --config Release --target workbench_views_test` and `ctest --test-dir build-dawn -C Release -R "^workbench_views$" --output-on-failure`. Expected: FAIL with `an arrow did not move the focused sash one coarse step`. The Deno test fails on the missing `sashKeys.ts`.
- [ ] **Step 3: Implement** as the Interfaces block states. Studio needs no wiring: `GlfwInput` already forwards arrows while the workbench has keyboard focus and `studio.cpp:1440` already dispatches sash deltas.
- [ ] **Step 4: Run** the two builds and `ctest --test-dir build-dawn -C Release -R "^(workbench_views|studio|design_tokens_literals)$" --output-on-failure`; from `web/`, `deno test --allow-read --allow-env src/protocol/shortcutsFixture.test.ts` and `deno task check:tokens`. Expected: `100% tests passed`; `ok | 3 passed | 0 failed`; tokens exit 0.
- [ ] **Step 5: Commit** (only if asked): `git add` the files this task names; `git commit -m "Resize dock sashes from the keyboard natively with the web's steps"`

### Task 5: Escape cancels a web gizmo drag

**Files:**
- Modify: `core/web_bridge/src/web_bridge.cpp:1637-1661`, `web/src/protocol/layer1Messages.ts:270-274,643`, `web/src/protocol/layer1Handler.ts:473-474`, `web/src/modules/scene/documentSceneProjection.ts:459`, `web/src/modules/viewport/gizmoUtils.ts:217-298`, `web/src/modules/viewport/DocumentSceneLayer.tsx:104-195`
- Test: `tests/web_bridge_test.cpp`, `web/src/modules/viewport/gizmoUtils.test.ts`, `web/src/protocol/layer1Handler.test.ts`

**Interfaces:**
- Protocol, additive: `WorkbenchUndoRedoMessage.operation` also accepts `"discard"`, with optional `mergeKey?: string`. The host answers with `host.undo ? host.undo->discard(mergeKey) : false`; a refusal's reason is `"Nothing to discard."`. An old host answers `"Unknown undo operation."` and changes nothing, so against it a cancelled drag stays at its last commit, as today.
- `Layer1Sender.discardGesture(mergeKey: string)` sends `{ type: "WorkbenchUndoRedoMessage", operation: "discard", mergeKey }`.
- `transformGestureMergeKey(command: { id: string }, gesture: number): string` returns `` `${command.id}:${gesture}` ``, the format of `set_transform_merge_key` and `timeline_operators.cpp:114-120`. It lives beside `buildLayer1TransformInvoke`.
- `setupGizmoDragHandlers` gains option `onDragCancel?: () => void` and returns `cancel(): void`, which ends the TransformControls drag as `interrupt()` does (`gizmoUtils.ts:294-298`), restores the camera control, and calls `onDragCancel` in place of `onDragEnd`.
- `bindGizmoCancelKey(doc: Document, isDragging: () => boolean, cancel: () => void): () => void` listens for `keydown` in the capture phase; on Escape while dragging it calls `cancel`, `preventDefault()` and `stopPropagation()`, so the Select-tool shortcut does not also fire.

- [ ] **Step 1: Write the failing tests.**
  - `tests/web_bridge_test.cpp`, beside the undo cases at `:594-600`: add an object; send `WorkbenchOperatorInvokeMessage` `object.set_transform` twice with `gesture` 7; send `{"type": "WorkbenchUndoRedoMessage", "operation": "discard", "mergeKey": "object.set_transform:7", "requestId": "r-discard"}`. Check the object's transform equals the one before the first invoke, the result has `done == true`, and a following `"undo"` removes the added object ("discard left the gesture's undo step"). Review Focus 4: a second discard with the same key, and one with `"object.set_transform:8"`, give `done == false`, `reason == "Nothing to discard."`, and the document unchanged.
  - `layer1Handler.test.ts`: `discardGesture("object.set_transform:7")` sends exactly that message, and the outbound validator accepts it.
  - `gizmoUtils.test.ts`, with `createTransformControlsHarness`: after `controls.emit("dragging-changed", true)`, `handlers.cancel()` makes `handlers.isDragging()` false and calls `onDragCancel` once and `onDragEnd` never. `bindGizmoCancelKey`, with the chord read from the fixture's `cancel` row: Escape while dragging calls `cancel` once, leaves the event `defaultPrevented`, and a bubble listener on the document sees nothing; Escape while idle calls nothing and is not prevented. `transformGestureMergeKey({ id: "animation.set_transform" }, 3) === "animation.set_transform:3"`.
- [ ] **Step 2: Run** `cmake --build _b --config Release --target web_bridge_test`, `ctest --test-dir _b -C Release -R "^web_bridge$" --output-on-failure`, and from `web/` `deno test --allow-read --allow-env src/modules/viewport/gizmoUtils.test.ts src/protocol/layer1Handler.test.ts`. Expected: C++ FAIL with `discard left the gesture's undo step`; Deno FAIL on the missing exports.
- [ ] **Step 3: Implement** the Interfaces block. In `DocumentSceneLayer.tsx`: remember the id of the last command `commit` sent in the gesture; `onDragCancel` runs `throttled.cancel()`, clears `changed`, restores the proxy and entry matrices from `projection().get(dragObjectId)`, calls `viewer.layer1Sender.discardGesture(...)` only if a commit was sent in this gesture, and clears `dragObjectId`. Bind `bindGizmoCancelKey(canvas.ownerDocument, handlers.isDragging, handlers.cancel)` and release it in the effect's `onCleanup`.
- [ ] **Step 4: Run** the Step 2 commands, then `ctest --test-dir _b -C Release --output-on-failure` and `deno task test`, `deno task typecheck`, `deno task check:contracts`. Expected: `100% tests passed`; Deno 0 failed.
- [ ] **Step 5: Commit** (only if asked): `git add` the files this task names; `git commit -m "Cancel a web gizmo drag on Escape and discard its undo step"`

### Task 6: Nudge selected timeline keys and clips from the keyboard

**Files:**
- Create: `web/src/modules/timeline/timelineNudge.ts`, `web/src/modules/timeline/timelineNudge.test.ts`
- Modify: `core/timeline_model/include/rmlui_visual/timeline_model.hpp:55` (action ids), `core/timeline_model/src/timeline_controller.cpp:190-228`, `modules/timeline/include/rmlui_visual/timeline.hpp` and `modules/timeline/src/timeline_module.cpp`, `apps/studio/src/studio_keymap.cpp`, `web/src/workbench/shortcutKeys.ts:12-22`, `web/src/modules/timeline/AnimationTracks.tsx:284-315`, `tests/parity/shortcuts.json`, `tests/timeline_test.cpp:46,2366`, `apps/studio/src/checks/check_timeline.cpp`, `apps/studio/src/checks/check_shortcuts.cpp`

**Interfaces:**
- Consumes: `KeyScope::Timeline`, `scope_focused` (Task 2); `key.move` and `clip.move` with `{delta}` on the timeline selection (`timeline_operators.cpp:446`, used by `timeline_view.cpp:1199-1200`); web `animation.moveKeys(ids, delta)` and `moveClips` (`layer1Animation.ts:224-225`), `flicksPerFrame` (`AnimationStrip.tsx:9`).
- Produces: `nudge_earlier_action = "timeline.nudge_earlier"`, title `"Nudge Selection Earlier"`, label `","`, palette order 11; `nudge_later_action = "timeline.nudge_later"`, `"Nudge Selection Later"`, `"."`, order 12. Each moves the selected keys and clips by one frame of the sequence's rate inside one `OperatorGroup`; disabled with `"Select a key or clip first."` when neither is selected or the rate is not exact.
- `bool TimelineModule::keyboard_focused() const`: keyboard focus is inside the pane and not in one of its text fields. `scope_focused(studio, KeyScope::Timeline)` is `!studio.workbench.keyboard_active()` and that predicate. Table rows, scope `Timeline`, `repeats = true`: `GLFW_KEY_COMMA` and `GLFW_KEY_PERIOD`, no modifiers.
- Web: `nudgeSelection(animation: Pick<Animation, "moveKeys" | "moveClips">, selection: { keys: string[]; clips: string[] }, frames: -1 | 1, flicksPerFrame: number): boolean` (the `Pick` is over the type of `layer1Animation.ts`'s returned object). `sceneShortcuts` gains `["timeline.nudge_earlier", ","]` and `["timeline.nudge_later", "."]`; `AnimationTracks.tsx` `keydown` calls `nudgeSelection` when the event matches the binding for that id, read the way `TimelineKeyboard.ts` reads its transport bindings, so a rebinding is honoured.
- Fixture rows: `timeline_nudge_earlier` and `timeline_nudge_later`, ids as above for both frontends, chords `[","]` and `["."]`, `context: "timeline"`, `frontends: "both"`, `kind: "command"`, note `"One frame; repeats while held"`.

- [ ] **Step 1: Write the failing tests.**
  - `tests/timeline_test.cpp`: add both ids to the list at `:46` and `{nudge_earlier_action, "Nudge Selection Earlier", ","}`, `{nudge_later_action, "Nudge Selection Later", "."}` to the table at `:2366`. New case: with one key at `frame(10)` selected, `f.actions.invoke(nudge_later_action)` puts it at `frame(11)` and one undo returns it to `frame(10)`; with a key and a clip selected, one invoke moves both and one undo restores both; with nothing selected `f.actions.status(nudge_later_action).enabled` is false.
  - `check_timeline.cpp`: timeline rows focused and a key selected, `studio.shortcut(GLFW_KEY_PERIOD, GLFW_PRESS, 0)` returns true and the key moved one frame; `GLFW_REPEAT` moves it one more (Review Focus 3); with the key strip's field focused it returns false and the key stays (Review Focus 1). Widen the `check_shortcuts` filter to include `"timeline"`.
  - `timelineNudge.test.ts`: keys `["k1", "k2"]`, `frames = -1`, `flicksPerFrame = 29400000` calls `moveKeys(["k1", "k2"], -29400000)` once and returns true; clips call `moveClips`; `flicksPerFrame = 29400000.5` or an empty selection returns false with no calls.
- [ ] **Step 2: Run** `cmake --build build-dawn --config Release --target timeline_test rmlui_visual_studio`, `ctest --test-dir build-dawn -C Release -R "^(timeline|studio)$" --output-on-failure`, and `deno test --allow-read --allow-env src/modules/timeline/timelineNudge.test.ts src/protocol/shortcutsFixture.test.ts`. Expected: compile FAIL on `nudge_later_action`; Deno FAIL on the missing module and `timeline_nudge_earlier: web keymap has no , for timeline.nudge_earlier`.
- [ ] **Step 3: Implement** the Interfaces block. The actions are not added to `exported_actions[]`: the web moves its own selection with explicit ids, as its drag release does.
- [ ] **Step 4: Run** the Step 2 commands, then `deno task test` and `deno task typecheck`. Expected: `100% tests passed`, `Studio check passed`, Deno 0 failed.
- [ ] **Step 5: Commit** (only if asked): `git add` the files this task names; `git commit -m "Nudge selected timeline keys and clips one frame from the keyboard"`

### Task 7: Focus and select 2D features from the keyboard

**Files:**
- Create: `web/src/modules/viewport2d/viewport2dFocus.ts`, `web/src/modules/viewport2d/viewport2dFocus.test.ts`
- Modify: `modules/viewport2d/src/viewport2d_view.cpp:513-544,652-688`, `web/src/modules/viewport2d/Viewport2DView.tsx:1106-1196` and its `aria-keyshortcuts`, `tests/parity/shortcuts.json`, `tests/viewport2d_test.cpp`, `tests/CMakeLists.txt` (give `viewport2d_test` `RMLUI_VISUAL_PARITY_DIR` as `workbench_views_test` has at `:98`)

**Interfaces:**
- Consumes: native `callbacks.selection(ids, additive)` and `viewport2d_detail::vector_visible`; web `send({ command: "select" | "addSelection", itemId })` (`geometry` is optional on the bridge, `web_bridge.cpp:1781-1786`).
- Candidates are the vector items a click can select, in `state.vectors` order: natively `hit_testable && vector_visible(state, item)`, on the web the predicate `select()` uses at `Viewport2DView.tsx:838`.
- Web: `type FocusMove = "previous" | "next" | "first" | "last"`; `focusTarget(candidates: readonly string[], current: string | undefined, move: FocusMove): string | undefined`; `focusMoveFromKey(event: { key: string; ctrlKey: boolean; metaKey: boolean; altKey: boolean; shiftKey: boolean }): FocusMove | undefined`. Natively the same two decisions as file-local functions in `viewport2d_view.cpp`.
- Keys, both frontends: `Ctrl+ArrowRight`/`Ctrl+ArrowDown` next, `Ctrl+ArrowLeft`/`Ctrl+ArrowUp` previous, `Ctrl+Home` first, `Ctrl+End` last; these no longer pan natively. With the Select tool and no path in progress, Enter selects the focused item and Shift+Enter adds it. Focus does not wrap, and clears on blur or when its item leaves the candidates.
- The focused item's view-space bounding box is stroked with the overlay that draws the box-select marquee, coloured `focusBorder` (`--vscode-focusBorder` on the web); no new token. If the box does not intersect the view, pan so its centre is the view's centre, zoom unchanged.
- Fixture adds rows `viewport2d_focus_feature` (chords `["Ctrl+ArrowRight", "Ctrl+ArrowLeft", "Ctrl+ArrowDown", "Ctrl+ArrowUp", "Ctrl+Home", "Ctrl+End"]`) and `viewport2d_select_feature` (`["Enter", "Shift+Enter"]`), both `context: "viewport2d"`, `frontends: "both"`, `kind: "interaction"`, and:

```json
"viewport2dFocus": { "candidates": ["a", "b", "c"], "cases": [
  { "current": null, "move": "next", "expect": "a" }, { "current": null, "move": "previous", "expect": "c" },
  { "current": "a", "move": "next", "expect": "b" }, { "current": "c", "move": "next", "expect": "c" },
  { "current": "a", "move": "previous", "expect": "a" }, { "current": "b", "move": "first", "expect": "a" },
  { "current": "b", "move": "last", "expect": "c" }, { "current": "gone", "move": "next", "expect": "a" } ] }
```

- [ ] **Step 1: Write the failing tests.**
  - `viewport2dFocus.test.ts`: every fixture case satisfies `focusTarget(candidates, current ?? undefined, move) === expect`; `focusMoveFromKey` maps each `viewport2d_focus_feature` chord to its move and returns undefined for a plain `ArrowRight` and for `Ctrl+Alt+ArrowRight`.
  - `tests/viewport2d_test.cpp`, in the style of the `KI_LEFT` dispatches at `:176-179`: a state with vectors `a`, `x` (not hit-testable), `b`, `c` (its layer hidden), `d`; `keydown` `KI_RIGHT` with `ctrl_key` twice then `KI_RETURN` reports `selection({"b"}, false)` ("keyboard focus did not skip an unselectable feature"); `KI_END` with `ctrl_key` then `KI_RETURN` with `shift_key` reports `({"d"}, true)`; the camera is unchanged by `Ctrl+Right` while the item is in view ("Ctrl+arrow panned the view"). Review Focus 5: with a path tool active and a path in progress, `KI_RETURN` finishes the path and reports no selection.
- [ ] **Step 2: Run** `cmake --build build-dawn --config Release --target viewport2d_test`, `ctest --test-dir build-dawn -C Release -R "^viewport2d$" --output-on-failure`, and `deno test --allow-read --allow-env src/modules/viewport2d/viewport2dFocus.test.ts`. Expected: C++ FAIL with `keyboard focus did not skip an unselectable feature`; Deno FAIL on the missing module.
- [ ] **Step 3: Implement** the Interfaces block on both frontends; add `Control+ArrowLeft Control+ArrowRight Control+Home Control+End` to the canvas's `aria-keyshortcuts`.
- [ ] **Step 4: Run** the Step 2 commands, then `ctest --test-dir build-dawn -C Release -R "^(viewport2d|parity|studio)$" --output-on-failure` and, from `web/`, `deno task test`, `deno task typecheck`, `deno task lint`, `deno task check:tokens`, `deno task build`. Expected: `100% tests passed`; every Deno task exits 0.
- [ ] **Step 5: Commit** (only if asked): `git add` the files this task names; `git commit -m "Focus and select 2D viewport features from the keyboard"`
