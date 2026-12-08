# CLAUDE.md

`rmlui_visual` is a C++17 workbench and headless session engine (`core/`, `modules/`, `apps/`, with C++20 in `gpu_dawn`/`viewport`), paired with a SolidJS + Three.js Layer 1 web frontend and JS/TS SDK (`web/`), and a Python nanobind + remote SDK (`bindings/python/`). Preserve public C++ APIs and Layer 1 protocol compatibility for downstream hosts.

## Build, test, and automated gates

- Headless Web Bridge build:
  `cmake -S . -B _b -DRMLUI_VISUAL_BUILD_WORKBENCH=OFF -DRMLUI_VISUAL_BUILD_WEB_BRIDGE=ON -DRMLUI_VISUAL_BUILD_TESTS=ON`
  `cmake --build _b --config Release --target web_bridge_test`
  `ctest --test-dir _b -C Release --output-on-failure`
- Native CMake static gates (also registered in CTest): `CheckBoundaries.cmake` (layering DAG + no RmlUi/GLFW in headless targets or any public `include/rmlui_visual/` header), `CheckCodeStyle.cmake`, `CheckDesignTokens.cmake`.
- Web checks (run from `web/`): `deno task check:tokens`, `deno task check:contracts`, `deno task typecheck`, `deno task lint`, `deno task test`, `deno task build`.
- Generators (`tools/`): single source of truth for the 38-type canonical schema (`tools/data_types/schema.json` -> C++/TS/Python via `tools/data_types/generate.py`), cross-runtime protocol & UI config contracts (`specs/{protocol.json,ui_config.json}` -> C++/TS/Python via `tools/contracts/generate.py`), design tokens (`tokens.json`), VS Code 1.148.0 themes (`color_ids.txt`), and Material Symbols WOFF2/TTF icons; verify with `--check`. Shared golden parity fixtures live in `tests/parity/` and are executed by `tests/parity_test.cpp`, `web/src/workbench/parityFixtures.test.ts`, and `bindings/python/tests/test_python_sdk.py`.

## Architecture & domain contracts

- **C++ layering:** `model` (pure state/geometry/color engine) -> `extensions` (`ui_config.hpp`, `.rvis.json`, theme loader) / `operators` (`Document`, `OperatorRegistry`, `UndoStack`, `EvaluatedView`, `Blob`) -> `project` / `animation` / `scene_model` (including cross-platform `image_decode.hpp` for raw tensors, PNG, and baseline JPEG) / `inspector_model` (including headless `document_gui_model.hpp`) / `timeline_model` -> `web_bridge` (headless HTTP/WS + Layer 1 MessagePack/blob/stream + `WorkbenchOperatorResultMessage` acks, no RmlUi/GLFW/Dawn) -> `session` (unified headless facade), or `workbench` (RmlUi/GLFW) -> `canvas` / `gpu_dawn` / `module` -> `modules/{scene,inspector,timeline,viewport}`. `modules/inspector` provides `PropertiesPane` and `ControlsPane` (`inspector.controls`, styled by `inspector_stylesheet.hpp`, giving native 38/38 canonical type parity); Studio's web bridge exports `inspector.controls` alongside `inspector.properties` under `SecondarySideBar` for 1:1 native/web tab parity. Hosts own their data; collections pass immutable `shared_ptr<const CollectionSnapshot>`.
- **Mirrored Web layout & DAG gate:** `web/src/` mirrors the C++ domains 1:1 (`protocol/`, `workbench/`, `session/`, `modules/{scene,inspector,timeline,viewport}/`, `app/`, `sdk/`), enforced by `checkWebLayerBoundaries` in `web/scripts/checkRepoContracts.ts` (web counterpart to `CheckBoundaries.cmake`).
- **Serializer consistency:** Reuse existing `ui_config` serializers/parsers where live bridge or web messages carry the same schema objects rather than duplicating field mappings.
- **Workbench UI chrome:** Strict design tokens (`--vscode-*`, generated `--size-*`/`--space-*`/`--radius-*`) live in `web/src/workbench/workbenchChrome.css` and `workbenchContrast.css`. Icons use `WorkbenchIcon` / `IconLabel` (`$(name)` syntax).
- **Conventions not caught by linters:** Explain non-obvious *why* in sparse `//` comments (~1 in 80 lines); match `PascalCase` types and `snake_case` functions/fields (trailing `_` for private C++ members); use `std::string_view` params and short sentence fragments without trailing periods for `std::invalid_argument` / `std::runtime_error` errors.
