# Creative tools: node graph, timeline, animation, video, chat agent, real 3D

Status: draft for review. Every decision marked **Call** was made by the author without the
project owner, who asked for best practice and first principles. Each one can be overturned.

## Intent

The workbench looks and behaves like VS Code. The product goal is that base plus the depth of
a creative tool: a node graph, animation, video editing, a 3D viewport with a real renderer,
and an assistant that can operate the application. This document designs all five as one
system, because they share most of their machinery, and fixes the order they are built in.

It is an architecture design. It does not replace a design pass for each phase. Only the
first phase gets an implementation plan now. A detailed plan for work two phases away is
out of date before anyone runs it.

## First principles

1. **One source of truth.** Everything a user can save lives in the `Document`. Nodes, links,
   tracks, clips, keyframes and media references are document objects. Undo, save, the
   assistant and scripting then work for every feature without feature-specific code.
2. **One way to change it.** Every change is an operator. Panels, shortcuts, menus, the
   assistant and later scripts all call the same operators. Nothing mutates the document
   directly.
3. **View state stays out.** Selection, the playhead, pan and zoom, playback state, cameras and
   the chat transcript are not document data and are never undoable.
4. **Derived state is computed, not stored.** An animated or graph-driven value is a function
   of the document and a time. Playing a timeline does not write to the document.
5. **Slow work is off the UI thread and cancellable.** Evaluation, decoding, export and model
   requests run on `jobs`. Workers never touch the document, RmlUi or the GPU.
6. **One GPU device, no readback on the display path.** A renderer or a video frame reaches
   the screen as a texture on the workbench's device.
7. **No interface without a working consumer.** Each phase ships a feature a user can try in
   the studio, checked by `rmlui_visual_studio --check`.
8. **Optional weight stays optional.** A decoder, a network client and the 3D renderer are
   opt-in build options. `model`, `extensions` and `workbench` gain no new dependency.

## What exists and what is missing

The GPU slice and the parity work left a document with undoable operators, a job pool, the
module contract, a texture-backed viewport and a studio app. A survey of that code found the
gaps below. Every feature in this document hits at least three of them, which is why a
foundation phase comes first.

| Gap | Today | Hits |
|---|---|---|
| Document structure | Flat objects; six value types; no lists, references or hierarchy | all |
| Document cost | Each `apply` copies the whole order list; observers get no per-object detail | graph, timeline |
| Persistence | No save or load | all |
| Selection | One object ID | graph, timeline |
| Operator description | No parameter schema, no listing, `run` returns `bool` | assistant, scripting |
| Job results | One result at the end; no stream; FIFO only | video, assistant, graph |
| Module services | No jobs, actions, settings or per-frame tick | all |
| 2D drawing | No canvas; only hand-built meshes | graph, timeline |
| Editor area | Tab model only; the host draws tab content | graph, viewer |
| Viewport seam | Orbit camera only; no pointer events; renders every frame | 3D, video |
| Property fields | Text, integer, real, boolean, choice | graph, animation |
| Text | No multi-line input, no markdown view | assistant |

## Approaches considered

**A. Feature by feature, each with its own model.** A timeline library, a graph library and a
chat panel, each holding its own data. Fastest to a first demo. Rejected: undo, save and the
assistant would need an adapter per feature, and animation and video would grow two
timelines.

**B. Adopt existing engines.** For example OpenTimelineIO for the timeline and an immediate
mode node editor widget. Rejected as the core: both bring their own data model and their own
undo, which breaks principles 1 and 2, and an immediate mode widget needs a second UI
toolkit beside RmlUi. OpenTimelineIO stays a candidate for import and export.

**C. One document, shared foundation, features as modules.** Chosen. It costs a foundation
phase before the first visible feature. In return each feature is mostly schema, operators
and a view, and every later feature is cheaper than the one before.

## Phases

```
F0 foundation ─┬─► F1 timeline and animation ─┬─► F4 video editing
               ├─► F2 node graph ─────────────┘   (graph effects on clips come after both)
               ├─► F5 assistant
               └─► F3 real 3D renderer (also needs changes in vispy_vulkan)
```

F1, F2, F3 and F5 are independent after F0 and can run as parallel lanes. F4 needs F1.

**Call:** video no longer waits for the 3D renderer. The earlier roadmap chained them. A
video viewer needs a texture pane and a decoder, not a scene renderer.

### F0. Foundation

One phase, several lanes. Nothing here is visible on its own, so each lane ends with a
studio feature that uses it.

**Document.** In `operators`.

- Values gain `Vec2`, `Color`, `Time`, `Ref` and `List`. A `Ref` names another object. A
  `List` holds values of one kind. **Call:** no nested maps. A structured part is a child
  object, so it has an ID and can be selected, referenced and undone on its own.
- Objects gain an optional parent and an ordered child list. Removing an object removes its
  children in the same change, so one undo restores them.
- References are checked. `apply` rejects a change that leaves a `Ref` to a missing object.
  A `Change` helper removes an object together with the objects that only exist to refer to
  it, such as a node's links. The document keeps a reverse index, so finding referrers does
  not scan.
- `apply` costs time in proportion to what it touches, not to the document size.
- Observers receive each touched object with its changed properties. The document has a
  revision number, and the undo stack has a saved marker for "unsaved changes".
- `Time` is a 64-bit count of flicks, 1/705 600 000 of a second. **Call:** flicks over
  floating seconds or a rational pair. Every common frame rate and audio rate divides it
  exactly, so frame arithmetic never drifts, and a single integer needs no normalising.

**Project files.** A new headless target, `project`, on `operators` and the JSON library.
It saves and loads a document as versioned JSON, refuses a newer version, and migrates
older ones. Media stays in external files that the document names by path. The studio gains
New, Open, Save and Save As.

**Selection.** A set of object IDs with one primary. The Outliner and the viewport use it.

**Operators.**

- Each operator declares its parameters: name, type, whether required, default and a
  one-sentence description, plus a description of the operator and a `destructive` flag.
- The registry lists its operators.
- `run` returns a result: success, the reason for a refusal, and the IDs it created.
- The palette prompts for a missing required parameter instead of disabling the command.

This one change serves the assistant, later scripting and "adjust last operation".

**Jobs.** A job may deliver chunks before its result. Chunks arrive in `drain()` on the UI
thread, in order. Jobs take one of two priorities, interactive or background. **Call:** no
dependency graph inside `jobs`. The graph evaluator orders its own work, and a general
scheduler has no second consumer.

**Module services.** `ModuleContext` lends the job system, the action registry and settings.
A module may implement `tick(time)`, called once per frame, and may request another frame.
The studio stops redrawing when nothing asks for a frame.

**Canvas.** A workbench element for zoomable 2D content: filled and stroked rectangles,
rounded rectangles, polylines, curves and text, in content coordinates with pan, zoom and
culling. Shapes are meshes. Interactive widgets on the canvas are ordinary RmlUi elements,
created only for visible items. It reads colors from theme variables. It uses no layers or
filters, so it draws the same on Dawn. The node editor and the timeline are both built on it.

This is the main technical risk in F0: drawing many text runs inside a custom element. It
gets a spike before the lane is planned. The fallback is pooled RmlUi text elements over a
mesh background.

**Editor area.** The controller can show a module view as an editor tab, with splits, from
the existing `EditorGroups` model. **Workspace pages** are named sets of layout, visible
views and keymap, switched from the title bar. They are view state and are saved with the
layout.

**Fields.** The property panel gains vector, color, slider, time and reference fields.

**Done when:** the studio saves and reopens a scene; multi-selects and edits several
objects; shows an operator's parameters in the palette; shows a stream-fed progress item;
and a canvas test view pans and zooms ten thousand items at frame rate on both renderers.

### F1. Timeline and animation

Module `timeline`. One model serves animation and, in F4, video.

- **Schema.** A `Sequence` has a frame rate and a duration and owns `Track` children. A track
  owns `Clip` children. A clip has a start, a duration and a source offset. An animation
  track's clips hold `Channel` children. A channel has a `Ref` to a target object, a property
  name and a list of keys. A key has a time, a value and an interpolation: step, linear or
  bezier with two handles.
- **Evaluation.** `evaluate(document, sequence, time)` returns property overrides. It is a
  pure function in a headless target. The viewport, the Properties pane and export read
  values through an "evaluated view" of the document that applies the overrides. Playing
  never commits anything.
- **Operators.** Insert, move, delete and retime keys; set interpolation; add and remove
  tracks, clips and channels; move, trim and split clips. A drag is one undo step. "Insert
  key" on a property records its current value at the playhead.
- **Transport.** Play, pause, stop, loop, step and seek are actions, not operators. The
  playhead is view state. The clock is the frame tick, and in F4 the audio clock.
- **Views.** A timeline view on the canvas with a ruler, tracks, clips, key markers,
  snapping and the scrubber. The existing scrubber is fixed to read theme colors and gets
  tests. A curve editor follows as the second view. **Call:** keys on the timeline first,
  curves second. Keys cover most edits, and curves need bezier handle editing that is easier
  once the canvas has been used once.
- A property field shows a key button and its animated state.

**Done when:** in the studio a cube's position is keyed at two times, plays back smoothly,
scrubs, loops, saves and reopens, and every edit undoes. The check reads pixels at three
times.

### F2. Node graph

Module `graph`, with a headless evaluation target.

- **Schema.** A `Graph` owns `Node` children. A node has a type name, a position and its
  parameters as properties. A `Link` is a child of the graph with two `Ref`s and two port
  names. Removing a node removes its links in the same change.
- **Node types.** A registry of types. A type declares typed input and output ports, its
  parameters with the operator parameter schema, and a pure function from inputs to
  outputs. A link connects only compatible port types. Cycles are refused at link time.
- **Evaluation.** Topological order; only nodes downstream of a change are recomputed;
  results are cached by a hash of inputs and parameters. Each node runs as a job with
  progress and cancellation. An edit during evaluation cancels what it invalidates.
- **Editor.** A canvas view: pan and zoom, add from a searchable menu, drag nodes, drag
  links between ports, box select, delete, duplicate, and frame all. Node parameters edit
  inline and in the Properties pane.
- **Scope. Call:** a general typed dataflow core with a small built-in set, not a
  special-purpose pipeline. The engine is the same in both cases, and a pipeline is a set of
  node types. The first set is values: constants, math, vector, mix, time and "set
  property". A graph can therefore drive object properties, as a channel does. Graph outputs
  join the same evaluated view as animation. GPU image nodes come with video effects.
- **Not in scope:** node types from extension packages, and subgraphs. Both are later
  designs.

**Done when:** a graph in the studio drives a cube's scale from time through a math node;
an artificially slow node shows progress and cancels on an edit; the graph saves, reopens
and undoes; and the editor handles a thousand nodes at frame rate.

### F3. Real 3D renderer

Two repositories. The renderer project today is a Python scene layer over a native
interpreter. The interpreter is free of Python, but it creates and owns its own device, has
no public header and is not shipped as a library.

**In the renderer repository:**

1. Accept an external instance and device, and report device loss instead of recreating it.
2. Render a canvas into a caller's texture.
3. Build the runtime as a static library with a trimmed public header, and ship it in the
   native SDK with its license files.
4. A small C++ scene layer that draws a lit mesh and a ray-cast volume. **Call:** it lives
   in that repository, because it ports that project's shaders and must track its runtime.
5. A native test that renders both into an external texture.

**Here:**

- `GpuDevice` requests the instance and device features that runtime needs.
- The viewport seam is generalised: a surface renderer with its own camera type, pointer
  events for picking and hover, and rendering only when something changed.
- `modules/viewport_vispy` maps scene objects to the scene layer. It reads the evaluated
  view, so animation and graphs move real geometry.
- Click selects an object in the viewport.

**Blockers.** This design may not change the renderer repository, and another session was
editing it during the survey. F3 starts when its owner agrees to changes 1 to 5.

**Done when:** the studio shows a mesh and a volume from C++ alone, on one device, with
click selection, and the animated cube from F1 moves in it.

### F4. Video editing

Module `media` for decoding and playback, and `video` for editing. Needs F1.

- **Assets.** A `MediaAsset` object holds a path and probed facts: duration, frame rate,
  size, and audio layout. A video or audio clip has a `Ref` to an asset.
- **Decoder.** An interface with open, seek, read video frame and read audio block.
  **Call:** FFmpeg as the first implementation, as shared libraries, behind an opt-in build
  option. It reads and writes the formats users have, runs on every platform, and also
  covers export. Its LGPL and GPL builds are both compatible with this project's license.
  How the binaries are pinned and supplied is settled in F4's own design. A Media
  Foundation decoder is the alternative if no bundled dependency is acceptable.
- **Playback.** A decode job streams frames into a bounded queue. Frames upload to a
  texture on the shared device, and a shader converts YUV to RGB. The viewer shows that
  texture through the generalised surface seam. Audio plays through a small audio output
  library, and the audio clock drives the playhead. Video frames are dropped to keep sync.
- **Cache.** Decoded frames near the playhead, thumbnails and audio peaks are computed by
  background jobs and stored beside the project file.
- **Editing.** The F1 clip operators, plus ripple, slip, slide and link of audio to video.
  Thumbnails and waveforms draw on timeline clips.
- **Export.** A cancellable job with progress: sequence, range, format and size.
- **Later:** transitions, and effects as F2 image nodes on a clip.

**Done when:** a clip imports, trims, splits, plays in sync with audio, and exports; a
second track composites over the first; and every edit undoes.

### F5. Assistant

Module `assistant`. Needs F0 only, and gains abilities as F1 to F4 add operators.

- **Tools are operators.** The tool list sent to the model is generated from operator
  schemas. An operator added by any module is available with no assistant code.
- **Safety.** The model can only call operators and read context. One turn is one undo
  group, so one undo reverts everything the turn did. Operators marked `destructive` ask
  first. The user chooses a mode: ask for every action, ask for destructive ones, or never.
  Text from documents and media is data, never instructions.
- **Context.** Providers describe the selection, the active document in outline, visible
  views and recent operator results. The model can request an object's properties.
- **Providers. Call:** a provider interface with two implementations: the Claude API, and
  any endpoint that speaks the OpenAI chat format, which covers local models. Keys live in
  the operating system's credential store. The network client is a small interface, first
  implemented on the platform's own HTTP stack, so no library is added.
- **Panel.** A streaming transcript with a markdown subset, action cards that show each
  operator call with its result and an undo button, a multi-line input, stop, and retry.
  The transcript is saved beside the project, not in the document.
- Requests run as stream jobs. The panel works offline and never blocks the frame.

**Done when:** against a recorded provider, the check asks for three cubes in a row, sees
three operator calls and the objects, undoes the turn in one step, and confirms that a
delete request waits for approval.

## Cross-cutting rules

- Each new target is added to the boundary map. Evaluation, the project format and the
  decoder interface are headless and have unit tests.
- Every embedded sheet reads theme variables and metric tokens only.
- Every command is reachable from the palette. A disabled command says why.
- Each phase adds steps to the studio check and keeps the existing checks passing.
- Public API changes are additions, except the document changes in F0. Those break
  `DocumentValue` switch statements and the observer signature, and are listed in the
  README migration notes.

## Not goals

- Collaborative editing, cloud storage or accounts.
- Python scripting. It stays the separate optional phase already on the roadmap, and F0's
  operator schemas are what it will bind.
- Color grading, audio mixing beyond clip gain, and motion tracking.
- A marketplace for node types or assistant tools.
- Platforms beyond Windows for the Dawn path in these phases.

## Risks

| Risk | Response |
|---|---|
| Text on the canvas is slow or blurry at zoom | Spike before planning; fallback to pooled text elements |
| Changing `Document` breaks hosts | Version the change, migrate in one release, document it |
| The renderer repository's owner declines the changes | F3 waits; no other phase depends on it |
| A decoder dependency is unwelcome | The interface allows Media Foundation instead |
| The assistant damages work | Operators only, one undo group per turn, confirmation, mode switch |
| F0 grows without showing anything | Each lane ends in a studio feature; lanes ship separately |

## Left to each phase's design

- F0: the canvas API, the JSON layout and migration rules, and the workspace page model.
- F1: snapping rules, the curve editor, and how the evaluated view is exposed.
- F2: the port type system, the cache key and eviction, and the node menu.
- F3: the feature list for the device, and the scene layer's API.
- F4: decoder supply, the codecs and containers for the first release, and the cache format.
- F5: the context budget, the markdown subset, and the confirmation UI.

## Next step

On approval: a spike for canvas text, then the implementation plan for F0.
