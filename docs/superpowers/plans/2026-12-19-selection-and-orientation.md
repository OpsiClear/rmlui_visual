# Selection and Orientation Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Every view projects the one canonical selection (a selected group included), shows the path to it as clickable breadcrumbs, offers a one-click way back, and calls each object by one name.

**Architecture:** Two pure projections of `(document, selection)` are added once per frontend and pinned to one parity fixture: the *marked set with group outlines* (consumed by both 3D renderers) and the *selection path* (consumed by both breadcrumb bars). Renderers and bars only draw what the projections return. The 2D zoom range and content bounds move into the shared 2D model; the Fit commands call the existing model fit. View and command names are asserted against one vocabulary fixture.

**Tech Stack:** C++17 (`core/scene_model`, `core/inspector_model`, `core/model`, `modules/{viewport,viewport2d,timeline}`, `apps/studio`), SolidJS + three.js + Deno tests (`web/`), JSON parity fixtures (`tests/parity/`).

**Spec:** `docs/superpowers/specs/2026-12-19-design-rules-audit.md` — "I10 One selection everywhere, and a way back"

**Rules closed:** `state-single-selection` (must), `state-orientation` (must), `state-direct-links` (should), `state-stable-nouns` (should). Principles: Unity, Movement.

**Verified facts this plan is built on (they differ from the brief):**

- There is no breadcrumb-items field on the wire. `specs/protocol.json` has no breadcrumb entry; `breadcrumbs: []` at `web/src/protocol/editorSessionRelay.ts:39` is web-local group state; the only wire field is per-tab `breadcrumbLabels` (`core/web_bridge/include/rmlui_visual/web_bridge.hpp:78-79`), which captions static actions. The web already receives the document and the selection, so each frontend derives the path locally from the same rule. No protocol change.
- Scene groups do not reach the 2D viewport: `Viewport2DVectorItem` is a flat list with its own `selected` flag (`core/model/include/rmlui_visual/viewport2d_model.hpp:94`). Group projection is 3D only.
- The native 2D view has no toolbar and no registered actions (keys only, `modules/viewport2d/src/viewport2d_view.cpp:652-688`), and no app or test constructs `Viewport2DModule`.
- No native operator creates a `group`; groups arrive through loaded documents and hosts. Tests build them with `Change`.
- Both frontends already say "Preferences" for the menu page and "Settings" for the editor inside it. Camera reset is "Reset View" in both; docking reset is "Reset View Location" in native, the web menu and `README.md:3418`.

**Commands** (referenced by every task):

- Native: `cmake --build build-dawn --config Release --target <target>` then `ctest --test-dir build-dawn -C Release -R "^<name>$" --output-on-failure`. `build-dawn` is the existing tree with Dawn, modules, Studio and tests ON. A passing binary prints `<file>: N cases passed`; GPU tests exit 77 (skipped) without a device.
- Web, from `web/`: `deno test --allow-read --allow-env <file>`; DOM harness: `deno test -A scripts/workbenchViewHarness.ts`.

## Global Constraints

- "Preserve public C++ APIs and Layer 1 protocol compatibility for downstream hosts." Changes are additive and defaulted; a new protocol field is optional and old peers keep working. This plan adds no protocol field.
- Layering: `model`, `extensions`, `operators`, the headless domain models, `web_bridge` and `session` stay independent of the RmlUi/GLFW workbench and its renderer modules; `checkWebLayerBoundaries` in `web/scripts/checkRepoContracts.ts` enforces the web layering.
- Strict design tokens: no literal colours or lengths in linted sheets (`deno task check:tokens`, `cmake/CheckDesignTokens.cmake`). New numbers go into `tools/design_tokens/tokens.json` and are regenerated, never typed into a sheet. This plan needs no new token: bar height is `--size-row`, fit padding is `--space-6`.
- Native and web stay in parity; shared C++, TypeScript and Python fixtures live in `tests/parity/`.
- Conventions: sparse `//` comments that explain a non-obvious why; `PascalCase` types, `snake_case` functions and fields, trailing `_` for private C++ members; `std::string_view` parameters; short error-string fragments without trailing periods.
- From the design rules (`C:\Users\HEQ\Projects\design_rules\README.md`): "Fix causes, not instances. When a rule fails, fix the shared layout, token or renderer logic, not one component with an offset." and "Numbers say what they depend on. A number either follows from profile values through a stated formula, or is marked `chosen: true`."
- The working tree carries a large amount of uncommitted work on `main`. A commit step stages only the files its task names, and is run only if the user has asked for commits.
- No new keyboard chords: every new command is registered for palette and toolbar with an empty shortcut (another plan owns chords).
- Sequencing: Task 5 edits `apps/studio/src/studio.cpp` (also edited by plans I5 and I6); Tasks 6 and 10 edit `web/src/workbench/workbenchStore.ts` (also edited by I8). Do not run those in parallel with them.

## Review Focus

1. **A selected group with nothing to draw** (no children, or every descendant hidden): no outline, no crash, breadcrumbs still show the path. Pinned by fixture case "group without drawables" (Tasks 1, 2) and the hidden-members assertion in Task 3.
2. **A stale selection** (primary deleted by undo or a remote change): nothing marked, path collapses to the root crumb. Pinned by fixture case "stale primary" (Tasks 1, 2).
3. **Activating a crumb during a multi-selection**: the selection becomes exactly that ancestor, not an addition. Pinned by Task 5's check (it starts from two selected cubes) and the `breadcrumbSelection` assertions in Task 2.
4. **Fit with nothing to fit** (no visible layer, a view not yet laid out, a pane narrower than twice the padding): camera unchanged, command disabled, no NaN. Pinned by Task 7's guard cases and Task 8's status.
5. **The outline during a drag**: members move before the document does, and the box must follow them. Pinned by the refit assertion in Task 4.

---

### Task 1: Selection fixture and headless native projections

**Files:**
- Create: `tests/parity/selection_cases.json`
- Modify: `core/scene_model/include/rmlui_visual/scene_model.hpp`, `core/scene_model/src/scene_model.cpp`
- Modify: `core/inspector_model/include/rmlui_visual/inspector_model.hpp`, `core/inspector_model/src/inspector_model.cpp:194-207`
- Test: `tests/parity_test.cpp` (next to `viewport2d_cases`, `:327`)

**Interfaces:**
- Produces (fixture): `{ roots, objects, cases[] }`. `objects` uses the web `DocumentObjectJson` shape `{id, type, parent, children, properties}`. Each case is `{ name, selected: string[], primary: string, marked: string[], outlines: [{group, members}], path: [{id, label}] }`.
- Produces (C++, `scene_model.hpp`):
  ```cpp
  struct SelectionOutline { std::string group; std::vector<std::string> members; };
  struct SelectionProjection { std::vector<std::string> marked; std::vector<SelectionOutline> outlines; };
  SelectionProjection project_selection(const Document& document, const Selection& selection);
  ```
- Produces (C++, `inspector_model.hpp`):
  ```cpp
  struct SelectionPathItem { std::string id, label; };
  inline constexpr auto selection_root_label = "Scene";
  std::string object_title(const Document& document, std::string_view id);
  std::vector<SelectionPathItem> selection_path(const Document& document, const Selection& selection);
  ```

**Rules the fixture fixes for both frontends:** `marked` = every non-`group` object that is selected or has a selected `group` ancestor, in document pre-order. `outlines` = one per selected group that has at least one member, in pre-order of the group; `members` = that group's non-group descendants at any depth, in pre-order. Only `group` propagates; a selected box does not mark its children. `path` = root item `{id: "", label: "Scene"}`, then the primary's ancestors from the root down, then the primary; just the root when the primary is empty or not in the document. A label is the `name` property when it is a non-empty string, else the id.

- [ ] **Step 1: Write the fixture.** Scene (roots `car`, `lamp`): `car` (group, name "Car") holds `body` (box) which holds `badge` (box, name "Badge"); `car` also holds `wheels` (group, name "Wheels") with `wheel-1` (box) and `wheel-2` (box, name `""`), and `spare` (group, no children); `lamp` (box). Cases:

  | name | selected | primary | marked | outlines | path labels |
  | --- | --- | --- | --- | --- | --- |
  | group marks every descendant | car | car | body, badge, wheel-1, wheel-2 | car: body, badge, wheel-1, wheel-2 | Scene, Car |
  | nested group | wheels | wheels | wheel-1, wheel-2 | wheels: wheel-1, wheel-2 | Scene, Car, Wheels |
  | a box marks only itself | body | body | body | none | Scene, Car, body |
  | empty name falls back to the id | wheel-2 | wheel-2 | wheel-2 | none | Scene, Car, Wheels, wheel-2 |
  | outer and inner group | car, wheels | wheels | body, badge, wheel-1, wheel-2 | car: all four; wheels: wheel-1, wheel-2 | Scene, Car, Wheels |
  | group without drawables | spare | spare | none | none | Scene, Car, spare |
  | empty selection | none | `""` | none | none | Scene |
  | stale primary | gone | gone | none | none | Scene |

- [ ] **Step 2: Write the failing test** `selection_cases` in `tests/parity_test.cpp`: build a `Document` from the fixture with `Change().create(...)` / `create_child(...)` in `roots`/`children` order (only `name` needs carrying over, as `object_name_property`), then per case `Selection selection; selection.replace(selected, primary);` and

  ```cpp
  const auto projected = project_selection(document, selection);
  check(Json(projected.marked) == item.at("marked"), name + ": marked");
  // outlines compared as [{group, members}] in order; path compared as [{id, label}] in order
  check(selection_path(document, selection).front().label == std::string(selection_root_label), name + ": root");
  ```

- [ ] **Step 3: Run it and see it fail.** Target `parity_test`. Expected: the build fails, `project_selection` and `selection_path` undeclared.
- [ ] **Step 4: Implement `project_selection`** in `scene_model.cpp` as one `document.preorder()` walk that carries the stack of selected-group ancestors. Ignore selected ids the document does not contain.
- [ ] **Step 5: Implement `object_title` and `selection_path`** in `inspector_model.cpp`, and make `outliner_rows` (`:200-202`) call `object_title`. This adopts the web rule (`web/src/protocol/documentStore.ts:356`): an empty `name` now shows the id in the native outliner, where it showed an empty title.
- [ ] **Step 6: Run and see it pass.** CTest `parity` → `parity_test: N cases passed`; also CTest `inspector` and `scene` stay green.
- [ ] **Step 7: Commit** (only if asked): `git add tests/parity/selection_cases.json tests/parity_test.cpp core/scene_model core/inspector_model` · `Project group selection and the selection path from one fixture`

### Task 2: Web projections against the same fixture

**Files:**
- Modify: `web/src/modules/scene/documentSceneProjection.ts:131-150`
- Create: `web/src/protocol/selectionPath.ts`, `web/src/protocol/selectionPath.test.ts`
- Modify: `web/src/protocol/documentStore.ts:351-356` (use `objectTitle`)
- Test: `web/src/modules/scene/documentSceneProjection.test.ts`

**Interfaces:**
- Consumes: `tests/parity/selection_cases.json` (Task 1), loaded as `viewport2dCamera.test.ts` loads its fixture (`Deno.readTextFileSync(new URL("../../../../tests/parity/…", import.meta.url))`).
- Produces (`documentSceneProjection.ts`): `ProjectedDocumentObject.selected` now means *drawn selected* (selected, or under a selected group); new field `outlineIds: readonly string[]` (selected group ancestors, outermost first); `interface SelectionOutline { id: string; memberIds: string[] }`; `selectionOutlines(items: readonly ProjectedDocumentObject[]): SelectionOutline[]` (visible members only; an outline without members is omitted). `primary` is unchanged.
- Produces (`selectionPath.ts`): `interface SelectionPathItem { id: string; label: string }`; `const SELECTION_ROOT_LABEL = "Scene"`; `objectTitle(object: DocumentObjectJson): string`; `selectionPath(objects: Readonly<Record<string, DocumentObjectJson>>, primaryId: string | undefined): SelectionPathItem[]`; `breadcrumbSelection(itemId: string): { primary: string | undefined; ids: string[] }` (what activating a path item selects: exactly that item, or nothing for the root).

- [ ] **Step 1: Write the failing tests.** `Deno.test("projectDocumentScene marks a selected group's descendants and yields its outline, as the shared fixture expects", …)`: per case call `projectDocumentScene` with the fixture's `roots`/`objects`, `selectedIds: new Set(selected)`, `primaryId: primary || undefined` (other inputs as the test at `:42` passes them) and assert `items.filter((o) => o.selected).map((o) => o.id)` equals `marked` and `selectionOutlines(items)` equals `outlines` mapped to `{ id: group, memberIds: members }`. `Deno.test("selectionPath walks from the scene root to the primary, as the shared fixture expects", …)` asserts `selectionPath(objects, primary || undefined)` equals `path` per case, `breadcrumbSelection("car")` equals `{ primary: "car", ids: ["car"] }` and `breadcrumbSelection("")` equals `{ primary: undefined, ids: [] }`.
- [ ] **Step 2: Run and see them fail.** `deno test --allow-read --allow-env src/modules/scene/documentSceneProjection.test.ts src/protocol/selectionPath.test.ts` → type error, `selectionOutlines` not exported and `selectionPath.ts` missing.
- [ ] **Step 3: Implement.** Thread the outline-id list through the existing `visit(id, parentWorld, parentVisible)` recursion; do not add a second walk. `selectionPath` guards against a parent cycle by stopping at a repeated id.
- [ ] **Step 4: Run and see them pass**, then `deno task check:contracts` (layering: `protocol` must not import `modules/scene`).
- [ ] **Step 5: Commit** (only if asked): `git add web/src/modules/scene/documentSceneProjection.ts web/src/modules/scene/documentSceneProjection.test.ts web/src/protocol/selectionPath.ts web/src/protocol/selectionPath.test.ts web/src/protocol/documentStore.ts` · `Project group selection and the selection path`

### Task 3: Native 3D viewport draws the group projection

**Files:**
- Modify: `modules/viewport/src/scene_collector.cpp:134,358-366`, `modules/viewport/src/scene_renderer_impl.hpp:87`, `modules/viewport/src/scene_renderer.cpp:203`
- Test: `tests/viewport_test.cpp` (after `hides_subtree_when_ancestor_visible_false`, `:3346`)

**Interfaces:**
- Consumes: `project_selection` (Task 1); `selected_color` (`scene_shaders.hpp:33`); `Drawn{id, world, bounds}`; `upload_cpu_lines`.
- Produces: no public API. `Impl` gains `GpuLineSet selection_box` (the 12 edges of the unit cube, uploaded once beside `grid`).

- [ ] **Step 1: Write the failing test.**

  ```cpp
  {"selecting_a_group_tints_descendants_and_outlines_their_bounds", [] {
      CanonicalScene s;
      const auto at = [](double x) { return Properties{{object_transform_property, Transform{{x, 0, 0}, {0, 0, 0}, {1, 1, 1}}}}; };
      s.add("grp-1", group_object_type);
      s.add("cube-1", cube_object_type, at(-1.5), "grp-1");
      s.add("cube-2", cube_object_type, at(1.5), "grp-1");
      const auto left = project(face_on(), {-1.5, 0, 0}), right = project(face_on(), {1.5, 0, 0});
      const auto tinted = [&](const Position& p) { const auto c = s.target.at(p); return c[2] > c[0] + 30; };
      const auto outline = [](const Pixel& p) { return near(p, 0x72, 0xa4, 0xdc, 6); };
      s.selection.select("cube-1");
      s.render_face_on();
      check(tinted(left) && !tinted(right) && !s.any_matching(outline), "A leaf selection tinted a sibling or drew an outline");
      s.selection.select("grp-1");
      s.render_face_on();
      check(tinted(left) && tinted(right), "A selected group did not tint every descendant");
      check(background(s.center()) && s.any_matching(outline), "A selected group has no bounds outline");
      s.document.apply(Change().set("cube-1", object_visible_property, false).set("cube-2", object_visible_property, false));
      s.render_face_on();
      check(!s.any_matching(outline), "A group with nothing drawn kept its outline");
      check_no_device_errors();
  }},
  ```

- [ ] **Step 2: Run and see it fail.** Target `viewport_test`, CTest `viewport`. Expected: "A selected group did not tint every descendant".
- [ ] **Step 3: Implement in `collect()`.** Call `project_selection` once per collection unless `pass == Pass::CleanCapture`; replace `selection.contains(id)` at `:358` with membership in its `marked`. After the object loop, for each outline take the union of its drawn members' world-space boxes (the eight corners of `Drawn.bounds` through `Drawn.world`) and push one `selection_box` line draw scaled and translated to that box, unlit in `selected_color`, through the existing depth-tested line pipeline. Skip an outline with no drawn member. Set `selection_drawn` when an outline is drawn. Picking is untouched.
- [ ] **Step 4: Run and see it pass.** CTest `viewport` → `viewport_test.cpp: N cases passed`.
- [ ] **Step 5: Commit** (only if asked): `git add modules/viewport/src/scene_collector.cpp modules/viewport/src/scene_renderer_impl.hpp modules/viewport/src/scene_renderer.cpp tests/viewport_test.cpp` · `Tint a selected group's descendants and outline their bounds`

### Task 4: Web 3D viewport draws the group projection

**Files:**
- Modify: `web/src/modules/viewport/layer1/renderers.ts:19`, `web/src/modules/viewport/DocumentSceneLayer.tsx`, `web/src/modules/viewport/viewportSelection.ts` (`beginMove`'s `preview()`)
- Test: `web/src/modules/viewport/layer1/renderers.test.ts`

**Interfaces:**
- Consumes: `selectionOutlines`, `outlineIds` (Task 2). Tinting needs no change: renderers already read `item.selected`.
- Produces (`renderers.ts`): `export const SELECTION_TINT`; `createSelectionOutline(): THREE.LineSegments` (unit box edges, `SELECTION_TINT`, hidden, never raycast, no `userData.documentObjectId`); `fitSelectionOutline(outline: THREE.LineSegments, members: readonly THREE.Object3D[]): boolean` (fits to the members' world box; hides and returns `false` when there is none).

- [ ] **Step 1: Write the failing test** `Deno.test("a group outline boxes its members, follows them when they move, and is never picked", …)`: two `THREE.Mesh(new THREE.BoxGeometry(1, 1, 1))` at `x = -1.5` and `x = 1.5`; after `fitSelectionOutline(outline, [a, b])` assert `true`, `outline.visible`, and `new THREE.Box3().setFromObject(outline)` spans `(-2, -0.5, -0.5)` to `(2, 0.5, 0.5)` within `1e-6`; move `b` to `x = 3.5`, refit, assert `max.x` is `4`; a `THREE.Raycaster` through the box returns no hit on `outline`; the material colour hex is `72a4dc`; `fitSelectionOutline(outline, [])` returns `false` and hides it.
- [ ] **Step 2: Run and see it fail.** `deno test --allow-read --allow-env src/modules/viewport/layer1/renderers.test.ts` → `createSelectionOutline` not exported.
- [ ] **Step 3: Implement the two functions.**
- [ ] **Step 4: Wire `DocumentSceneLayer`.** Keep `outlines: Map<string, THREE.LineSegments>` keyed by group id in the same `THREE.Group` as the entries. One `refitOutlines()` creates, fits and disposes them from `selectionOutlines(projection())` and each member's entry object. Call it at the end of the projection effect, in the gizmo `change()` handler, and from the drag `preview()` through a new optional `onPreview?: () => void` on the surface type `viewportSelection.ts` exports.
- [ ] **Step 5: Run and see it pass**, then `deno task typecheck`.
- [ ] **Step 6: Commit** (only if asked): `git add web/src/modules/viewport/layer1/renderers.ts web/src/modules/viewport/layer1/renderers.test.ts web/src/modules/viewport/DocumentSceneLayer.tsx web/src/modules/viewport/viewportSelection.ts` · `Outline a selected group's bounds in the 3D viewport`

### Task 5: Studio places selection breadcrumbs

**Files:**
- Modify: `apps/studio/src/studio_host.hpp:86` (constant), `apps/studio/src/studio.cpp:1047` (`dispatch`), `apps/studio/src/studio.cpp:1418-1422` (placement)
- Test: `apps/studio/src/checks/check_scene.cpp`, declared in `apps/studio/src/checks/check_harness.hpp:254`, called from `apps/studio/src/studio_check.cpp:433`

**Interfaces:**
- Consumes: `selection_path` (Task 1); `Workbench::place_breadcrumbs`, `take_breadcrumb_activation`, `hide_breadcrumbs` (`core/workbench/include/rmlui_visual/workbench.hpp:350-352`); `breadcrumb_control_id` (`widgets.hpp`).
- Produces: `inline constexpr auto selection_breadcrumbs_mount = "studio.selection";`

- [ ] **Step 1: Write the failing check** `void check_selection_breadcrumbs(Studio& studio)`: `add_four_cubes`; create `group-1` with `studio.document.apply(Change().create("group-1", group_object_type, {}))` and parent `cube-1` to it with `studio.operators.run(set_parent_operator, …)` (as `tests/viewport_test.cpp:1280`); `studio.selection.replace({"cube-1", "cube-2"}, "cube-1")`; `draw(studio)`. With `crumb(id)` = `studio.workbench.bounds(breadcrumb_control_id(selection_breadcrumbs_mount, id))` assert: `crumb("")`, `crumb("group-1")` and `crumb("cube-1")` have positive width, in that left-to-right order, and `crumb("").y` is at or below the toolbar's bottom and above the viewport pane. `click(studio, crumb("group-1"))` → `studio.selection.objects() == {"group-1"}` and primary `group-1`; after `draw`, `crumb("cube-1")` has zero width. `click(studio, crumb(""))` → the selection is empty and the bar still shows the root crumb. End with `expect_idle`.
- [ ] **Step 2: Run and see it fail.** Target `rmlui_visual_studio`, CTest `studio`. Expected: the first width assertion fails (no bar is placed).
- [ ] **Step 3: Implement.** After the toolbar line (`:1421`): when not `layout_ui.zen`, map `selection_path(document, selection)` to `BreadcrumbItem{id, label}` and call `place_breadcrumbs(selection_breadcrumbs_mount, {editor.x, editor.y + toolbar, editor.width, design_metric(body, "--size-row") * frame.scale}, items)`; add the returned height to the offset used for `view_bounds`. In zen mode call `hide_breadcrumbs`. In `dispatch`: `if (const auto crumb = workbench.take_breadcrumb_activation(selection_breadcrumbs_mount)) selection.select(*crumb);` (an empty id clears, which is the root crumb's meaning).
- [ ] **Step 4: Run and see it pass.** CTest `studio` exits 0.
- [ ] **Step 5: Commit** (only if asked): `git add apps/studio/src/studio_host.hpp apps/studio/src/studio.cpp apps/studio/src/studio_check.cpp apps/studio/src/checks/check_scene.cpp apps/studio/src/checks/check_harness.hpp` · `Show the selection path as breadcrumbs`

### Task 6: Web breadcrumbs are buttons fed by the selection path

**Files:**
- Modify: `web/src/workbench/editorController.ts:515-518,545-546` (and wherever `setGroupBreadcrumbs` is surfaced on the store)
- Modify: `web/src/workbench/components/WorkbenchEditorArea.tsx:109-152`
- Modify: `web/src/modules/viewport/viewportSelection.ts`, `web/src/modules/viewport/ViewerToolbar.tsx:67`
- Create: `web/src/modules/viewport/viewportBreadcrumbs.ts`
- Test: `web/src/workbench/views/workbenchViews.test.tsx` (beside the breadcrumb assertions at `:1382-1389`)

**Interfaces:**
- Consumes: `selectionPath` (Task 2); `BreadcrumbItem` (`web/src/workbench/types.ts:53-57`).
- Produces (store): `setEditorBreadcrumbs(tabId: string, items: readonly BreadcrumbItem[]): void`; `editorBreadcrumbs(tabId: string): readonly BreadcrumbItem[]`; `activateEditorBreadcrumb(tabId: string, itemId: string): void`; `onEditorBreadcrumb(listener: (tabId: string, itemId: string) => void): () => void`. Held in a signal outside `change(...)`, so it never enters the editor-session relay or saved layout.
- Produces (`viewportSelection.ts`): `applySelection(viewer, primary: string | undefined, ids: string[]): void`, the two lines `select` already runs (`store.setSelection` then `layer1Sender.updateSelection`), now shared.
- Produces: `useViewportBreadcrumbs(viewer): void`, called beside `useViewportTools`. It sets the crumbs of tab `"viewer3d"` from `selectionPath(documentStore.objects(), documentStore.selectedObjectId())` and, on activation for that tab, calls `applySelection(viewer, primary, ids)` with the result of `breadcrumbSelection(itemId)` (Task 2).

- [ ] **Step 1: Write the failing test** `Deno.test("selection breadcrumbs are buttons that report the activated ancestor", …)`, mounted as the test holding `:1382` mounts its editor area, with `tab` the group's active tab id:

  ```ts
  store.setEditorBreadcrumbs(tab, [{ id: "", label: "Scene" }, { id: "car", label: "Car" }, { id: "body", label: "body" }]);
  const picked: string[] = [];
  const off = store.onEditorBreadcrumb((at, id) => at === tab && picked.push(id));
  const crumbs = [...host.querySelectorAll<HTMLButtonElement>('nav[aria-label="Breadcrumbs"] button')];
  assert.deepEqual(crumbs.map((item) => item.textContent), ["Scene", "Car", "body"]);
  assert.equal(crumbs[2].getAttribute("aria-current"), "location");
  assert.equal(host.querySelector('nav[aria-label="Breadcrumbs"] .workbench-breadcrumb-label'), null);
  crumbs[1].click();
  crumbs[0].click();
  assert.deepEqual(picked, ["car", ""]);
  off();
  store.setEditorBreadcrumbs(tab, []);
  assert.equal(host.querySelector('nav[aria-label="Breadcrumbs"] button'), null);
  ```

- [ ] **Step 2: Run and see it fail.** `deno test -A scripts/workbenchViewHarness.ts` → `store.setEditorBreadcrumbs is not a function`.
- [ ] **Step 3: Implement the store API** with the listener pattern of `onEditorFocus` (`:515-518`).
- [ ] **Step 4: Render buttons.** In `WorkbenchEditorArea.tsx` the host crumbs are `props.group.breadcrumbs` when non-empty, else `store.editorBreadcrumbs(selected())`. Each renders as `<button type="button" class="workbench-breadcrumb-action" title={item.label}>` with the icon and `IconLabel` the span had, `aria-current="location"` on the last, and `onClick` calling `activateEditorBreadcrumb(selected(), item.id)`. The span branch (`:136-150`) goes away; `.workbench-breadcrumbs button` already styles it, so no sheet changes. The `crumbs` and `compact` memos (`:70-77`) are unchanged.
- [ ] **Step 5: Add `applySelection` and `useViewportBreadcrumbs`**, and call the hook in `ViewerToolbar.tsx` beside `useViewportTools`.
- [ ] **Step 6: Run and see it pass**, then `deno task typecheck` and `deno task check:contracts`.
- [ ] **Step 7: Commit** (only if asked): `git add web/src/workbench/editorController.ts web/src/workbench/components/WorkbenchEditorArea.tsx web/src/workbench/views/workbenchViews.test.tsx web/src/modules/viewport/viewportSelection.ts web/src/modules/viewport/viewportBreadcrumbs.ts web/src/modules/viewport/ViewerToolbar.tsx` · `Clickable selection breadcrumbs`

### Task 7: One 2D zoom range and content bounds in the shared model

**Files:**
- Modify: `core/model/include/rmlui_visual/viewport2d_model.hpp:36-40`, `core/model/src/viewport2d_model.cpp:182-214`
- Modify: `web/src/modules/viewport2d/viewport2dCamera.ts:110,149`
- Modify: `tests/parity/viewport2d_cases.json`
- Test: `tests/viewport2d_model_test.cpp`, `tests/parity_test.cpp:327-356`, `web/src/modules/viewport2d/viewport2dCamera.test.ts`

**Interfaces:**
- Produces (C++): `inline constexpr double viewport2d_min_zoom = 1e-6, viewport2d_max_zoom = 1e6;` (chosen: the range the web already clamps to); `std::optional<Viewport2DBounds> viewport2d_content_bounds(const Viewport2DState& state);` (union of visible layers with positive size, each `{0, 0, width * pixel_size, height * pixel_size}`). `zoom_at` and `fit_bounds` clamp to the range; signatures unchanged.
- Produces (TS): `VIEWPORT2D_MIN_ZOOM`, `VIEWPORT2D_MAX_ZOOM` replacing the literals; `contentBounds(state: Pick<Viewport2DState, "layers">): WorldBounds | undefined`; `fitToContent(camera, state, width, height, padding): Viewport2DCamera` (returns the same camera when there is nothing to fit).
- Produces (fixture, new top-level keys): `"zoomRange": [1e-6, 1e6]`, `"contentBounds": { "minX": 0, "minY": 0, "maxX": 736, "maxY": 640 }`, `"fitToContent": { "viewDimensions": [800, 688], "padding": 24, "rotationDeg": 0, "expected": { "centerX": 368, "centerY": 320, "zoom": 1 } }`.

- [ ] **Step 1: Write the failing tests.** `viewport2d_model_test.cpp`, case `zoom_and_fit_stay_inside_the_shared_range`: 200 × `zoom_at(50, 40, 100, 80, 1.25)` from the default camera ends at exactly `viewport2d_max_zoom`; 400 × factor `0.8` ends at exactly `viewport2d_min_zoom`; `fit_bounds({0, 0, 1e-9, 1e-9}, 100, 80)` gives `viewport2d_max_zoom`. Case `content_bounds_cover_visible_layers`: layers 100×50 at pixel size 2, 400×10 hidden, 30×300 → `{0, 0, 200, 300}`; no visible layer → `nullopt`. `parity_test.cpp` `viewport2d_cases`: the two constants equal `zoomRange`; `viewport2d_content_bounds` of the fixture layer equals `contentBounds`; fitting it into `viewDimensions` with `padding` at `rotationDeg` gives `expected` within `1e-9`. `viewport2dCamera.test.ts`, `Deno.test("fit to content matches the shared fixture and leaves the camera alone when there is nothing to fit", …)`: the same three fixture assertions, plus `fitToContent` returns the identical camera for `{ layers: [] }`, for a `40 × 40` view with padding `24`, and for a `0 × 0` view; and at `rotationDeg: 90` in a `688 × 800` view the zoom is `1` within `1e-9`.
- [ ] **Step 2: Run and see them fail.** Targets `viewport2d_model_test`, `parity_test`; `deno test --allow-read --allow-env src/modules/viewport2d/viewport2dCamera.test.ts`. Expected: undeclared `viewport2d_max_zoom`; `fitToContent` not exported.
- [ ] **Step 3: Implement** both sides. The existing case `tiny_zoom_does_not_commit_nonfinite_camera` (`:72`) must still pass: a non-finite centre is still refused after clamping.
- [ ] **Step 4: Run and see them pass.** CTest `viewport2d_model` and `parity`; the Deno file.
- [ ] **Step 5: Commit** (only if asked): `git add core/model/include/rmlui_visual/viewport2d_model.hpp core/model/src/viewport2d_model.cpp tests/viewport2d_model_test.cpp tests/parity_test.cpp tests/parity/viewport2d_cases.json web/src/modules/viewport2d/viewport2dCamera.ts web/src/modules/viewport2d/viewport2dCamera.test.ts` · `Share the zoom range and content bounds`

### Task 8: "Fit to Content" in both 2D viewports

**Files:**
- Modify: `web/src/modules/viewport2d/Viewport2DView.tsx:1211-1233`
- Modify: `modules/viewport2d/include/rmlui_visual/viewport2d.hpp`, `modules/viewport2d/src/viewport2d_view.cpp:225-234`, `modules/viewport2d/src/viewport2d_module.cpp:14-44`
- Test: `web/src/workbench/views/workbenchViews.test.tsx:1342-1351`, `tests/viewport2d_test.cpp` (in the style of the view built at `:239`)

**Interfaces:**
- Consumes: `fitToContent`, `contentBounds`, `viewport2d_content_bounds` (Task 7); token `--space-6` (24dp) read as `parseFloat(DESIGN_METRIC_TOKENS["--space-6"])` on web (pattern `overviewGeometry.ts:1-8`) and `design_metric(element, "--space-6")` natively.
- Produces (web): toolbar tool `{ id: "fit", label: "Fit to Content", icon: "fit_screen", ...command }` after `in` in `zoomTools`, `enabled` only with content; palette action `local.viewport2d.fitContent`, title "Fit to Content", category "Viewport", keywords "zoom all home", no shortcut, registered with `store.registerLocalAction` while this view is the active editor's view (the condition `ownsHole` uses, `:200`) and removed on cleanup.
- Produces (native): `bool Viewport2DView::fit_content();` (additive; `true` when the camera changed; it goes through `camera_changed()`, so a host's sticky `fit_layer_id` is released as for any manual camera). Action `viewport2d.fitContent`, title "Fit to Content", category "Viewport", placements `{"palette", 4, 0}` and `{"viewport2d.tools", 0, 0}`, `toolbar = {ToolbarRole::Command, ""}`, registered in `Viewport2DModule::attach` when `context.actions` is set and removed in `detach`; enabled only with content.

- [ ] **Step 1: Write the failing tests.** Web: in the 2D toolbar test, with no host tool list (`store.setToolbarTools({})`, as at `:1368`), `labels()` holds `"Zoom out", "Actual size", "Zoom in", "Fit to Content"` in that order, `button("Fit to Content").getAttribute("role")` matches the other command tools, and `store.describeAction("local.viewport2d.fitContent")?.definition.title === "Fit to Content"`. Native: one 736×640 layer at pixel size 1, `view.place({0, 0, 800, 688})`, a `KI_ADD` keydown changes the zoom, then `check(view.fit_content(), …)` and the camera is centre `(368, 320)`, zoom `1` within `1e-9`, the camera callback fired, `view.state().fit_layer_id.empty()`; after `set_state` with no layers `fit_content()` returns `false` and the camera is unchanged.
- [ ] **Step 2: Run and see them fail.** `deno test -A scripts/workbenchViewHarness.ts` → no button "Fit to Content". Target `viewport2d_test` → `fit_content` is not a member.
- [ ] **Step 3: Implement the web tool and palette action**; the tool runs `changeCamera(fitToContent(camera(), props.state, width, height, padding))`. The label lists asserted at `:1342` and `:1351` may gain the new tool: update the expected arrays, do not reorder tools to preserve them.
- [ ] **Step 4: Implement `fit_content()` and the module action.** Padding is in the units `fit_layer()` passes (`view_width()`, `view_height()`). The host's sticky fit (`fit_layer()`) keeps zero padding.
- [ ] **Step 5: Run and see them pass.** DOM harness; CTest `viewport2d`.
- [ ] **Step 6: Commit** (only if asked): `git add web/src/modules/viewport2d/Viewport2DView.tsx web/src/workbench/views/workbenchViews.test.tsx modules/viewport2d tests/viewport2d_test.cpp` · `feat(viewport2d): Fit to Content command`

### Task 9: "Fit Timeline to Range" in both timelines

**Files:**
- Modify: `modules/timeline/include/rmlui_visual/timeline.hpp:21-23`, `modules/timeline/src/timeline_view.hpp:180`, `modules/timeline/src/timeline_view.cpp:41-52,322-336,624-630`, `modules/timeline/src/timeline_module.cpp:46-82`
- Create: `web/src/modules/timeline/frameNavigation.ts`, `web/src/modules/timeline/frameNavigation.test.ts`
- Modify: `web/src/modules/timeline/AnimationTracks.tsx:93-95,262,276,362`, `web/src/modules/timeline/AnimationEditor.tsx:72-128`
- Test: `tests/timeline_test.cpp` (function beside `navigation_keeps_the_ruler_in_step`, `:3869`; registered at `:6383`)

**Interfaces:**
- Produces (native): `inline constexpr auto fit_range_action = "timeline.fit_range";`; `void TimelineView::fit_range();` (sets `fit_pending_`, so the existing auto-fit at `timeline_view.cpp:1685-1694` runs once more); toolbar button `icon_button("timeline-fit", "fit", text("Fit Timeline to Range"), fit_glyph)` with `constexpr auto fit_glyph = "$(fit_screen)";`, handled in `apply()` as command `"fit"`; action registered with `registry.add` in `add_menu_actions`, title "Fit Timeline to Range", category "Timeline", palette placement in the group the transport actions use, no shortcut, enabled when a sequence is shown.
- Produces (web): `createFrameNavigation(grid: Accessor<FrameGrid>, width: Accessor<number>): { view: Accessor<FrameView>; navigate(next: FrameView): void; fit(): void }`, replacing the `navigation` signal and `view` memo in `AnimationTracks.tsx:93-95` (`navigate` where `setView(x)` was, `fit()` where `setView(undefined)` was). `AnimationEditor` owns the navigation, passes it to `AnimationTracks` as a prop, adds `<TransportButton label="Fit Timeline to Range" icon="fit_screen" run={navigation.fit} />` after "Add Clip", and registers palette action `local.timeline.fitRange` (title as the label, category "Timeline", no shortcut) with cleanup.

- [ ] **Step 1: Write the failing tests.** Native `fit_timeline_to_range_restores_the_fitted_view`: set up as `navigation_keeps_the_ruler_in_step` does, record `fitted = f.rows().view()`, zoom with `f.wheel(f.rows(), {300, 30}, -2, Rml::Input::KM_CTRL)`, then `f.click_button("Fit Timeline to Range"); f.settle();` and check `scale_x` and `origin.x` of rows and ruler equal `fitted`; zoom again, `check(f.actions.invoke(fit_range_action), …)`, settle, same check; the action's described title is "Fit Timeline to Range". Web, with `grid` as `animationGeometry.test.ts:11-12` builds it, inside `createRoot`:

  ```ts
  const [width, setWidth] = createSignal(1084);
  const nav = createFrameNavigation(() => grid, width);
  assertEquals(nav.view(), fitFrames(grid, 1084));
  nav.navigate(zoomFrames(nav.view(), 322, 1.25));
  setWidth(600);
  assertNotEquals(nav.view(), fitFrames(grid, 600)); // a navigated view ignores resizes
  nav.fit();
  assertEquals(nav.view(), fitFrames(grid, 600));
  setWidth(900);
  assertEquals(nav.view(), fitFrames(grid, 900)); // a fitted view follows them
  ```

- [ ] **Step 2: Run and see them fail.** Target `timeline_test` → `fit_range_action` undeclared. `deno test --allow-read --allow-env src/modules/timeline/frameNavigation.test.ts` → module not found.
- [ ] **Step 3: Implement native** (constant, `fit_range()`, button, `apply()` branch, action).
- [ ] **Step 4: Implement web** (`createFrameNavigation`, the prop, the button, the palette action).
- [ ] **Step 5: Run and see them pass.** CTest `timeline`; the Deno file; `deno task typecheck`.
- [ ] **Step 6: Commit** (only if asked): `git add modules/timeline tests/timeline_test.cpp web/src/modules/timeline/frameNavigation.ts web/src/modules/timeline/frameNavigation.test.ts web/src/modules/timeline/AnimationTracks.tsx web/src/modules/timeline/AnimationEditor.tsx` · `feat(timeline): Fit Timeline to Range command`

### Task 10: One noun per object, as data

**Files:**
- Create: `tests/parity/vocabulary.json`
- Modify (strings, ids unchanged): `modules/viewport/src/viewport_view.cpp:67`; `web/src/modules/viewport/viewportTools.ts:127`; `web/src/workbench/workbenchStore.ts:932,936`; `web/src/app/standaloneConfig.ts:12`; `web/src/protocol/layer1Handler.ts:159`; `web/src/app/StudioApp.tsx:429`; `web/public/configs/studio_workbench.json:28,29,33,71,74`; `examples/ui_config/studio_workbench.json` (same lines); `apps/studio/src/studio_access.cpp:123`
- Modify: `apps/studio/CMakeLists.txt:32-33` (add `"RMLUI_VISUAL_PARITY_DIR=\"${PROJECT_SOURCE_DIR}/tests/parity\""`)
- Test: `apps/studio/src/checks/check_workbench.cpp` (+ `check_harness.hpp`, `studio_check.cpp`), `tests/parity_test.cpp`, `web/src/app/standaloneConfig.test.ts:25`, `web/src/app/chrome/ChromeDomChecks.tsx`

**Interfaces:**
- Produces (fixture):
  ```json
  {
    "views": [
      { "name": "Outliner", "native": "inspector.outliner", "webStandalone": "scene.tree" },
      { "name": "Properties", "native": "inspector.properties", "webStandalone": "inspector.properties" }
    ],
    "commands": [
      { "name": "Reset Camera", "native": "viewport.resetView", "web": "local.viewport.resetView" },
      { "name": "Reset View Location", "web": "local.resetViewLocation" },
      { "name": "Fit Timeline to Range", "native": "timeline.fit_range", "web": "local.timeline.fitRange" },
      { "name": "Fit to Content", "web": "local.viewport2d.fitContent" }
    ],
    "menus": [{ "name": "Preferences", "web": "local.toolbar.preferences" }],
    "selectionRoot": "Scene"
  }
  ```

**Strings that change** (decided against the code and `README.md`):

| Where | From | To |
| --- | --- | --- |
| camera reset, `viewport_view.cpp:67` and `viewportTools.ts:127` | Reset View | Reset Camera |
| web palette docking reset, `workbenchStore.ts:932,936` | Reset Location (keyword "Reset View Location") | Reset View Location (keyword dropped) |
| web standalone tree view, `standaloneConfig.ts:12`; fallback label, `layer1Handler.ts:159` | Scene | Outliner |
| web left panel fallback title, `StudioApp.tsx:429` | Explorer | Outliner |
| demo configs (both JSON files) `:28` container title, `:33` view title, `:71` content title, `:74` collection label (ids stay) | Explorer, Scene | Outliner |
| demo configs `:29` container | Inspector | Properties |
| native accessibility heading, `studio_access.cpp:123` | Inspector (for both panes) | Properties inside the property pane, Controls inside the controls pane |

Unchanged and recorded: "Outliner", "Properties" (native and bridged web), "Preferences" (both), "Reset View Location" (native header, web menu, README), demo action "Reset Camera" (`:51`, already the target name). The docking command is **not** renamed to "Reset Panel Location": "Panel" already names the bottom area ("Toggle Panel", "Maximize Panel", `ViewArea::Panel`) and the README documents the current name; renaming the camera command gives "Reset View" no remaining second meaning at a cost of two literals.

- [ ] **Step 1: Write the failing tests.** Studio check `check_vocabulary(Studio&)`: load `RMLUI_VISUAL_PARITY_DIR "/vocabulary.json"`; for each view with `native`, `studio.layout.view_title(id)` equals `name`; for each command with `native`, `studio.actions.describe(id)` exists and its `definition.title` equals `name`. `parity_test.cpp` case `vocabulary`: `selection_root_label` equals `selectionRoot`. Web, `standaloneConfig.test.ts`: for each view, `layout.viewTitle(webStandalone)` equals `name`; `SELECTION_ROOT_LABEL` equals `selectionRoot`; and both demo JSON files contain no title "Explorer", "Scene" or "Inspector". Web, `ChromeDomChecks.tsx`, `Deno.test("Studio commands carry the names in tests/parity/vocabulary.json", …)`, mounted as the test at `:565`: `local.viewport.resetView` and `local.resetViewLocation` must be registered, every command or menu id that is registered has `stripIcons(title) === name`, and no registered action is titled exactly "Reset View".
- [ ] **Step 2: Run and see them fail.** CTest `studio` → "Reset Camera" mismatch; `deno test --allow-read --allow-env src/app/standaloneConfig.test.ts` → `"Scene" !== "Outliner"`; DOM harness → "Reset View" mismatch.
- [ ] **Step 3: Change the strings in the table.** Then grep the tests for the old quoted strings (`"Reset View"`, `"Reset Location"`, `"Explorer"`, `"Scene"` as a view title, `"Inspector"` as a heading) and update the assertions that quote them; `tests/viewport_test.cpp:992` mentions the old name in a message.
- [ ] **Step 4: Run and see them pass.** CTest `studio`, `parity`, `viewport`, `ui_config`, `web_bridge`; `deno task test`.
- [ ] **Step 5: Commit** (only if asked): stage the files listed under **Files** · `One name per view and command, pinned by a vocabulary fixture`

---

## Final gates

Native: `ctest --test-dir build-dawn -C Release --output-on-failure` (includes `CheckBoundaries`, `CheckCodeStyle`, `CheckDesignTokens`). Web, from `web/`: `deno task check:tokens`, `deno task check:contracts`, `deno task typecheck`, `deno task lint`, `deno task test`, `deno task build`.

## Follow-ups (not in this plan)

- 3D "Frame Selection": no such feature exists; it would be the 3D counterpart of Fit to Content.
- Fit insets that clear the 2D readout band: `--space-6` is a symmetric margin and does not account for the readout's height.
- Padding for the host's sticky `fit_layer_id` fit, which stays edge to edge.
- A native operator that creates a group, and a native toolbar surface for `viewport2d.tools` once an app hosts the 2D module.
- Keyboard chords for the new commands (owned by the shortcuts plan); node graph selection.
