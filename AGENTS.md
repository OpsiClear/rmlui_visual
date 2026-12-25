# AGENTS.md

Fast router for coding agents integrating with or contributing to `rmlui_visual`.

## Where to Start

| Task | Read First | Working Example / Spec |
| --- | --- | --- |
| Integrate the **native C++17 / RmlUi UI** into a host app | [`docs/NATIVE_UI_INTEGRATION.md`](docs/NATIVE_UI_INTEGRATION.md) | [`examples/native_starter/`](examples/native_starter/) |
| Integrate the **browser `@rmlui/visual` UI** into a host app | [`docs/USING_THE_UI_FRAMEWORK.md`](docs/USING_THE_UI_FRAMEWORK.md) | [`docs/reference/WEB_AND_BRIDGE.md`](docs/reference/WEB_AND_BRIDGE.md#embedding-the-browser-workbench) |
| Check **framework vs. host ownership** & verification gates | [`specs/feature_ownership.json`](specs/feature_ownership.json) | `tools/contracts/check_ui_ownership.py` |
| Contribute to **`rmlui_visual` itself** (build, tests, conventions) | [`CLAUDE.md`](CLAUDE.md) | [`README.md`](README.md) |

## Integration Tracks

| Track | Entry Point | Config Format | Starter | Key Limits |
| --- | --- | --- | --- | --- |
| **1. Native Desktop (C++17 / RmlUi)** | `rmlui_visual::workbench` (+ `canvas`, `node_graph`, GPU modules) | `WorkbenchManifest` | [`examples/native_starter/`](examples/native_starter/) | Dawn GPU modules (`gpu_dawn`, `viewport`, `viewport2d`) are Windows MSVC x64 Release only |
| **2. Embedded Browser** | `@rmlui/visual` (types in `web/sdk/index.d.ts`, bundled via `web/sdk.mjs`) | `WorkbenchManifest` | [`examples/web_starter/`](examples/web_starter/) | Shell, collections, status bar, node graph, themes, locale, stories |
| **3. Headless / Hybrid Bridge** | `rmlui_visual::web_bridge` + `web/build/` (Layer 1 HTTP/WS) | `UiConfig` | [`examples/hybrid_starter/`](examples/hybrid_starter/) | Adds tables, jobs, dialogs, 2D/3D viewports, and assistant |

## Non-Negotiable Integration Rules

1. **Use public framework APIs only.** Never include private headers (`detail/`, `internal/`, `private/`, `core/*/src/`, `modules/*/src/`), import `web/src/`, or copy/fork framework types. Installed SDKs exclude `detail/` physically and ship `<rmlui_visual/version.hpp>` (`RMLUI_VISUAL_CONTRACT_VERSION`).
2. **Start from `WorkbenchManifest` + `WorkbenchRegistration` (Tracks 1–2) or `UiConfig` (Track 3).** Wrap config in top-level `{"ui": { "schemaVersion": 1, ... }, "layout": {...}}`. Load with `load_workbench_manifest_file()` / `load_workbench_manifest_json()` (unknown keys, invalid icons, and wrapped `$(...)` in `activityIcon` are rejected). Reference `specs/schemas/*.schema.json` in `"$schema"`.
3. **Link `RmlUi::Core`, `glfw`, and `OpenGL::GL` explicitly** when your native host creates a GLFW window and host RML document (`rmlui_visual::workbench` links them `PRIVATE`).
4. **Do not duplicate auto-bound actions or reserved settings.** `register_workbench()` + `use_settings()` auto-bind area toggles (`Ctrl+B`, `Ctrl+J`, `Ctrl+Alt+B`), `settingsAction` (`Ctrl+,`), `themeAction`, `colorThemeAction`, `compactRailAction`, and `workbench.action.showCommands` (when `menubar.help` exists). Never define settings under `appearance.`, `accessibility.`, `workbench.`, `editor.`, `notifications.`, `extension.`, or `local.`. Use `setting_bool()` / `make_bool_setting()` / `Settings::bool_value()` instead of raw `"on"`/`"off"` string checks.
5. **Use framework tokens, helpers, and smoke checks.** Use `sync_host_document()`, `RmlPanes::bind()`, `run_workbench_smoke_check()`, and `--vscode-*` / `--size-*` / `--space-*` / `--radius-*` tokens only (no hardcoded colors or `dp`/`px`), and never override framework-owned tab, navigation, or tool-state selectors.
6. **Verify before finishing:**
   - Preferred (works from installed SDK with zero source checkout): `rmlui_visual_add_contract_test(TARGET my_app MANIFEST manifest.json FEATURES ...)` in CMake, or:
     ```sh
     python <sdk>/share/rmlui_visual/tools/verify_host.py --host <app> --source <cpp_dir> --manifest manifest.json
     ```
   - Full monorepo hygiene (in-tree source checkout only):
     ```sh
     python tools/contracts/check_ui_ownership.py --host <app> --host-source <cpp_dir>
     python tools/contracts/check_locales.py --host <app>
     ```

## CMake Component Quick-Pick

| Need | `find_package(rmlui_visual 0.1 CONFIG REQUIRED COMPONENTS ...)` | Requires Build Option |
| --- | --- | --- |
| Headless models, jobs, operators, animation | `model` `jobs` `operators` `animation` `scene_model` `inspector_model` `timeline_model` `node_graph_model` | Default (always built) |
| Desktop shell, panes, settings, collections | `workbench` (+ `extensions`, `project`, `session`) | `RMLUI_VISUAL_BUILD_WORKBENCH=ON` (default) |
| 2D canvas or node graph | `canvas`, `node_graph` | `RMLUI_VISUAL_BUILD_WORKBENCH=ON` |
| Web bridge (headless HTTP/WebSocket) | `web_bridge` (+ `session`) | `RMLUI_VISUAL_BUILD_WEB_BRIDGE=ON` |
| GPU modules (inspector, scene, timeline, 2D/3D viewports) | `inspector` `scene` `timeline` `gpu_dawn` `viewport` `viewport2d` | `RMLUI_VISUAL_BUILD_MODULES=ON` (+ `RMLUI_VISUAL_BUILD_DAWN=ON` for `gpu_dawn`, `viewport`, `viewport2d`) |

## Deep Reference

All detailed subsystem docs live under `docs/reference/`:
[`WORKBENCH_REFERENCE.md`](docs/reference/WORKBENCH_REFERENCE.md) ·
[`THEMING_AND_ICONS.md`](docs/reference/THEMING_AND_ICONS.md) ·
[`CANVAS_AND_MODULES.md`](docs/reference/CANVAS_AND_MODULES.md) ·
[`WEB_AND_BRIDGE.md`](docs/reference/WEB_AND_BRIDGE.md) ·
[`MIGRATION.md`](docs/reference/MIGRATION.md)
