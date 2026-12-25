# Using the `rmlui_visual` UI Framework

Any application built with `rmlui_visual` must build its user interface on the
`rmlui_visual` UI framework's public APIs rather than implementing parallel
shells, custom chrome, duplicate widgets, hand-rolled dialogs, standalone
settings screens, separate localization layers, theme overrides, or custom
graph/2D/3D renderers.

This guide summarizes the contract between the framework and host applications.
The machine-checked boundary specification lives in
[`specs/feature_ownership.json`](../specs/feature_ownership.json) (installed
alongside `contract_manifest.json` and `tools/verify_host.py` under
`${rmlui_visual_RESOURCE_DIR}`) and is enforced by
`tools/contracts/check_ui_ownership.py` and `rmlui_visual_add_contract_test()`.

## Ownership contract

| Owned by `rmlui_visual` | Owned by the host application |
| --- | --- |
| Window shell, title bar, menu bar, activity bar, primary/secondary sidebars, panel, status bar, editor tabs, splits, Zen mode | Mountable destinations, view body content, documents, and initial layout defaults |
| Control states, focus management, keyboard navigation, accessibility semantics, and overflow behavior | Domain commands, shortcuts, availability rules (`when` / `enablement`), and business logic |
| Design tokens (`--vscode-*`, `--size-*`, `--space-*`, `--radius-*`), built-in/custom color themes, typography, scaling, reduced motion, and `$(name)` Material Symbols | Branding, font assets, and supported appearance presets |
| Settings panel, validation, layered storage (`User` / `Workspace` / session), keyboard shortcuts editor, portable profiles, and display-language switching | Application-specific setting definitions, reactions to setting changes, storage paths, and English-keyed translation tables |
| Trees, lists, outlines, faceted filtering, Quick Pick, context menus, confirmation dialogs, overlays/toasts, tooltips, and screen-reader announcements | Row data, facet definitions, selection semantics, and handlers for accepted actions |
| User story schema checking, runtime action recording, and guided walkthrough presentation | Writing `stories.json`, publishing context keys checked by stories, and mounting the guide view |
| Node graph viewport, tables, jobs view, inspector/property panel, agent pane, 2D pyramid/vector viewport, and 3D scene viewport | Domain data projection into framework scene/model structs, validation of edits against active documents, and execution |

## Integration tracks

| Track | Entry Point | Config Format | Starter | Key Limits |
| --- | --- | --- | --- | --- |
| **1. Native Desktop (C++17 / RmlUi)** | `rmlui_visual::workbench` (+ `canvas`, `node_graph`, GPU modules) | `WorkbenchManifest` | [`examples/native_starter/`](../examples/native_starter/) | Dawn GPU modules (`gpu_dawn`, `viewport`, `viewport2d`) are Windows MSVC x64 Release only |
| **2. Embedded Browser** | `@rmlui/visual` (types in `web/sdk/index.d.ts`, bundled via `web/sdk.mjs`) | `WorkbenchManifest` | [`examples/web_starter/`](../examples/web_starter/) | Shell, collections, status bar, node graph, themes, locale, stories |
| **3. Headless / Hybrid Bridge** | `rmlui_visual::web_bridge` + `web/build/` (Layer 1 HTTP/WS) | `UiConfig` | [`examples/hybrid_starter/`](../examples/hybrid_starter/) | Adds tables, jobs, dialogs, 2D/3D viewports, and assistant |

## Start with the shared manifest and public entry points

Define UI contributions once in a declarative manifest JSON containing `"ui"`
(`UiConfig` — containers, views, actions, and application settings), optional
`"layout"` defaults, and optional `"policy"` commands. Pair it with optional
`stories.json` and `messages.json` documents.

For the complete copy-pasteable native guide (manifest pitfalls, object lifetimes, canonical per-frame loop, RCSS rules, and feature/component lookup table), start with [`docs/NATIVE_UI_INTEGRATION.md`](NATIVE_UI_INTEGRATION.md) and the minimal runnable starter at [`examples/native_starter/`](../examples/native_starter/).

### Desktop (C++17 / RmlUi)

Link the installed SDK components you need:

```cmake
find_package(rmlui_visual 0.1 CONFIG REQUIRED COMPONENTS workbench canvas node_graph extensions)
target_link_libraries(my_app PRIVATE
  rmlui_visual::workbench
  rmlui_visual::canvas
  rmlui_visual::node_graph
  rmlui_visual::extensions
  RmlUi::Core   # omit only if the host creates no Rml::Context of its own
  glfw
  OpenGL::GL
)
```

Optional components (`inspector`, `scene`, `timeline`, `gpu_dawn`, `viewport`,
`viewport2d`, `session`, `web_bridge`, and headless model components) are
listed in [`docs/NATIVE_UI_INTEGRATION.md`](NATIVE_UI_INTEGRATION.md#8-native-feature-lookup-table) and [`README.md`](../README.md#sdk-components--build-options).

1. Load the manifest (validated against `specs/schemas/workbench_manifest.schema.json`)
   with `load_workbench_manifest_file()` or `load_workbench_manifest_json()`
   (`<rmlui_visual/workbench_manifest.hpp>`).
2. Create `Workbench`, `WorkbenchController`, `ActionRegistry`,
   `ContextKeyService`, and `SettingsStore`.
3. Wire `WorkbenchRegistration`: call `use_settings()` (read booleans with
   `setting_bool()` / `make_bool_setting()`), `configure()`,
   `register_workbench()`, and `register_views()`, and call `apply_settings()`
   each frame before `update()`.
4. Mount host-specific RML content panes with `RmlPanes::bind()` and call
   `sync_host_document()` (`<rmlui_visual/rml_panes.hpp>`) each frame so
   content panes inherit the active theme tokens, DPI scale, reduced motion,
   and icons.
5. Pass `ActionTrigger` when invoking host controls so user stories and
   diagnostics track triggers consistently, and verify with
   `run_workbench_smoke_check()` (`<rmlui_visual/workbench_check.hpp>`).

### Browser (`@rmlui/visual`)

1. Write a thin web adapter entry (for example `apps/web/workbench.tsx`) that
   imports **only** from `@rmlui/visual` and relative `.json` inputs.
2. Mount the shell with `mountWorkbench()` / `createWorkbenchController()`,
   binding host view IDs to content containers and passing `messages`,
   `stories`, `workspace`, and `onSettingsChange`.
3. Bundle the adapter into a single offline `workbench.js` / `workbench.css`
   pair using `buildWorkbench()` from `web/sdk.mjs`.
4. Never import from `web/src/` or create private path aliases to SDK
   internals.

## Framework UI primitives reference

| Capability | Desktop C++ API | Browser `@rmlui/visual` API | Host responsibility |
| --- | --- | --- | --- |
| Shell, title bar, menu bar, activity bar, sidebars, panel, status bar, editor tabs & splits, Zen mode | `WorkbenchManifest`, `WorkbenchRegistration`, `Workbench`, `WorkbenchController`, `WorkbenchLayout`, `SavedWorkbenchLayout`, `EditorGroups`, `SplitView`, `RmlPanes::bind()`, `sync_host_document()`, `run_workbench_smoke_check()` | `mountWorkbench`, `createWorkbenchController`, `mountStatusBar` | Declare views/containers, supply view bodies and documents, choose layout defaults |
| Trees, lists, outlines, diagnostics, faceted filtering | `CollectionSnapshot`, `CollectionRow`, `CollectionFacets`, `place_collection()` | `mountCollection`, `createCollectionFacets` | Supply rows, hierarchy, icons, progress counts, and facet metadata |
| Commands, toolbars, breadcrumbs, toasts/overlays, Quick Pick, context menus, confirmation dialogs, tooltips, announcements | `ActionRegistry`, `place_toolbar()`, `place_action_bar()`, `place_breadcrumbs()`, `place_overlay()`, `open_quick_pick()`, `ContextMenu`, `DialogOverlay`, `Workbench::announce()` | `showQuickPick()`, `confirm()`, `announce()`, `attachToolHelp()` | Register commands, availability rules, tool groups/order, and action handlers |
| Settings, shortcuts, profiles & appearance | `SettingsStore`, `WorkbenchSettingsOptions`, `setting_bool()`, `SettingsPane`, `PreferencesEditor`, `apply_framework_settings()`, `ui_text_scale()` | Built-in Settings panel via `mountWorkbench` (`onSettingsChange`, `setting()`, `setSetting()`) | Declare non-reserved app settings, persist host storage path, react to values |
| Display language & localization | `add_messages()`, `localize()`, `message()`, `current_language()`, `language_revision()` | `messages` option, `t()`, `message()`, `language()` | Author English keys and supply translations table (`messages.json`) |
| User stories & guided walkthroughs | `parse_action_stories()`, `action_story_problems()`, `ActionRecorder`, `StoryGuide` | `stories` option, `controller.stories`, `createStoryGuide()` | Author `stories.json`, publish context keys, place the guide rows |
| Theming, design tokens & icons | `Workbench::theme_stylesheet()`, `design_tokens_stylesheet()`, `design_metric()`, `$(name)` Material Symbols | `--vscode-*`, `--size-*`, `--space-*`, `--radius-*` tokens, `$(name)`, `VSCODE_BUILTIN_THEMES`, `resolveThemeVariables` | Select theme presets and optional color customizations; register matching fonts |
| Node graphs, tables, jobs, inspector/properties, 2D & 3D viewports, agent pane | `NodeGraphView`, `TablePane` / `TableView`, `JobsViewPane`, `PropertyPanel` / `Inspector`, `AgentPane` / `AgentSession`, `ViewportModule`, `Viewport2DRenderer` | `createNodeGraphViewport`; `@rmlui/visual` does not export the others | Project domain data into framework models and validate edits/commands |

## What host applications must not do

The ownership checker rejects these shortcuts:

- Do not hand-roll duplicate shells, activity/title/status bars, tab strips,
  Quick Pick popups, confirmation modals, settings panels, or custom 2D-canvas
  node graphs or minimaps.
- Do not include private headers (`detail/`, `internal/`, `private/`,
  `core/*/src/`, `modules/*/src/`), import `web/src/`, alias `@rmlui/visual` to
  local files, or copy/fork framework types (`Workbench`, `WorkbenchStore`,
  `UiConfig`, `UiWorkbenchConfig`, `SettingDefinition`, `AppShell`,
  `WorkbenchTitleBar`, etc.).
- Do not override framework-owned tab, navigation, or tool-state CSS/RCSS
  selectors, tab metric/color tokens, or tab theme color roles.
- Do not redefine reserved framework settings (`appearance.*`,
  `accessibility.*`, `workbench.*`, `editor.*`, `notifications.*`,
  `extension.*`, `local.*`).
- Do not hand-edit or bypass `workbench.js` / `workbench.css` generated by
  `web/sdk.mjs` `buildWorkbench()`.

## Required host verification gates

Prefer the CMake gate exported by `find_package(rmlui_visual)` (works from an installed SDK with zero source checkout):

```cmake
rmlui_visual_add_contract_test(
  TARGET my_app
  MANIFEST "${CMAKE_CURRENT_SOURCE_DIR}/manifest.json"
  FEATURES appearance workbench settings)
```

Or run the standalone verifier directly against the installed `contract_manifest.json`:

```sh
python <sdk>/share/rmlui_visual/tools/verify_host.py --host . \
  --source <cpp_dir> \
  --manifest manifest.json \
  --web-adapter <entry.tsx> \
  --web-bundle <out_dir> \
  --features appearance,workbench,settings
```

For monorepo hygiene (when pointing at an `rmlui_visual` source checkout):

```sh
# 1. Verify framework ownership boundaries (and optional web bundle provenance)
python <rmlui_visual>/tools/contracts/check_ui_ownership.py --host . \
  --host-source <cpp_dir> \
  --web-adapter <entry.tsx> \
  --web-bundle <out_dir>
# Add --host-features <profile.json> to require full feature coverage across all registry IDs.

# 2. For localized apps supplying apps/messages.json (or pass --messages <file>):
python <rmlui_visual>/tools/contracts/check_locales.py --host .
```

For browser bundles, verify offline output without writing files using
`buildWorkbench({ entry, outDir, name, check: true })` from `web/sdk.mjs`.
For interactive behavior, run your host's `--check` smoke check and replay
your declared user stories on both desktop and browser.
