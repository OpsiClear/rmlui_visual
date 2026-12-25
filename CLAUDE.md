# CLAUDE.md

`rmlui_visual` is a C++17 workbench and headless session engine (`core/`, `modules/`, `apps/`, with C++20 in the Dawn targets), paired with a SolidJS Layer 1 web frontend and JS/TS SDK (`web/`), and a Python nanobind + remote SDK (`bindings/python/`). Preserve public C++ APIs and Layer 1 protocol compatibility for downstream hosts.

## Host applications must use the UI framework

Any application using `rmlui_visual` must build its UI on the public framework APIs rather than custom chrome, duplicate widgets, standalone settings screens, hand-rolled dialogs, separate localization layers, theme overrides, or custom graph/2D/3D renderers. See [`AGENTS.md`](AGENTS.md), [`docs/NATIVE_UI_INTEGRATION.md`](docs/NATIVE_UI_INTEGRATION.md), [`examples/native_starter/`](examples/native_starter/), [`docs/USING_THE_UI_FRAMEWORK.md`](docs/USING_THE_UI_FRAMEWORK.md), and [`specs/feature_ownership.json`](specs/feature_ownership.json) (installed to `${rmlui_visual_RESOURCE_DIR}`).

- **Desktop entry points:** `<rmlui_visual/version.hpp>`, `load_workbench_manifest_file()` / `load_workbench_manifest_json()`, `WorkbenchRegistration`, `Workbench`, `WorkbenchController`, `RmlPanes::bind()`, `sync_host_document()`, `run_workbench_smoke_check()`, and `Workbench::theme_stylesheet()` first in every host RML document.
- **Browser entry points:** import only from `@rmlui/visual` (declarations in `web/sdk/index.d.ts`) and relative `.json` inputs, mount via `mountWorkbench()` / `createWorkbenchController()`, and bundle via `buildWorkbench()` in `web/sdk.mjs`.
- **Three starter tracks:** `examples/native_starter/` (Track 1 native desktop), `examples/web_starter/` (Track 2 embedded `@rmlui/visual`), and `examples/hybrid_starter/` (Track 3 headless/hybrid `WebBridge`). JSON Schemas live in `specs/schemas/`.
- **Forbidden shortcuts:** private headers (`detail/`, `internal/`, `private/`, `core/*/src/`, `modules/*/src/`), `web/src/` imports or private aliases, forked framework types/chrome, overriding framework-owned tab/navigation/tool-state selectors or tab tokens/theme roles, redefining reserved framework settings, or hand-editing generated `workbench.js` / `workbench.css`.
- **Host verification gates:** installed SDK `rmlui_visual_add_contract_test()` / `tools/contracts/verify_host.py --host <app> [--source <cpp_dir>] [--manifest <file>] [--features <csv>]`, plus monorepo `python tools/contracts/check_ui_ownership.py --host <app> [--host-source <cpp_dir>] [--web-adapter <entry.tsx> --web-bundle <out_dir>] [--host-features <profile.json>]` and `python tools/contracts/check_locales.py --host <app>`.

## Build, test, and automated gates

- Headless Web Bridge build:
  `cmake -S . -B _b -DRMLUI_VISUAL_BUILD_WORKBENCH=OFF -DRMLUI_VISUAL_BUILD_WEB_BRIDGE=ON -DRMLUI_VISUAL_BUILD_TESTS=ON`
  `cmake --build _b --config Release --target web_bridge_test`
  `ctest --test-dir _b -C Release --output-on-failure`
- Native CMake static gates (also registered in CTest): `CheckBoundaries.cmake` (layering DAG + no RmlUi/GLFW in headless targets or any public `include/rmlui_visual/` header), `CheckCodeStyle.cmake`, `CheckDesignTokens.cmake`.
- Web checks (run from `web/`): `deno task check:tokens`, `deno task check:contracts`, `deno task typecheck`, `deno task lint`, `deno task test`, `deno task build`.
- Use `--check` with the generators for the canonical schema (`tools/data_types/schema.json`), protocol and UI configuration (`specs/{protocol.json,ui_config.json}`), design tokens, VS Code themes, and Material Symbols. Shared C++, TypeScript and Python fixtures live in `tests/parity/`.

## Architecture & domain contracts

- **C++ layering.** Keep `model`, `extensions`, `operators`, the headless domain models, `web_bridge`, and `session` independent of the RmlUi/GLFW workbench and its renderer modules. `model` provides `polygon2d.hpp`, `table.hpp`, `jobs_view.hpp`, `dialog.hpp`, and `viewport2d_model.hpp`. `ui_config.hpp` defines `UiViewKind::Table`, `UiViewKind::Jobs`, and `UiViewKind::Viewport2D`.
- **Installed SDK.** Downstream hosts select targets with `find_package(rmlui_visual CONFIG REQUIRED COMPONENTS ...)`. Available by build option are `canvas` with workbench, `module`, `scene`, `inspector`, and `timeline` with modules, `gpu_dawn` with Dawn, and `viewport` and `viewport2d` with both modules and Dawn.
- **Bridge views.** `WebBridge` publishes table, jobs, dialog, and viewport state via `publish_table`, `publish_jobs`, `publish_dialog`, and `publish_viewport2d`, with layer invalidation via `invalidate_viewport2d`. Wire `on_table_interaction`, `on_job_command`, `on_dialog_response`, and `on_viewport2d_command` through `WebBridgeHost` or `SessionWebHooks`. Set `on_http_request` with `make_tile_http_handler` for `GET` and `HEAD` on `/tiles/<layer>/<level>/<x>/<y>`.
- **Native and web parity.** The 42-type schema adds `gui_range_slider`, `gui_scatter`, `gui_channel_list`, and `gui_file_picker` to `inspector.controls` in both RmlUi and web. Core views include `TableView`, `JobsView`/`JobsViewPane`, `DialogModal`/`DialogOverlay`, and `ContextMenu`. The 2D pyramid/vector viewport runs on Dawn in `modules/viewport2d` and WebGL2 in `web/src/modules/viewport2d`. `core/canvas` supports `CanvasShape::Polygon` with holes and RGBA style overrides.
- **Web DAG.** `web/src/` mirrors the C++ domains (`protocol/`, `workbench/`, `session/`, `modules/{scene,inspector,timeline,viewport,viewport2d}/`, `app/`, `sdk/`). `checkWebLayerBoundaries` in `web/scripts/checkRepoContracts.ts` enforces the layering.
- **Serializer consistency:** Reuse existing `ui_config` serializers/parsers where live bridge or web messages carry the same schema objects rather than duplicating field mappings.
- **Workbench UI chrome:** Strict design tokens (`--vscode-*`, generated `--size-*`/`--space-*`/`--radius-*`) live in `web/src/workbench/workbenchChrome.css` and `workbenchContrast.css`. Icons use `WorkbenchIcon` / `IconLabel` (`$(name)` syntax).
- **Conventions not caught by linters:** Explain non-obvious *why* in sparse `//` comments (~1 in 80 lines); match `PascalCase` types and `snake_case` functions/fields (trailing `_` for private C++ members); use `std::string_view` params and short sentence fragments without trailing periods for `std::invalid_argument` / `std::runtime_error` errors.
