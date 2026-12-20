# Accessibility Coverage by Registration Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Every view Studio can mount publishes a role, an accessible name and screen bounds for what it draws, and a test fails when a registered view publishes nothing.

**Architecture:** `ViewPaneDescriptor` (the one registry every view already goes through) gains two defaulted callbacks with the existing describe/request signatures; `WorkbenchController` builds the frame by iterating registered views, so Studio's hand list at `apps/studio/src/studio.cpp:1505-1510` disappears. DOM form panes (Properties, Controls, the floating-window strip) share one element describer in `core/workbench`; the 2D feature list is a pure `model` function mirrored in TypeScript against one parity fixture. The Studio check enumerates `controller.view_ids()` and fails on any view with no contribution, an unnamed node or degenerate bounds.

**Tech Stack:** C++17 (`core/model`, `core/workbench`, `core/canvas`, `modules/{inspector,viewport,viewport2d,timeline}`, `apps/studio`), RmlUi, UIA/ATK/Cocoa providers, CTest; SolidJS + Deno tests in `web/`.

**Spec:** `docs/superpowers/specs/2026-12-19-design-rules-audit.md`, section "I5 Accessibility coverage by registration". Rule closed (`must`, check: auto) — **state-accessible-names:** "Custom-drawn items expose a role, an accessible name and screen bounds to assistive technology."

## Global Constraints

- "Preserve public C++ APIs and Layer 1 protocol compatibility for downstream hosts." Changes are additive and defaulted; a new protocol field is optional and old peers keep working. `ViewPaneDescriptor` is aggregate-initialised positionally in `examples/notes/notes.cpp:307-321`: new fields go at the END. New `AccessibleRole` values are appended. This plan adds no protocol field.
- Layering: `model`, `extensions`, `operators`, the headless domain models, `web_bridge` and `session` stay independent of the RmlUi/GLFW workbench and its renderer modules; `checkWebLayerBoundaries` in `web/scripts/checkRepoContracts.ts` enforces the web layering. Public headers forward-declare `namespace Rml { class Element; }` and `struct GLFWwindow;`, never include RmlUi/GLFW (`cmake/CheckBoundaries.cmake`).
- Strict design tokens: no literal colours or lengths in linted sheets (`deno task check:tokens`, `cmake/CheckDesignTokens.cmake`). New numbers go into `tools/design_tokens/tokens.json` and are regenerated, never typed into a sheet.
- Native and web stay in parity; shared C++, TypeScript and Python fixtures live in `tests/parity/`.
- Conventions: sparse `//` comments that explain a non-obvious why; `PascalCase` types, `snake_case` functions and fields, trailing `_` for private C++ members; `std::string_view` parameters; short error-string fragments without trailing periods.
- From the design rules: "Fix causes, not instances. When a rule fails, fix the shared layout, token or renderer logic, not one component with an offset." and "Numbers say what they depend on. A number either follows from profile values through a stated formula, or is marked `chosen: true`." This plan introduces no new number: the feature cap is the existing `Viewport2DLabelLayout::max_labels` (128), feature bounds use the existing hit tolerances (`stroke_px / 2 + 3`, `radius_px + 3`, `modules/viewport2d/src/viewport2d_vectors.cpp:146,150`), and the 1 px window slack is the rounding bound of whole framebuffer pixels divided by the scale.
- The working tree carries a large amount of uncommitted work on `main`. A commit step stages only the files its task names, and is run only if the user has asked for commits.
- Commands. Native: existing tree `build-dawn` (all options ON). Build with `cmake --build build-dawn --config Release --target <target>`; run with `ctest --test-dir build-dawn -C Release -R "^<name>$" --output-on-failure` (written below as `ctest <name>`); pass is `100% tests passed`. `studio`, `viewport` and `viewport2d` exit 77 (Skipped) without a GPU adapter: run them where one exists. Web: from `web/`, `deno task test` (unit tests, then the happy-dom view harness `scripts/workbenchViewHarness.ts`); pass ends `ok | N passed | 0 failed`.

## Review Focus

1. A registered view whose host never set the new callbacks (downstream hosts, `examples/notes`) keeps working and is reported as `ViewAccessibility::None` — Task 2 test.
2. A control scrolled out of its pane is not published; an unnamed control IS published, so the gap shows instead of hiding — Task 3 test.
3. More than 128 visible 2D features: the parent says how many are listed and that more exist — Task 6 and Task 12 tests (130 items).
4. An unlabelled point or zero-stroke feature still has a name and non-degenerate bounds — fixture item `spot`, Task 6.
5. A detached editor leaves the main window's tree and appears in its own window's tree — Task 2 and Task 8 tests.
6. A job that reports progress many times produces no live announcement until its state changes — Task 9 tests (native and web).
7. Manual, not automated: read each view with a real screen reader (Narrator or NVDA, VoiceOver, Orca). No test covers the Windows/macOS mapping of the new `Slider`/`ComboBox` roles or UIA `RangeValue.SetValue`; inspect them with Accessibility Insights. ATK/Cocoa value setting for sliders is not planned here.

---

### Task 1: Frame vocabulary (roles, gap checker, selection summary, fixture)

**Files:**
- Modify: `core/model/include/rmlui_visual/accessibility.hpp:15-18` and end of file; Create: `core/model/src/accessibility.cpp` (add to `core/model/CMakeLists.txt`)
- Modify: `core/workbench/src/window_accessibility.cpp:68-91,221-233,366`, `window_accessibility_linux.cpp:28-49`, `window_accessibility_cocoa.mm:259-282`
- Create: `tests/parity/accessibility_cases.json`; Test: `tests/parity_test.cpp` (new case after `viewport2d_cases`, `:327-356`)

**Interfaces:**
- Produces: `AccessibleRole::Slider`, `AccessibleRole::ComboBox` (appended after `MenuBar`).
- Produces: `std::vector<std::string> accessibility_gaps(const AccessibilityFrame& frame, float width, float height);` — in frame order, at most one message per control, first that applies: `"<id>: no name"`, `"<id>: empty bounds"` (width or height ≤ 0), `"<id>: outside the window"` (more than 1 px beyond `[0,width]×[0,height]`).
- Produces: `std::string accessible_selection_summary(const std::vector<std::string>& names);`

- [ ] **Step 1: Create the fixture and the failing test**

```json
{
  "selectionSummary": [{ "names": [], "expected": "Nothing selected" }, { "names": ["Cube"], "expected": "Selected: Cube" },
    { "names": ["Cube", "Lamp", "Camera"], "expected": "Selected: Cube and 2 more" }],
  "viewport2dFeatures": { "width": 200, "height": 100,
    "state": {
      "camera": { "centerX": 100, "centerY": 50, "zoom": 1, "rotationDeg": 0, "planeZ": 0, "planeT": 0 },
      "layers": [{ "id": "base", "visible": true, "opacity": 1 }, { "id": "off", "visible": false, "opacity": 1 }],
      "vectors": [
        { "id": "area", "layerId": "base", "label": "Area", "strokePx": 2, "radiusPx": 4, "selected": false, "geometry": { "kind": "polygon", "label": "", "holes": [], "points": [{"x":10,"y":10},{"x":60,"y":10},{"x":60,"y":40},{"x":10,"y":40}] } },
        { "id": "spot", "layerId": "base", "label": "", "strokePx": 0, "radiusPx": 4, "selected": true, "geometry": { "kind": "point", "label": "", "holes": [], "points": [{"x":150,"y":50}] } },
        { "id": "gone", "layerId": "base", "label": "Gone", "strokePx": 2, "radiusPx": 4, "selected": false, "geometry": { "kind": "polygon", "label": "", "holes": [], "points": [{"x":300,"y":10},{"x":320,"y":10},{"x":320,"y":20}] } },
        { "id": "edge", "layerId": "base", "label": "Edge", "strokePx": 2, "radiusPx": 4, "selected": false, "geometry": { "kind": "polyline", "label": "", "holes": [], "points": [{"x":190,"y":90},{"x":230,"y":90}] } },
        { "id": "hidden", "layerId": "off", "label": "Hidden", "strokePx": 2, "radiusPx": 4, "selected": false, "geometry": { "kind": "point", "label": "", "holes": [], "points": [{"x":20,"y":20}] } }
      ]
    },
    "expected": { "omitted": 0, "summary": "3 features", "items": [
      { "id": "spot", "name": "Point 2", "bounds": { "x": 143, "y": 43, "width": 14, "height": 14 }, "selected": true },
      { "id": "area", "name": "Area", "bounds": { "x": 6, "y": 6, "width": 58, "height": 38 }, "selected": false },
      { "id": "edge", "name": "Edge", "bounds": { "x": 186, "y": 86, "width": 14, "height": 8 }, "selected": false } ] }
  }
}
```

```cpp
{"accessibility_cases", [] {
    const auto doc = load_json(repo_root / "tests/parity/accessibility_cases.json");
    for (const auto& item : doc.at("selectionSummary"))
        check(accessible_selection_summary(item.at("names").get<std::vector<std::string>>()) ==
            item.at("expected").get<std::string>(), "selection summary");
    AccessibilityFrame frame;
    frame.controls.emplace_back("ok", "", "Named", AccessibleRole::Slider, Rect{0, 0, 10, 10});
    frame.controls.emplace_back("unnamed", "", "", AccessibleRole::ComboBox, Rect{0, 0, 10, 10});
    frame.controls.emplace_back("flat", "", "Flat", AccessibleRole::Group, Rect{0, 0, 10, 0});
    frame.controls.emplace_back("off", "", "Off", AccessibleRole::Group, Rect{95, 0, 10, 10});
    check(accessibility_gaps(frame, 100, 100) == std::vector<std::string>{
        "unnamed: no name", "flat: empty bounds", "off: outside the window"}, "gap messages");
}},
```

- [ ] **Step 2: Run** `cmake --build build-dawn --config Release --target parity_test` — Expected: FAIL, `'accessible_selection_summary': identifier not found`
- [ ] **Step 3: Implement** the two functions and the enum values. Map the roles: Slider → `UIA_SliderControlTypeId` / `ATK_ROLE_SLIDER` / `NSAccessibilitySliderRole`; ComboBox → `UIA_ComboBoxControlTypeId` / `ATK_ROLE_COMBO_BOX` / `NSAccessibilityPopUpButtonRole`. In `window_accessibility.cpp`: offer the Value pattern for `ComboBox` as for `Edit`; `IRangeValueProvider::SetValue` (`:366`) queues `AccessibilityRequest{SetValue, id, std::to_string(value)}` when the role is `Slider` and `!read_only`, and still returns `UIA_E_INVALIDOPERATION` otherwise.
- [ ] **Step 4: Run** `ctest parity`, `ctest boundaries`, `ctest code_style` — Expected: `100% tests passed`
- [ ] **Step 5: Commit** `git add core/model core/workbench/src/window_accessibility.cpp core/workbench/src/window_accessibility_linux.cpp core/workbench/src/window_accessibility_cocoa.mm tests/parity/accessibility_cases.json tests/parity_test.cpp && git commit -m "Add Slider and ComboBox roles and the accessibility gap checker"`

### Task 2: Registration seam in `WorkbenchController`

**Files:**
- Modify: `core/workbench/include/rmlui_visual/widget_manager.hpp` (`ViewPaneDescriptor`, after `can_close`; `WorkbenchController` public section), `core/workbench/src/widget_manager.cpp`
- Test: `tests/editor_views_test.cpp` (its `Fixture` and `editor_view()` helper, `:38-51`)

**Interfaces:**
- Produces, appended to `ViewPaneDescriptor`: `std::function<void(AccessibilityFrame&, float framebuffer_scale)> describe_accessibility;` and `std::function<bool(const AccessibilityRequest&)> accessibility_request;`. Contract: the callback publishes only what the view currently shows (as `TimelineView::describe_accessibility`, `timeline_view.cpp:2142`, already does) and returns `false` for ids it does not own.
- Produces: `enum class ViewAccessibility { None, Collection, Described };` and on `WorkbenchController`:
  - `std::vector<std::string> view_ids() const;` — every registered view, id order
  - `ViewAccessibility view_accessibility(std::string_view view) const;` — `Described` if the callback is set, else `Collection` if `collection` is set, else `None` (also for unknown ids)
  - `void describe_accessibility(AccessibilityFrame& frame, float framebuffer_scale) const;` — every `Described` view in id order, skipping `editor_detached(id)`
  - `bool describe_view_accessibility(std::string_view view, AccessibilityFrame& frame, float framebuffer_scale) const;` — one view, detached or not; `false` if not `Described`
  - `bool accessibility_request(const AccessibilityRequest& request);` — offers to each non-detached view in id order, stops at the first `true`
  - `bool view_accessibility_request(std::string_view view, const AccessibilityRequest& request);`

- [ ] **Step 1: Write the failing tests** (two cases added to `run_cases`)

```cpp
{"registered_views_contribute_accessibility_through_one_seam", [] {
    Fixture f;
    std::vector<std::string> asked;
    auto a = editor_view("a", "A"), c = editor_view("c", "C");
    a.describe_accessibility = [](AccessibilityFrame& frame, float) {
        frame.controls.emplace_back("host/a", "", "A", AccessibleRole::Viewer, Rect{0, 0, 10, 10}); };
    a.accessibility_request = [&](const AccessibilityRequest& r) { asked.push_back(r.id); return r.id == "host/a"; };
    c.collection = [] { return std::shared_ptr<const CollectionSnapshot>(); };
    for (auto* view : {&a, &c}) f.views.register_view(std::move(*view));
    f.views.register_view(editor_view("b", "B"));
    check(f.views.view_ids() == std::vector<std::string>{"a", "b", "c"} &&
        f.views.view_accessibility("a") == ViewAccessibility::Described && f.views.view_accessibility("b") == ViewAccessibility::None &&
        f.views.view_accessibility("c") == ViewAccessibility::Collection && f.views.view_accessibility("x") == ViewAccessibility::None, "sources");
    AccessibilityFrame frame;
    f.views.describe_accessibility(frame, 1);
    check(frame.controls.size() == 1 && frame.controls[0].id == "host/a", "only contributing views publish");
    check(f.views.accessibility_request({AccessibleAction::Invoke, "host/a", ""}) &&
        !f.views.accessibility_request({AccessibleAction::Invoke, "host/x", ""}) &&
        asked == std::vector<std::string>{"host/a", "host/x"}, "requests reach the owning view");
    // A detached editor leaves the main frame and stays describable for its own window
    check(f.views.open_editor("a") && f.views.detach_editor("a"), "detach");
    AccessibilityFrame main, own;
    f.views.describe_accessibility(main, 1);
    check(main.controls.empty() && !f.views.accessibility_request({AccessibleAction::Invoke, "host/a", ""}), "main window");
    check(f.views.describe_view_accessibility("a", own, 1) && own.controls.size() == 1 &&
        f.views.view_accessibility_request("a", {AccessibleAction::Invoke, "host/a", ""}), "own window");
}},
```

- [ ] **Step 2: Run** `cmake --build build-dawn --config Release --target editor_views_test` — Expected: FAIL, `'describe_accessibility': is not a member of 'rmlui_visual::ViewPaneDescriptor'`
- [ ] **Step 3: Implement** over `views_` (already an id-ordered `std::map`); include `<rmlui_visual/accessibility.hpp>` in the header.
- [ ] **Step 4: Run** `ctest editor_views`, `ctest boundaries` — Expected: `100% tests passed`; also build target `rmlui_visual_example` to prove positional initialisers still compile.
- [ ] **Step 5: Commit** `git add core/workbench/include/rmlui_visual/widget_manager.hpp core/workbench/src/widget_manager.cpp tests/editor_views_test.cpp && git commit -m "Let registered views contribute accessibility through WorkbenchController"`

### Task 3: Shared element describer for DOM panes

**Files:**
- Create: `core/workbench/include/rmlui_visual/element_accessibility.hpp`, `core/workbench/src/element_accessibility.cpp` (add to `core/workbench/CMakeLists.txt`; uses `element_rect`/`intersect` from `src/rml_document.hpp:45-56`)
- Test: `tests/workbench_views_test.cpp` (new function `dom_forms_publish_role_name_value_and_bounds`, registered beside `jobs_and_dialog_dispatch_commands_and_one_response_per_revision`)

**Interfaces:**
- Produces: `struct ElementAccessibility { std::string id, name; AccessibleRole role = AccessibleRole::Group; };`, `void describe_elements(Rml::Element& root, const ElementAccessibility& scope, AccessibilityFrame& frame, float framebuffer_scale);`, `bool element_accessibility_request(Rml::Element& root, std::string_view scope_id, const AccessibilityRequest& request);`
- Rules (the whole contract; Properties, Controls and the floating strip rely on it):
  - Publishes `root` as `scope` (bounds = root rect), then each visible descendant matched below; parent = nearest published ancestor, else `scope.id`; bounds = element rect ∩ root rect, and an empty intersection is skipped. Nothing is published when `frame.modal` or the root is hidden.
  - Role, explicit `role` attribute first: `status` → `Status` (`live` unless `aria-live="off"`), `group` → `Group`, `tablist` → `TabList`, `tab` → `Tab` (`selected` from `aria-selected`), `img` → `Viewer`. Otherwise by tag: `input[type=checkbox]` → `CheckBox` (`checked`); `input[type=range]` → `Slider` (`range = {value - min, max - min}`, `value` = value text); other `input`, `textarea` → `Edit` (`value`, `edit_bytes`, `read_only` from `readonly`, `multiline` for `textarea`); `select` → `ComboBox` (`value` = selected option text); `button` → `Button` (`checked` from `aria-pressed`, `expanded` from `aria-expanded`); any other element carrying `aria-label` → `Viewer`.
  - Name: `aria-label`; else the text of `label[for=<id>]`, prefixed with the `aria-label` of the nearest `role="group"` ancestor and a space; else the element's text; else `title`. An empty result stays empty (the gap checker reports it). `help` = `aria-description`; `enabled` = no `disabled`; `focusable`/`invokable` for form controls and buttons; `frame.focused` = the control of the context's focus element.
  - Id: `<scope.id>/<element id>`; an element without an id uses `<parent control id>/<tag><n>` (1-based among published same-tag siblings).
  - Requests: `Focus` → `Focus()`; `Invoke`, `Toggle`, and `Expand`/`Collapse` when the state differs → `Click()`; `SetValue` → set the value (for `select`, the option whose text matches) and dispatch `change`. Unknown id or disabled element → `false`.

- [ ] **Step 1: Write the failing test.** Under `CanvasHarness h{1, 640, 480}` build `div#form` (`display:block; width:300px; height:200px; overflow:auto`) whose children each have `display:block; width:120px; height:20px`: `div[role=group][aria-label=Location]` holding `label[for=loc-x]` "X" and `input#loc-x[type=text][value=1.5]`; `input#gain[type=range][min=1][max=3][value=2][aria-label=Gain]`; `input#on[type=checkbox][checked][aria-label=Enabled]`; `select#mode[aria-label=Mode]` with options "Fast" (selected) and "Exact"; `button#go[aria-pressed=true]` "Run"; `gui-scatter#plot[aria-label=Scatter]`; `button#bare` (no text); `input#far[aria-label=Far]` with `margin-top:400px`. With `at(id)` returning the control or failing:

```cpp
AccessibilityFrame frame;
describe_elements(*form, {"host/view/t", "Test", AccessibleRole::Group}, frame, 1);
check(frame.controls.front().id == "host/view/t" && frame.controls.front().name == "Test", "scope root");
check(at("host/view/t/loc-x").role == AccessibleRole::Edit && at("host/view/t/loc-x").name == "Location X" &&
    at("host/view/t/loc-x").value == "1.5", "a labelled component is named with its group");
check(at("host/view/t/gain").role == AccessibleRole::Slider && at("host/view/t/gain").range->value == 1 &&
    at("host/view/t/gain").range->maximum == 2 && at("host/view/t/gain").value == "2", "slider range starts at its minimum");
check(at("host/view/t/on").role == AccessibleRole::CheckBox && at("host/view/t/on").checked == true &&
    at("host/view/t/mode").role == AccessibleRole::ComboBox && at("host/view/t/mode").value == "Fast", "checkbox and select");
check(at("host/view/t/go").name == "Run" && at("host/view/t/go").checked == true &&
    at("host/view/t/plot").role == AccessibleRole::Viewer && at("host/view/t/plot").name == "Scatter", "pressed button and custom surface");
check(std::none_of(frame.controls.begin(), frame.controls.end(), [](const auto& c) { return c.id == "host/view/t/far"; }),
    "a control scrolled out of the root is not published");
check(accessibility_gaps(frame, 640, 480) == std::vector<std::string>{"host/view/t/bare: no name"}, "an unnamed control stays visible as a gap");
check(element_accessibility_request(*form, "host/view/t", {AccessibleAction::SetValue, "host/view/t/gain", "3"}) &&
    gain->GetValue() == "3", "SetValue reaches the input");
check(element_accessibility_request(*form, "host/view/t", {AccessibleAction::Toggle, "host/view/t/on", ""}) &&
    !on->HasAttribute("checked") && !element_accessibility_request(*form, "host/view/t", {AccessibleAction::Invoke, "host/other", ""}),
    "requests act on the owning element only");
```

- [ ] **Step 2: Run** `cmake --build build-dawn --config Release --target workbench_views_test` — Expected: FAIL, `Cannot open include file: 'rmlui_visual/element_accessibility.hpp'`
- [ ] **Step 3: Implement** per the rules above. Do not migrate `agent_pane.cpp:1030-1144` to it.
- [ ] **Step 4: Run** `ctest workbench_views`, `ctest boundaries`, `ctest code_style` — Expected: `100% tests passed`
- [ ] **Step 5: Commit** `git add core/workbench/include/rmlui_visual/element_accessibility.hpp core/workbench/src/element_accessibility.cpp core/workbench/CMakeLists.txt tests/workbench_views_test.cpp && git commit -m "Add a shared accessibility describer for DOM form panes"`

### Task 4: Properties and Controls contributions

**Files:**
- Modify: `modules/inspector/src/properties_pane.{hpp,cpp}`, `modules/inspector/src/controls_pane.{hpp,cpp}` (markup at `controls_pane.cpp:700-1208`), `modules/inspector/src/inspector_module.cpp` (the `properties_view` and `controls_view` registrations)
- Test: `tests/inspector_pane_test.cpp` (`PaneFixture`, `:26-93`)

**Interfaces:**
- Consumes: Task 2 descriptor callbacks; Task 3 `describe_elements` / `element_accessibility_request`.
- Produces: on both panes `void describe_accessibility(AccessibilityFrame&, float framebuffer_scale) const;` and `bool accessibility_request(const AccessibilityRequest&);`, forwarding the pane root with scope `{"host/view/inspector.properties", "Properties"}` / `{"host/view/inspector.controls", "Controls"}`; the module sets both descriptor callbacks on both views.
- Names fixed in the Controls markup (the describer invents nothing): `gui_range_slider` inputs `"<label> minimum"`, `"<label> maximum"`, `"<label> gamma"` and its `gui-histogram` surface `aria-label="<label> histogram"`; `gui_scatter`, `gui_plot`, `gui_image` surfaces `aria-label="<label>"`; `gui_channel_list` inputs `"<channel> minimum"`, `"<channel> maximum"`, `"<channel> gamma"`, `"<channel> opacity"`; `gui_file_picker` button `aria-label="Browse <label>"`.

- [ ] **Step 1: Write the failing test** (case `properties_publish_each_field_through_the_registered_view`; `find(frame, id)` returns a pointer or null)

```cpp
PaneFixture f;
f.settle();
AccessibilityFrame empty, frame;
check(f.views.describe_view_accessibility(properties_view, empty, 1) && empty.controls.size() == 2 &&
    empty.controls[1].role == AccessibleRole::Status &&
    empty.controls[1].name == "Select an object to edit its properties.", "the empty state is published");
f.add_cube();
f.settle();
f.views.describe_view_accessibility(properties_view, frame, 1);
const auto* name = find(frame, "host/view/inspector.properties/inspector-name");
const auto* x = find(frame, "host/view/inspector.properties/inspector-location-x");
check(name && name->role == AccessibleRole::Edit && !name->name.empty() &&
    name->value == f.input("inspector-name")->GetValue(), "a field publishes its label and value");
check(x && x->name.size() > 2 && x->name.compare(x->name.size() - 2, 2, " X") == 0, "a component carries its field's label");
check(accessibility_gaps(frame, 1000, 700).empty(), "every Properties node has a name and bounds in the window");
check(f.views.view_accessibility_request(properties_view, {AccessibleAction::Focus, name->id, ""}) &&
    f.focused(f.input("inspector-name")), "Focus reaches the field");
check(f.views.view_accessibility(controls_view) == ViewAccessibility::Described, "Controls registers a contribution");
```

- [ ] **Step 2: Run** `cmake --build build-dawn --config Release --target inspector_pane_test` then `ctest inspector_pane` — Expected: FAIL, `the empty state is published`
- [ ] **Step 3: Implement** the forwards, the descriptor callbacks and the markup names. Controls' node-level assertions run in Task 7, where the Studio check already renders `gui_*` objects.
- [ ] **Step 4: Run** `ctest inspector_pane`, `ctest inspector`, `ctest property_panel` — Expected: `100% tests passed`
- [ ] **Step 5: Commit** `git add modules/inspector/src tests/inspector_pane_test.cpp && git commit -m "Publish Properties and Controls to assistive technology"`

### Task 5: 3D viewport contribution

**Files:**
- Modify: `modules/viewport/src/viewport_module.cpp:114-153` (`ViewportModule::add_view`)
- Test: `tests/viewport_test.cpp` (new case using its `Fixture`, `:94`, attaching a `ViewportModule` as the case at `:657` does)

**Interfaces:**
- Consumes: Task 1 `accessible_selection_summary`; Task 2 callbacks.
- Produces: per view one control `host/viewport/<view id>`, role `Viewer`, name `"3D viewport"`, bounds = the `viewport-view` element rect, `focusable = true`, `help = accessible_selection_summary(names)`, where `names` are the selected objects' display names as the Outliner shows them (primary first; the id when an object has no name). `Focus` → the view's existing focus path. Objects stay reachable through the Outliner tree; no per-object nodes.

- [ ] **Step 1: Write the failing test** (case `each_viewport_publishes_a_named_viewer_that_states_the_selection`): attach, place one frame, `f.views.describe_view_accessibility(viewport_view, frame, 1)`; check one control with id `"host/viewport/viewport"`, role `Viewer`, name `"3D viewport"`, `help == "Nothing selected"` and `accessibility_gaps(frame, <fixture width>, <fixture height>).empty()`; add one object, select it, describe again and check `help == "Selected: " + <its name>`.
- [ ] **Step 2: Run** `cmake --build build-dawn --config Release --target viewport_test` then `ctest viewport` — Expected: FAIL (`describe_view_accessibility` returns `false`)
- [ ] **Step 3: Implement** the two descriptor callbacks in `add_view` (copies `viewport.N` go through the same function).
- [ ] **Step 4: Run** `ctest viewport` — Expected: `100% tests passed`
- [ ] **Step 5: Commit** `git add modules/viewport tests/viewport_test.cpp && git commit -m "Publish each 3D viewport as a named viewer with its selection"`

### Task 6: 2D viewport features (model planner + native view)

**Files:**
- Modify: `core/model/include/rmlui_visual/viewport2d_model.hpp` (after `Viewport2DState`), `core/model/src/viewport2d_model.cpp`
- Modify: `modules/viewport2d/src/viewport2d_vectors.cpp:136-139` (`vector_visible` forwards to the model function), `modules/viewport2d/include/rmlui_visual/viewport2d.hpp`, `modules/viewport2d/src/viewport2d_view.cpp`, `modules/viewport2d/src/viewport2d_module.cpp` (descriptor)
- Test: `tests/parity_test.cpp` (extend `accessibility_cases`), `tests/viewport2d_test.cpp` (new `mounted_accessibility(view, context, surface)` called beside `mounted_vector_labels`, `:322`)

**Interfaces:**
- Produces in `model`: `struct Viewport2DAccessibleFeature { std::string id, name; Viewport2DLabelBox bounds; bool selected = false; };`, `struct Viewport2DAccessibleFeatures { std::vector<Viewport2DAccessibleFeature> items; std::size_t omitted = 0; std::string summary; };`, `bool viewport2d_vector_visible(const Viewport2DState& state, const Viewport2DVectorItem& item);`, `Viewport2DAccessibleFeatures viewport2d_accessible_features(const Viewport2DState& state, double width, double height);`
- Planner rules: a candidate is a layer-visible item whose box intersects the view. Box = axis-aligned box of every geometry point through `camera.world_to_view` (for `Rect`/`Ellipse` also the other two corners of the world box), grown by `radius_px + 3` for `Point`/`Points` and `stroke_px / 2 + 3` otherwise, clipped to `[0,width]×[0,height]` (logical px from the view's top left). Name = `item.label`, else `geometry.label`, else `"<Kind> <n>"` (`Point`, `Points`, `Rectangle`, `Ellipse`, `Polygon`, `Polyline`; `n` = 1-based index in `state.vectors`). Order: selected first, then vector order. Cap: `Viewport2DLabelLayout::max_labels`; `omitted` = candidates beyond it. `summary`: `"No features in view"`, `"1 feature"`, `"<n> features"`, or `"<listed> of <total> features listed, zoom in to list the rest"`. Non-positive or non-finite `width`, `height` or `zoom` → no items.
- Produces on `Viewport2DView`: `void describe_accessibility(AccessibilityFrame&, float framebuffer_scale) const;` and `bool accessibility_request(const AccessibilityRequest&);`. Controls: `host/viewport2d/<view id>` `Viewer` named `"2D viewport"` with `help = summary`; `…/features` `List` named `"Features"` (`multiple`); `…/feature/<item id>` `ListItem` (name, `selected`, bounds offset by the surface rect origin). `Select` → `callbacks.selection({id}, false)`; `AddSelection` → `({id}, true)`; `RemoveSelection` → `(<selected ids without id>, false)`. Nothing is published while hidden; the empty state publishes the Viewer alone with `help = state.empty_message`.

- [ ] **Step 1: Write the failing tests.** In `accessibility_cases`: read `viewport2dFeatures` field by field (as `viewport2d_cases` reads its camera), call the planner and compare `items` (id, name, selected, bounds to 1e-9), `omitted` and `summary` with `expected`; then 130 copies of `area` with ids `"0"…"129"` → `items.size() == 128`, `omitted == 2`, `summary == "128 of 130 features listed, zoom in to list the rest"`; then `width = 0` → `items.empty()` and `summary == "No features in view"`. In `mounted_accessibility`: set a state with one labelled polygon inside the view, describe at scale 1, and check the three controls exist with the names above, `accessibility_gaps(frame, <window size>).empty()`, and that `accessibility_request({AccessibleAction::Select, "host/viewport2d/<view id>/feature/<item id>", ""})` calls the selection callback with that id and `additive == false`.
- [ ] **Step 2: Run** `cmake --build build-dawn --config Release --target parity_test viewport2d_test` — Expected: FAIL, `'viewport2d_accessible_features': identifier not found`
- [ ] **Step 3: Implement** the planner, the view methods and the descriptor callbacks in `Viewport2DModule`.
- [ ] **Step 4: Run** `ctest parity`, `ctest viewport2d`, `ctest viewport2d_model`, `ctest boundaries` — Expected: `100% tests passed`
- [ ] **Step 5: Commit** `git add core/model modules/viewport2d tests/parity_test.cpp tests/viewport2d_test.cpp && git commit -m "Publish visible 2D features with names and bounds"`

### Task 7: Studio builds the frame from the registry; coverage check

**Files:**
- Modify: `apps/studio/src/studio.cpp:1505-1510,1684-1697`, `modules/timeline/src/timeline_module.cpp:184-199`, `apps/studio/src/studio_table.cpp`, `apps/studio/src/studio_agent.cpp:83-97`
- Modify: `core/canvas/include/rmlui_visual/canvas.hpp:154`, `core/canvas/src/canvas.cpp:140`, `modules/timeline/src/timeline_view.cpp` (where `rows_` is created); `core/workbench/src/workbench_input.cpp:288,290,309,359`
- Test: `tests/canvas_test.cpp:3176-3213`; `apps/studio/src/checks/check_access.cpp`, `check_harness.hpp`, `apps/studio/src/studio_check.cpp:567-632` (step 16), `apps/studio/src/checks/check_timeline.cpp:847`

**Interfaces:**
- Consumes: Tasks 1-6.
- Produces: `void Canvas::set_accessible_name(std::string_view name);` — names the `host/canvas/<id>` list (empty today, `canvas.cpp:140`); the timeline sets `"Timeline"`.
- Produces: `void check_access_coverage(Studio& studio);` (declared in `check_harness.hpp`), called in step 16 after `:626`, before the cleanup loop.
- Studio frame: `accessibility = {}; controller.describe_accessibility(accessibility, frame.framebuffer_scale); access.describe(*this, accessibility); workbench.publish_accessibility(accessibility);`
- `Studio::route_accessibility` keeps its first two guards, then `if (!controller.accessibility_request(request)) return false;` and clears workbench focus when (the id starts with `host/canvas/` and the action is not `Invoke`) or (another id and the action is `Focus`). `check_timeline.cpp:936-939` must hold unchanged.
- Registrants set both callbacks: timeline (→ `describe_accessibility` / `handle_accessibility`); each `StudioObjectTable` instance for itself (drop the `copies_` loop and the `editor_detached` guard from its describe: the controller owns both); the Assistant view (→ the pane; while the view shows a state without a pane it publishes that state as a named `Status`).
- Chrome names: `titlebar` → `"Title bar"`, `titlebar/menubar` → `"Menu bar"`, `header/<mount>` → `"View header"` (command centre unchanged), `actionbar/<mount>` → `"View actions"`.

- [ ] **Step 1: Write the failing tests.** `canvas_test`: in the existing accessibility case call `set_accessible_name("Rows")` and check the list control's `name == "Rows"`. Studio: extend step 16 with one object each of `gui_range_slider` ("Levels"), `gui_scatter` ("Cells"), `gui_channel_list` ("Channels", one channel "DAPI") and `gui_file_picker` ("Source"), added like `gui_slider` (`:589-593`) with the properties `tools/data_types/schema.json` requires, and delete them in the cleanup loop. Then:

```cpp
void check_access_coverage(Studio& studio) {
    static const std::map<std::string_view, std::string_view> kinds{   // where each view kind's coverage is asserted
        {"collection", outliner_view}, {"propertyPanel", properties_view}, {"viewport3d", viewport_view},
        {"custom", controls_view}, {"table", objects_view},
        {"jobs", "test:workbench_views"}, {"viewport2d", "test:viewport2d"}, {"log", "none:no native pane"}};
    for (const auto kind : view_kinds) check(kinds.count(kind) == 1, "Accessibility coverage: a view kind states no coverage");
    check(studio.actions.invoke("studio.ui.objects"), "Accessibility coverage: could not open the objects table");
    auto& controller = studio.controller;
    std::set<std::string> inspected;
    AccessibilityFrame full;
    for (const auto& id : controller.view_ids()) {
        const auto fail = [&](const std::string& what) { check(false, ("Accessibility coverage: " + id + " " + what).c_str()); };
        const auto source = controller.view_accessibility(id);
        if (source == ViewAccessibility::None) fail("registers no contribution");
        if (!studio.layout.has_view(id)) continue;
        if (studio.layout.area(id) == ViewArea::Editor) controller.open_editor(id); else studio.layout.reveal(id);
        draw_once(studio);
        full = studio.accessibility;
        studio.workbench.describe_accessibility(full);
        inspected.insert(id);
        const auto holds = [](const AccessibilityFrame& frame, std::string_view prefix, bool exact) {
            return std::any_of(frame.controls.begin(), frame.controls.end(), [&](const auto& c) {
                return exact ? c.id == prefix : c.id.compare(0, prefix.size(), prefix) == 0; }); };
        if (source == ViewAccessibility::Collection) {
            if (!holds(full, "collection/", false)) fail("publishes no collection");
            continue;
        }
        AccessibilityFrame own;
        controller.describe_view_accessibility(id, own, studio.frame.framebuffer_scale);
        if (own.controls.empty()) fail("publishes nothing");
        for (const auto& gap : accessibility_gaps(own, float(studio.frame.width), float(studio.frame.height))) fail("has " + gap);
        for (const auto& control : own.controls)
            if (!holds(studio.accessibility, control.id, true)) fail("is missing from the published frame");
    }
    for (const auto& [kind, view] : kinds)
        check(view.find(':') != std::string_view::npos || inspected.count(std::string(view)) == 1,
            "Accessibility coverage: a covered kind was not inspected");
    check(inspected.count(timeline_view) == 1, "Accessibility coverage: the timeline was not inspected");
    for (const auto& c : full.controls) check(!c.name.empty(), ("Accessibility coverage: unnamed " + c.id).c_str());
}
```

  Also assert, on the frame described for `controls_view`: a `Slider` named `"Gain"` with a `range`; a `Button` `"Trigger"`; `Viewer`s `"Metrics"`, `"Thumb"`, `"Cells"`, `"Levels histogram"`; `Edit`s `"Levels minimum"`, `"DAPI opacity"`, `"Source"`; a `CheckBox` `"DAPI"`; a `Button` `"Browse Source"`; and a control count of at least the number of visible `[data-gui-kind]` elements in `content_document(studio)`. On the frame for `viewport_view`: one `Viewer` named `"3D viewport"`. In `check_timeline.cpp:847` find `host/canvas/timeline` by id instead of `controls.front()` (frame order is now id order) and add `name == "Timeline"`; keep the role, bounds and selection assertions.
- [ ] **Step 2: Run** `cmake --build build-dawn --config Release --target canvas_test rmlui_visual_studio` — Expected: FAIL, `'set_accessible_name': is not a member of 'rmlui_visual::Canvas'`. After adding only that function, `ctest studio` — Expected: FAIL, `Accessibility coverage: inspector.controls is missing from the published frame`
- [ ] **Step 3: Implement** the Studio frame, routing, registrant callbacks and chrome names. Any further gap the check reports is fixed where that node is published, never skipped in the check.
- [ ] **Step 4: Run** `ctest canvas`, `ctest timeline`, `ctest workbench_views`, `ctest studio` — Expected: `100% tests passed` (`Studio check passed`). Then prove the guard: temporarily remove the Controls descriptor callbacks in `inspector_module.cpp`, rerun `ctest studio`, expect `Accessibility coverage: inspector.controls registers no contribution`, restore.
- [ ] **Step 5: Commit** `git add apps/studio/src core/canvas modules/timeline/src core/workbench/src/workbench_input.cpp tests/canvas_test.cpp && git commit -m "Build Studio's accessibility frame from registered views and check coverage"`

### Task 8: Floating editor windows publish their own tree

**Files:**
- Create: `core/workbench/include/rmlui_visual/accessible_window.hpp`, `core/workbench/src/accessible_window.cpp` (wraps the private `WindowAccessibility`, `src/window_accessibility.hpp`; add to `core/workbench/CMakeLists.txt`)
- Modify: `apps/studio/src/studio_window.{hpp,cpp}` (`Impl` next to `create_window`, `:80-89`; `draw()`, `:444-543`)
- Test: `apps/studio/src/checks/check_window.cpp` (`check_floating_window`)

**Interfaces:**
- Produces: `class AccessibleWindow { public: explicit AccessibleWindow(GLFWwindow* window); ~AccessibleWindow(); bool observed() const; void publish(AccessibilityFrame frame, int width, int height); std::vector<AccessibilityRequest> take_requests(); };` (pimpl; the header forward-declares `struct GLFWwindow;`)
- Produces: `const AccessibilityFrame& StudioWindow::accessibility(std::size_t window) const;` — the last frame that window published.
- Each window, each frame: `describe_elements(<strip root>, {"window/strip", "Editor window", AccessibleRole::Group}, frame, 1.f)`, then `controller.describe_view_accessibility(panel.id, frame, 1.f)` for each shown panel (the window lays out in physical pixels, hence scale 1), then `publish(frame, <framebuffer width>, <framebuffer height>)`. Requests: `element_accessibility_request(<strip root>, "window/strip", r)`, else `controller.view_accessibility_request(panel.id, r)` over shown panels.

- [ ] **Step 1: Write the failing check.** After the existing detach of `viewport_view` in `check_floating_window`: `const auto& own = studio.floating.accessibility(0);` check that it holds `host/viewport/viewport` (`Viewer`, `"3D viewport"`), a `TabList` and at least one `Tab`; that `accessibility_gaps(own, <that window's framebuffer size>).empty()`; and that `studio.accessibility` holds no `host/viewport/viewport` while detached. After docking back, the main frame holds it again.
- [ ] **Step 2: Run** `cmake --build build-dawn --config Release --target rmlui_visual_studio` — Expected: FAIL, `'accessibility': is not a member of 'StudioWindow'`
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `ctest studio`, `ctest boundaries`, `ctest code_style` — Expected: `100% tests passed`
- [ ] **Step 5: Commit** `git add core/workbench/include/rmlui_visual/accessible_window.hpp core/workbench/src/accessible_window.cpp core/workbench/CMakeLists.txt apps/studio/src && git commit -m "Give floating editor windows their own accessibility tree"`

### Task 9: Job rows announce state, not percent (native and web)

**Files:**
- Modify: `core/workbench/src/jobs_view_pane.cpp:268-276`; `web/src/workbench/views/JobsView.tsx:150-171`
- Test: `tests/workbench_views_test.cpp` (`jobs_and_dialog_dispatch_commands_and_one_response_per_revision`, `:292`); `web/src/workbench/views/workbenchViews.test.tsx` (after the case at `:828`)

**Interfaces:**
- Native: the live `Status` name becomes `"<label>: <phase>"` (no percent); the `ProgressBar` gains `value = <percent text>`.
- Web: `.wb-job-detail` keeps its two spans (`web/scripts/workbench_semantics.tsx:164-165` and `workbench_states.tsx:433,474` read them) and loses `role`, `aria-live`, `aria-atomic`, `aria-label`. The progressbar gains ``aria-valuetext={`${detail()}, ${Math.round(percent())}%`}``. Each `<li>` gains `<span class="workbench-activity-announcement" role="status" aria-live="polite" aria-atomic="true">` (the class `TableView.tsx:730` uses) whose text is `""` while Queued, else `"<label>: started"`, `"<label>: completed"`, `"<label>: failed"` or `"<label>: cancelled"` from `state()`.

- [ ] **Step 1: Write the failing tests.** Native: describe after the revision at fraction 0.4 and again after 0.7 (`:300`, `:314`); check control `host/jobs/tasks/status/running` has `name == "Build: Working"` both times, and `host/jobs/tasks/progress/running` has `range->value` 40 then 70 and `value == "70%"`. Web, `"JobsView announces state changes, never percent"`: mount the signal-driven row of the case at `:886` (`fraction: 0.4`, `phase: "Running"`); with `live = () => host.querySelector('.wb-job [role="status"]')!` and `bar = () => host.querySelector('[role="progressbar"]')!` assert `live().textContent === "Build: started"` and `host.querySelector(".wb-job-detail")!.getAttribute("aria-live") === null`; set `fraction: 0.9` and assert `live().textContent === "Build: started"`, `bar().getAttribute("aria-valuenow") === "90"`, `bar().getAttribute("aria-valuetext") === "Running, 90%"`; finish the job and assert `live().textContent === "Build: completed"`.
- [ ] **Step 2: Run** `cmake --build build-dawn --config Release --target workbench_views_test` then `ctest workbench_views` — Expected: FAIL (the status name still ends `, 40%`). From `web/`: `deno test -A scripts/workbenchViewHarness.ts` — Expected: FAIL, `AssertionError` on `"Build: started"`
- [ ] **Step 3: Implement** both sides.
- [ ] **Step 4: Run** `ctest workbench_views`; from `web/`: `deno task test && deno task typecheck && deno task lint` — Expected: pass
- [ ] **Step 5: Commit** `git add core/workbench/src/jobs_view_pane.cpp tests/workbench_views_test.cpp web/src/workbench/views/JobsView.tsx web/src/workbench/views/workbenchViews.test.tsx && git commit -m "Announce job state changes instead of every percent"`

### Task 10: Web — menubar roles

**Files:**
- Modify: `web/src/workbench/components/WorkbenchTitleBar.tsx:57-76,332-334,358-374`
- Test: `web/src/app/chrome/ChromeDomChecks.tsx` (uses `mountChrome()`, as the case at `:225`)

**Interfaces:**
- `div.workbench-menubar`: `role="menubar"` and `aria-label="Menu bar"` only while `config().menus.length > 0` (the name `accessibilityHelp.ts:132` already uses); `div.workbench-menubar-titles` and `div.workbench-menubar-entry`: `role="none"`; every `.workbench-menubar-trigger` (including the collapsed "Application Menu" button): `role="menuitem"`, keeping `aria-haspopup="menu"` and `aria-expanded`. Tab stops and key handling do not change (keyboard bindings are another plan).

- [ ] **Step 1: Write the failing test** `"Menu bar exposes menubar and menuitem roles"`: after `const { host, cleanup } = mountChrome();`, with `bar = host.querySelector('[role="menubar"]')!`, assert `bar.getAttribute("aria-label") === "Menu bar"`; `bar.querySelectorAll(".workbench-menubar-trigger")` is non-empty and every one has `role === "menuitem"` and `aria-haspopup === "menu"`; every `.workbench-menubar-titles, .workbench-menubar-entry` inside `bar` has `role === "none"`; `await cleanup()` in `finally`.
- [ ] **Step 2: Run** `deno test -A scripts/workbenchViewHarness.ts` — Expected: FAIL, `TypeError` reading `getAttribute` of `null`
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `deno task test && deno task typecheck && deno task check:contracts` — Expected: pass
- [ ] **Step 5: Commit** `git add web/src/workbench/components/WorkbenchTitleBar.tsx web/src/app/chrome/ChromeDomChecks.tsx && git commit -m "Give the web menu bar menubar and menuitem roles"`

### Task 11: Web — the 3D canvas says what it shows

**Files:**
- Create: `web/src/workbench/ui/accessibleSummary.ts`, `web/src/workbench/ui/accessibleSummary.test.ts`
- Modify: `web/src/modules/viewport/three/Canvas.tsx:273-288` (props and `<canvas>`), `web/src/modules/viewport/Viewer3DViewport.tsx:100-109`

**Interfaces:**
- Produces: `export function selectionSummary(names: readonly string[]): string` — the same strings as native (Task 1 fixture).
- `Canvas` accepts and forwards `role?: string` and `"aria-label"?: string` to its `<canvas>`. `ViewerCanvas` passes `role="img"` and ``aria-label={`3D scene. ${selectionSummary(selectedNames())}`}``, with `selectedNames` from `viewer.documentStore.selectedObjectId()` / `selectedObjectIds()` (primary first) mapped to the names the Outliner shows. The container keeps `role="group"`, `aria-label="3D viewport"` and its key help.

- [ ] **Step 1: Write the failing test**: (a) for each `selectionSummary` case of `tests/parity/accessibility_cases.json`, `assertEquals(selectionSummary(c.names), c.expected)`; (b) a source contract in the style of `workbenchParity.test.ts:69` (the viewer cannot mount under happy-dom): `Canvas.tsx` matches `/role=\{props\.role\}/` and `/aria-label=\{props\["aria-label"\]\}/`; `Viewer3DViewport.tsx` matches `/role="img"/` and `/3D scene\. \$\{selectionSummary\(/`.
- [ ] **Step 2: Run** `deno test --allow-read --allow-env src/workbench/ui/accessibleSummary.test.ts` — Expected: FAIL, `Module not found`
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `deno task test && deno task typecheck && deno task check:contracts` — Expected: pass
- [ ] **Step 5: Commit** `git add web/src/workbench/ui/accessibleSummary.ts web/src/workbench/ui/accessibleSummary.test.ts web/src/modules/viewport/three/Canvas.tsx web/src/modules/viewport/Viewer3DViewport.tsx && git commit -m "Label the 3D canvas with what it shows"`

### Task 12: Web — 2D features as a hidden list

**Files:**
- Create: `web/src/modules/viewport2d/accessibleFeatures.ts`, `web/src/modules/viewport2d/accessibleFeatures.test.ts`
- Modify: `web/src/modules/viewport2d/Viewport2DView.tsx:1371-1385` (`Overlays`), `web/src/modules/viewport2d/viewport2d.css`
- Test: also `web/src/workbench/views/workbenchViews.test.tsx` (Viewport2DView section; size the surface as the case at `:1689` does)

**Interfaces:**
- Produces: `export function viewport2dAccessibleFeatures(state: Pick<Viewport2DState, "camera" | "layers" | "vectors">, width: number, height: number): { items: { id: string; name: string; bounds: { x: number; y: number; width: number; height: number }; selected: boolean }[]; omitted: number; summary: string }` — Task 6's planner rules, verbatim.
- Markup inside `Overlays`: `<ul class="rvis-viewport2d-features" aria-label="Features" aria-description={features().summary}>` with one `<li><button type="button" tabindex={-1} aria-pressed={selected}>{name}</button></li>` per item (out of the tab order; reachable by a screen reader's browse cursor). A click sends what a pointer click sends (`:861-865`): `send({ command: event.ctrlKey || event.metaKey ? "addSelection" : "select", itemId, geometry: geometry("point", [world(<bounds centre>)]) })`. The captions list at `:1373` gains `aria-hidden="true"` (the feature list carries every caption's name).
- CSS: `.rvis-viewport2d-features` takes the six declarations of `.workbench-activity-announcement` (`workbenchAccessibility.css:95-100`: `position`, `width`, `height`, `overflow`, `clip-path`, `white-space`) and not its `pointer-events`; tokens only.

- [ ] **Step 1: Write the failing tests.** Unit: read `viewport2dFeatures` from `tests/parity/accessibility_cases.json`; `assertEquals(viewport2dAccessibleFeatures(c.state, c.width, c.height), c.expected)`; 130 copies of `vectors[0]` with ids `"0"…"129"` → `[items.length, omitted, summary]` equals `[128, 2, "128 of 130 features listed, zoom in to list the rest"]`. View: mount `Viewport2DView` with the fixture state on a 200×100 surface; assert the buttons under `ul.rvis-viewport2d-features[aria-label="Features"]` read `[["Point 2", "true"], ["Area", "false"], ["Edge", "false"]]` as `[textContent, aria-pressed]`, each with `tabIndex === -1`; click "Area" and assert the last sent command has `command === "select"` and `itemId === "area"`; `.rvis-viewport2d-labels`, when present, has `aria-hidden="true"`.
- [ ] **Step 2: Run** `deno test --allow-read --allow-env src/modules/viewport2d/accessibleFeatures.test.ts` — Expected: FAIL, `Module not found`
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** `deno task test && deno task typecheck && deno task lint && deno task check:tokens && deno task check:contracts` — Expected: pass
- [ ] **Step 5: Commit** `git add web/src/modules/viewport2d web/src/workbench/views/workbenchViews.test.tsx && git commit -m "Expose 2D features to assistive technology on the web"`
