# Platform architecture: GPU ownership, operators, jobs and modules

Status: draft for approval. Date: 2026-11-29. Branch: `architecture`, based on
`design-tokens` (`c5a1cc9`).

## Intent

`rmlui_visual` stays a **library that applications build on**. The downstream host uses it
today, and a new reference product will be built from the same public parts.
The product's direction:

- as clean as VS Code;
- as powerful as Blender, but less confusing;
- modular components in the manner of DaVinci Resolve and ComfyUI;
- built-in video editing and 3D rendering, with `../vispy_vulkan` (Dawn) as the
  3D engine, used **from C++**;
- a chat agent panel like Copilot in VS Code;
- Python as an **optional** scripting layer, never required by the core or by
  any rendering path.

This step decides only what would be expensive to reverse later. It derives
abstractions from real consumers instead of guessing at future ones. The
features (timeline, chat, scripting, the `vispy_vulkan` adapter and a C++ scene
API) each get their own design after this core exists.

## Goals

1. **GPU ownership.** The application owns one GPU device. The workbench draws
   through a pluggable render backend: the existing OpenGL 3 backend, plus a new
   Dawn (WebGPU) backend. Content such as a 3D viewport renders on the same
   Dawn device and appears in a panel without cross-API texture sharing.
2. **Data, operators and undo.** A headless core in which application state is
   addressable data. Every change is an *operator* with undo. Commands,
   shortcuts, menus and (later) scripts and the chat agent all invoke the same
   operators.
3. **Jobs.** A headless job system for background work, with cancellation,
   progress, and results delivered on the UI thread.
4. **Enforced module boundaries.** Core, modules and apps live in separate
   CMake targets. The build fails when a module uses another module's private
   code.
5. **One vertical slice** that proves 1–4 together: a `viewport` module on Dawn
   drawing a live scene, whose object edits are undoable operators, assembled
   in a new `studio` reference app.

## Non-goals for this step

- Timeline and video editing, chat agent, Python scripting, node graph.
- The `vispy_vulkan` adapter and a C++ scene API for VisPy. See
  [Cross-repo dependency](#cross-repo-dependency-vispy_vulkan).
- Moving the downstream host onto Dawn or onto the new operator core.
- Dynamic loading of modules. Modules are linked by the host. User-installed
  `.rvis.json` extensions keep their existing dynamic path.
- Replacing GLFW.

## Anti-goals: failures even if it technically works

- Any change that leaves the downstream host unable to configure or build, or changes its
  behaviour without it opting in. A coordinated change to the downstream host's CMake for
  the new header location is allowed. See Decisions made by the user.
- A Python interpreter, Dawn or any module becoming a hard dependency of
  `rmlui_visual::model`, `::extensions` or `::workbench`.
- A second GPU device, or a CPU readback, on the path from viewport content to
  the screen.
- Placeholder modules whose interfaces were invented without a working
  consumer.
- Boundaries that exist only as folder names.

## Constraints

- **C++17** for the library and modules, to match the current targets and
  the downstream host. The Dawn backend may require **C++20** inside its own target if the
  Dawn C++ headers demand it. It must not leak C++20 into public headers of
  other targets.
- **Public API compatibility.** Existing headers keep their include paths
  (`#include <rmlui_visual/workbench.hpp>`). Existing targets and package
  components (`rmlui_visual::model`, `::extensions`, `::workbench`) keep their
  names and contents. `Workbench(GLFWwindow*, Options)` keeps selecting OpenGL.
- **Tests:** the existing `--check` modes of `rmlui_visual_example` and
  `workbench_notes` must pass unchanged, apart from intentional fixture updates
  already made for the design tokens.
- **Dawn source.** Use the same Dawn build that `vispy_vulkan` uses, so that one
  `webgpu_dawn` library and one device serve both. `vispy_vulkan` exports it
  through its opt-in native SDK (`VISPY_EXPORT_NATIVE_SDK`, package
  `VispyNativeSDK`, target `vispy_native::webgpu_dawn`). That export is
  currently **Windows/MSVC only**, so the Dawn path is Windows-first. The OpenGL
  path stays cross-platform.
- **RmlUi** stays pinned at the current revision. It ships no WebGPU renderer,
  so this project writes one.
- **License:** AGPL-3.0-only, matching both repositories.

## Approaches considered

### Repository shape

- **A. Grow in place.** New targets as more files in the flat `src/`. No churn,
  but boundaries exist only in CMake lists and erode with every module.
  Rejected: it contradicts goal 4.
- **B. Layered repository with an enforced module contract.** Chosen.
  `core/`, `modules/` and `apps/` with per-target `include/` and `src/`, and a
  build-time boundary check. One-time file move. Public include paths and
  target names stay the same.
- **C. Separate repositories** for core, each module and the app. Strongest
  isolation, but every change becomes a cross-repo release while APIs are still
  moving. Deferred: B's boundaries make a later split mechanical.

### GPU path for viewport content

- **OpenGL UI plus Dawn content, shared through external-memory interop.**
  Avoids a new UI renderer, but every video or 3D frame crosses an API seam
  forever, on top of platform-specific interop code. Rejected.
- **One app-owned Dawn device, with the UI on a Dawn RmlUi renderer.** Chosen.
  Content textures are ordinary RmlUi textures on the same device. OpenGL
  remains a second backend for hosts that already use OpenGL.
- **Move everything to Dawn and drop OpenGL.** Breaks the downstream host and every GL
  host. Rejected.

### Module language

C++ core and modules. Python is an optional embedded scripting module, off by
default, never required by another module. Decided by the user.

## Design

### Layout

```
core/
  model/         rmlui_visual::model       headless; unchanged contents
  extensions/    rmlui_visual::extensions  unchanged contents
  operators/     rmlui_visual::operators   NEW headless: data, operators, undo
  jobs/          rmlui_visual::jobs        NEW headless: background jobs
  workbench/     rmlui_visual::workbench   OpenGL backend; unchanged behaviour
  gpu_dawn/      rmlui_visual::gpu_dawn    NEW: device owner + RmlUi Dawn renderer
modules/
  viewport/      rmlui_visual::viewport    NEW: GPU-content panel + test renderer
apps/
  studio/        rmlui_visual_studio       NEW reference app (Dawn, viewport)
examples/        workbench.cpp, notes/     unchanged role
tests/           headless unit tests       NEW
cmake/           package config, boundary check
```

Each target directory holds `include/rmlui_visual/...` (public) and `src/`
(private). Moving today's headers from `include/rmlui_visual/` into
`core/<target>/include/rmlui_visual/` keeps every include path the same. The
installed SDK keeps the flat `include/rmlui_visual/` layout.

Dependency direction, which the boundary check enforces:

```
jobs                        (standard library only)
model ← operators           (operators register into model's ActionRegistry)
model ← extensions ← workbench ← gpu_dawn
operators, jobs, gpu_dawn, workbench ← viewport ← studio
```

- `operators` and `jobs` are headless and do not depend on RmlUi, GLFW or Dawn.
- `gpu_dawn` depends on `workbench` (for the backend seam) and on Dawn.
- A module may depend on core targets and on other modules' **public**
  headers. Apps may depend on anything public.

### Render backend seam (in `workbench`)

Today `Workbench` constructs `RenderInterface_GL3` internally and requires the
caller's GL context to be current. The change:

- Introduce a public abstract `RenderBackend` in `workbench`. It owns the
  `Rml::RenderInterface` implementation and frame boundaries
  (`begin_frame(width, height)`, `end_frame()`), and can register an external
  GPU texture as an RmlUi texture handle.
- `OpenGlBackend` wraps the existing GL3 renderer. The current constructor
  `Workbench(GLFWwindow*, Options)` creates an `OpenGlBackend`, so existing
  behaviour and the downstream host are unchanged.
- Add a constructor `Workbench(GLFWwindow*, Options, std::unique_ptr<RenderBackend>)`.
- The system interface (GLFW input, cursors, clipboard) stays as it is. It is
  independent of the renderer.

### `gpu_dawn`

- `GpuDevice` owns the Dawn instance, adapter, device and queue, and the
  swapchain surface for a GLFW window. The **application** creates it and
  passes it to anything that needs the GPU, including the workbench backend and
  modules. This is "one device, owned by the app".
- `DawnBackend` implements `RenderBackend` with an RmlUi `RenderInterface` on
  WebGPU. Required: compiled geometry, textures (including font atlases),
  scissor, and transforms. RmlUi's optional layers, filters and shaders may be
  unsupported at first, but each unsupported call must fail visibly in debug
  output, not silently. `default_stylesheet` uses none of them today. The
  builder confirms this against the stylesheets.
- `DawnBackend` can wrap an existing `wgpu::Texture` as an RmlUi texture, so
  content rendered on the same device composites with no copy.

### `operators`: data, operators and undo

Headless and C++17. This is the backbone that panels, scripts and the agent all
use.

- **Data.** A `Document` holds objects identified by stable string IDs, each
  with a type name and typed properties: bool, int, double, string, vec3 and
  transform at first. It emits change notifications with the affected IDs and
  property names. Panels never mutate data directly.
- **Operators.** An operator has a stable ID, a title, typed parameters, a
  `poll(context)` availability check, and `execute(context, params)`, which
  returns a `Change`. An operator registers into the existing `ActionRegistry`
  as well, so the Command Palette, shortcuts, `when` clauses, menus and toolbar
  invoke it through today's machinery, with no parallel command system.
- **Undo.** An `UndoStack` records each applied `Change` as an invertible delta
  of property values and object creation or removal. It supports transactions
  that group several operators into one undo step, and merging repeated drags
  into one step.
- **What is undoable:** document state. **What isn't:** view state such as
  camera orbit, panel layout and selection. This mirrors Blender, and the
  builder documents the rule where operators are registered.

### `jobs`

Headless and C++17. A `JobSystem` with a fixed worker pool:

- `submit(work, on_complete)` returns a `JobHandle` with cancellation and
  progress (0..1 plus a short phase label).
- Completions run only on the UI thread, when the host calls `drain()` once per
  frame. Workers never touch the document, RmlUi or the GPU queue.
- Shutdown cancels outstanding jobs and joins the workers.

Notes' Outline Checks, which use their own worker thread today, are the first
existing consumer to validate the API against. Migrating Notes is optional in
this step.

### Module contract

Derived from Notes and the viewport slice, not designed in the abstract:

```cpp
struct ModuleContext {
    ActionRegistry& actions;     // existing
    OperatorRegistry& operators; // new
    ViewLayout& layout;          // existing: containers and views
    Settings& settings;          // existing
    JobSystem& jobs;             // new
    GpuDevice* gpu;              // null when the host has no Dawn device
};
class Module {
public:
    virtual ~Module() = default;
    virtual std::string_view id() const = 0;
    virtual void attach(ModuleContext&) = 0;   // register contributions
    virtual void detach(ModuleContext&) = 0;   // remove them
};
```

- The host constructs modules and attaches them. There is no dynamic loading.
- A module that needs the GPU checks `gpu` and contributes nothing GPU-backed
  when it is null.
- The final shape of `ModuleContext` is whatever the viewport slice and a Notes
  adaptation actually need. Fields that neither uses are left out.

### `viewport` module: the vertical slice

- `ViewportView`: a panel body that shows a `wgpu::Texture` through
  `DawnBackend`. It resizes the texture with the panel and routes pointer, wheel
  and keyboard input to a camera controller. It is visible in a view container
  like any other view, through `ViewLayout`.
- `ViewportRenderer`: the interface a 3D backend implements:
  `render(target texture, camera, size)` on the shared device. The future
  `vispy_vulkan` adapter is another implementation of this interface.
- A built-in `TestSceneRenderer` draws the document's objects (lit cubes with
  transforms) directly with Dawn. It is enough to prove the pipeline, and it
  stays as a test fixture once VisPy arrives.
- Operators: add object, delete object, set transform (merged across a drag),
  rename. All are undoable. Camera orbit, pan and zoom are view state, not
  undoable.

### `studio` app

- One GLFW window, a `GpuDevice`, and a `Workbench` with `DawnBackend`, using
  the design tokens.
- Views: the viewport (editor area); an **Outliner** using the existing
  collection widget over document objects; **Properties** using the existing
  `property_panel` for the selected object's transform and name.
- Undo/Redo in the Command Palette and on Ctrl+Z / Ctrl+Shift+Z, plus a status
  bar entry for the last operator.
- A `--check` mode, in the same style as the examples: run in a hidden window,
  add an object, transform it, undo and redo, read back viewport pixels to
  confirm the object moved, and exit non-zero on failure.

### Enforcing boundaries

- Each target's `src/` is a `PRIVATE` include directory. Only `include/` is
  public.
- A CMake-time check (`cmake/CheckBoundaries.cmake`, run as a test) scans each
  module's sources for `#include` of another target's `src/` or of a
  disallowed dependency, for example Dawn headers outside `gpu_dawn` and
  `modules`. It fails with the offending file and line.
- Options `RMLUI_VISUAL_BUILD_DAWN`, `RMLUI_VISUAL_BUILD_MODULES` and
  `RMLUI_VISUAL_BUILD_STUDIO` default to off unless `VispyNativeSDK` is found.
  The downstream host's build is unaffected.

### Testing

- New `tests/` directory with headless test executables for `operators`
  (operator apply/undo/redo, transactions, merging, change notifications) and
  `jobs` (completion on drain, cancellation, shutdown), registered with CTest.
  Keep the repository's style, a `check(condition, message)` helper with no
  test framework, unless the builder finds a strong reason otherwise.
- The existing example and Notes `--check` modes stay green.
- `rmlui_visual_studio --check` covers Dawn rendering, operators and undo end
  to end, including a pixel readback.
- The boundary check is registered as a CTest test.

## Cross-repo dependency: `vispy_vulkan`

`vispy_vulkan`'s C++ runtime (`cpp/runtime.cpp`, about 9,500 lines, with no
Python dependency) currently creates its own device (`ensure_device()`) and
draws to window surfaces (`set_surface(hwnd, …)`). Its interface is a stream of
low-level draw commands (`Command{op, args}`). The scene graph lives in Python
VisPy, and the runtime is compiled only into the Python extension `_dawn`.

For the 3D module to use it from C++ on the app's device, that repo needs,
**in separate work with its own design**:

1. a linkable C++ library target for the runtime, exported in the native SDK;
2. an entry point that accepts an external `wgpu::Device` (and instance) instead
   of creating one;
3. rendering a canvas into a caller-provided `wgpu::Texture` instead of a window
   surface;
4. later, a C++ scene layer (visuals, cameras) so C++ callers need not issue raw
   draw commands.

This step does not depend on any of these. The `ViewportRenderer` interface is
the seam they plug into.

## Decisions made by the user

- Stay a library that apps build on (not become the application).
- C++ core with optional embedded Python.
- `vispy_vulkan` is used from C++, and Python is optional.
- Reprioritised scope: GPU ownership, operators/undo, jobs, enforced
  boundaries, and one vertical slice first; timeline, chat and scripting
  later.
- **The downstream host gets a coordinated change rather than compatibility shims.**
  `<host>/cmake/RmlUiVisual.cmake` currently refuses to configure unless
  `<source>/include/rmlui_visual/workbench.hpp` exists, and it reads
  `examples/notes/extensions/*.rvis.json` from this source tree. The header move
  ships with a matching downstream-host change that checks the new location. The
  manifests stay at `examples/notes/extensions/`. Both repositories must
  configure and build at each step of the move. The downstream host's pinned-archive path
  keeps working until it is deliberately re-pinned.

## Calls made in this design (open to correction)

- Repository layout B and its directory names.
- One app-owned Dawn device, with the UI on a new Dawn RmlUi renderer and
  OpenGL kept as a backend.
- Dawn comes from `vispy_vulkan`'s native SDK, so the Dawn path is
  Windows-first.
- Operators register into the existing `ActionRegistry`, not a parallel
  command system.
- View state (camera, layout, selection) is not undoable.
- Modules are linked statically, with no dynamic module loading.
- Tests use the repository's existing `check()` style without a framework.

## Calls made after the builder check

- **GPU types in public headers are Dawn's C handles** (`WGPUDevice`,
  `WGPUTexture` from `webgpu.h`), wrapped in small reference-counting owners
  defined by this library. Dawn's `webgpu_cpp.h` requires C++20 (`<span>`,
  `requires`), so it is used only inside `gpu_dawn` and module `src/`
  directories, which compile as C++20. Public headers, including
  `ViewportRenderer` (which the future VisPy adapter implements), stay C++17.
- **Dawn is opt-in and explicit.** `RMLUI_VISUAL_BUILD_DAWN` defaults to OFF
  and has no auto-detection, so it can never switch on inside the downstream host's
  `add_subdirectory` build. When it is ON, the host passes
  `VispyNativeSDK_DIR` pointing at a staged SDK. The current one is
  `../vispy_vulkan/build/native-sdk/windows-x64-release-3`, the newest of three
  copies. The build delegates to that package's own config for its manifest and
  compiler checks, and accepts its constraints when Dawn is ON: Release-only,
  `/MD`, and its compiler flags. OpenGL-only builds keep every configuration.
- **New targets are not installed package components in this step.** They build
  in-tree only. Installing `operators`, `jobs`, `gpu_dawn` and `viewport` and
  covering them in the install-and-consume test is a follow-up, once their APIs
  have settled.
- **The `Module` contract has two real consumers inside the studio app:**
  `viewport`, and an `inspector` module that provides the Outliner and
  Properties views. Notes is not adapted to `Module` in this step, so
  `notes.cpp` stays as it is apart from the job migration below. `ModuleContext`
  contains only what those two modules use.
- **`jobs` gets a second consumer by migrating Notes' Outline Checks** from its
  `std::async` worker to `JobSystem`. The Notes `--check` must stay green.
- **The studio end-to-end check needs a Vulkan adapter.** The SDK ships only the
  Vulkan backend, with no null or software fallback. When no adapter is found,
  `rmlui_visual_studio --check` exits with code 77 and CTest registers that code
  as a skip (`SKIP_RETURN_CODE 77`). Headless tests and the boundary check run
  everywhere. There is no CI today, so none needs to stay green.
- **The Dawn backend supports RmlUi clip masks with a stencil buffer.**
  `.workbench-collection` combines `overflow-y: auto` with `border-radius`,
  which uses them. Layers, filters and shaders stay unsupported and must fail
  visibly in debug output.

## Left to the builder

- The exact `RenderBackend` method set, as long as the GL backend preserves
  current behaviour bit for bit in the existing checks.
- `Document` storage and change-notification mechanics; the property type list
  beyond the minimum above.
- Worker pool size and the job progress-reporting details.
- How the boundary check parses includes.
- The test scene's shading and geometry.
- Migration order of files into `core/` and the CMake refactor, keeping every
  commit buildable.
