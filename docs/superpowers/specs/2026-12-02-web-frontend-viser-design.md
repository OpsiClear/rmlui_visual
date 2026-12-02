# Web frontend integration (`OpsiClear/viser`)

Status: approved for Phase 0 import. Date: 2026-12-02. Branch: `web-frontend`, based on
`creative-f1` (`28288a4`). Upstream web client pinned to `https://github.com/OpsiClear/viser.git`
(`main`, commit `50adc60ffc155887c0b22e4c91666b14fe6ab76c`).

## Intent

Combine `OpsiClear/viser`'s SolidJS + Three.js + SparkJS web client into `rmlui_visual` as an
optional web frontend, with **`rmlui_visual` as the gold standard for UI style**, a **unified
declarative UI configuration** shared by both frontends, and **optional frontend, backend, and
hybrid deployments**.

`rmlui_visual` remains a C++17 library first: native builds (`model`, `extensions`, `operators`,
`jobs`, `animation`, `canvas`, `project`, `workbench`, `gpu_dawn`, `studio`) must continue to
configure, build, and pass all boundary and design-token checks with zero dependency on Deno,
Node, Three.js, network transport, or Python.

Decided by the user:

- **Extract the web client only** (`src/viser/client/` -> `web/`) plus the wire-protocol
  definitions (`src/viser/_message_defs/` and `src/viser/design/specs/` -> `web/protocol/`).
  Do not vendor Viser's Python server implementation into this repository.
- **`rmlui_visual` is the visual gold standard.** VS Code 1.148.0 color IDs and transforms,
  metric tokens, Material Symbols Outlined `$(name)` icons, and classic workbench chrome and
  interaction states define the target look for both native RmlUi and `web/`.
- **Both C++ and Python backends are supported** over one layered MessagePack-over-WebSocket
  protocol: an opt-in headless C++ `core/web_bridge` (`RMLUI_VISUAL_BUILD_WEB_BRIDGE=OFF` by
  default) and external optional Python `viser` servers.
- **Hybrid and switchable deployment modes** from one unified UI configuration:
  1. **Native-only** (existing default): C++ RmlUi workbench (OpenGL or Dawn), no web runtime.
  2. **Web Frontend-only**: standalone static browser app (`web/build/`) booting from the unified
     JSON config or TypeScript APIs with local client stores and Three.js/SparkJS rendering.
  3. **Headless Backend + Web Frontend**: C++ headless core (`RMLUI_VISUAL_BUILD_WORKBENCH=OFF` +
     `web_bridge`) or an external Python `viser` server serving the web UI over HTTP/WebSocket.
  4. **Hybrid**:
     - **Live Native + Browser Mirror**: native desktop app (`workbench` + `gpu_dawn`/`studio`)
       with `web_bridge` mirroring live `Document`, `OperatorRegistry`, `ViewLayout`,
       `Selection`, and `ColorTheme` state to companion/remote browser clients.
     - **Switchable Deployment**: one declarative UI configuration targets Native-only, Web-only,
       or Headless+Web without duplicating UI definitions.

## Anti-goals and constraints

- **No impact on default C++ targets or downstream hosts.** Every existing `CMakeLists.txt`
  default stays unchanged, `cmake/CheckBoundaries.cmake` and `cmake/CheckDesignTokens.cmake`
  remain strict, and native headless builds still fetch nothing beyond vendored `utf8proc`.
- **No dual hand-maintained style tables.** Color registries, built-in VS Code themes, metric
  tokens, and Material Symbols subsets are generated from single sources in `tools/`.
- **No hard dependency on Python or Deno in C++.** `core/web_bridge` (Phase 4) belongs to
  `headless_targets` in `cmake/CheckBoundaries.cmake` — free of RmlUi, GLFW, Dawn, and Python.
- **Wire compatibility with external Python `viser` servers.** Layer new unified workbench and
  document messages alongside Viser's existing protocol rather than breaking `WebsocketMessages.ts`.
- **License compliance.** Both `rmlui_visual` and `OpsiClear/viser` are `AGPL-3.0-only`. Upstream
  Apache-2.0 attribution from `nerfstudio-project/viser` (`third_party/viser/LICENSE_VISER`) and
  VS Code / Material Symbols notices are preserved.

## Visual parity architecture (Phase 1 and Phase 2)

`OpsiClear/viser` currently maintains 73 hand-coded fallback colors in
`web/src/theme/VSCodeTheme.ts`, `rem`/`em` spacing and `0.5/1/1.5rem` radii in `design-tokens.json`,
and `lucide-solid` icons, inside a simpler `AppShell` (`top-bar`, `toolbar-panel`, `left-panel`,
`canvas`, `right-panel`, `status-bar`). Phases 1 and 2 bring `web/` to exact visual parity with
`rmlui_visual`'s VS Code 1.148.0 specification:

1. **Single-source color themes (Phase 1).**
   - Extend `tools/vscode_themes/generate.py` (driven by `tools/vscode_themes/color_ids.txt`,
     currently 144 color IDs plus referenced dependencies) to emit both C++ (`core/model`) and
     TypeScript/JSON (`web/src/theme/generated/`): the color registry, VS Code's color transform
     rules (`darken`, `lighten`, `transparent`, `opacity`, `opaque`, `oneOf`, `lessProminent`,
     `ifDefinedThenElse`, `mix`), Dark 2026 / Light 2026 / High Contrast Dark / High Contrast Light
     built-in themes, and the `unset_colors` fallback chain from
     `core/workbench/src/design_tokens.cpp`.
   - Unify body classes (`vs`, `vs-dark`, `hc-black`, `hc-light`, `light`, `contrast`) while
     retaining `data-vscode-theme-kind` compatibility during migration.

2. **Single-source metric and shadow tokens (Phase 1).**
   - Extract `metric_tokens[]` and `shadow_tokens[]` from `core/workbench/src/design_tokens.cpp`
     into canonical `tools/design_tokens/metrics.json`, generating C++ (`dp`) and web CSS/TS (`px`,
     preserving exact variable names: `--size-header: 35px`, `--size-row: 22px`,
     `--size-rail: 48px`, `--size-input: 28px`, `--font-body: 13px`, `--font-caption: 11px`,
     `--radius-s`/`--radius`/`--radius-l`/`--radius-xl`/`--radius-xxl`, `--vscode-shadow-lg`,
     `--vscode-shadow-xl`).
   - Add a web token lint check (`deno task check:tokens`) mirroring `cmake/CheckDesignTokens.cmake`
     so workbench chrome stylesheets read only `--vscode-*` and metric variables without literal
     colors or lengths.

3. **Single-source Material Symbols icons (Phase 1).**
   - Extend `tools/material_symbols/subset.py` to emit a `.woff2` web font and a TypeScript
     codepoint map alongside `MaterialSymbolsOutlined-subset.ttf` and `codepoints.txt` (90 icons
     on `creative-f1`).
   - Add a Solid `<WorkbenchIcon>` / `$(name)` label renderer enforcing the VS Code grid (16 px
     standard/tabs/lists, 24 px activity bar, 14 px command-center search, 18 px toasts), replacing
     `lucide-solid` across workbench chrome.

4. **Workbench shell and state parity (Phase 2).**
   - Align `web/src/layout/AppShell.tsx` and panel components with `rmlui_visual::ViewLayout` and
     `WorkbenchLayout`:
     - **Title bar (35 px):** app icon, MenuBar (`menubar.*`), centered 22 px Command Center pill,
       layout controls; optional browser window-chrome controls when running in PWA/frameless mode.
     - **Activity bar (48 px):** side, top, or hidden position; 24 px icons; 2 px active indicator
       only in the activity bar (no side accent rails on lists, tabs, or toasts).
     - **Primary & Secondary Side Bars:** 35 px single-row title (`11 px` uppercase label, 22 px
       action buttons), supporting both stacked collapsible view sections and tabbed view headers.
     - **Splittable Editor Groups:** 35 px editor tab strip (`1 px` `tab.activeBorderTop`, trailing
       editor actions), 22 px truncating breadcrumbs, and multi-group splits hosting Three.js/SparkJS
       3D viewports, image viewers, timeline/canvas views, or custom panes.
     - **Panel (Bottom / Left / Right):** 35 px title, 11 px uppercase tabs with 1 px bottom
       underline (`panelTitle.activeBorder`).
     - **Status bar (22 px):** inline `$(name)` items with `5 px` padding and `3 px` margin.
     - **Overlays & Lists:** Quick Pick (`min(600px, 62vw)`, `12 px` radius, `xl` shadow), Context
       Menus (`8 px` radius, `lg` shadow), Toasts (18 px severity icon, no colored border stripe),
       and 22 px full-row-fill lists/trees with 1 px inset `list.focusOutline`.
   - Keep Viser's floating right panel and mobile bottom-sheet responsive fallbacks as opt-in web
     behavior on narrow viewports.

## Unified UI configuration and layered protocol (Phase 3 and Phase 4)

### Declarative UI configuration (`schemaVersion: 1`)

One JSON document configures both the native C++ workbench and the web frontend:

- `theme`: built-in theme ID (`Dark2026`, `Light2026`, `HighContrastDark`, `HighContrastLight`) or
  VS Code color-theme JSON path/object, `colorCustomizations`, and metric overrides.
- `workbench`: title bar options, top-level menu bar bindings (`menubar.*`), command center
  configuration, activity/sidebar/panel alignment and positions, and a portable `ViewLayout`
  snapshot (compatible with `rmlui_visual`'s versioned layout format).
- `contributions`: containers (`PrimarySideBar`, `SecondarySideBar`, `Panel`, `Editor`, `Floating`,
  with `stacked` / `tabbed` presentation and `$(name)` `activityIcon`), views, `ActionRegistry`
  commands (`when` clauses, `enablement`, shortcuts, palette/menu placements), and settings schema.
- `views`: declarative view bindings — Collections/Trees (`CollectionSnapshot`), Property Panels /
  Forms (superset of `PropertyField` and Viser GUI inputs), 3D/2D Viewports, and custom panes.

### Layered WebSocket + MessagePack protocol

Wire messages use MessagePack (`@msgpack/msgpack` on the web, `nlohmann::json::to_msgpack()` /
`from_msgpack()` in C++ — reusing the existing `nlohmann_json` v3.12.0 dependency):

- **Layer 1 — Workbench & Document protocol (new, shared across C++ and web):**
  `WorkbenchConfigMessage`, `ThemeTokensMessage`, `LayoutSnapshotMessage`, `ActionInvokeMessage`,
  `CollectionSnapshotMessage`, `PropertyPanelMessage`, `DocumentPatchMessage`, and
  `OperatorInvokeMessage` (mapping directly to `core/model`, `core/extensions`, and
  `core/operators` without leaking RmlUi types).
- **Layer 2 — Viser 3D & Rich Widget protocol (preserved):**
  Existing `WebsocketMessages.ts` (`SceneNodeMessage`, `GuiComponentMessage`, timeline/animation,
  file browser, uPlot/Plotly, SparkJS/Three.js) stays intact so external Python `viser` servers
  and rich web 3D components continue working seamlessly.

### C++ Web Bridge (`core/web_bridge`, Phase 4)

- **Opt-in CMake target:** `RMLUI_VISUAL_BUILD_WEB_BRIDGE` (defaults to `OFF`).
- **Boundaries:** Added to `headless_targets` in `cmake/CheckBoundaries.cmake` (no RmlUi, GLFW,
  or Dawn headers); depends only on `model`, `extensions`, `operators`, `jobs`, `nlohmann_json`,
  and a single opt-in HTTP/WebSocket library selected in Phase 4's design/plan.
- **Responsibilities:** Serves the static `web/build/` bundle over HTTP, accepts WebSocket
  connections, pushes initial `WorkbenchConfigMessage` / `ThemeTokensMessage` / `ViewLayout` /
  `Document` state, dispatches incoming `ActionInvokeMessage` and `OperatorInvokeMessage` onto the
  UI thread / `JobSystem` drain loop, and broadcasts state/document deltas to all connected clients.
- In **Hybrid mode**, a native app (`workbench` + `gpu_dawn`) instantiates `WebBridge` against the
  same `Document`, `UndoStack`, `OperatorRegistry`, `ViewLayout`, and active `ColorTheme` so desktop
  and browser stay synchronized without duplicating application logic.

## Repository layout

```text
rmlui_visual/
  core/
    model/ ... workbench/ ...     # existing C++ targets (unchanged defaults)
    web_bridge/                   # Phase 4 (opt-in): headless HTTP/WS + msgpack bridge
  tools/
    vscode_themes/                # Phase 1: generates C++ + web TS/JSON theme data
    design_tokens/                # Phase 1: canonical metrics -> C++ dp + web px
    material_symbols/             # Phase 1: generates C++ TTF + web WOFF2 + names
  third_party/
    viser/                        # LICENSE_VISER + provenance README
  web/                            # modified Viser SolidJS client (from OpsiClear/viser@main)
    protocol/
      viser_message_defs/         # extracted _message_defs/*.py reference
      component_specs/            # extracted design/specs/*.json schemas
    src/                          # SolidJS + Three.js + SparkJS client
```

## Phased roadmap

- **Phase 0 — Import & Green Harness (this branch):** Import `OpsiClear/viser@main` web client and
  protocol definitions into `web/` and `third_party/viser/`. Verify `deno task typecheck`,
  `deno task test`, `deno task build`, `cmake/CheckBoundaries.cmake`, and
  `cmake/CheckDesignTokens.cmake` all pass cleanly.
- **Phase 1 — Single-Source Theme, Metric & Icon Generators:** Extend `tools/vscode_themes/generate.py`
  and `tools/material_symbols/subset.py`, introduce `tools/design_tokens/metrics.json`, generate
  web theme/token/icon artifacts, and add `deno task check:tokens`.
- **Phase 2 — Web Workbench Visual & Structural Parity:** Refactor `web/src/layout/` and
  `web/src/solid-components/` to match `rmlui_visual`'s VS Code 1.148.0 geometry, states,
  title/menu bar, command center, sidebars, splittable editor groups, panel, status bar, Quick
  Pick, toasts, and Material Symbols icons.
- **Phase 3 — Unified UI Config & Frontend-Only Mode:** Implement the `schemaVersion: 1` JSON
  loader and runtime stores in both `core/` and `web/` so `web/` boots standalone from the unified
  config with identical layout and styling.
- **Phase 4 — Backend (`core/web_bridge`) & Hybrid Mirror:** Add the opt-in headless `core/web_bridge`
  library, wire Layer 1 (+ optional Layer 2 scene sync) over WebSocket/MessagePack, and validate
  both Headless+Web and Hybrid Native+Browser Mirror setups end-to-end.
