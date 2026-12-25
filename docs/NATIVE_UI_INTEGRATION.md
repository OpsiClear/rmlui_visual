# Native UI Integration Guide

Concise guide for integrating `rmlui_visual`'s native C++17 / RmlUi workbench into a host application. For the complete runnable example, see [`examples/native_starter/`](../examples/native_starter/). For ownership boundaries and browser rules, see [`docs/USING_THE_UI_FRAMEWORK.md`](USING_THE_UI_FRAMEWORK.md) and [`specs/feature_ownership.json`](../specs/feature_ownership.json).

## 1. Golden Path (5 Steps)

1. **Declare the UI once in `manifest.json`** (`{"$schema": ".../workbench_manifest.schema.json", "ui": {...}, "layout": {...}}`): title bar menus, docked containers, views, actions, layout defaults, and non-reserved app settings.
2. **Load and validate the manifest** with `load_workbench_manifest_file()` / `load_workbench_manifest_json()` (`<rmlui_visual/workbench_manifest.hpp>`).
3. **Wire settings, options, and window**: create `SettingsStore`, `WorkbenchRegistration`, `ViewLayout`, `ContextKeyService`, `ActionRegistry`, and `WorkbenchController`. Call `registration.use_settings()` (read booleans with `setting_bool()` / `make_bool_setting()`), `registration.configure(options)`, construct `Workbench`, create a host `Rml::Context`, and attach `GlfwInput`.
4. **Register containers, views, and host actions**: call `registration.register_workbench()` and `registration.register_views()`. Attach framework `CollectionSnapshot` callbacks for lists/trees/logs, or mount host RML panes with `RmlPanes::bind()` (`<rmlui_visual/rml_panes.hpp>`).
5. **Run the canonical per-frame loop** (Section 5), call `sync_host_document()` (Section 6), and add a `--check` mode calling `run_workbench_smoke_check()` (`<rmlui_visual/workbench_check.hpp>`).

## 2. CMake Integration

### Installed SDK (recommended)

```cmake
cmake_minimum_required(VERSION 3.22)
project(my_app LANGUAGES CXX)

find_package(rmlui_visual 0.1 CONFIG REQUIRED COMPONENTS workbench)
add_executable(my_app src/main.cpp)
target_compile_features(my_app PRIVATE cxx_std_17)
target_link_libraries(my_app PRIVATE
  rmlui_visual::workbench
  RmlUi::Core   # omit only if the host creates no Rml::Context of its own
  glfw
  OpenGL::GL
)
```

> **Important:** `RmlUi::Core`, `glfw`, and `OpenGL::GL` are `PRIVATE` dependencies of `rmlui_visual::workbench` because public `rmlui_visual/` headers never include RmlUi or GLFW. Any host that creates a GLFW window and host RML document must link them explicitly.

### In-tree `add_subdirectory`

```cmake
add_subdirectory(path/to/rmlui_visual)
target_link_libraries(my_app PRIVATE rmlui_visual::workbench RmlUi::Core glfw OpenGL::GL)
```

In a source build, include directories are **per target**: link every `rmlui_visual::*` component whose headers you include (e.g., `rmlui_visual::jobs` for `<rmlui_visual/jobs.hpp>`, `rmlui_visual::node_graph` for `<rmlui_visual/node_graph.hpp>`). Installed SDKs expose a flat `include/rmlui_visual/` layout, so `#include` lines do not change.

## 3. Manifest JSON Schema & Gotchas

Minimal valid `manifest.json` (adapted from [`examples/native_starter/manifest.json`](../examples/native_starter/manifest.json)):

```json
{
  "$schema": "../../specs/schemas/workbench_manifest.schema.json",
  "ui": {
    "schemaVersion": 1,
    "title": "My App",
    "workbench": {
      "statusBarHeightDp": 24,
      "settings": ["workbench.statusBarVisible"],
      "titleBar": {
        "appIcon": "$(layers)",
        "menus": [
          { "id": "file", "title": "File", "surface": "menubar.file" },
          { "id": "view", "title": "View", "surface": "menubar.view" },
          { "id": "help", "title": "Help", "surface": "menubar.help" }
        ]
      }
    },
    "contributions": {
      "containers": [
        { "id": "app.explorer", "title": "Explorer", "defaultArea": "PrimarySideBar", "activityIcon": "folder", "views": ["app.items"] },
        { "id": "app.details", "title": "Inspector", "defaultArea": "SecondarySideBar", "activityIcon": "tune", "views": ["app.inspector"] },
        { "id": "app.output", "title": "Output", "defaultArea": "Panel", "activityIcon": "terminal", "views": ["app.log"] }
      ],
      "views": [
        { "id": "app.items", "title": "Items", "defaultArea": "PrimarySideBar", "container": "app.explorer" },
        { "id": "app.inspector", "title": "Details", "defaultArea": "SecondarySideBar", "container": "app.details" },
        { "id": "app.log", "title": "Log", "defaultArea": "Panel", "container": "app.output" },
        { "id": "app.editor", "title": "Workspace", "defaultArea": "Editor", "fixedContainer": true }
      ],
      "actions": [
        { "id": "app.addItem", "title": "Add Item", "category": "File", "shortcut": "Ctrl+N",
          "placements": [{ "surface": "menubar.file", "group": 0, "order": 0 }, { "surface": "palette" }] },
        { "id": "app.colorTheme", "title": "Color Theme", "category": "View",
          "placements": [{ "surface": "menubar.view", "group": 6, "order": 0 }, { "surface": "palette" }] },
        { "id": "app.settings", "title": "Settings", "category": "View", "shortcut": "Ctrl+,",
          "placements": [{ "surface": "menubar.view", "group": 6, "order": 1 }, { "surface": "palette" }] }
      ],
      "settings": [
        { "id": "app.showSummary", "title": "Show Summary Banner", "section": "App", "default": true }
      ]
    }
  },
  "layout": {
    "primaryFraction": 0.22,
    "secondaryFraction": 0.24,
    "panelFraction": 0.24,
    "layoutControls": [
      "workbench.action.toggleSidebarVisibility",
      "workbench.action.togglePanel",
      "workbench.action.toggleAuxiliaryBar"
    ],
    "settingsAction": "app.settings",
    "colorThemeAction": "app.colorTheme",
    "toolHelp": { "app.explorer": "Browse items", "app.settings": "Configure preferences" }
  }
}
```

### Common Manifest Pitfalls

| Pitfall | Rule |
| --- | --- |
| Missing `"ui"` wrapper | `load_workbench_manifest_*()` requires `{"ui": { "schemaVersion": 1, ... }, "layout": {...}, "policy": [...]}`. Raw `UiConfig` files (like `examples/ui_config/studio_workbench.json`) omit `"ui"` and are for `load_ui_config_*()`. |
| Icon syntax mismatch | `containers[].activityIcon` takes a **bare** Material Symbol name (`"folder"`, `"tune"`). `titleBar.appIcon`, status bar items, `Control::glyph`, and `ActionBarItem::glyph` use `"$(name)"`. Every name must exist in the embedded subset ([`third_party/material-symbols/codepoints.txt`](../third_party/material-symbols/codepoints.txt), listed in Section 7). |
| Editor views in containers | Views with `"defaultArea": "Editor"` do **not** belong to any container. `PrimarySideBar`, `SecondarySideBar`, and `Panel` views belong to containers. |
| Double-registering auto-bound actions | `register_workbench()` + `use_settings()` automatically bind `workbench.action.toggleSidebarVisibility` (`Ctrl+B`), `workbench.action.togglePanel` (`Ctrl+J`), `workbench.action.toggleAuxiliaryBar` (`Ctrl+Alt+B`), layout actions, `layout.settingsAction` (`Ctrl+,` default), `layout.themeAction`, `layout.colorThemeAction`, `layout.compactRailAction`, and `workbench.action.showCommands` (`Ctrl+Shift+P` when a `menubar.help` menu exists and the manifest does not declare it). Do not re-add them to `ActionRegistry`. |
| Reserved setting prefixes | Do not define settings starting with `appearance.`, `accessibility.`, `workbench.`, `editor.`, `notifications.`, `extension.`, or `local.`. |
| Boolean settings type | `"default": true/false` in `ui.contributions.settings` is stored in `SettingValue` (`std::variant<std::string, double>`) as `"on"` / `"off"` strings, **not** `bool`. Prefer `setting_bool(value)` / `make_bool_setting(enabled)` / `Settings::bool_value(id)` instead of raw string comparisons. |
| Unknown keys & icons | `load_workbench_manifest_*()` rejects unknown keys (in `ui`, `layout`, `policy[]`), wrapped `$(...)` in `activityIcon`, unknown Material Symbol names, and Editor views placed in containers. Reference `specs/schemas/workbench_manifest.schema.json` in `"$schema"` for editor validation. |
| Registration call order | Call `use_settings()` before `register_workbench()`, and `register_workbench()` before `register_views()`. Out-of-order calls throw `std::logic_error`. |

## 4. Object Lifetime & Destruction Order

The OpenGL context must stay current during `Workbench` construction, rendering, and destruction. Only one `Workbench` may own the RmlUi runtime at a time.

Declare members in this order (C++ destroys in reverse):

1. **Must outlive `Workbench`:**
   - Font byte buffers passed to `Options::fonts`
   - Anything captured by `Options::log` (it can fire inside `~Workbench`)
   - `WorkbenchManifest` (must outlive `WorkbenchRegistration` and remain unchanged)
   - `SettingsStore` (must outlive `WorkbenchRegistration` and `ActionRegistry`)
   - `ViewLayout`, `ContextKeyService`, `ActionRegistry`, `WorkbenchController`, `WorkbenchRegistration`
2. **`Workbench`** itself
3. **Must be constructed *after* `Workbench` and destroyed *before* `Workbench`:**
   - Host `Rml::Context` (remove with `Rml::RemoveContext()` on destroy)
   - Host `Rml::ElementDocument` (call `document->Close()` on destroy)
   - `GlfwInput`
   - Framework panes attached to host/workbench documents: `TablePane`, `SettingsPane`, `JobsViewPane`, `DialogOverlay`, `ContextMenu`, `NodeGraphView`

## 5. Canonical Per-Frame Loop

Call these steps in exact order each frame:

```cpp
// 1. Drain assistive-technology requests so they act like clicks this frame.
workbench.take_accessibility_requests();

// 2. Dispatch chrome commands and status bar clicks from the previous frame.
controller.dispatch(workbench);
for (const auto& item : workbench.take_status_actions()) {
    actions.invoke(item.target, {}, ActionTrigger::Click);
}

// 3. Build a fresh Frame from current window/framebuffer metrics.
Frame frame;
frame.width = surface.width;
frame.height = surface.height;
frame.framebuffer_scale = surface.framebuffer_scale();
// Windows/X11: framebuffer_scale == 1, content_scale carries DPI; macOS Retina: both equal 2.
frame.scale = surface.content_scale / frame.framebuffer_scale;
frame.contrast = system_contrast_colors();

// 4. Combine user settings (zoom, text size, density, theme, reduced motion) into frame.
registration.apply_settings(workbench, frame, controller);

// 4. Update chrome and present the registration-managed Settings panel.
//    Pass extra_controls as the 5th argument when appending host Options::controls.
registration.update(workbench, frame, controller, actions);

// 5. Place the title bar and compute top/status insets.
const auto insets = registration.insets(workbench, frame);

// 6. Dispatch title bar menu/command-center requests.
registration.dispatch_title(workbench, actions);

// 7. Present menus/pickers/palette (loops internally when an item chains into another popup).
registration.present_popups(workbench, actions, frame, insets.command_height);

// 8. Present docked regions, optional toolbar, editor groups, and status bar.
const auto geometry = controller.present(workbench, frame, insets, {}, true, true);
controller.place_editors(workbench, geometry.editor);
workbench.place_status_bar(geometry.status_bar, make_status_bar());

// 9. Sync host Rml::Context dimensions, DPI ratio, reduced motion, and active theme tokens.
//    (Rml::ElementDocument is the body element.)
sync_host_document(workbench, frame, *content, *document, host_rcss, applied_theme,
    surface.pixel_width, surface.pixel_height);

// 10. Update host document, publish accessibility, and render both contexts + Quick Pick.
content->Update();
workbench.publish_accessibility();
workbench.render(surface.pixel_width, surface.pixel_height, *content);
workbench.render_quick_pick(surface.pixel_width, surface.pixel_height);
```

- **Extra host `Options::controls`:** pass your host `ControlState` vector to `registration.update(workbench, frame, controller, actions, extra_controls)`. It merges them with `registration.sync()` in `Options::controls` order and keeps the registration-managed `SettingsPane` active.
- **Startup flash & resize repaint:** create the GLFW window with `GLFW_VISIBLE = GLFW_FALSE`, call `glfwShowWindow()` only after the first rendered frame, and register `glfwSetWindowRefreshCallback()` to redraw during live resize drags on Windows/macOS (cleared before exit).
- **Event-driven sleep:** after step 10, pass `std::min(content->GetNextUpdateDelay(), workbench.next_update_delay())` (clamped as needed) to `glfwWaitEventsTimeout()`. For `JobSystem`, call `jobs.set_wake([] { glfwPostEmptyEvent(); });` before submitting work.

## 6. Host Content RML & RCSS Rules

### Sync the active theme sheet first in your document

Call `sync_host_document()` from `<rmlui_visual/rml_panes.hpp>` each frame:

```cpp
sync_host_document(workbench, frame, *content, *document, host_rcss, applied_theme,
    surface.pixel_width, surface.pixel_height);
```

It sets context dimensions, updates the DPI ratio (calling `refresh_design_metrics()` on change), applies `set_reduced_motion()`, compiles `workbench.theme_stylesheet()` + `workbench_views_stylesheet` (when `include_views_stylesheet` is `true`, the default) + `host_rcss`, updates the `vs`/`vs-dark`/`hc-black`/`hc-light`/`contrast` classes on the document, and calls `document.Show()` on first load.

### Mount panes with `RmlPanes`

Keep pane root elements as direct children of a full-size positioned `<body>`. In `register_views()`:

```cpp
panes.bind(view, workbench, framebuffer_scale);
```

(`RmlPanes::bind()` wires `on_layout`, `on_visibility_changed`, and `on_focus`.)

### RCSS & button rules

- Use `append_view_button()` with `.rv-view-actions` / `.rv-view-button` from `<rmlui_visual/workbench_views_stylesheet.hpp>` for standard buttons.
- **No hardcoded colors or `dp`/`px` lengths:** use `--vscode-*`, `--size-*`, `--space-*`, `--radius-*`, `--font-*`, `--line-*`, `--border-width`, `--border-indicator`.
- **Avoid `border:` shorthand with `var()`** on elements whose border color changes; set `border-width` and `border-color` separately (RmlUi expands shorthands with variables in unspecified order).
- Add `button > * { pointer-events: none; }` so clicks target the `<button>` element rather than its child span/icon.
- Never override framework-owned tab, navigation, or tool-state selectors, tokens, or theme color roles (enforced by `check_ui_ownership.py`).

## 7. Day-2 Native Recipes

### Fonts (`Options::fonts`)

Load Regular and Semibold TTF/OTF bytes into buffers that outlive `Workbench` (the SDK installs IBM Plex Sans under `${rmlui_visual_RESOURCE_DIR}/fonts/`), register them with the same family name, and match `font-family` on your host `<body>`:

```cpp
options.fonts = {
    {font_regular.data(), font_regular.size(), "IBM Plex Sans"},
    {font_bold.data(), font_bold.size(), "IBM Plex Sans", false, true},
};
```

```xml
<body style="font-family: IBM Plex Sans">
```

### Workbench-mounted vs. host-RML-parented views

- **`TablePane(Workbench&, ...)`** lives in the workbench's own pane layer. `GlfwInput` only auto-routes the covering `modal_pane()` (such as `SettingsPane`), **not** non-modal `TablePane`s — so hosts using `GlfwInput` must forward pointer/key events to `TablePane::input()` themselves, or instead embed **`TableView(Rml::Element&, ...)`** inside the host RML document.
- **`TableView`**, **`JobsViewPane`**, **`DialogOverlay`**, **`ContextMenu`**, and **`NodeGraphView`** mount onto a host `Rml::Element&` and require `rmlui_visual::workbench_views_stylesheet` right after `workbench.theme_stylesheet()`.

### Dynamic / multi-tab editors & splits

Register each editor view with `ViewArea::Editor` (set `document_title = true` for document filenames so tab labels are not translated). Use `RmlPanes::create_editor(id, *body)` to keep editor panes adjacent in Tab order even when split, then drive tabs through `WorkbenchController`:

```cpp
controller.open_editor("doc-a");
controller.open_editor_beside("doc-b", "doc-a", SplitDirection::Right);
controller.set_editor_dirty("doc-b", true);
```

### Custom toolbar buttons (`place_toolbar`)

Declare the role in `manifest.json` on each action (`"toolbar": {"role": "choice"|"toggle"|"command", "group": "..."}`), append matching `Control` entries to `Options::controls` after `registration.configure(options)`, pass your host `ControlState` items to `registration.update(workbench, frame, controller, actions, extra_controls)` (which keeps the managed `SettingsPane` active), and call `workbench.place_toolbar(editor.x, editor.y, editor.width, {}, "More Actions")` above `controller.place_editors()`.

### Persisting layout (`workbench_layout_io.hpp`)

Save and restore dock positions, panel alignment, collapse states, and sidebar/panel sizes as schema-versioned JSON (atomic writes, never throws on I/O errors):

```cpp
if (auto saved = load_workbench_layout_file(layout_path)) {
    apply_workbench_layout(layout, *saved);
}
save_workbench_layout_file(layout_path, capture_workbench_layout(layout));
```

### English-only settings (`WorkbenchSettingsOptions`)

Omit the display-language row (and any other excluded framework settings) cleanly when calling `use_settings()`:

```cpp
registration.use_settings(store, WorkbenchSettingsOptions{false}, on_change);
```

### Embedded Material Symbols subset

All 95 icon names available in `third_party/material-symbols/codepoints.txt` (use bare names in `activityIcon`, `"$(name)"` everywhere else):

`3d_rotation`, `account_tree`, `add`, `arrow_back`, `arrow_downward`, `arrow_forward`, `arrow_selector_tool`, `arrow_upward`, `biotech`, `bookmark`, `brush`, `bug_report`, `check`, `check_circle`, `chevron_left`, `chevron_right`, `circle`, `close`, `code`, `content_copy`, `content_paste`, `crop_square`, `delete`, `deployed_code`, `description`, `deselect`, `diamond`, `dock_to_bottom`, `dock_to_left`, `dock_to_right`, `donut_large`, `download`, `edit`, `error`, `expand_less`, `expand_more`, `extension`, `filter_list`, `filter_none`, `fit_screen`, `folder`, `folder_copy`, `folder_open`, `format_shapes`, `history`, `hub`, `image`, `info`, `keyboard`, `layers`, `link`, `lock`, `menu`, `minimize`, `more_horiz`, `more_vert`, `note_add`, `notifications`, `open_in_new`, `palette`, `pause`, `pentagon`, `play_arrow`, `polyline`, `push_pin`, `radio_button_unchecked`, `rectangle`, `redo`, `refresh`, `remove`, `repeat`, `restart_alt`, `save`, `scatter_plot`, `schema`, `school`, `search`, `select_all`, `settings`, `shape_line`, `skip_next`, `skip_previous`, `splitscreen`, `star`, `stop`, `straighten`, `terminal`, `tune`, `undo`, `upload`, `view_in_ar`, `view_sidebar`, `visibility`, `visibility_off`, `warning`

## 8. Native Feature Lookup Table

| Capability | CMake Component | Public Header (`rmlui_visual/...`) | Key API |
| --- | --- | --- | --- |
| Shell & manifest | `workbench` | `version.hpp`, `workbench_manifest.hpp`, `workbench.hpp`, `widget_manager.hpp`, `workbench_layout_io.hpp`, `workbench_check.hpp` | `contract_version`, `load_workbench_manifest_file()`, `WorkbenchManifest`, `WorkbenchRegistration`, `Workbench`, `WorkbenchController`, `SavedWorkbenchLayout`, `capture_workbench_layout()`, `apply_workbench_layout()`, `load_workbench_layout_file()`, `save_workbench_layout_file()`, `run_workbench_smoke_check()` |
| Input routing | `workbench` | `glfw_input.hpp` | `GlfwInput`, `GlfwInputOptions` |
| Host RML panes | `workbench` | `rml_panes.hpp`, `design_tokens.hpp`, `workbench_views_stylesheet.hpp` | `RmlPanes`, `RmlPanes::bind()`, `sync_host_document()`, `Workbench::theme_stylesheet()`, `refresh_design_metrics()`, `append_view_button()` |
| Collections, trees, facets | `model`, `workbench` | `collection.hpp`, `workbench.hpp` | `CollectionSnapshot`, `CollectionRow`, `CollectionFacets`, `ViewPaneDescriptor::collection` |
| Settings, profiles, locale | `extensions`, `model`, `workbench` | `settings.hpp`, `settings_store.hpp`, `portable_preferences.hpp`, `locale.hpp`, `settings_pane.hpp`, `preferences_editor.hpp` | `setting_bool()`, `make_bool_setting()`, `Settings::bool_value()`, `WorkbenchSettingsOptions`, `SettingsStore`, `user_settings_file()`, `SettingsPane`, `PreferencesEditor`, `localize()`, `add_messages()` |
| User feedback & view states | `model` | `user_message.hpp`, `view_state.hpp`, `wait_tier.hpp` | `UserMessage`, `format_user_message()`, `ViewState`, `describe_view_state()`, `WaitIndicator` |
| Toolbars, breadcrumbs, overlays, Quick Pick, status bar | `workbench` | `workbench.hpp`, `widgets.hpp`, `status_bar.hpp`, `quick_pick.hpp` | `place_toolbar()`, `place_breadcrumbs()`, `place_overlay()`, `place_action_bar()`, `open_quick_pick()`, `place_status_bar()` |
| Tables | `model`, `workbench` | `table.hpp`, `table_pane.hpp`, `table_view.hpp` | `TableSnapshot`, `TablePane`, `TableView` |
| Background jobs & view | `jobs`, `model`, `workbench` | `jobs.hpp`, `jobs_view.hpp`, `jobs_view_pane.hpp` | `JobSystem`, `JobHandle`, `JobsSnapshot`, `JobsViewPane` |
| Dialogs & context menus | `model`, `workbench` | `dialog.hpp`, `dialog_overlay.hpp`, `context_menu.hpp` | `DialogState`, `DialogOverlay`, `ContextMenu` |
| Property panel markup | `model`, `workbench` | `property_field.hpp`, `property_panel.hpp` | `PropertyField`, `property_panel_markup()` |
| 2D canvas | `canvas` | `canvas.hpp`, `canvas_types.hpp`, `canvas_navigation.hpp` | `Canvas`, `CanvasShape`, `CanvasView` |
| Node graph | `node_graph` | `node_graph_model.hpp`, `node_graph.hpp` | `GraphScene`, `NodeGraphView`, `NodeGraphOptions` |
| Dawn GPU modules | `inspector`, `scene`, `timeline`, `viewport`, `viewport2d` | `inspector.hpp`, `scene.hpp`, `timeline.hpp`, `viewport.hpp`, `viewport2d.hpp` | `Inspector`, `Scene`, `Timeline`, `ViewportModule`, `Viewport2DRenderer` |
| Assistant & vision | `session`, `workbench` | `agent_session.hpp`, `agent_pane.hpp`, `viewport_image.hpp` | `AgentSession`, `AgentPane`, `encode_viewport_png()` |
| User stories | `model`, `extensions` | `action_stories.hpp`, `action_stories_loader.hpp`, `story_guide.hpp` | `parse_action_stories()`, `ActionRecorder`, `StoryGuide` |

## 9. Host Verification Checklist

Prefer the CMake gate exported by `find_package(rmlui_visual)` (works from an installed SDK with zero source checkout):

```cmake
rmlui_visual_add_contract_test(
  TARGET my_app
  MANIFEST "${CMAKE_CURRENT_SOURCE_DIR}/manifest.json"
  FEATURES appearance workbench settings)
```

Or run the standalone verifier directly:

```sh
python <sdk>/share/rmlui_visual/tools/verify_host.py --host . --source <cpp_dir> --manifest manifest.json --features appearance,workbench,settings
```

For full monorepo hygiene (when pointing at an `rmlui_visual` source checkout):

```sh
python <rmlui_visual>/tools/contracts/check_ui_ownership.py --host . --host-source <cpp_dir>
# For localized apps supplying apps/messages.json (or pass --messages <file>):
python <rmlui_visual>/tools/contracts/check_locales.py --host .
```

English-only apps without a translation table skip `check_locales.py --host` (and can pass `WorkbenchSettingsOptions{false}` to `registration.use_settings()` to omit the display-language setting).

Also provide a hidden-window `--check` mode calling `run_workbench_smoke_check()` (`<rmlui_visual/workbench_check.hpp>`, as in [`examples/native_starter/src/main.cpp`](../examples/native_starter/src/main.cpp)) to verify zero RmlUi logs across built-in/high-contrast themes, non-zero pane bounds, Settings/Command Palette open & dismiss, and optional `stories.json` validity.

For deeper subsystem details, see [`docs/reference/WORKBENCH_REFERENCE.md`](reference/WORKBENCH_REFERENCE.md), [`docs/reference/THEMING_AND_ICONS.md`](reference/THEMING_AND_ICONS.md), and [`docs/reference/CANVAS_AND_MODULES.md`](reference/CANVAS_AND_MODULES.md).
