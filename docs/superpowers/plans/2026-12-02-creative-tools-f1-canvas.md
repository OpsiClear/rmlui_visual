# Creative tools F1: canvas — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Build `core/canvas`, the element the timeline draws on: many simple items in a zoomable plane with
independent x and y scales, culled, hit-tested, themed from `--vscode-*` colors, keyboard operable and published to
accessibility, drawing the same picture on OpenGL and Dawn within a measured tolerance and logging nothing. Until the
timeline exists, a "Canvas Diagnostics" view in the example check and in the studio is its consumer.

**Architecture:** A non-installed static library `rmlui_visual::canvas` (`core/canvas`), built whenever the
workbench is. Its public header has no RmlUi types: `Canvas` hides a custom `Rml::Element` behind `struct Impl`. Hosts
hand it immutable item layers (`shared_ptr<const vector<CanvasItem>>`, as collections take snapshots) and a
`CanvasView`. The canvas builds meshes in device pixels per 512 px tile and per layer, keeps them while only the
view's origin moves, and draws each tile with an integer translation under its own scissor. Text is glyph meshes from
RmlUi's font engine, generated when a tile is built. The canvas reports pointer, wheel and key events and never acts on
them, except keyboard focus between accessible items.

**Tech Stack:** C++17, CMake ≥ 3.22, RmlUi (pinned; the 6.x `RenderManager`, `Geometry`, `TexturedMesh` and
`FontEngineInterface` API), GLFW, Dawn from the staged native SDK (tests and the studio only), MSVC 2022 x64 Release,
CTest.

**Spec:** `docs/superpowers/specs/2026-12-02-creative-tools-f1-design.md`, "Where things live" and section 8
"Canvas requirements" and "Timeline view" (lane E), over the roadmap
`docs/superpowers/specs/2026-12-01-creative-tools-design.md` ("F1", the canvas paragraph under the shared base). F0's
plan, `docs/superpowers/plans/2026-12-01-creative-tools-f0.md`, holds the conventions and execution rulings this plan
inherits. The spike report, `.superpowers/sdd/f1-prep/canvas-spike-report.md`, holds the measurements below; the
spike's code on branch `spike-canvas` (`apps/canvas_spike/src/main.cpp`) may be read for technique and is never
copied wholesale.

## Spike findings this plan relies on

Measured on an i7-12700K and an RTX 4090, Release, 300 frames after 30 warm-up frames, with the pinned RmlUi on its
GL3 renderer and on `DawnBackend`. Each finding becomes a rule (R) and a test (T).

1. **The backends anti-alias differently.** RmlUi's GL3 renderer draws into a 2-sample framebuffer
   (`RMLUI_NUM_MSAA_SAMPLES` defaults to 2) and `DawnBackend` is single-sample. Plain meshes differ by up to 128 per
   channel on every sloped edge; a 1 dp line at y = 20.5 is two half-bright rows on GL and one full row on Dawn.
   Feathered quads (a 1 px band fading to transparent, premultiplied) give 24–30 coverage levels on both and bring
   GL and Dawn within a mean of 0.06–0.45 and a maximum of 44–128 per region. Blending (`One, OneMinusSrcAlpha`)
   matches exactly. R: every sloped or curved edge is feathered by one device pixel; axis-aligned edges are snapped
   to whole device pixels and never feathered (Decision 3). T: Task 7 `canvas_backends`.
2. **Font-engine text in `OnRender` works and is identical on both backends** (difference 0 on every regenerated text
   region at scale 1 and 2). Scaling a glyph mesh blurs it (crisp ratio 0.000 at zoom 1.5, 2 and 4 against
   0.25–0.59 regenerated). R: text is generated at its final pixel size and never scaled (Decision 1). T: Task 3
   `text_is_generated_at_its_pixel_size`, Task 7 `canvas_backends`.
3. **A new text pixel size costs 1.0–1.2 ms and one atlas that RmlUi keeps until `ReleaseFontResources()`.**
   R: text sizes are in dp, quantized to whole pixels, and a canvas uses at most eight sizes (Decision 1). T: Task 3
   `text_sizes_stay_bounded`, Task 4 `zooming_creates_no_text_sizes`.
4. **The family name passed to `GetFontFaceHandle` must be lowercase** (`FontProvider` asserts). R: Task 3 lowercases
   the computed `font-family`. T: Task 3 `text_draws_in_the_document_font`.
5. **Real RmlUi elements are too slow as labels:** 3.6–4.5 ms per frame for 500 moving labels and 12–15 ms for 2,000
   (against 0.6–0.8 ms for batched glyph meshes), and 7–30 ms when created and destroyed per frame. R: elements only
   for item widgets, created for visible items (Task 5). T: Task 5 `widgets_exist_only_for_visible_items`.
6. **A custom element's own drawing is not clipped by its `overflow: hidden`**: RmlUi clips an element by its
   ancestors only, and only when they overflow. Calling `Rml::ElementUtilities::SetClippingRegion(this, true)` leaked
   0 pixels on both backends, with or without a transform. R: the element clips itself, then each tile intersects
   its own scissor (Decision 2). T: Task 2 `drawing_stays_inside_the_canvas`.
7. **Dawn refuses a buffer over 256 MiB** (`maxBufferSize` 268,435,456): a 14.3M-vertex mesh drew nothing, and only
   `GpuDevice::take_errors()` reported it; RmlUi logged nothing. GL drew it. R: one mesh holds at most
   `canvas_max_mesh_vertices` (1,048,576, 20 MiB) (Decision 6). T: Task 2 `dense_tile_stops_at_the_vertex_cap`, Task 7
   `canvas_backends` (no device error).
8. **Indices are 32-bit on both backends** (`GL_UNSIGNED_INT`, `IndexFormat::Uint32`); a 3.58M-vertex mesh drew
   correctly on both. R: no 65,535 split. T: covered by Task 2's cap test, which builds a mesh past 65,535 vertices.
9. **Frame cost for 10,000 items with about 500 visible, panning every frame:** retained tiles plus batched labels
   0.59 ms CPU on GL and 0.72 ms on Dawn; per-frame rebuild of shapes plus labels 0.94 ms and 1.25 ms; rebuilding
   about 4,000 visible items 2.7–3.7 ms. Retained pixel tiles drawn with an integer translation were pixel-identical
   to a full rebuild (0 differing pixels) and cost 0.1 ms (GL) to 0.3 ms (Dawn) per pan frame; scaling retained
   geometry with `SetTransform` scaled stroke widths (4,000–8,000 differing pixels at zoom 1.5). R: Decision 2. T:
   Task 7 `scale_10000_items` (counts, not time).
10. **Theme colors resolve cheaply:** `GetProperty("--vscode-<id>")` plus `ParsePropertyDeclaration(..., "color", ...)`
    costs 0.3–0.5 µs per variable; a sheet swap gives one `OnPropertyChange(Color)` only if the variable behind
    `color` changed. R: resolve every used color on each rendered frame and compare (Decision 7). T: Task 4
    `theme_change_reaches_offscreen_tiles`.
11. **Input:** `mousedown` carries framebuffer pixels; with `drag: drag` RmlUi sends `dragstart`/`drag`/`dragend` for
    button 0 even outside the element; `mousescroll` carries `wheel_delta_y` and modifiers, and `StopPropagation()`
    stops RmlUi's own scrolling; a focused child `<input>` keeps focus and typing while the canvas pans. T: Task 5.

## Decisions

The design's "Pending the spike" list and the code force these. Reviewers hold tasks to them.

1. **Text: glyph meshes from the font engine, quantized, bounded.** (Pending item 1.)
   - A Text item's size is `size_dp`, fixed under zoom (the timeline's labels and ruler numbers keep their size).
     Its pixel size is `std::clamp(int(std::lround(size_dp * ratio)), canvas_min_text_px, canvas_max_text_px)`
     with `canvas_min_text_px = 6` and `canvas_max_text_px = 96`.
   - A canvas keeps at most `canvas_max_text_sizes = 8` pixel sizes. A ninth distinct size uses the nearest kept size
     and counts `CanvasStats::text_size_fallbacks`. A dp ratio change clears the set. RmlUi's faces live for the
     process, so the bound also caps how many atlases one canvas can add: eight per dp ratio.
   - Strings are generated when their tile is built; the tile is the cache. No per-string cache.
   - The face's `GetVersion()` is recorded per size at build time; a change invalidates every tile that used the
     size (new glyphs regenerate the atlas).
   - Zoom-scaled text (node graphs) waits for F2, its first consumer.
2. **Retained pixel-space tiles with an integer translation, rebuilt per tile.** (Pending item 2.)
   - Device-pixel space `S(p) = (p.x * scale_x * ratio, p.y * scale_y * ratio)`, in doubles. Tiles are 512 x 512
     cells of S, per layer. A tile's vertices are tile-local floats, so large content coordinates keep precision.
   - A tile is drawn with the translation `round(element_origin_px + tile_origin_S - S(view.origin))` (computed in
     double, rounded once) and no `SetTransform`, under a scissor of its own pixel rectangle intersected with the
     canvas clip. An item overlapping several tiles is built into each; the scissor makes the copies seamless.
   - A change of `origin` only translates. A change of `scale_x`, `scale_y` or the dp ratio drops every tile; visible
     tiles rebuild in the next frame. `set_layer` with a new pointer drops that layer's tiles; `set_selection` drops
     the tiles of the items whose selection changed. Fast-changing items (the playhead, a drag preview) go in their
     own small layer.
3. **Anti-aliasing: feathered edges, snapped axis-aligned edges.** (Pending item 3.) `Rect` fills and strokes are
   snapped to whole device pixels (stroke at least 1 px) and drawn hard; `RoundedRect`, `Marker` (diamond),
   `Polyline` and `Bezier` edges get a 1 device-pixel feather (algorithm in Task 2). GL's extra MSAA on a feather band
   is the remaining difference, held by Task 7's tolerance. Changing `RMLUI_NUM_MSAA_SAMPLES` would change every GL
   host's rendering and is out of scope.
4. **Culling margin: 64 dp.** (Pending item 4.) Visible tiles are those meeting the content box grown by
   `canvas_cull_margin = 64; // dp`. A tile's item query grows the tile's content rectangle by the layer's largest
   fixed extent (half a marker, half a stroke, `canvas_hit_slop`) converted at the current scale, so dp-sized
   markers at a tile edge are never lost.
5. **Rounded rectangles are meshes, not RmlUi boxes.** (Pending item 5.) An element per item costs what finding 5
   measured. The fill is a fan over the outline inset by 0.5 px plus a feather ring; corners take
   `std::clamp(int(std::ceil(radius_px / 2)), 2, 12)` segments.
6. **Mesh limits.** One mesh holds at most `canvas_max_mesh_vertices = 1 << 20`. A tile that would pass it stops
   adding items in that layer, draws what fits, adds the rest to `CanvasStats::dropped_items` and logs one
   `LT_WARNING` "Canvas tile exceeds the vertex limit: <canvas id>" per `set_layer` of that layer. A canvas never
   submits a buffer Dawn refuses. Per-frame item and text counts have no other limit: the cost grows with visible
   items (finding 9), and the timeline's density is the host's choice.
7. **Theme colors.** Item colors are VS Code color IDs, validated against `vscode_color_registry()` in `set_layer`
   (`std::invalid_argument` "Unknown color ID: " + id). Each rendered frame the canvas resolves every ID in use, plus
   `contrastBorder` and `contrastActiveBorder`, from its element (`--vscode-` + the ID with `.` replaced by `-`), and
   drops every tile of every layer, visible or not, when a value changed. Colors are baked into vertices,
   premultiplied. High contrast: a nonzero `contrastBorder` adds a 1 dp outline to every filled item and a nonzero
   `contrastActiveBorder` outlines selected items. The built-in dark and light themes leave both transparent, so no
   mode flag exists; Task 4's `high_contrast_outlines_items` pins that, and if a non-contrast theme ever sets
   `contrastBorder`, the rule gains a check of the body's `hc-black`/`hc-light` class instead.
8. **dp ratio.** Read from the context in every `OnRender`. A change drops all tiles and the text sizes, and rescales
   the slop and margin. Hosts still call `refresh_design_metrics()` for their sheets.
9. **Events, not actions.** The canvas reports `Down` (with the topmost item), `Drag` after `canvas_drag_slop = 3;
   // dp` (F0 ruling Q12), `Up`, `Click` (an `Up` without a drag), `Wheel` (with modifiers; the event's
   propagation is stopped), `Key` for every key it receives, Space and the arrows included, and `Activate` for
   Enter on the focused item. The host zooms with `CanvasView::zoom_x_at()` and moves item focus with
   `neighbour()` and `focus_item()`. The canvas never moves focus on a key by itself, because the design binds
   Space, Left, Right, Home, End, Up and Down to transport while the timeline has focus (section 7); the timeline
   chooses which keys move between items, and the diagnostics view maps the arrows.
10. **Text runs are elided, not clipped.** A Text item draws one line elided with "…" to its rectangle's width and
    centred on its height; a rectangle narrower than the ellipsis draws nothing. A scissor per item would cost a draw
    per item.
11. **Accessibility through the host frame.** Today's model offers exactly what is needed: hosts append
    `AccessibleControl`s with `host/` IDs to the `AccessibilityFrame` they pass to `publish_accessibility()`, and get
    their requests back from `take_accessibility_requests()`. The canvas appends a `List` group
    `host/canvas/<id>` (with `multiple = true`) and one `ListItem` per *visible* item with an accessible name
    (`host/canvas/<id>/item/<item id>`, `selected`, `focusable`, `invokable`, logical-pixel bounds clipped to the
    canvas), and sets `frame.focused` when the canvas element has focus. `handle_accessibility()` maps Focus, Select,
    AddSelection and RemoveSelection to keyboard focus with a `Focus` event (the host owns selection), and Invoke to
    `Activate`. The studio publishes no host frame today and drops host
    requests; Task 7 makes it pass the diagnostic view's controls and route its requests.
12. **The interim consumer is "Canvas Diagnostics".** `canvas_diagnostics.hpp` in `core/canvas` builds a ruler,
    clip-like rounded rectangles with labels, key diamonds, a playhead, a link and one widget item. The example check
    draws it with 1,000 items on OpenGL (the design's example check), the studio shows it as an editor-area view on
    Dawn, and `canvas_backends` compares the two renderers. The timeline plan deletes the header, the studio view and
    its action, and moves the checks to the timeline.

## Global Constraints

- **Language and layering.** C++17 in every canvas source and header; MSVC builds with `/utf-8`; the target keeps
  `POSITION_INDEPENDENT_CODE`. `cmake/CheckBoundaries.cmake` gains `canvas=model+extensions+workbench+canvas` (Task
  1). `canvas` may include `model`, `extensions` and `workbench` public headers and RmlUi; it never includes
  `operators`, `module`, `project`, `animation`, `gpu_dawn` or `webgpu/`/`dawn/` headers. `workbench` never includes
  `canvas`. Apps, examples and tests may include it; the timeline module will (`timeline=` its map entry in the
  timeline plan).
- **Public header.** `core/canvas/include/rmlui_visual/canvas.hpp` and `canvas_diagnostics.hpp` include no RmlUi or
  GLFW headers: `namespace Rml { class Element; }` and `struct Impl; std::unique_ptr<Impl> impl_;`.
- **Installed components** (`model`, `jobs`, `extensions`, `workbench`) do not change. `canvas` is not installed
  (design Call). `rmlui_visual_example` links it statically; its install rule is unchanged.
- **Same picture.** The diagnostic scene drawn on OpenGL and on Dawn is identical in every Text item's rectangle, and
  over the whole canvas the mean absolute channel difference is at most 0.5 and at most 1% of pixels differ by more
  than 8 (Task 7). No RmlUi warning or error (the example's and the studio's log collectors) and no device error
  (`GpuDevice::take_errors()` empty after every Dawn step). No layers, filters, shadows, gradients or
  `SetTransform` in canvas code.
- **Design tokens.** Canvas colors are color IDs, never values. `cmake/CheckDesignTokens.cmake` scans every canvas
  source whole (Task 4). dp policy constants are `inline constexpr` with a `// dp` comment.
- **Nothing before its consumer.** Every public name is used by the diagnostic view, its checks or the timeline's
  stated needs. Zoom-scaled text, more marker shapes and node ports wait for F2.
- **Tests.** `tests/check.hpp` cases; deterministic; no wall-clock limits: cost tests count tiles, items, vertices,
  draws and generated strings through `CanvasStats`. Checks use hidden windows or offscreen frames and never show,
  minimize, maximize or restore a window. `canvas` (OpenGL, hidden window) registers in `build` and `build-dawn`;
  `canvas_backends` registers only with `RMLUI_VISUAL_BUILD_DAWN` and exits 77 without a Vulkan adapter, which on this
  machine counts as a failure.
- **Code style.** `CLAUDE.md` "Code style": snake_case, `struct` for data, `class` for invariants, trailing `_` on
  private members, anonymous namespaces, `std::invalid_argument` for contract violations at `set_layer`, messages as
  fragments ending with the offending ID, no `[[nodiscard]]` or Doxygen, rare full-sentence comments.
- **Process.** One lane in `.worktrees/f1-canvas` on `creative-f1-canvas`, branched from `creative-f1` at the design
  commit; it merges into `creative-f1` before lane F. Logs and scratch files go in a per-task directory under the
  session scratchpad. Commands report their real exit status (`set -o pipefail`, or no pipe). Stage only the files a
  task names, never `git add -A`.
- **Public repository.** No personal absolute paths, no downstream host names, no AI or co-author trailers; commit
  messages read `<area>: <summary>`.

Shell variables (Git Bash, worktree root):

```bash
CM="/c/Program Files/Microsoft Visual Studio/2022/Community/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe"
CT="/c/Program Files/Microsoft Visual Studio/2022/Community/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/ctest.exe"
F=examples/notes/resources/IBMPlexSans-Regular.ttf
```

`VERIFY` (the first half of F0's `VERIFY`):

```bash
"$CM" --build build --config Release -- -m -v:minimal && \
"$CM" --build build-notes --config Release -- -m -v:minimal && \
./build/Release/rmlui_visual_example.exe $F --check && \
./build-notes/Release/workbench_notes.exe $F --extensions examples/notes/extensions --check && \
"$CT" --test-dir build -C Release --output-on-failure
```

`VERIFY_DAWN` (the second half; modules and the studio build only here):

```bash
"$CM" --build build-dawn --config Release -- -m -v:minimal && \
./build-dawn/Release/rmlui_visual_example.exe $F --check && \
./build-dawn/Release/rmlui_visual_studio.exe $F --check && \
"$CT" --test-dir build-dawn -C Release --output-on-failure
```

Every task ends with both. Both CTest runs report 100% passed; a skip in `build-dawn/` counts as a failure on this
machine. A task that touches the studio runs the studio check five times in a row, and each run must exit 0. The
focused test command used in the steps below is `"$CT" --test-dir build -C Release -R '^canvas$' --output-on-failure`
(abbreviated `CANVAS`).

## Review Focus

1. **Zooming continuously through many scales, or a host using many text sizes.** x zoom must never create text
   sizes (text is fixed in dp), tiles must rebuild only visible items, and a host passing a dozen distinct `size_dp`
   values must stay at eight sizes with fallbacks counted, not grow RmlUi's atlases without bound.
   Tests: Task 3 `text_sizes_stay_bounded`; Task 4 `zooming_creates_no_text_sizes`; Task 7 `scale_10000_items`
   (step "continuous zoom").
2. **A document dense enough to approach the Dawn mesh limit.** A tile that would pass `canvas_max_mesh_vertices`
   draws what fits, counts the rest, warns once, and Dawn reports no device error.
   Tests: Task 2 `dense_tile_stops_at_the_vertex_cap`; Task 7 `canvas_backends` (step "dense layer on Dawn").
3. **A theme or dp-ratio change leaving stale colors or blurry text,** including tiles built before the change and
   off-screen at the time, and tiles whose glyphs moved because the atlas grew.
   Tests: Task 4 `theme_change_reaches_offscreen_tiles`, `dp_change_matches_a_fresh_canvas` and
   `high_contrast_outlines_items`; Task 3 `new_glyphs_refresh_built_tiles`.
4. **A pan by a fractional amount shimmering text or seams appearing between tiles.** Every tile moves by the same
   whole-pixel translation, so a glyph's pixels are an exact shift of the previous frame's, and an item crossing a
   tile edge has no gap or double-blended seam.
   Tests: Task 3 `fractional_pan_moves_text_by_whole_pixels`; Task 2 `items_cross_tile_edges_without_seams`.
5. **Child RmlUi widgets on the canvas losing focus or drifting from their item during a pan,** or vanishing while
   focused when their item scrolls away.
   Tests: Task 5 `widget_follows_its_item_while_panning` and `focused_widget_survives_culling`.

## Task graph and lanes

```
Lane E (canvas)   T1 ─► T2 ─► T3 ─► T4 ─► T5 ─► T6 ─► T7
```

| Task | Title | Depends on |
|---|---|---|
| 1 | `core/canvas` target, element, clipping and the view transform | — |
| 2 | Items, layers, shapes, tiles and limits | 1 |
| 3 | Text: font-engine glyphs, quantized sizes, elision | 2 |
| 4 | Theming: refresh, high contrast, dp ratio, token check | 3 |
| 5 | Hit testing, input events, keyboard focus and item widgets | 2 (after 4 in this lane) |
| 6 | Accessibility: items as host controls | 5 |
| 7 | Canvas Diagnostics in the example and the studio, backend comparison, scale test, docs | 6 |

The lane is serial because every task edits `canvas.cpp` and `canvas.hpp`. It shares no file with lanes A–D except
`CMakeLists.txt`, `tests/CMakeLists.txt` (additive blocks), `cmake/CheckBoundaries.cmake` (one map entry) and, in
Task 7, `apps/studio/src/studio.cpp`, `apps/studio/src/studio_check.cpp`, `README.md` and `CLAUDE.md`; the merger
keeps both sides.

---

### Task 1: `core/canvas` target, element, clipping and the view transform

**Files:**
- Create: `core/canvas/CMakeLists.txt`, `core/canvas/include/rmlui_visual/canvas.hpp`, `core/canvas/src/canvas.cpp`,
  `core/canvas/src/canvas_element.hpp`, `core/canvas/src/canvas_element.cpp`, `tests/canvas_harness.hpp`,
  `tests/canvas_test.cpp`
- Modify: `CMakeLists.txt` (add `core/canvas` right after `core/workbench`), `cmake/CheckBoundaries.cmake`,
  `tests/CMakeLists.txt`

**Interfaces:**

```cpp
// canvas.hpp
namespace Rml { class Element; }
namespace rmlui_visual {

struct CanvasPoint {
    double x = 0, y = 0;
};

inline constexpr double canvas_min_scale = 1e-6, canvas_max_scale = 1e6;

// Content (x, y) appears at view ((x - origin.x) * scale_x, (y - origin.y) * scale_y). View coordinates are dp from
// the top-left of the canvas's content box.
struct CanvasView {
    CanvasPoint origin;
    double scale_x = 1, scale_y = 1;

    CanvasPoint to_view(CanvasPoint content) const;
    CanvasPoint to_content(CanvasPoint view) const;
    // Multiplies the scale, clamped to the limits, keeping the content under the view coordinate in place.
    void zoom_x_at(double view_x, double factor);
    void zoom_y_at(double view_y, double factor);
    void pan(double view_dx, double view_dy);
};

struct CanvasStats {
    std::size_t visible_tiles = 0, tiles_built = 0, items_built = 0, vertices_built = 0, draws = 0;
    std::size_t strings_generated = 0, text_sizes = 0, text_size_fallbacks = 0, dropped_items = 0, widgets = 0;
};

class Canvas {
    struct Impl;
    std::unique_ptr<Impl> impl_;

public:
    // Appends the canvas element to parent; the destructor removes it. The ID names the accessibility controls.
    // Throws std::invalid_argument for an empty ID.
    Canvas(Rml::Element& parent, std::string id);
    ~Canvas();
    Canvas(const Canvas&) = delete;
    Canvas& operator=(const Canvas&) = delete;

    Rml::Element& element() const;
    // The content box in dp, as of the last layout.
    CanvasPoint view_size() const;
    // Throws std::invalid_argument for a non-finite origin or a scale outside the limits.
    void set_view(const CanvasView& view);
    const CanvasView& view() const;
    // The last rendered frame.
    const CanvasStats& stats() const;
};

}
```

`canvas_element.hpp` (private): `class CanvasElement final : public Rml::Element, private Rml::EventListener` with tag
`rvis-canvas`, registered once through a function-local `Rml::ElementInstancerGeneric<CanvasElement>`; it sets
`display: block`, `drag: drag` and `tab-index: auto` inline (no lengths or colors), holds a back pointer to
`Canvas::Impl`, and its `OnRender` begins with `Rml::ElementUtilities::SetClippingRegion(this, true)` and calls
`Impl::render()`. `tests/canvas_harness.hpp` owns a hidden GL 3.3 window, a `Workbench` with the repository font
(`RMLUI_VISUAL_TEST_FONT`, a compile definition naming `examples/notes/resources/IBMPlexSans-Regular.ttf` under
`PROJECT_SOURCE_DIR`), a content context whose document starts with `theme_stylesheet()`, an `Options::log` collector
(`log`), `workbench()`, `context()`, `body()`, `frame()`, `pixels()` (RGBA rows, top first), `pixel(x, y)`,
`theme_color(id)` (the workbench's, as RGBA bytes), `set_theme(BuiltinTheme)` (sets the theme and swaps the content
sheet as the studio's `follow_theme` does) and `set_dp_ratio(float)` (with `refresh_design_metrics()`); Task 7 adds a
Dawn mode.

- [ ] **Step 1: Write the failing tests** in `tests/canvas_test.cpp`:

```cpp
#include <rmlui_visual/canvas.hpp>

#include "canvas_harness.hpp"
#include "check.hpp"

#include <algorithm>
#include <cmath>

using namespace rmlui_visual;

namespace {

bool near(double a, double b) { return std::abs(a - b) < 1e-9 * std::max(1.0, std::abs(a)); }

void view_round_trips() {
    CanvasView view{{100, -20}, 2.5, 40};
    for (const CanvasPoint p : {CanvasPoint{0, 0}, CanvasPoint{1e7, 3}, CanvasPoint{-12.25, 0.5}}) {
        const auto back = view.to_content(view.to_view(p));
        check(near(back.x, p.x) && near(back.y, p.y), "to_content did not invert to_view");
    }
}

void zoom_keeps_the_anchor_and_y() {
    CanvasView view{{10, 5}, 1, 30};
    const auto anchor = view.to_content({300, 0});
    view.zoom_x_at(300, 1.7);
    check(near(view.to_content({300, 0}).x, anchor.x), "zoom_x_at moved the content under the pointer");
    check(view.scale_y == 30 && view.origin.y == 5, "zoom_x_at changed the y axis");
    view.zoom_x_at(300, 1e30);
    check(view.scale_x == canvas_max_scale, "zoom_x_at did not clamp");
}

void element_follows_its_box_and_ratio() {
    CanvasHarness h(1, 640, 400);
    {
        Canvas canvas(h.body(), "c");
        canvas.element().SetProperty("width", "300px");
        canvas.element().SetProperty("height", "200px");
        h.frame();
        check(canvas.view_size().x == 300 && canvas.view_size().y == 200, "view_size is not the content box");
        h.set_dp_ratio(2);
        h.frame();
        check(canvas.view_size().x == 150, "view_size is not in dp at ratio 2");
    }
    check(h.body().GetNumChildren() == 0, "the destructor left the element");
    check(h.log.empty(), "RmlUi logged a message");
}

}

int main() {
    return run_cases("canvas_test.cpp", {
        {"view_round_trips", view_round_trips},
        {"zoom_keeps_the_anchor_and_y", zoom_keeps_the_anchor_and_y},
        {"element_follows_its_box_and_ratio", element_follows_its_box_and_ratio},
        {"invalid_views_are_refused", invalid_views_are_refused},
    });
}
```

`invalid_views_are_refused`: `set_view` with a NaN origin, a scale of 0 and a scale of 1e9 each throw
`std::invalid_argument` and leave `view()` unchanged; `Canvas(body, "")` throws.

- [ ] **Step 2: Run and see it fail.** Add `add_executable(canvas_test canvas_test.cpp)` linking
  `rmlui_visual::canvas rmlui_visual::workbench glfw OpenGL::GL RmlUi::Core`, the font definition and
  `add_test(NAME canvas COMMAND canvas_test)` inside the workbench block of `tests/CMakeLists.txt`, reconfigure
  `build`, build. Expected: FAIL to configure or compile, `rmlui_visual::canvas` and `canvas.hpp` do not exist.
- [ ] **Step 3: Implement.** `core/canvas/CMakeLists.txt` creates the static `rmlui_visual_canvas` with the alias
  `rmlui_visual::canvas`, `PUBLIC rmlui_visual::workbench`, `PRIVATE RmlUi::Core`, C++17, `/utf-8`,
  `POSITION_INDEPENDENT_CODE`, no install rule; the root `CMakeLists.txt` adds it inside the workbench condition.
  Append `"canvas=model+extensions+workbench+canvas"` to `allowed` in `CheckBoundaries.cmake`. `CanvasView` methods:
  `to_view = ((x - origin.x) * scale_x, ...)`; `zoom_x_at` computes `anchor = to_content`, clamps the new scale, then
  sets `origin.x = anchor.x - view_x / scale_x`; `pan` subtracts `view_d / scale` from the origin. `view_size()`
  divides the element's content box by the context's dp ratio.
- [ ] **Step 4: Verify.** `CANVAS` passes 4 cases; run `VERIFY` and `VERIFY_DAWN` (`boundaries` passes with the new
  entry and its fixtures still report their messages).
- [ ] **Step 5: Commit.** `git add core/canvas tests/canvas_harness.hpp tests/canvas_test.cpp tests/CMakeLists.txt
  CMakeLists.txt cmake/CheckBoundaries.cmake && git commit -m "canvas: target, element and view transform"`

---

### Task 2: Items, layers, shapes, tiles and limits

**Files:**
- Create: `core/canvas/src/canvas_mesh.hpp`, `core/canvas/src/canvas_mesh.cpp` (geometry builders),
  `core/canvas/src/canvas_scene.hpp`, `core/canvas/src/canvas_scene.cpp` (layers, index, tiles)
- Modify: `core/canvas/include/rmlui_visual/canvas.hpp`, `core/canvas/src/canvas.cpp`,
  `core/canvas/src/canvas_element.cpp`, `core/canvas/CMakeLists.txt`, `tests/canvas_test.cpp`

**Interfaces:**

```cpp
enum class CanvasShape { Rect, RoundedRect, Polyline, Bezier, Marker, Text };

// Colors are VS Code color IDs such as "charts.blue", read from the element's --vscode-* variables. An empty ID draws
// nothing. The selected colors apply while the item is selected; empty keeps the plain ones.
struct CanvasStyle {
    std::string fill, stroke, selected_fill, selected_stroke;
    float stroke_dp = 1;
};

struct CanvasItem {
    std::string id;
    CanvasShape shape = CanvasShape::Rect;
    // Rect, RoundedRect and Text: two opposite corners. Polyline: two or more points. Bezier: start, two controls and
    // end. Marker: its centre.
    std::vector<CanvasPoint> points;
    CanvasStyle style;
    float radius_dp = 0;
    // Marker: the diamond's width. Text: the font size.
    float size_dp = 0;
    std::string text;
    // Published as a host control, and reachable with the arrow keys, when not empty.
    std::string accessible_name;
    bool hit_testable = true;
    // Asks the widget builder for a child element over the item while it is visible.
    bool widget = false;
};

using CanvasLayer = std::shared_ptr<const std::vector<CanvasItem>>;

inline constexpr std::size_t canvas_max_mesh_vertices = std::size_t(1) << 20;
inline constexpr float canvas_cull_margin = 64; // dp
inline constexpr float canvas_tile_px = 512;

class Canvas {
public:
    // Replaces a layer's items. Layers draw in ascending order, then by name; items in vector order. The same pointer
    // again changes nothing. Throws std::invalid_argument for an empty layer name, an empty or duplicate item ID
    // ("Duplicate canvas item ID: " + id, across all layers), a wrong point count ("Wrong point count for canvas
    // item: " + id), a non-finite point or size, or an unknown color ID ("Unknown color ID: " + id).
    void set_layer(std::string_view layer, int order, CanvasLayer items);
    bool remove_layer(std::string_view layer);
    void set_selection(std::vector<std::string> ids);
};
```

Private (`canvas_scene.hpp`): `struct LayerIndex` (a uniform grid of `g x g` buckets over the layer's content bounds,
`g = std::clamp(int(std::sqrt(n / 4.0)), 1, 256)`, items in every bucket their bounds meet, a stamp vector for
deduplication) with `void query(const ContentRect& r, std::vector<std::size_t>& out) const`; `struct Tile { Rml::Geometry
shapes; std::vector<std::pair<Rml::Texture, Rml::Geometry>> text; std::vector<TextUse> uses; bool valid; }` keyed by
`(layer, i, j)` in an `std::unordered_map`.

**Tile scheme** (Decision 2), the body of `Impl::render()`:

```cpp
// S = device-pixel space at the current scale; tiles are canvas_tile_px squares of S, per layer.
const double sx = view.scale_x * ratio, sy = view.scale_y * ratio;
const double left = view.origin.x * sx, top = view.origin.y * sy;            // S of the content box's corner
const double margin = canvas_cull_margin * ratio;
const int i0 = int(std::floor((left - margin) / canvas_tile_px)), i1 = int(std::floor((left + width_px + margin) / canvas_tile_px));
const int j0 = ..., j1 = ...;                                                   // the same for y
for (layer in ascending order)
    for (j = j0..j1) for (i = i0..i1) {
        Tile& tile = tiles[{layer, i, j}];
        if (!tile.valid) build(layer, i, j, tile);                              // tile-local px vertices
        const Rml::Vector2f at{float(std::round(element_x + i * canvas_tile_px - left)),
                               float(std::round(element_y + j * canvas_tile_px - top))};
        scissor(intersect(canvas_clip, {at, canvas_tile_px}));                  // RenderManager::SetScissorRegion
        tile.shapes.Render(at); for (auto& [texture, g] : tile.text) g.Render(at, texture);
    }
restore the canvas clip; drop tiles outside [i0 - 2, i1 + 2] x [j0 - 2, j1 + 2] so memory follows the view.
```

`build()` queries the layer index with the tile's content rectangle grown by the layer's largest fixed extent, and
appends each item that meets it in tile-local pixels `S(p) - tile_origin`, stopping at `canvas_max_mesh_vertices`
(Decision 6).

**Feathering** (Decision 3), in `canvas_mesh.cpp`:

```cpp
// A convex outline in pixels, either winding. Solid core = outline offset inward by 0.5 px; a ring from there to
// 0.5 px outward fades to transparent (premultiplied (0,0,0,0)), covering one pixel of edge.
void add_feathered_fill(Rml::Mesh& mesh, const std::vector<Rml::Vector2f>& outline, Rml::ColourbPremultiplied color);
// Each vertex's offset direction is the normalised sum of its two edge normals scaled by 1 / cos(half angle), clamped
// to 4x, so the band keeps its width at corners.
std::vector<Rml::Vector2f> offset_outline(const std::vector<Rml::Vector2f>& outline, float distance);

// A stroke of width w px along points: per point a miter normal (clamped to 4x). For w >= 1: core at ±(w/2 - 0.5)
// with the full color and fringe at ±(w/2 + 0.5) transparent (three quads per segment). For w < 1: the core collapses
// to the centre line with the color scaled by w (coverage) and the fringe at ±(w/2 + 0.5).
void add_feathered_polyline(Rml::Mesh& mesh, const std::vector<Rml::Vector2f>& points, float width,
        Rml::ColourbPremultiplied color);
// Flattens with n = std::clamp(int(std::ceil(control_polygon_length_px / 6)), 4, 64) segments.
void flatten_bezier(Rml::Vector2f a, Rml::Vector2f b, Rml::Vector2f c, Rml::Vector2f d, std::vector<Rml::Vector2f>& out);
// Snapped: edges rounded to whole pixels, no feather; a stroke of max(1, round(w)) px inside the rectangle.
void add_snapped_rect(Rml::Mesh& mesh, Rml::Rectanglef rect, Rml::ColourbPremultiplied fill);
void add_snapped_rect_stroke(Rml::Mesh& mesh, Rml::Rectanglef rect, float width, Rml::ColourbPremultiplied color);
```

Colors in this task resolve from the element through one helper, `std::optional<Rml::Colourb> resolve_color(
Rml::Element&, std::string_view id)` (`GetProperty("--vscode-" + dashed(id))` then `ParsePropertyDeclaration` into a
`color`); Task 4 adds caching and refresh.

- [ ] **Step 1: Write the failing tests** (rendered at ratio 1 in a 640 x 400 harness, theme Dark2026):
  - `bad_layers_are_refused`: empty ID, duplicate ID across two layers, a Rect with one point, a NaN point and the
    color ID `"no.such.color"` each throw with the messages above and leave the previous layer drawn.
  - `rect_pixels_take_the_theme_color`: a 100 x 40 Rect filled `"charts.blue"` at content (10, 10) with the identity
    view; every pixel inside equals `theme_color("charts.blue")` and the pixels one outside equal the background.
  - `drawing_stays_inside_the_canvas`: the canvas inset to (100, 120)-(400, 320) in a body filled with the editor
    background; layers of Rects, a RoundedRect, a Polyline and a Bezier extending 500 px past every edge; no pixel
    outside the box differs from the body background (finding 6).
  - `items_cross_tile_edges_without_seams`: a translucent (`"charts.green"` with alpha from a customization of 50%)
    RoundedRect spanning the tile boundary at x = 512 px; the column at the boundary equals its neighbours' blend
    (no gap, no double blend), with `view.origin.x` at 0, 0.3 and 0.5.
  - `feathered_edges_have_coverage_levels`: a 30° Polyline of 1.5 dp has at least 8 distinct partial alpha levels
    along a cross-section; a snapped Rect has none.
  - `pan_translates_retained_tiles`: after one frame, `set_view` changing only `origin` gives `stats().tiles_built
    == 0` and `vertices_built == 0`; changing `scale_x` rebuilds exactly `stats().visible_tiles` tiles per layer.
  - `culling_builds_only_visible_items`: a layer of 20,000 Rects in a 200 x 100 grid; `items_built` after the first
    frame is at most the items whose bounds meet the visible area plus the margin, rounded out to tiles (computed in
    the test from the grid), and is equal for a 40,000-item layer with the same density.
  - `dense_tile_stops_at_the_vertex_cap`: 20,000 RoundedRects of radius 12 dp stacked in one tile; `stats().
    vertices_built <= canvas_max_mesh_vertices`, `dropped_items > 0`, exactly one log message containing "Canvas
    tile exceeds the vertex limit", and a second frame logs nothing more. The mesh passes 65,535 vertices
    (finding 8).
- [ ] **Step 2: Run and see it fail.** Build `canvas_test`. Expected: FAIL to compile (`CanvasItem`, `set_layer`
  unknown).
- [ ] **Step 3: Implement** the builders, `LayerIndex`, the tiles and `set_layer` validation as above. `set_selection`
  stores a sorted vector and drops the tiles that contain items whose membership changed (index query of each such
  item's bounds). `stats()` is reset at the start of each `render()`; `draws` counts `Geometry::Render` calls.
- [ ] **Step 4: Verify.** `CANVAS` passes 12 cases; `VERIFY`, `VERIFY_DAWN`.
- [ ] **Step 5: Commit.** `git add core/canvas tests/canvas_test.cpp && git commit -m "canvas: items, layers,
  feathered shapes and retained tiles"`

---

### Task 3: Text: font-engine glyphs, quantized sizes, elision

**Files:**
- Create: `core/canvas/src/canvas_text.hpp`, `core/canvas/src/canvas_text.cpp`
- Modify: `core/canvas/src/canvas_scene.cpp`, `core/canvas/src/canvas.cpp`, `core/canvas/CMakeLists.txt`,
  `tests/canvas_test.cpp`

**Interfaces** (private):

```cpp
inline constexpr int canvas_min_text_px = 6, canvas_max_text_px = 96;
inline constexpr std::size_t canvas_max_text_sizes = 8;

class CanvasText {
    struct Size {
        int px = 0;
        Rml::FontFaceHandle face = 0;
        Rml::FontEffectsHandle effects = 0;
        float ascent = 0, line_height = 0;
        int version = 0;
    };
    std::vector<Size> sizes_;
    std::string family_;   // lowercase
    Rml::String language_;

public:
    // Reads font-family from the element's computed values and lowercases it; clears the sizes when it or the ratio
    // changes.
    void use(Rml::Element& element, float ratio);
    // The kept size for size_dp (Decision 1); counts a fallback when the set is full. Null when the family has no face.
    const Size* size(float size_dp, float ratio, CanvasStats& stats);
    float width(const Size& size, std::string_view text) const;
    // The longest prefix (by UTF-8 code point) that fits with "…", or the whole text when it fits, or empty.
    std::string elide(const Size& size, std::string_view text, float max_width) const;
    // Appends glyph meshes for one line whose baseline starts at origin (tile-local px), merging per texture.
    void generate(Rml::RenderManager& rm, const Size& size, std::string_view text, Rml::Vector2f origin,
            Rml::ColourbPremultiplied color, std::vector<std::pair<Rml::Texture, Rml::Mesh>>& out, CanvasStats& stats);
    // Sizes whose face version changed since `use`; their tiles are dropped.
    std::vector<int> changed_versions();
};
```

**Size quantization** (Decision 1):

```cpp
const Size* CanvasText::size(float size_dp, float ratio, CanvasStats& stats) {
    const int px = std::clamp(int(std::lround(size_dp * ratio)), canvas_min_text_px, canvas_max_text_px);
    for (const auto& s : sizes_) if (s.px == px) return &s;
    if (sizes_.size() == canvas_max_text_sizes) {
        ++stats.text_size_fallbacks;
        return &*std::min_element(sizes_.begin(), sizes_.end(),
            [px](const Size& a, const Size& b) { return std::abs(a.px - px) < std::abs(b.px - px); });
    }
    // GetFontFaceHandle(family_, Normal, Normal, px); PrepareFontEffects(face, {}); metrics; GetVersion(face).
    ...
}
```

A Text item's baseline is `round(rect_top_px + (rect_height_px - line_height) / 2 + ascent)` and its x is
`round(rect_left_px)`, both tile-local, so every glyph starts on a whole pixel.

- [ ] **Step 1: Write the failing tests:**
  - `text_draws_in_the_document_font`: a Text item "Clip 12" at 12 dp in a 120 x 20 dp rectangle; lit pixels appear
    inside the rectangle and none outside; `stats().strings_generated == 1`, `text_sizes == 1`; no log message (the
    lowercase family, finding 4).
  - `text_is_generated_at_its_pixel_size`: the same item at ratio 2 equals, pixel for pixel, a reference drawn
    through `GetFontEngineInterface()->GenerateString` at 24 px into the same position by a test-only element
    (finding 2).
  - `long_text_is_elided`: "A fairly long clip title that will not fit" in a 60 dp rectangle; the rightmost lit
    pixel is left of the rectangle's right edge, and a 4 dp rectangle draws nothing.
  - `text_sizes_stay_bounded`: Text items at 12 distinct `size_dp` values in one layer; `stats().text_sizes == 8` and
    `text_size_fallbacks == 4`; a second frame generates no strings.
  - `fractional_pan_moves_text_by_whole_pixels`: crop 64 x 24 px around a label; pan by 0.3 dp per frame for 10
    frames; each frame's crop equals the first crop shifted by the whole-pixel translation the canvas used (computed
    in the test as in Decision 2), byte for byte.
  - `new_glyphs_refresh_built_tiles`: a tile showing "abc" is built; a second layer adds "éß" in another tile, which
    adds glyphs to the atlas and changes the face's version (if the font engine already holds them, use characters
    of the repository font outside its initial ASCII set); the first tile is rebuilt in that frame (`tiles_built`
    counts it) and its pixels equal a fresh canvas's.
- [ ] **Step 2: Run and see it fail.** Expected: `text_draws_in_the_document_font` fails with no lit pixels (Text
  items draw nothing yet); the others fail likewise.
- [ ] **Step 3: Implement** `CanvasText` and the Text branch of `build()`: elide, generate, merge each texture's mesh
  into the tile's `text` list after the shapes (text draws above the layer's shapes in that tile).
- [ ] **Step 4: Verify.** `CANVAS` passes 18 cases; `VERIFY`, `VERIFY_DAWN`.
- [ ] **Step 5: Commit.** `git add core/canvas tests/canvas_test.cpp && git commit -m "canvas: font-engine text with
  bounded sizes"`

---

### Task 4: Theming: refresh, high contrast, dp ratio, token check

**Files:**
- Create: `core/canvas/src/canvas_theme.hpp`, `core/canvas/src/canvas_theme.cpp`
- Modify: `core/canvas/src/canvas.cpp`, `core/canvas/src/canvas_scene.cpp`, `core/canvas/CMakeLists.txt`,
  `cmake/CheckDesignTokens.cmake`, `tests/canvas_test.cpp`

**Interfaces** (private):

```cpp
class CanvasTheme {
    std::vector<std::string> ids_;                         // every ID in use, plus the two contrast borders
    std::vector<Rml::ColourbPremultiplied> colors_;

public:
    // Called by set_layer with the layer's IDs; throws std::invalid_argument for an ID the registry lacks.
    void use(const std::vector<CanvasItem>& items);
    // Resolves every ID from the element; true when any value differs from the last refresh.
    bool refresh(Rml::Element& element);
    Rml::ColourbPremultiplied color(std::string_view id) const;   // transparent for an empty ID
    std::optional<Rml::ColourbPremultiplied> contrast_border() const, contrast_active_border() const;
};
```

`Impl::render()` begins with `theme.refresh()` and the dp ratio check (Decisions 7 and 8): a changed color drops
every tile of every layer; a changed ratio also clears `CanvasText`. `build()` adds a 1 dp snapped (Rect) or feathered
(other filled shapes) outline in `contrast_border()` around every filled item, and `contrast_active_border()` around
selected items, when the color's alpha is nonzero.

`cmake/CheckDesignTokens.cmake` adds every `core/canvas/src/*.cpp` file by name to `markup_sources`, so a hex color,
`rgb(`, `rgba(`, a `dp` length in a string or a `var(--color-` reference fails the build's token test.

- [ ] **Step 1: Write the failing tests:**
  - `theme_change_reaches_offscreen_tiles`: two Rects 3,000 px apart; draw, pan the second into view and back, switch
    the harness to Light2026 (sheet swap as the studio's `follow_theme`), draw, pan to the second; its pixels equal
    `theme_color("charts.blue")` of the light theme in the first frame that shows it.
  - `high_contrast_outlines_items`: in Dark2026 a filled Rect's border pixels equal its fill; in HighContrastDark they
    equal `theme_color("contrastBorder")`; a selected Rect's equal `theme_color("contrastActiveBorder")`.
  - `selection_uses_selected_colors`: `set_selection({"r"})` turns a Rect styled `selected_fill =
    "list.activeSelectionBackground"` to that color in the next frame and rebuilds only its tile.
  - `dp_change_matches_a_fresh_canvas`: a canvas drawn at ratio 1, then switched to 2, equals a canvas created at
    ratio 2 with the same layers (shapes and text), pixel for pixel.
  - `zooming_creates_no_text_sizes`: 100 frames of `zoom_x_at` by 1.05 over a layer of 500 labelled rounded rects;
    `stats().text_sizes` stays 1 and `text_size_fallbacks` 0 in every frame, and each frame's `items_built` is at
    most twice the visible item count.
  - Token check: copy `#00ff00` into a comment of `canvas_theme.cpp` temporarily; `"$CT" --test-dir build -C Release
    -R design_tokens_literals` fails naming the file; remove it.
- [ ] **Step 2: Run and see it fail.** Expected: `theme_change_reaches_offscreen_tiles` fails (the off-screen tile
  keeps the dark color); `high_contrast_outlines_items` fails (no outline).
- [ ] **Step 3: Implement** `CanvasTheme`, the refresh and invalidation in `render()`, the outlines, and the token
  list.
- [ ] **Step 4: Verify.** `CANVAS` passes 23 cases; `design_tokens_literals` passes; `VERIFY`, `VERIFY_DAWN`.
- [ ] **Step 5: Commit.** `git add core/canvas cmake/CheckDesignTokens.cmake tests/canvas_test.cpp && git commit -m
  "canvas: theme refresh, high contrast and dp ratio"`

---

### Task 5: Hit testing, input events, keyboard focus and item widgets

**Files:**
- Create: `core/canvas/src/canvas_input.cpp`, `core/canvas/src/canvas_widgets.cpp`
- Modify: `core/canvas/include/rmlui_visual/canvas.hpp`, `core/canvas/src/canvas.cpp`,
  `core/canvas/src/canvas_element.cpp`, `core/canvas/src/canvas_scene.cpp`, `core/canvas/CMakeLists.txt`,
  `tests/canvas_test.cpp`

**Interfaces:**

```cpp
inline constexpr float canvas_hit_slop = 3;   // dp, for markers, polylines and curves
inline constexpr float canvas_drag_slop = 3;  // dp

enum class CanvasEventType { Down, Drag, Up, Click, Wheel, Key, Focus, Activate };
enum class CanvasKey { Other, Escape, Delete, Backspace, Enter, Space, Left, Right, Up, Down, Home, End };

struct CanvasEvent {
    CanvasEventType type = CanvasEventType::Down;
    // The pointer; for Key, Focus and Activate the focused item's centre.
    CanvasPoint view, content;
    // Drag, Up and Click: the view point of the Down.
    CanvasPoint start;
    // Down: the topmost item under the pointer; Drag, Up and Click repeat it; Key, Focus, Activate: the focused item.
    std::string item;
    int button = 0;
    double wheel_x = 0, wheel_y = 0;
    CanvasKey key = CanvasKey::Other;
    bool shift = false, ctrl = false, alt = false;
};

class Canvas {
public:
    // The topmost hit-testable item, by layer order then item order: inside a Rect, RoundedRect or Text rectangle,
    // or within canvas_hit_slop of a marker's diamond or a polyline or curve.
    std::optional<std::string> hit(CanvasPoint view) const;
    // Every hit-testable item whose bounds meet the rectangle, in drawing order.
    std::vector<std::string> hit_rect(Rect view) const;
    // The item's bounds in view dp, slop excluded.
    std::optional<Rect> item_bounds(std::string_view id) const;
    std::vector<CanvasEvent> take_events();
    std::string_view focused_item() const;
    // Moves keyboard focus to an item with an accessible name; false for any other ID.
    bool focus_item(std::string_view id);
    // The accessible item next to `from` in a direction (Left, Right, Up, Down, Home, End); nothing at the ends or
    // for another key.
    std::optional<std::string> neighbour(std::string_view from, CanvasKey direction) const;
    // Called when an item whose widget flag is set becomes visible: fill the container, a positioned child of the
    // canvas kept over the item's bounds each frame. The canvas removes the container when the item leaves the
    // visible area unless the container holds focus, and when the item goes.
    void set_widget_builder(std::function<void(const CanvasItem& item, Rml::Element& container)> builder);
};
```

Hit testing queries each layer's `LayerIndex` with the point's content rectangle grown by the slop at the current
scale, then tests shapes exactly (diamond: `|dx| / half_w + |dy| / half_h <= 1` in dp plus slop; polyline and curve:
distance to the flattened segments in dp); cost is O(items in the touched buckets). `neighbour()` orders accessible
items by bounds top then left (content space); Left and Right step through that order, Up and Down pick the nearest
item whose centre is above or below (by vertical then horizontal distance), Home and End take the ends.
Widget containers are `div`s positioned with `left`/`top`/`width`/`height` in px through `place()` from
`core/workbench/src/rml_document.hpp`'s pattern (skip unchanged properties), at the item's rounded pixel bounds,
before `Context::Update` of the frame: the host calls nothing extra, because the canvas positions widgets in its
`OnUpdate`.

- [ ] **Step 1: Write the failing tests** (events injected with `Context::ProcessMouseMove`/`ButtonDown`/`ButtonUp`/
  `MouseWheel`/`KeyDown`, as `GlfwInput` does):
  - `hit_picks_the_topmost_item`: overlapping Rects in two layers return the higher layer's; a diamond 6 dp wide is hit
    2 dp outside its edge and missed 4 dp outside; a 1 dp polyline is hit 2.5 dp away; `hit_rect` over three items
    returns them in drawing order; a non-hit-testable item is never returned.
  - `pointer_events_report_content_points`: a press at view (50, 20), moves of 1 dp then 5 dp, release: `Down` with
    the item, no `Drag` before the slop, one `Drag` after, `Up`, no `Click`; a press and release without movement
    gives `Click`; contents equal `view().to_content(view)` at ratio 1 and 2.
  - `wheel_is_reported_and_stopped`: Ctrl+wheel gives one `Wheel` with `ctrl` and `wheel_y`; the document's scroll
    position does not change; `view()` does not change (the canvas never zooms by itself).
  - `keys_are_reported_and_enter_activates`: three accessible markers a, b, c in a row and one d below b;
    `neighbour(b, Right) == c`, `neighbour(c, Right)` is empty, `neighbour(b, Down) == d`, `neighbour(c, Home) == a`;
    with the canvas focused on b, Right and Space give `Key` events (`CanvasKey::Right`, `CanvasKey::Space`, item b)
    and leave `focused_item()` at b; Enter gives `Activate` on b; Delete gives `Key` with `CanvasKey::Delete`.
  - `widgets_exist_only_for_visible_items`: 200 widget items across a wide layer; the builder ran only for items in
    the visible area plus the margin, and `stats().widgets` equals that count; panning away removes them.
  - `widget_follows_its_item_while_panning`: a widget item whose builder adds an `<input>`; over 20 frames of
    fractional pans (0.3 dp), the container's absolute offset equals the item's rounded pixel bounds in every frame.
  - `focused_widget_survives_culling`: focus the `<input>`, type "ab", pan the item out of view for 10 frames, pan
    back, type "c": the value is "abc", the element is the same object, and the builder ran once; after `Blur()` and
    a pan away the container is removed.
  - `mouse_down_on_a_widget_is_not_a_canvas_press`: a click on the `<input>` focuses it and produces no `Down`.
- [ ] **Step 2: Run and see it fail.** Expected: FAIL to compile (`hit`, `take_events` unknown).
- [ ] **Step 3: Implement** the listener in `CanvasElement` (`mousedown`, `mouseup`, `dragstart`, `drag`, `dragend`,
  `mousescroll`, `keydown`; ignore events whose target is not the canvas element, except `keydown` from a widget,
  which is ignored too), the queue, hit testing, focus order and widgets.
- [ ] **Step 4: Verify.** `CANVAS` passes 31 cases; `VERIFY`, `VERIFY_DAWN`.
- [ ] **Step 5: Commit.** `git add core/canvas tests/canvas_test.cpp && git commit -m "canvas: hit tests, input
  events, keyboard focus and widgets"`

---

### Task 6: Accessibility: items as host controls

**Files:**
- Modify: `core/canvas/include/rmlui_visual/canvas.hpp`, `core/canvas/src/canvas.cpp`, `tests/canvas_test.cpp`

**Interfaces:**

```cpp
class Canvas {
public:
    // Appends "host/canvas/<id>" (AccessibleRole::List, multiple) under parent, and one ListItem per visible item
    // with an accessible name: "host/canvas/<id>/item/<item id>", selected, focusable and invokable, bounds in
    // logical pixels clipped to the canvas. Sets frame.focused to the focused item while the element has focus.
    void describe_accessibility(AccessibilityFrame& frame, std::string_view parent, float framebuffer_scale) const;
    // Focus and Select move keyboard focus (and report Focus); Invoke reports Activate. False for a request that is
    // not one of this canvas's items, or for an item that is gone.
    bool handle_accessibility(const AccessibilityRequest& request);
};
```

The workbench's model has no "move focus to a host control" path other than `AccessibilityFrame::focused`, no
selection request beyond `Select`/`AddSelection`/`RemoveSelection`, and no scroll-into-view; so this task publishes
visible items only, maps `AddSelection` and `RemoveSelection` to `Focus` (the host owns selection and reads the
`Focus` event), and reports nothing else. A focused item that is scrolled out keeps keyboard focus but is not
published until visible; the host reveals it with `item_bounds()` and `CanvasView::pan()` on the `Focus` event.

- [ ] **Step 1: Write the failing tests:**
  - `visible_named_items_are_published`: a layer of 50 items, 20 visible, 15 of those named; the frame gains 16
    controls (the list and 15 items), each item's parent is the list, IDs as above, bounds equal `item_bounds()`
    divided by the framebuffer scale and clipped, `selected` follows `set_selection`.
  - `focus_is_published_while_the_canvas_has_it`: after `focus_item("b")` with the element focused, `frame.focused`
    is b's control ID; after `Blur()` it is empty.
  - `requests_map_to_events`: `Invoke` on b gives `Activate` b; `Focus` on c moves `focused_item()` to c and gives
    `Focus`; a request for `host/other/x`, or for an item removed by `set_layer`, returns false and changes nothing.
- [ ] **Step 2: Run and see it fail.** Expected: FAIL to compile (`describe_accessibility` unknown).
- [ ] **Step 3: Implement** both functions with `AccessibleControl`'s constructor and fields; IDs reuse the
  canvas ID given at construction.
- [ ] **Step 4: Verify.** `CANVAS` passes 34 cases; `VERIFY`, `VERIFY_DAWN`.
- [ ] **Step 5: Commit.** `git add core/canvas tests/canvas_test.cpp && git commit -m "canvas: items as host
  accessibility controls"`

---

### Task 7: Canvas Diagnostics in the example and the studio, backend comparison, scale test, docs

**Files:**
- Create: `core/canvas/include/rmlui_visual/canvas_diagnostics.hpp`, `core/canvas/src/canvas_diagnostics.cpp`,
  `apps/studio/src/canvas_diagnostics_view.hpp`, `apps/studio/src/canvas_diagnostics_view.cpp`,
  `tests/canvas_backends_test.cpp`
- Modify: `core/canvas/CMakeLists.txt`, `examples/workbench.cpp`, `CMakeLists.txt` (link the example),
  `apps/studio/CMakeLists.txt`, `apps/studio/src/studio.hpp`, `apps/studio/src/studio.cpp`,
  `apps/studio/src/studio_check.cpp`, `tests/canvas_harness.hpp` (Dawn mode), `tests/canvas_test.cpp`,
  `tests/CMakeLists.txt`, `cmake/CheckDesignTokens.cmake` (the new source), `README.md`, `CLAUDE.md`,
  `docs/feature-coverage.md`

**Interfaces:**

```cpp
// canvas_diagnostics.hpp. Interim: the timeline plan deletes this header with its consumers.
struct CanvasDiagnostics {
    std::size_t clips = 1000;      // rounded rectangles in rows of 40, each labelled "Clip <n>"
    double frames_per_clip = 24;   // content x units per clip slot
};
// Sets the layers "ruler" (0), "clips" (1), "keys" (2), "links" (3) and "playhead" (4) on the canvas: a ruler with
// major and minor ticks and frame labels, the clips with names, two key diamonds per clip, a bezier link between the
// first two clips, a playhead line, and a widget item on clip 0. Colors: editorRuler.foreground,
// charts.blue/green/purple, list.activeSelectionBackground, focusBorder, editor.foreground.
void show_canvas_diagnostics(Canvas& canvas, const CanvasDiagnostics& diagnostics = {});
// The playhead layer alone, so a check can move it without rebuilding the clips.
void set_diagnostic_playhead(Canvas& canvas, double frame);
```

```cpp
// apps/studio/src/canvas_diagnostics_view.hpp
// An editor-area view ("canvas_diagnostics") holding a Canvas in an RmlPanes pane of the content document, placed by
// on_layout like ViewportView. Ctrl+wheel zooms x at the pointer; a drag on empty space pans; a click selects; the
// arrows move item focus through Canvas::neighbour() and Enter's Activate selects the focused item.
class CanvasDiagnosticsView {
public:
    CanvasDiagnosticsView(Rml::Element& panes_parent, WorkbenchController& controller);
    ~CanvasDiagnosticsView();
    // Applies the frame's events; true when it changed the view or the selection (the studio draws again).
    bool tick();
    void describe_accessibility(AccessibilityFrame& frame, float framebuffer_scale) const;
    bool handle_accessibility(const AccessibilityRequest& request);
    Canvas* canvas();     // null while the tab is closed
};
```

The studio registers the action `studio.canvasDiagnostics` ("Canvas Diagnostics", View menu `{"menubar.view", 2, 1}`
and palette `{"palette", 2, 1}`) that opens the view with `controller.open_editor`, passes an `AccessibilityFrame` with
the view's controls to `publish_accessibility()`, and routes `take_accessibility_requests()` results with the
`host/canvas/` prefix to the view. `canvas_backends_test.cpp` renders the same diagnostic scene with the harness on GL
(hidden window) and on Dawn (`GpuDevice` offscreen, hidden `GLFW_NO_API` window), one `Workbench` at a time, at ratio 1
and 2; it exits 77 when `GpuDevice` throws `GpuUnavailable`.

- [ ] **Step 1: Write the failing tests and check steps:**
  - `tests/canvas_test.cpp` `scale_10000_items`: diagnostics with 10,000 clips at a view showing about 500. Steps:
    first frame `items_built` at most 2x the visible clips' items; "pan inside built tiles" (origin moves 40 dp) →
    `tiles_built == 0`, `strings_generated == 0`; "pan into new tiles" → `items_built` at most the new tiles'
    items; "20,000 clips" → the same view's `items_built` and `vertices_built` equal the 10,000-clip run's;
    "continuous zoom" → 60 frames of `zoom_x_at(…, 1.03)` keep `text_sizes == 1` and `items_built` at most 2x the
    visible items per frame; `draws` at most `layers x visible_tiles x (1 + text_sizes)`.
  - `tests/canvas_backends_test.cpp` `same_picture_on_both_renderers`: at ratio 1 and 2, every Text item's rectangle
    is byte-identical between GL and Dawn; over the canvas the mean absolute channel difference is at most 0.5 and
    at most 1% of pixels differ by more than 8; Dawn's `take_errors()` is empty and both log collectors are empty.
    Step "dense layer on Dawn": the Task 2 dense layer on Dawn reports `dropped_items > 0`, its one warning, and no
    device error.
  - Example check `verify_canvas()` in `examples/workbench.cpp`, called from `main` after `verify_editor_views`:
    1,000 clips in a content context on GL; `hit()` at a clip's centre, a key diamond and empty space; `hit_rect`
    over a row; culling (`items_built` less than the layer's items); a label's pixels inside its clip and none past
    its right edge; clip and ruler pixels equal `theme_color()` in Dark2026 and Light2026; `check_no_messages()`.
  - Studio check steps (Dawn): "Canvas Diagnostics" opens from the palette; the clip and playhead pixels equal
    `theme_color()`; a click on a clip selects it (pixel turns `list.activeSelectionBackground`); Ctrl+wheel at a
    point keeps the clip under it within 1 px; the published frame contains the list and the visible clips;
    keyboard Right moves focus and Enter activates; the light theme switch recolors the clips in the same frame;
    `studio.gpu.take_errors()` is empty after each step; idle frames stay pixel-stable.
- [ ] **Step 2: Run and see it fail.** Build `build-dawn`. Expected: FAIL to compile (`show_canvas_diagnostics`,
  `CanvasDiagnosticsView` unknown).
- [ ] **Step 3: Implement** the diagnostics scene, the example check, the studio view, action and accessibility
  routing, the Dawn harness mode and `canvas_backends` (registered under `RMLUI_VISUAL_BUILD_DAWN`, linking
  `rmlui_visual::gpu_dawn`). Record the measured mean and differing-pixel share in the commit message; the
  thresholds may tighten after the run, never loosen.
- [ ] **Step 4: Document.** README gains a "Canvas" section (the target, `CanvasView`, layers and IDs, colors as
  color IDs, events, widgets, accessibility through the host frame, the limits of Decisions 1 and 6, and that the
  target is not installed); `CLAUDE.md` adds `core/canvas` to the targets list and the architecture, the `canvas`
  and `canvas_backends` tests and the boundary entry; `docs/feature-coverage.md` lists the canvas and its tests.
- [ ] **Step 5: Verify.** `VERIFY`, `VERIFY_DAWN` (this lane adds `canvas` to both trees and `canvas_backends` to
  `build-dawn`), and the studio check five times.
- [ ] **Step 6: Commit.** `git add core/canvas apps/studio examples/workbench.cpp CMakeLists.txt tests
  cmake/CheckDesignTokens.cmake README.md CLAUDE.md docs/feature-coverage.md && git commit -m "canvas: diagnostics
  view, backend comparison and scale test"`

## Disagreements with the design

The design's canvas section stands except where the measurements contradict it. The design text should be amended.

1. **"OpenGL and Dawn draw the same and log nothing"** cannot hold for plain meshes: RmlUi's GL3 renderer uses 2x MSAA
   and Dawn none (finding 1). The plan states a tolerance (Global Constraints) and feathers every non-axis-aligned
   edge (Decision 3).
2. **"Text runs clipped to a rectangle"** becomes elided to the rectangle's width (Decision 10); a clip per run would
   cost a draw per run.
3. **"The wheel (Ctrl zooms x at the pointer)" beside "never acts on them"** is read as: the canvas reports the wheel
   and the host zooms with `CanvasView::zoom_x_at()` (Decision 9).
4. **"Arrow keys move between them and Enter activates"** collides with section 7, which binds Left, Right, Up,
   Down, Home, End and Space to transport while the timeline has focus. The canvas reports every key and offers
   `neighbour()` and `focus_item()`; the timeline plan must pick the item-navigation keys (for example Tab and
   Shift+Tab, or Alt with the arrows) and state them in the design (Decision 9).
5. **"Items with an accessible name are published as host controls"** needs the host to pass a frame; the studio
   passes none today and drops host requests (Decision 11, Task 7).
6. **Item widgets** come from the roadmap ("interactive widgets are ordinary RmlUi elements, created only for visible
   items") and are absent from the F1 section; the timeline does not need them, so the diagnostics widget is their
   only F1 consumer (Task 5, Decision 12). Dropping them would leave Review Focus 5 untested until F2.
7. **"The token check covers the sources"** guards little: the canvas holds no RCSS. The real guard is that colors are
   registry IDs refused at `set_layer` (Decision 7); the token check still scans the sources (Task 4).
8. **An element's own drawing is unclipped** by its `overflow` (finding 6) — not in the design; the canvas clips itself.
9. **Lane E's five tasks** become seven: accessibility and the diagnostics consumer are tasks of their own.

## Self-review

**Requirement coverage:**

| Requirement (F1 design §8 and roadmap) | Task |
|---|---|
| Content in doubles; independent x and y scale and offset; `to_view`/`to_content` | 1 |
| Items with stable IDs, layers and roles; rects, rounded rects, polylines with dp width, dp-sized markers, text runs in a rectangle | 2, 3 |
| A host replaces a layer; only visible items plus a margin produce geometry | 2 (Decisions 2, 4), 7 scale test |
| `hit` topmost with dp slop; `hit_rect`; O(visible) or less | 5 |
| Colors from `--vscode-*`; selection colors; playhead `focusBorder`; `contrastBorder` outlines under high contrast | 2, 4, 7 (diagnostic layers) |
| Lengths follow the dp ratio | 1, 4 |
| No layers, filters, shadows, gradients; same on both renderers; logs nothing | Global Constraints, 7 `canvas_backends` |
| Token check covers the sources | 4 |
| Pointer down, drag after 3 dp, up, click, wheel, keys, in content coordinates with modifiers; never acts | 5 |
| Accessible items as host controls (role, name, selected); arrows move, Enter activates | 5 (`neighbour`, `Activate`), 6, 7 (the view maps the arrows; see Disagreement 4) |
| Interactive widgets as RmlUi elements for visible items only (roadmap) | 5 |
| Shapes are meshes; curves (roadmap) | 2 |
| Non-installed `core/canvas` with the workbench; boundary entry | 1 |
| Example draws 1,000 items: hit tests, culling, text pixels, both themes | 7 |
| Interim consumer, replaced when the timeline arrives | 7 (Decision 12) |

**Names:** `Canvas`, `CanvasView`, `CanvasPoint`, `CanvasItem`, `CanvasStyle`, `CanvasShape`, `CanvasLayer`,
`CanvasEvent`, `CanvasEventType`, `CanvasKey`, `CanvasStats`, `CanvasDiagnostics`, `show_canvas_diagnostics`,
`set_diagnostic_playhead`, `CanvasDiagnosticsView`; constants `canvas_min_scale`, `canvas_max_scale`,
`canvas_max_mesh_vertices`, `canvas_cull_margin`, `canvas_tile_px`, `canvas_min_text_px`, `canvas_max_text_px`,
`canvas_max_text_sizes`, `canvas_hit_slop`, `canvas_drag_slop`. `CanvasStats` fields are declared once in Task 1 and
used by name in Tasks 2–7 (`text_size_fallbacks` included). The tests named in Review Focus appear in their tasks'
Step 1: Task 2 `dense_tile_stops_at_the_vertex_cap` and `items_cross_tile_edges_without_seams`; Task 3
`text_sizes_stay_bounded`, `fractional_pan_moves_text_by_whole_pixels` and `new_glyphs_refresh_built_tiles`; Task 4
`theme_change_reaches_offscreen_tiles`, `dp_change_matches_a_fresh_canvas`, `high_contrast_outlines_items` and
`zooming_creates_no_text_sizes`; Task 5 `widget_follows_its_item_while_panning` and
`focused_widget_survives_culling`; Task 7 `scale_10000_items` and `canvas_backends`.

**Review Focus coverage:** item 1 → Tasks 3, 4, 7; item 2 → Tasks 2, 7; item 3 → Tasks 3, 4; item 4 → Tasks 2, 3;
item 5 → Task 5.

**Case counts:** `canvas` grows 4 → 12 → 18 → 23 → 31 → 34 → 35 (Task 7 adds `scale_10000_items`).
