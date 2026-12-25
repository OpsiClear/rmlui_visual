# rmlui_visual

`rmlui_visual` is a cross-platform UI framework for desktop (**C++17 / RmlUi**) and browser (**`@rmlui/visual`**) applications. It owns the VS Code-inspired shell layout, chrome, control states, focus and keyboard navigation, accessibility semantics, design tokens, themes, Material Symbols icons, settings, localization, user-story guidance, collections, dialogs, and standard viewports. Host applications supply domain data, commands, layout defaults, and view body content.

> **Start here for AI agents:** [`AGENTS.md`](AGENTS.md) · [`docs/NATIVE_UI_INTEGRATION.md`](docs/NATIVE_UI_INTEGRATION.md) · [`examples/native_starter/`](examples/native_starter/)

## Quick Start: Integrate the Native UI

1. Read the concise native manual: **[`docs/NATIVE_UI_INTEGRATION.md`](docs/NATIVE_UI_INTEGRATION.md)**.
2. Copy or adapt the minimal runnable starter: **[`examples/native_starter/`](examples/native_starter/)** (`manifest.json` + `src/main.cpp` + `CMakeLists.txt`).
3. Respect the framework/host boundary contract: **[`docs/USING_THE_UI_FRAMEWORK.md`](docs/USING_THE_UI_FRAMEWORK.md)** and **[`specs/feature_ownership.json`](specs/feature_ownership.json)**.

### Build and install the SDK

```sh
cmake -S . -B build/sdk -DCMAKE_BUILD_TYPE=Release -DRMLUI_VISUAL_BUILD_EXAMPLE=OFF
cmake --build build/sdk --config Release
cmake --install build/sdk --config Release --prefix /path/to/sdk
```

### Link from a consuming C++ app

```cmake
find_package(rmlui_visual 0.1 CONFIG REQUIRED COMPONENTS workbench)
target_link_libraries(my_app PRIVATE rmlui_visual::workbench RmlUi::Core glfw OpenGL::GL)
```

`RmlUi::Core`, `glfw`, and `OpenGL::GL` are `PRIVATE` dependencies of `rmlui_visual::workbench` (omit `RmlUi::Core` only if your host creates no `Rml::Context` of its own).

### Verify host ownership boundaries

From an installed SDK (preferred, zero source checkout required):

```cmake
rmlui_visual_add_contract_test(
  TARGET my_app
  MANIFEST "${CMAKE_CURRENT_SOURCE_DIR}/manifest.json"
  FEATURES appearance workbench settings)
```

Or from the CLI (standalone verifier or full monorepo check):

```sh
python <sdk>/share/rmlui_visual/tools/verify_host.py --host /path/to/app --source <cpp_dir> --manifest manifest.json
python tools/contracts/check_ui_ownership.py --host /path/to/app \
  --host-source <cpp_dir> [--web-adapter <entry.tsx> --web-bundle <out_dir>]
# For localized apps supplying apps/messages.json (or --messages <file>):
python tools/contracts/check_locales.py --host /path/to/app
```

## Build and Try the Examples

Use CMake 3.22+, a C++17 compiler, and OpenGL 3.3 (OpenGL 4.1 core on macOS).

```sh
cmake -S . -B build
cmake --build build --config Release --target rmlui_visual_native_starter
build/examples/native_starter/Release/rmlui_visual_native_starter --check
```

Omit `Release/` for single-configuration generators. Other bundled examples:

- **Full workbench demo:** `--target rmlui_visual_example` (`rmlui_visual_example font.ttf --check`) — see [`WORKBENCH_REFERENCE.md`](docs/reference/WORKBENCH_REFERENCE.md#build-and-try-the-example).
- **HumanXX imaging workstation:** `--target rmlui_visual_humanxx` — see [`WORKBENCH_REFERENCE.md`](docs/reference/WORKBENCH_REFERENCE.md#humanxx-imaging-workstation).
- **Installed Notes plugin example:** configure `sdk/share/rmlui_visual/examples/notes` with `-DCMAKE_PREFIX_PATH=/path/to/sdk` and run `ctest`.
- **Installed Native Starter (Track 1):** configure `sdk/share/rmlui_visual/examples/native_starter` with `-DCMAKE_PREFIX_PATH=/path/to/sdk` and run `ctest`.
- **Embedded Browser Starter (Track 2):** see [`examples/web_starter/`](examples/web_starter/) (`@rmlui/visual` types in `web/sdk/index.d.ts`, bundled via `web/sdk.mjs`).
- **Installed Hybrid Starter (Track 3):** configure `sdk/share/rmlui_visual/examples/hybrid_starter` with `-DCMAKE_PREFIX_PATH=/path/to/sdk` and run `ctest`.
- **Standalone agent host:** [`tests/installed_agent`](tests/installed_agent) builds against the installed SDK.

## SDK Components & Build Options

| Build Option | Default | Exported Components |
| --- | --- | --- |
| *(always built)* | `ON` | `model`, `jobs`, `operators`, `animation`, `scene_model`, `inspector_model`, `timeline_model`, `node_graph_model` |
| `RMLUI_VISUAL_BUILD_WORKBENCH` | `ON` | `workbench`, `canvas`, `node_graph` (+ `extensions`, `project`, `session`) |
| `RMLUI_VISUAL_BUILD_WEB_BRIDGE` | `OFF` | `web_bridge` (+ `extensions`, `project`, `session`) |
| `RMLUI_VISUAL_BUILD_MODULES` | `OFF` | `module`, `scene`, `inspector`, `timeline` |
| `RMLUI_VISUAL_BUILD_DAWN` | `OFF` | `gpu_dawn` (plus `viewport` and `viewport2d` when `MODULES=ON`; Windows MSVC x64 Release only) |
| `RMLUI_VISUAL_BUILD_STUDIO` | `OFF` | `rmlui_visual_studio` app (requires `DAWN=ON` and `MODULES=ON`) |
| `RMLUI_VISUAL_BUILD_PYTHON` | `OFF` | Optional nanobind Python bindings in [`bindings/python/`](bindings/python/) |
| `RMLUI_VISUAL_BUILD_EXAMPLE` | top-level | `rmlui_visual_native_starter`, `rmlui_visual_example`, `rmlui_visual_humanxx` (+ `rmlui_visual_hybrid_starter` when `WEB_BRIDGE=ON`) |
| `RMLUI_VISUAL_BUILD_TESTS` | top-level | CTest suite and static boundary/style/token gates |
| `RMLUI_VISUAL_INSTALL` | top-level | Installs CMake package, headers, docs, reference guides, fonts, and examples |

## Documentation Index

| Document | Purpose |
| --- | --- |
| [`AGENTS.md`](AGENTS.md) | Concise router and non-negotiable rules for coding agents |
| [`CLAUDE.md`](CLAUDE.md) | Repo build, test, architecture, and contributor conventions |
| [`docs/NATIVE_UI_INTEGRATION.md`](docs/NATIVE_UI_INTEGRATION.md) | Step-by-step native C++/RmlUi integration guide, manifest pitfalls, frame loop, RCSS rules, and feature table |
| [`docs/USING_THE_UI_FRAMEWORK.md`](docs/USING_THE_UI_FRAMEWORK.md) | Framework vs. host ownership contract, browser `@rmlui/visual` entry points, and verification gates |
| [`specs/feature_ownership.json`](specs/feature_ownership.json) | Machine-checked ownership boundary registry |
| [`specs/schemas/`](specs/schemas/) | JSON Schemas for `workbench_manifest`, `ui_config`, `action_stories`, and `messages` |
| [`examples/native_starter/`](examples/native_starter/) | Track 1: minimal runnable native desktop starter (`manifest.json`, `src/main.cpp`, `CMakeLists.txt`) |
| [`examples/web_starter/`](examples/web_starter/) | Track 2: minimal embedded browser starter (`@rmlui/visual`, `manifest.json`, `workbench.tsx`) |
| [`examples/hybrid_starter/`](examples/hybrid_starter/) | Track 3: minimal headless/hybrid `WebBridge` starter (`ui_config.json`, `src/main.cpp`, `CMakeLists.txt`) |
| [`docs/reference/WORKBENCH_REFERENCE.md`](docs/reference/WORKBENCH_REFERENCE.md) | Embedding, control states, user stories, settings, localization, host layout, views, data views, accessibility, local extensions |
| [`docs/reference/THEMING_AND_ICONS.md`](docs/reference/THEMING_AND_ICONS.md) | Color themes, Material Symbols icons, title bar and menu bar, visual migration |
| [`docs/reference/CANVAS_AND_MODULES.md`](docs/reference/CANVAS_AND_MODULES.md) | Documents, operators, jobs, animation, Dawn renderer, modules, timeline, Studio, node inspection, Canvas |
| [`docs/reference/WEB_AND_BRIDGE.md`](docs/reference/WEB_AND_BRIDGE.md) | Browser workbench embedding, SolidJS frontend, WebBridge, assistant/agent runtime, protocol and parity fixtures |
| [`docs/reference/MIGRATION.md`](docs/reference/MIGRATION.md) | Migration notes from earlier releases |
| [`VSCODE_PARITY_CHECKLIST.md`](VSCODE_PARITY_CHECKLIST.md) | Cross-renderer VS Code parity checklist and audit status |

## Source and licenses

The workbench is AGPL-3.0-only and includes presentation code extracted from an earlier desktop application. CMake pins the RmlUi (MIT), GLFW (zlib/libpng), HarfBuzz, SheenBidi (Apache-2.0) and FreeType (FTL)
sources and the JSON parser (MIT). The icon font is a subset of Material
Symbols Outlined (Apache-2.0) made by `tools/material_symbols/subset.py`.
Its notice is `third_party/material-symbols/LICENSE`.

The VS Code color registry and all ten upstream color theme packages are
[MIT licensed](https://github.com/microsoft/vscode/blob/661626d0e72f97806550790a98fb87116c9db825/LICENSE.txt),
not public domain. You may use, modify and redistribute this data, including
commercially. Include [Microsoft's copyright and permission notice](third_party/vscode/LICENSE.txt)
with copies or substantial portions, including compiled distributions. The
SDK installs it under `share/rmlui_visual/licenses/vscode` by default. The
Python wheel includes it under `rmlui_visual/licenses/vscode`, the standalone
web build links it from its HTML, and `buildWorkbench` embeds it in
`workbench.js`. Preserve the notice if you repackage those assets. Community
presets offered separately on the web and themes you import are not covered
by this grant; check their own licenses before redistributing them.

The generators run with `uv run`, their outputs are committed, and the build
never runs them. Set `RMLUI_VISUAL_NOTICE_DIRECTORY` before adding the subdirectory to
install their notices and the workbench license with your application. Include
the matching companion source when distributing a build that uses this workbench.
The Notes Draft Index module is AGPL-3.0-only. The SDK includes its matching
[C source](examples/notes/draft_index.c) and the workbench license. The module
uses the provider ABI and the platform C runtime.
For an installed host dependency, supply `RMLUI_VISUAL_GLFW_SOURCE_DIR` or
`RMLUI_VISUAL_FREETYPE_SOURCE_DIR` if CMake cannot locate its matching notices.

See the [web client credits](third_party/web-client/README.md) for the
AGPL-3.0-only source attribution and upstream Apache-2.0 notice.
