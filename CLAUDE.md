# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## What this is

`rmlui_visual` is a C++17 library: a VS Code-style workbench (activity rail, sidebars, panel, editor groups, Quick Pick, status bar, extension packages) with VS Code 1.148.0's look (color themes, sizes, custom title bar and menu bar, Material Symbols icons), rendered with RmlUi on GLFW/OpenGL 3.3, or on Dawn (WebGPU) in an opt-in build that adds linked modules and the `studio` reference app. Downstream hosts consume it, so keep public API changes compatible with external hosts. README.md is the authoritative integration guide. It documents the host-facing contracts (frame order, input routing, accessibility, theming, icons, the title bar, extension manifest versions 1–7) in detail, and its "Migrating from the previous look" section lists what the VS Code parity work changed for hosts. Update it when behavior changes.

## Build and test

Dependencies (RmlUi, GLFW, FreeType, nlohmann_json) are pinned and fetched by CMake `FetchContent` unless the host already supplies the targets. The first configure needs network access. On this machine the existing `build/` and `build-notes/` trees use the multi-config Visual Studio generator, so binaries land in `Release/`.

```sh
# Library + standalone example
cmake -S . -B build
cmake --build build --config Release --target rmlui_visual_example

# Notes example (adds the library as a subdirectory from ../..)
cmake -S examples/notes -B build-notes
cmake --build build-notes --config Release
```

The opt-in `build-dawn/` tree turns on three options that default to OFF: `RMLUI_VISUAL_BUILD_DAWN` adds `core/gpu_dawn`, `RMLUI_VISUAL_BUILD_MODULES` adds `core/module` and `modules/*` (`modules/viewport` only when Dawn is on too), and `RMLUI_VISUAL_BUILD_STUDIO` adds `apps/studio` (it needs the other two). Dawn comes from the VispyNativeSDK that the sibling `vispy_vulkan` checkout stages. The SDK holds one Release build for MSVC x64 with the `/MD` runtime, so configure fails unless the compiler is MSVC for x64, Release is the only configuration (`CMAKE_CONFIGURATION_TYPES` for multi-config generators, `CMAKE_BUILD_TYPE` otherwise) and `CMAKE_MSVC_RUNTIME_LIBRARY` is unset or `MultiThreadedDLL`. Every target in that tree gets the SDK's `_DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR` definition. None of these targets is installed.

```sh
# Git Bash, from the repository root
SDK="$(cd ../vispy_vulkan/build/native-sdk/windows-x64-release-3 && pwd -W)"
cmake -S . -B build-dawn -G "Visual Studio 17 2022" -A x64 -DCMAKE_CONFIGURATION_TYPES=Release \
  -DRMLUI_VISUAL_BUILD_DAWN=ON -DRMLUI_VISUAL_BUILD_MODULES=ON -DRMLUI_VISUAL_BUILD_STUDIO=ON \
  -DVispyNativeSDK_DIR="$SDK/lib/cmake/VispyNativeSDK"
cmake --build build-dawn --config Release
build-dawn/Release/rmlui_visual_example examples/notes/resources/IBMPlexSans-Regular.ttf --check
build-dawn/Release/rmlui_visual_studio examples/notes/resources/IBMPlexSans-Regular.ttf --check
ctest --test-dir build-dawn -C Release
```

Unit tests are CTest executables that use `tests/check.hpp` (`run_cases`, `check`); `tests/CMakeLists.txt` lists them. The rendered checks are the `--check` modes of the two examples and of the studio. Each opens a hidden GLFW window, runs assertions through a local `check(cond, msg)` helper that throws, and exits non-zero on the first failure with the message printed. The examples need a desktop OpenGL context, the studio a Vulkan GPU, and all of them a font file. The repo ships one at `examples/notes/resources/IBMPlexSans-Regular.ttf`.

```sh
build/Release/rmlui_visual_example examples/notes/resources/IBMPlexSans-Regular.ttf --check
build-notes/Release/workbench_notes examples/notes/resources/IBMPlexSans-Regular.ttf --extensions examples/notes/extensions --check
```

- `examples/workbench.cpp`: `verify_models()` covers the headless model (ViewLayout, QuickPick, Grid, layout serialization). `verify()` and `verify_editor_context()` cover the rendered workbench. `verify_default_log()` checks that an RmlUi assert without `Options::log` returns without opening a dialog.
- `examples/notes/notes.cpp` (about 3k lines) is the main integration test. It covers extensions, the native provider module, collections, editor groups, preferences and the extension manager.
- To run one check, temporarily run only the function you need from `run()`, or add the case to it. There is no test filter.
- Run `ctest --test-dir build -C Release` for the top-level tests (`design_tokens_literals`, `boundaries` and its fixture tests `boundaries_detect_violation`, `boundaries_reject_unmapped`, `boundaries_reject_quoted_owner`, `boundaries_reject_dawn`, `boundaries_reject_module_dependency`, `boundaries_reject_app_private_include`, `boundaries_accept_unresolved_quoted`, plus `operators`, `jobs`, `color_theme`, `theme_loader`, `icons`, `extensions_manifest` and `title_bar`). `color_theme` covers color resolution and the built-in themes, `theme_loader` loads the files in `tests/theme_fixtures`, `icons` the icon names and embedded font, `extensions_manifest` manifest version 7's `activityIcon`, and `title_bar` the headless title bar geometry and hit testing.
- `build-dawn/` also registers `gpu_dawn` (`tests/gpu_dawn_test.cpp`), which needs a Vulkan GPU. It clears offscreen frames and reads them back with `GpuDevice::read_pixels()`, and it presents to a hidden `GLFW_NO_API` window. Without a Vulkan adapter it exits 77, which CTest reports as skipped.
- `RMLUI_VISUAL_BUILD_MODULES=ON` registers `module`, `scene` and `inspector` (`tests/module_test.cpp`, `scene_test.cpp`, `inspector_test.cpp`), which are headless. With Dawn it also registers `viewport` (`tests/viewport_test.cpp`), which needs a Vulkan GPU and exits 77 without one.
- `RMLUI_VISUAL_BUILD_STUDIO=ON` registers `studio`, which runs `rmlui_visual_studio --check` (`apps/studio/src/studio_check.cpp`). It drives the whole app with offscreen frames: Outliner clicks, viewport pixels, Ctrl+drag, Properties edits, undo while a field has focus, shortcuts through the window's key callback, the palette, a high-DPI frame and undo, then the title bar's size and color, the File, Edit and View menus, the collapsed menu bar and a light theme switch, with expected colors from `theme_color()` and sizes from metric tokens. Its `Options::log` collector fails the check on any RmlUi error or warning, teardown included. It exits 77 without a Vulkan adapter. On this machine every `build-dawn/` test must pass, not skip.
- Notes registers its own `ctest` only when built against an *installed* SDK (`WORKBENCH_SOURCE` empty). The README describes that install-and-consume flow, which tests packaging.
- `workbench_notes_accessibility_check` is a Windows-only `EXCLUDE_FROM_ALL` target. It drives UI Automation against a running Notes process that has the Command Palette open.

Useful CMake options: `RMLUI_VISUAL_BUILD_WORKBENCH=OFF` builds the headless libraries (model, operators, jobs) only, with no fetches except utf8proc, which is vendored, and installs `model` and `jobs`. `RMLUI_VISUAL_BUILD_EXAMPLE` and `RMLUI_VISUAL_INSTALL` default on only at top level. `RMLUI_VISUAL_BUILD_DAWN`, `RMLUI_VISUAL_BUILD_MODULES` and `RMLUI_VISUAL_BUILD_STUDIO` default off with no auto-detection, as above. Set `RMLUI_VISUAL_RMLUI_SOURCE_DIR` when the host's `RmlUi::Core` comes from an installed package, because the GL3/GLFW backend `.cpp` files are compiled from RmlUi's source tree.

## Architecture

The targets are layered strictly. Core targets live in `core/<target>/`: the static libraries `model`, `extensions`, `workbench`, `operators`, `jobs` and `gpu_dawn`, and the header-only `module`. Linked modules live in `modules/<name>/`: the static libraries `scene`, `inspector` and `viewport`. Apps live in `apps/<app>/`: the `studio` executable. Each has public headers in `include/rmlui_visual/` (apps have none), sources and private headers in `src/`, and its own `CMakeLists.txt`. Each new `.cpp` file must be added to that target's list. The `boundaries` CTest (`cmake/CheckBoundaries.cmake`) fails when a target includes a header of a target it may not depend on (the allowed-dependency map is a list at the top of the script; extend it when adding a target), when a quoted include leaves its target's `src` or `include`, or when a `core/` or `modules/` directory has no map entry, or when model, extensions, operators or jobs include RmlUi or GLFW, or when a target other than `gpu_dawn` and `viewport` includes a `webgpu/` or `dawn/` header. It scans `core/*` and `modules/*` as mapped targets, and a header name declared by two of them is a violation. It also scans `apps/*`: an app may include every target's public headers and Dawn, but its quoted includes must stay inside its own `src/`. The `boundaries_*` fixture tests run it on `tests/boundary_fixture*` and must report the expected message.

1. **`rmlui_visual::model`** is headless, depends only on the standard library and vendored utf8proc, and has no RmlUi or GL. It holds the pure state and geometry: `ViewLayout` (views.hpp: containers, view areas, selection, open/collapse state, `serialize()`/`restore()` with a versioned layout format), `WorkbenchLayout`, `SplitView`, `Grid`, the `EditorGroups<Id>` template (header-only), `ActionRegistry` with `ContextKeyService`/`WhenClause` (`when`/`enablement` rules), `QuickPick` matching, `Settings`, `ShortcutProfile`, and `fold_search_text()` for Unicode case-folded search. The theme engine is here too: `color_theme.hpp` has `ThemeColor`, `ColorRegistry` with VS Code's color transforms, `resolve_colors()`, `vscode_color_registry()` and `builtin_color_theme()`, whose data is generated into `vscode_color_registry.cpp` and `vscode_builtin_themes.cpp`. `icon_names.hpp` has the Material Symbols name table (`icon_codepoint()`) and the `$(name)` tokenizer shared by labels, accessible names and manifest validation. `title_bar.hpp` has the title bar's geometry and `hit_test_title_bar()`. Keep RmlUi and GLFW includes out of this layer, because hosts link it alone.
2. **`rmlui_visual::extensions`** = model + nlohmann_json (private). `Extensions` loads `*.rvis.json` packages, qualifies their IDs with the package ID, and binds commands and views to host-registered providers and capabilities. `core/extensions/src/extension_store.cpp` is the on-disk package store (`.packages`, one retained rollback manifest). `native_provider.cpp` loads trusted in-process C modules through the C ABI in `core/extensions/include/rmlui_visual/provider_plugin.h` (`rvis_provider_get_api_v1`). `examples/notes/draft_index.c` is the reference module. `color_theme_loader.hpp` loads VS Code theme files (JSONC with `include` chains) and the theme contributions of an unpacked extension. Manifest version 7 adds `container.activityIcon`, validated against the model's icon names at load.
3. **`rmlui_visual::workbench`** = extensions + RmlUi + GLFW + OpenGL. `Workbench` (`core/workbench/src/workbench.cpp`, the largest file) owns the single process-wide RmlUi runtime (`Rml::Initialise`/`Shutdown`) and a retained RML document. Hosts call `update(frame, states)`, then `place_*()` per region, then `render()`, and drain results with `take_*()` (commands, view commands, placements, accessibility requests). Most widgets are split into a model part and a view part (`quick_pick.cpp` and `quick_pick_view.cpp`, collection and `collection_view.cpp`, status bar and `status_bar_view.cpp`). It renders through `RenderBackend` (`render_backend.hpp`), and the private `OpenGlBackend` wraps RmlUi's GL3 renderer. Windows UI Automation lives in `window_accessibility.cpp`. The theme state (`set_color_theme()`, `set_color_customizations()`, `theme_color()`, `theme_stylesheet()`) lives in `Workbench`, and `design_tokens.cpp` writes the theme sheet. `icons.hpp` exposes the embedded Material Symbols subset (`icon_font()`), and `icon_markup.cpp` turns `$(name)` glyphs and labels into icon spans. `place_title_bar()` builds the title bar and menu bar in the workbench document, and `title_bar_frame.cpp` subclasses the Win32 window for `TitleBar::Custom` (caption removal, hit testing, Alt+Space).
4. **`rmlui_visual::operators`** = model, headless (no RmlUi, GLFW or Dawn). Document data lives in `Document` (`document.hpp`: objects with typed `Properties`, whose values are `DocumentValue`, named so it does not collide with the workbench's `PropertyValue`), and every change goes through an operator in `OperatorRegistry` (`operators.hpp`). An operator returns a `Change`, and `Document::apply` applies it all-or-none and returns the inverse `Change`. `UndoStack` undoes by applying that inverse, merges commits that share a merge key, and groups commits into one step. Operators register in `ActionRegistry` as actions, together with `edit.undo` and `edit.redo`, so palettes, shortcuts and menus need no extra code. Undo and Redo have `palette` and `menubar.edit` placements. View state such as selection or camera never goes into the document.
5. **`rmlui_visual::jobs`** is headless and standard-library only (plus Threads). `JobSystem` runs work functions on a fixed worker pool, and results reach the host only through `drain()`, which runs completions on the calling (UI) thread. Workers never touch the document, RmlUi or the GPU. `JobHandle` gives progress, cancellation and `wait()` (which waits for the work, not the completion). The destructor cancels, joins and never runs pending completions. Notes' Outline Checks use it.
6. **`rmlui_visual::module`** is header-only and links workbench and operators (built only with `RMLUI_VISUAL_BUILD_MODULES=ON`). `module.hpp` declares `Module` (`attach()`/`detach()`), `ModuleContext` (what the host lends: operators, a read-only document, `Selection`, views, layout, and optional content element, frame, GPU device and renderer) and `Selection`, which is view state and never enters the document. Linked modules live in `modules/<name>/` with the same layout as `core/`.
7. **`rmlui_visual::gpu_dawn`** = workbench + Dawn (`vispy_native::webgpu_dawn`), built only with `RMLUI_VISUAL_BUILD_DAWN=ON`. `GpuDevice` (`gpu_device.hpp`) is the process's one device on a Vulkan adapter. It draws into a window surface or, without a window, an offscreen frame, and it offers `read_pixels()` and `take_errors()`. It throws `GpuUnavailable` without an adapter. `DawnBackend` (`dawn_backend.hpp`) is the `RenderBackend` on WebGPU and shows same-device textures through `register_texture()`/`release_texture()`. Its class comment lists the unsupported layers, filters and shaders. Its sources compile as C++20 for `webgpu_cpp.h`, and its public headers use only the C handles of `webgpu/webgpu.h` and stay C++17.
8. **`rmlui_visual::scene`** (`modules/scene`) = module. `SceneModule` registers the undoable object operators `object.add`, `object.delete`, `object.set_transform` (a `gesture` parameter merges a drag into one step) and `object.rename`, and clears the selection when its object disappears.
9. **`rmlui_visual::inspector`** (`modules/inspector`) = module + scene. `InspectorModule` adds the Outliner, a collection over the document's objects, and the Properties pane, which shows `property_panel_markup()` in the host's content document and commits through `commit_property()`.
10. **`rmlui_visual::viewport`** (`modules/viewport`) = module + scene + gpu_dawn, C++20 sources like `gpu_dawn`. It has `ViewportCamera`, the `ViewportRenderer` seam, the `TestSceneRenderer` fixture and `ViewportView`, a content-document pane that shows the renderer's texture through `DawnBackend` without a copy and maps orbit, pan, zoom and Ctrl+drag input.
11. **`rmlui_visual_studio`** (`apps/studio`) assembles all of them. `Studio` (`studio.hpp`) holds the device, the workbench on `DawnBackend`, the content context, the document and undo state, the controller and the three modules, declared so that they are destroyed in a safe order. `draw_frame()` runs one frame and `studio_check.cpp` is its `--check`. The studio uses `TitleBar::Custom` with a File, Edit and View menu bar, and its content document starts with `Workbench::theme_stylesheet()`, which it replaces when the theme changes. The executable is built beside the example in `build-dawn/Release/`.

Retained-UI conventions that span files:
- Controls, views, commands and collection rows are identified by **stable string IDs**, and everything is dispatched by ID. Layout snapshots and accessibility depend on those IDs not changing.
- The default RML markup is generated in `workbench.cpp`, and default RCSS is embedded as raw strings in `core/workbench/src/default_stylesheet.hpp`, `title_bar_stylesheet.hpp` and `contrast_stylesheet.*` (high-contrast rules, theme-type classes and palette variables). The theme sheet, the `.icon` sheet and the title bar sheet are prepended to every document, a host's `DocumentFiles` document included. There are no external resource files at runtime. A custom `DocumentFiles` document must have `<body id="workspace" schema="N">` and the `activity`/`toolbar`/`tooltip` elements. `Control::required_since` gates controls by schema version.
- `core/workbench/src/rml_document.hpp` has the shared helpers for writing RmlUi elements: `escaped()` for markup, and `set_px()`/`place()`, which skip unchanged properties to avoid relayout.
- Hosts own their data. Collections take immutable `shared_ptr<const CollectionSnapshot>`, which the host replaces only when the data changes. Captured actions (`ActionTarget`, row contexts) are revalidated at invoke time against the current scope and document ID.

## Code style

There is no `.clang-format`. Match the existing code, which follows these rules consistently.

**Formatting**
- Indent with 4 spaces and never tabs. Put opening braces on the same line, K&R style. A wrapped parameter list or expression continues with 8 spaces, a double indent.
- Keep lines within about 120 columns. Nearly the whole tree fits, but the code is dense: short guards stay on one line, as in `if (found == end) return false;`. Use braces only when the body has more than one statement.
- Write `case` labels at the same indent as their `switch`.
- Put spaces around binary operators in library code. The `check(...)` assertions in `examples/` are terser, but don't copy that into `core/*/src/`.
- Wrap all code in `namespace rmlui_visual {` … `}` without indenting the contents. The closing brace takes no comment. File-local helpers go in an anonymous `namespace {` and not in `static` functions.

**Naming**
- Types and `enum class` values use PascalCase (`ViewLayout`, `ViewArea::PrimarySideBar`). Functions, variables, members and files use snake_case.
- Private data members end in a trailing underscore (`bindings_`, `impl_`). Public struct fields have no suffix.
- Constants are `inline constexpr` with snake_case names (`toolbar_overflow_id`), never macros, except in the C ABI.
- Host-facing verbs follow fixed patterns: `place_*()` lays out a region this frame, `take_*()` drains queued results, `set_*()`/`use_*()` attach state or services, and `register_*()` declares a capability before discovery.

**Headers and includes**
- Every C++ header uses `#pragma once`. Public headers in `core/*/include/rmlui_visual/` and `modules/*/include/rmlui_visual/` must not include RmlUi or GLFW, and only those of `gpu_dawn` and `viewport` may include Dawn, as `<webgpu/webgpu.h>` only. Use forward declarations such as `struct GLFWwindow;` and `namespace Rml { class Context; }`, or hide the dependency behind `struct Impl; std::unique_ptr<Impl> impl_;`, as in `Workbench`, `RmlPanes` and `GlfwInput`.
- In a `.cpp`, includes go in this order: the matching public header first, then other `<rmlui_visual/...>` headers, then private `"..."` headers from the target's `src/`, then third-party headers (RmlUi, GLFW, json), then a blank line and the standard headers. Sort each group alphabetically.
- Aggregate data types are `struct`s with public fields and default member initializers (`bool open = true;`). Use `class` only for types with invariants. Classes list private nested types and members first, then `public:`.

**Types and APIs**
- Take strings as `std::string_view` and own them as `std::string`. Return `std::optional`, `bool` or an empty `{}` for a lookup that can miss. Return values by move, and use `const auto&` for loop and lookup bindings.
- Never write `using namespace std`. `using namespace rmlui_visual;` is fine inside an anonymous namespace in the examples.
- There is no `[[nodiscard]]` or Doxygen in the tree. Don't add them piecemeal.

**Errors**
- Contract violations at registration or construction throw `std::invalid_argument`. Examples are an empty or duplicate ID, an invalid `when` clause and a bad schema. Failures of I/O, resources or the runtime throw `std::runtime_error`.
- Exception messages are short sentence fragments without a final period. They usually end with the offending ID: `"Duplicate action ID: " + id`.
- Recoverable lookups and user actions don't throw. They return `false` or an empty optional, or they report the failure in a status or diagnostic. For example, `reload()` keeps the previous document, and `installed()` lists invalid manifests.
- User-visible text, such as disabled reasons, is written as a full sentence with a period. Hosts supply most labels. Built-in strings use English as the source text and go through the host's optional `Translate` callback via a local lambda: `text("Close")` in `preferences_editor.cpp` and `extension_manager.cpp`. Follow that pattern for new built-in labels.

**Comments**
- Comments are rare, around 1 line in 80. They are plain `//` prose in full sentences. They explain a contract or a non-obvious reason and don't restate the code. A typical example sits above a struct field to say what the host is allowed to do.

**C ABI (`provider_plugin.h`, `draft_index.c`)**
- The C ABI is C11. The header uses an include guard instead of `#pragma once`, with `/* */` comments and `extern "C"`.
- Every exported name has a `rvis_provider_` prefix and a `_v1` suffix. Strings are passed as `{data, size}` structs.
- Additions must be new versioned symbols. Don't change existing structs.

**Design tokens**
- The theme sheet, written by `core/workbench/src/design_tokens.cpp`, comes first in every workbench and Quick Pick document. On `body` it defines the metric tokens and one `--vscode-<id>` variable per color ID in `vscode_color_registry()`, named after the ID with `.` replaced by `-` and resolved from the active color theme. A change of theme, customizations, `Frame::light` or `Frame::contrast` replaces it in the live documents.
- The public `rmlui_visual/design_tokens.hpp` (in `core/workbench/include/`) exports the sheet builder, `refresh_design_metrics()` and `design_metric()`. `Workbench::theme_stylesheet()` returns the active sheet, which a host content document, such as the studio's, puts first and replaces after a theme change.
- Embedded RCSS reads colors only from `--vscode-<id>` variables, and a part uses the color ID VS Code uses for the equivalent part. The only exceptions are `--vscode-shadow-lg`, `--vscode-shadow-xl`, `--window-control-hover` and `--window-close-hover`, defined in C++ next to the other tokens.
- An ID without a color is `#00000000`, except the IDs in `unset_colors`, which name the first candidate with a color that VS Code shows in their place (a container's foreground, the surface beneath, `contrastBorder` for a part border or, under high contrast, another border).
- To read an ID the registry lacks, add it to `tools/vscode_themes/color_ids.txt` and run the generator (`tools/vscode_themes/README.md`). Never write a color value by hand.
- Sizes come only from metric tokens. Existing metric tokens keep their names, because host sheets read them, and take VS Code's values. New sizes get new tokens.
- Embedded RCSS holds no literal colors, no `dp` lengths and no `.light` rules. High-contrast rules may be scoped by `hc-black`, `hc-light` or `contrast`. The theme supplies the high-contrast colors, so these rules only add what VS Code's high-contrast themes draw beyond the color IDs: the `contrastBorder` and `contrastActiveBorder` outlines, `disabledForeground` on disabled buttons, the body text color, opaque list details, underlined Quick Pick matches and popups without shadows (`filter: none`).
- The `design_tokens_literals` CTest (`cmake/CheckDesignTokens.cmake`) fails on any hex color, `rgb(`, `rgba(`, number followed by `dp`, `.light` selector or `var(--color-` reference in the embedded sheets. The script lists those sheets, including `apps/studio/src/studio_stylesheet.hpp`. Add a new sheet there, as an `R"rcss(` raw string.
- C++ geometry that mirrors a stylesheet size reads it with `design_metric(element, "--name")`, which resolves host overrides. Constants that exist only as C++ policy stay named `constexpr` values with a `// dp` comment.
- RmlUi does not recompute a `var()`-substituted dp length after a density change. Call `refresh_design_metrics()` on the document body after changing the dp ratio.
- A host restyles the workbench with `set_color_theme()` and `set_color_customizations()`, or by redefining `--vscode-*` and metric variables in its own `body { ... }` rule. The body carries VS Code's theme-type class (`vs`, `vs-dark`, `hc-black` or `hc-light`), and `light` and `contrast` remain for host sheets, as do the `--workbench-contrast-*` variables under high contrast.

**RCSS, CMake and docs**
- Embedded RCSS reads design tokens with `var(--name)` (see Design tokens) and scopes selectors under workbench classes.
- CMake files indent with 2 spaces and use lowercase commands. Options are named `RMLUI_VISUAL_*` and targets `rmlui_visual_*`, each with an `rmlui_visual::` alias.
- The README uses short declarative sentences in the present tense, addressed to the host developer ("Pass…", "Use…"). It avoids marketing language and filler. Keep new sections in that voice.

## Project constraints

- The code is C++17, except the `gpu_dawn` and `viewport` sources, which compile as C++20 for Dawn's `webgpu_cpp.h`. MSVC builds with `/utf-8`. Keep `POSITION_INDEPENDENT_CODE` on the targets, because hosts may link them into shared objects.
- The license is AGPL-3.0-only. Install rules also ship third-party notices (`cmake/InstallNotices.cmake`). Keep them in sync when changing dependencies or their pinned hashes.
- Generators live under `tools/`: `tools/vscode_themes/generate.py` writes the color registry and built-in themes from VS Code 1.148.0 (MIT), and `tools/material_symbols/subset.py` writes the Material Symbols subset (Apache-2.0) and `codepoints.txt`. Run them with `uv run`. Their outputs are committed and the build never runs them. Both notices ship through `cmake/InstallNotices.cmake`.
- This directory is a git repository. `build/`, `build-notes/` and `build-dawn/` are generated build trees that `.gitignore` excludes.
