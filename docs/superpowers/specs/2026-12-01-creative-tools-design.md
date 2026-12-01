# Creative tools: node graph, timeline, animation, video, assistant, real 3D

Status: approved for now by the project owner, then revised after a consistency review
against the code. Where the F0 plan's "Disagreements with the design" section differs, the plan is right.
Every decision marked **Call** was made by the author and can be
overturned.

## Intent

The workbench looks and behaves like VS Code. The product goal is that base plus the depth of
a creative tool: a node graph, animation, video editing, a 3D viewport with a real renderer,
and an assistant that can operate the application. This document designs all five as one
system, because they share most of their machinery, and fixes the order they are built in.

It is an architecture design. It does not replace a design pass for each phase. Only the
first phase gets an implementation plan now.

## First principles

1. **One source of truth.** Everything a user edits and undoes lives in the `Document`:
   nodes, links, tracks, clips, keys and media references. Undo, save, the assistant and
   scripting then work for every feature without feature-specific code.
2. **One way to change it.** Every change is an operator. Panels, shortcuts, menus and the
   assistant call the same operators. The single exception is replacing the whole document
   on New and Open.
3. **View state stays out.** Selection, the playhead, pan and zoom, playback state, cameras,
   workspace pages and the chat transcript are not document data and are never undoable.
   Caches are derived files beside the project.
4. **Derived state is computed, not stored.** An animated or graph-driven value is a function
   of the document and a time. Playing a timeline does not write to the document.
5. **Slow work is off the UI thread and cancellable.** Evaluation, decoding, export and model
   requests run on `jobs`. A job receives an immutable snapshot of the values it reads,
   taken on the UI thread. No job holds a `Document`, RmlUi or the GPU.
6. **One GPU device, no readback on the display path.**
7. **Nothing ships before its first consumer.** Each addition lands in the phase that first
   uses it, with a feature a user can try in the studio and a step in
   `rmlui_visual_studio --check`. This follows the platform spec's rule against placeholder
   interfaces.
8. **Optional weight stays optional.** The decoder, the network client and the 3D renderer
   are opt-in build options. `model`, `extensions` and `workbench` gain no dependency, and
   the headless build still fetches nothing.

## What exists and what is missing

| Gap | Today | First needed by |
|---|---|---|
| Document structure | Flat objects; six value types; no references or hierarchy | F0 |
| Document cost | Each `apply` copies the whole order list | F0 |
| Persistence | No save or load | F0 |
| Selection | One object ID | F0 |
| Operator description | No parameter schema, no listing, `run` returns `bool` | F0 |
| Module services | No jobs, actions, context keys, settings or per-frame tick | F0 |
| Editor area | Tab model only; the controller presents three regions | F0 |
| Viewport input | No pointer events; renders on every placement | F0 |
| Derived values | Renderers and panes read the document directly | F1 |
| 2D drawing | No canvas; only hand-built meshes | F1 |
| Job results | One result at the end; FIFO only | F4, F5 |
| Viewport camera | Orbit camera only | F4 |
| Text | No multi-line input, no markdown view | F5 |

## Approaches considered

**A. Feature by feature, each with its own model.** Fastest to a first demo. Rejected: undo,
save and the assistant would need an adapter per feature, and animation and video would grow
two timelines.

**B. Adopt existing engines**, such as OpenTimelineIO and an immediate mode node editor.
Rejected as the core: each brings its own data model and undo, and an immediate mode widget
needs a second UI toolkit beside RmlUi. OpenTimelineIO stays a candidate for import and
export.

**C. One document, shared foundation, features as modules.** Chosen. It costs a foundation
phase. In return each feature is mostly schema, operators and a view.

## Phases

```
F0 foundation ─┬─► F1 timeline and animation ─┬─► F4 video editing
               │        └─ shared base ───────┼─► F2 node graph
               ├─► F5 assistant
               └─► F3 real 3D renderer (also needs changes in the renderer repository)
```

- F1's first tasks are a **shared base**: the `Ref` and `Time` values, the evaluated view and
  the canvas. F2 starts when that base has merged. F2's headless evaluator can start earlier.
- F3 and F5 need only F0. F4 needs F1.
- **Call:** video does not wait for the 3D renderer. A viewer needs a texture pane and a
  decoder, not a scene renderer.

## Where things live

Each new target gets an entry in `cmake/CheckBoundaries.cmake`. No feature module depends on
another feature module, except `video` on `timeline`.

| Target | Kind | Depends on | Phase |
|---|---|---|---|
| `core/operators` (extended) | headless | model | F0, F1 |
| `core/project` | headless sources, JSON private | operators | F0 |
| canvas, in `core/workbench` | RmlUi element behind a plain header | — | F1 |
| `core/animation` | headless | operators | F1 |
| `modules/timeline` | module | module, animation | F1 |
| `core/dataflow` | headless | operators, jobs | F2 |
| `modules/graph` | module | module, dataflow | F2 |
| `modules/viewport_vispy` | GPU module | module, scene, gpu_dawn, viewport | F3 |
| `core/media` | headless decoder interface | jobs | F4 |
| `modules/video` | GPU module | module, timeline, media, gpu_dawn, viewport | F4 |
| `core/agent` | headless, JSON private | operators, jobs | F5 |
| `modules/assistant` | module | module, agent | F5 |

- `project` and `agent` use the JSON library privately, as `extensions` does. They build only
  with `RMLUI_VISUAL_BUILD_MODULES`, so the headless build's fetch promise holds.
- `video` and `viewport_vispy` join the script's list of targets that may include Dawn. A GPU
  module contributes nothing when the context has no device.
- `operators` and the modules are not installed components. Changes to them affect in-tree
  code only: `scene`, `inspector`, `viewport`, the studio and their tests.
- New dependencies add their notices to `cmake/InstallNotices.cmake`.

### F0. Foundation

Every lane ends in something the studio does.

**Document** (`operators`).

- Objects gain an optional parent and ordered children. Removing an object removes its
  children in the same change, so one undo restores them. First consumer: parenting in
  `scene`, shown as a tree in the Outliner.
- `apply` costs time in proportion to what it touches. `DocumentChange` gains the list of
  touched objects, each with its changed properties. The `subscribe` signature is unchanged.
  The document has a revision number, and the undo stack a saved marker.
- `Color` joins `DocumentValue`. First consumer: an object color in `scene`.
- `Document::replace(Document&&)` is the one non-operator mutation. It clears undo, bumps
  the revision and notifies observers.

**Project files** (`project`). Saves and loads a document as versioned JSON, refuses a newer
version and migrates older ones. The studio gains New, Open, Save and Save As, and shows
unsaved changes in the title bar.

**Selection.** `Selection` becomes a set of IDs with one primary. The Outliner selects
several rows, the Properties pane edits them together, and the viewport tints them.

**Operators.**

- An operator declares its parameters: name, type, required or not, default and a
  one-sentence description, plus a description of itself. The registry lists its operators.
- `run` returns an `OperatorResult` that converts to `bool`, like `PropertyValidation`. It
  carries the refusal reason and the IDs created. It catches nothing.
- The palette prompts for missing string, number, choice and color parameters. An operator
  that needs any other missing parameter stays disabled with its reason, as today. The
  schema lives in `operators` and the prompting in `module`, because `workbench` may not see
  operator types.

**Module services.** `ModuleContext` gains trailing pointers: `JobSystem* jobs`,
`ActionRegistry* actions`, `ContextKeyService* keys`, `Settings* settings` and
`const Translate* translate`. `Module` gains a non-pure `tick()` called once per frame.
`JobSystem` calls a host wake callback when a completion is ready, and the studio stops
redrawing when nothing asks for a frame. First consumer: the save and load jobs.

**Editor area.** The controller presents a view whose `default_area` is `ViewArea::Editor`
in editor groups, built on `EditorGroups`, with its body placed through `on_layout` like a
side bar view. First consumer: the studio's viewport becomes an editor tab and can be split.

**Viewport input.** `ViewportView` reports click, move and hover, and renders only when its
inputs changed. First consumer: click and box selection in the test renderer's scene.

**Fields.** The property panel gains vector and color fields. They carry workbench-neutral
values, as `PropertyValue` does.

**Done when:** the studio parents and colors objects, multi-selects by click and edits
several at once, prompts for a parameter from the palette, saves and reopens a scene with
its hierarchy, shows the viewport as a splittable editor tab, and idles without redrawing.

**As built.** F0 is done. It differs from the text above in these points, and the README
describes what was built:

- The document color type is `DocumentColor`, because the workbench already exports a
  `Color`. Project files store a color as four exact doubles, so it reads back unchanged.
- `Document::apply` refuses a hierarchy deeper than `document_max_depth` (256), so every
  document can be saved. `Document` has a move constructor and no assignment, which keeps
  `replace()` the one way to swap an observed document's content.
- `UndoStack` clears itself on a replace by observing the document, which does not know its
  stack.
- The migration rule exists with an empty table, because version 1 has no older version.
- `Selection` is an ordered list of unique IDs with a primary, the last one chosen. The
  scene's operators act on the selection when no "object" parameter is given, because the
  document has no list value.
- `module` is a static library, because the parameter prompt needs sources. `module.hpp`
  declares the namespace-level `Translate`. `ModuleContext` gained `actions`, `keys` and
  `translate`. `jobs` and `settings` wait for F1, because the save and load jobs belong to
  the studio, not to a module.
- `ParameterPrompt::ask()` asks the host's own questions without an operator. The file
  commands and their questions are plain actions, so nothing that is not an undoable
  document change appears in `OperatorRegistry::list()`. `run_guarded()` turns an
  exception into a refusal at the host's boundary, while `run()` still catches nothing.
- Editor-area views split through a `duplicate` callback, because one view ID holds one tab
  and a lone tab cannot split. `on_close` lets a copy unregister itself. The controller
  takes editor tab gestures only from hosts that call `place_editors()`. Editor-area tabs
  are not persisted.
- The studio shows unsaved changes as "● " before the document name in the command center
  and the window title, because the title bar has no title text. Open and Save As ask for
  a path in the Quick Pick, because the library has no file dialog. Exit and closing the
  window ask about unsaved changes, as New and Open do.
- Idling waits on RmlUi's next update delay, so a caret still blinks and transitions
  finish.
- `ViewportView` reports clicks, with a 3 dp slop before a drag engages, and box
  selections. Move and hover wait for F3, their first consumer.

### F1. Timeline and animation

**Shared base, first.**

- `Ref` and `Time` join `DocumentValue` as distinct types: `struct Ref { std::string id; }`
  and `struct Time { std::int64_t flicks; }`. `apply` rejects a change that leaves a `Ref`
  to a missing object, and a `Change` helper removes an object with the objects that exist
  only to refer to it. A reverse index finds referrers without a scan.
- **Call:** time is a 64-bit count of flicks, 1/705 600 000 of a second. Every common frame
  rate and audio rate divides it exactly, so frame arithmetic never drifts.
- **Call:** no list or nested-map value. A structured part is a child object, so it has an
  ID and can be selected, referenced and undone alone. A key is a child of its channel.
- `EvaluatedView` in `operators`: a document, a time and ordered override providers that
  modules register through the context. Renderers and the Properties pane read values only
  through it. Later providers win on the same property, so graph outputs apply after
  animation.
- The **canvas**, a workbench element for zoomable 2D content: rectangles, rounded
  rectangles, polylines, curves and text in content coordinates, with pan, zoom and culling.
  Shapes are meshes. Interactive widgets are ordinary RmlUi elements, created only for
  visible items.
  - Colors come from `--vscode-*` properties on the element and follow the high-contrast
    palette. Lengths scale with the dp ratio. The `design_tokens_literals` check extends to
    canvas sources.
  - Items are published as host accessibility controls and are keyboard operable.
  - It uses no layers, filters, shadows or gradients, so it draws the same on Dawn and logs
    nothing.
  - Drawing many text runs in one element is the main technical risk. A spike comes before
    the plan. The fallback is pooled RmlUi text elements over a mesh background.

**Timeline.**

- **Schema.** Object types are lowercase, as in `scene`. A `sequence` has a frame rate and a
  duration and owns `track` children. A track owns `clip` children with a start, a duration
  and a source offset. An animation clip owns `channel` children. A channel has a `Ref` to
  its target and a property name, and owns `key` children. A key has a time, a value and an
  interpolation: step, linear or bezier with two handles.
- **Evaluation** (`animation`). A pure function from a document, a sequence and a time to
  property overrides, registered as an `EvaluatedView` provider. Playing commits nothing.
- **Operators.** Insert, move, delete and retime keys; set interpolation; add and remove
  tracks, clips and channels; move, trim and split clips. A drag is one undo step.
- **Transport.** Play, pause, stop, loop, step and seek are actions with `when` clauses on
  context keys, not operators. The playhead is view state.
- **Views.** A timeline view on the canvas: ruler, tracks, clips, key markers, snapping and
  the scrubber. `TimelineAxis` gains fractional time, zoom, scroll and ticks. The scrubber
  reads theme colors and gets tests. A curve editor follows as the second view. **Call:**
  keys on the timeline first, curves second.
- **Workspace pages.** A page is a `ViewLayout` snapshot plus a shortcut `Settings` layer,
  switched from the title bar. The layout format becomes version 5 and still loads versions
  1 to 4. Module sets per page are out of scope. First consumer: Layout and Animation pages.
- A property field shows a key button and its animated state.

**Done when:** a cube's position is keyed at two times, plays, scrubs, loops, saves and
reopens, and every edit undoes. The check reads pixels at three times. The canvas draws the
timeline in the studio on Dawn and in the OpenGL example, and draws only visible items.

### F2. Node graph

- **Schema.** A `graph` owns `node` children. A node has a type name, a `Vec2` position,
  added here, and its parameters as properties. A `link` is a child of the graph with two
  `Ref`s and two port names. Removing a node removes its links in the same change.
- **Node types** (`dataflow`). A registry. A type declares typed ports, its parameters in
  the operator schema, and a pure function from inputs to outputs. A link connects only
  compatible types. A link that would close a cycle is refused.
- **Evaluation.** Topological order; only nodes downstream of a change recompute; results
  are cached by a hash of inputs and parameters. Work receives snapshots. A chain of cheap
  nodes runs inside one job, so a deep graph does not take a frame per level. A slow node is
  its own job with progress and cancellation. An edit cancels what it invalidates.
- **Editor** (`graph`). A canvas view in the editor area: pan and zoom, add from a
  searchable menu, drag nodes and links, box select, delete, duplicate and frame all.
- **Scope. Call:** a general typed dataflow core with a small first set: constants, math,
  vector, mix, time and "set property". A graph drives object properties through an
  `EvaluatedView` provider. GPU image nodes come with video effects.
- **Not in scope:** node types from extension packages, and subgraphs.

**Done when:** a graph drives a cube's scale from time through a math node; a slow test
node shows progress and cancels on an edit; the graph saves, reopens and undoes.

### F3. Real 3D renderer

The renderer project is a Python scene layer over a native interpreter. The interpreter is
free of Python, but it creates and owns its device, has no public header and is not shipped
as a library.

**In the renderer repository:**

1. Accept an external instance and device, and report device loss instead of recreating it.
2. Render a canvas into a caller's texture.
3. Build the runtime as a static library with a trimmed public header, and ship it in the
   native SDK with its license files.
4. A small C++ scene layer that draws a lit mesh and a ray-cast volume. **Call:** it lives
   there, because it ports that project's shaders and must track its runtime.
5. A native test that renders both into an external texture.

**Here:** `GpuDevice` requests the features that runtime needs. `viewport_vispy` implements
`ViewportRenderer`, maps scene objects to the scene layer and reads `EvaluatedView` when F1
has landed, or the document before that.

**Blockers.** This design may not change the renderer repository, and another session was
editing it during the survey. F3 starts when its owner agrees to changes 1 to 5.

**Done when:** the studio shows a mesh and a volume from C++ alone on one device, selects
them by click, and a transform changed by an operator moves the mesh.

### F4. Video editing

- **Assets.** A `media_asset` object holds a path and probed facts. A video or audio clip
  has a `Ref` to one.
- **Decoder** (`media`). An interface with open, seek, read video frame and read audio
  block. **Call:** FFmpeg first, as shared libraries, behind an opt-in build option. It
  reads and writes the formats users have, and covers export. A Media Foundation decoder is
  the alternative if no bundled dependency is acceptable. Binary supply is settled in F4's
  design.
- **Jobs.** A job may deliver chunks before its result, in order, in `drain()`. Jobs take
  one of two priorities, so playback decoding runs ahead of thumbnails.
- **Viewer** (`video`). The viewport seam takes a renderer-specific camera, so a flat viewer
  with pan and zoom sits beside the orbit one. Frames upload to a texture on the shared
  device, and a shader converts YUV to RGB. Tracks composite with a fixed alpha-over pass.
- **Playback.** A decode job streams frames into a bounded queue. Audio plays through a
  small audio output library. The audio clock drives the playhead, and video frames are
  dropped to keep sync.
- **Cache.** Frames near the playhead, thumbnails and audio peaks, stored beside the project.
- **Editing.** The F1 clip operators, plus ripple, slip, slide and linking audio to video.
- **Export.** A cancellable job with progress.
- **Later:** transitions, and effects as F2 image nodes on a clip.

**Done when:** a clip imports, trims, splits, plays in sync with audio and exports; a second
track composites over the first; and every edit undoes.

### F5. Assistant

- **Tools are operators** (`agent`). The tool list is generated from operator schemas, so an
  operator added by any module is available with no assistant code. Actions that are not
  operators, such as transport and extension commands, are out of the assistant's reach.
  **Call:** intended. Only undoable changes are delegated.
- **Safety.** Operators gain a `destructive` flag, added here. The user picks a mode: ask
  for every action, ask for destructive ones, or never.
  - Only the assistant's operator calls form a turn's undo group. The group opens for a
    batch of calls and closes before any wait for the model or the user, so Undo stays
    available and the user's own edits never join it. Undoing a turn undoes its batches.
  - The caller turns an operator's exception into a refused result for the model.
  - Text from documents and media is data, never instructions.
- **Context.** Providers describe the selection, the document in outline, visible views and
  recent results. The model can ask for an object's properties.
- **Providers. Call:** an interface with two implementations: the Claude API, and any
  endpoint that speaks the OpenAI chat format, which covers local models. Keys live in the
  operating system's credential store. The network client is a small interface on the
  platform's own HTTP stack.
- **Panel** (`assistant`). A streaming transcript with a markdown subset, action cards with
  each call, its result and an undo button, a multi-line input, stop and retry. Built-in
  labels go through `Translate`. The transcript is saved beside the project.
- Requests are stream jobs. If F5 lands before F4, the job chunk delivery lands here.

**Done when:** against a recorded provider, the check asks for three cubes, sees three
operator calls and the objects, undoes the turn, and confirms that a delete waits for
approval.

## Cross-cutting rules

- Evaluation, the project format, the decoder interface and tool generation are headless
  and have unit tests in `tests/`.
- Every embedded sheet reads theme variables and metric tokens only, and module sheets use
  no shadows or gradients.
- Names follow the existing patterns: `place_*`, `take_*`, `set_*`, `register_*`,
  snake_case, structs for data, lowercase object type strings.
- Every command is reachable from the palette. A disabled command says why.
- Each phase adds steps to the studio check and keeps every existing check passing.
- Installed components (`model`, `jobs`, `extensions`, `workbench`) change by addition only.

## Not goals

- Collaborative editing, cloud storage or accounts.
- Python scripting. It stays the separate optional phase, and binds F0's operator schemas.
- Color grading, audio mixing beyond clip gain, and motion tracking.
- A marketplace for node types or assistant tools.
- Platforms beyond Windows for the Dawn path in these phases.

## Risks

| Risk | Response |
|---|---|
| Canvas text is slow or blurry at zoom | Spike before the F1 plan; fallback to pooled text elements |
| The shared base delays F2 | F2's headless evaluator starts in parallel; only its editor waits |
| The renderer repository's owner declines the changes | F3 waits; no other phase depends on it |
| A decoder dependency is unwelcome | The interface allows Media Foundation instead |
| The assistant damages work | Operators only, undo per turn, confirmation, mode switch |
| F0 grows without showing anything | Every lane ends in a studio feature and ships separately |

## Left to each phase's design

- F0: the JSON layout and migration rules, and multi-object editing in the Properties pane.
- F1: the canvas API, snapping, the curve editor, and the page switcher.
- F2: the port type system, the cache key and eviction, and the node menu.
- F3: the device feature list and the scene layer's API.
- F4: decoder supply, the first codecs and containers, and the cache format.
- F5: the context budget, the markdown subset, and the confirmation UI.

## Next step

F0 is complete (see its plan). The canvas text spike runs next, then the F1 plan.
