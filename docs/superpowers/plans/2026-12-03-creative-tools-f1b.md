# Creative tools F1b: the timeline — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A user keys a cube's position at two frames, plays, scrubs and loops it in a timeline, drags keys and clips,
saves, reopens and undoes every edit. This is the second half of F1: a `modules/timeline` module with transport and
time, the key and timeline operators, the timeline view on the canvas, and the studio integration that replaces the
interim wiring of F1a and the canvas phase.

**Architecture:** `core/animation` gains the pure change builders and poll checks of every timeline operator,
including `commit_value()`, which turns an edit of a driven value into keys and stored writes in one change. A new
module, `modules/timeline`, registers the timeline's object types and operators, owns the transport and the timeline
selection (view state), puts the animation provider with its commit and key operators on the lent `EvaluatedView`, and
draws a `ViewArea::Panel` view on two canvases (a ruler and the rows) with RmlUi track headers and a key strip. The
installed `model` and `workbench` gain, by addition, `TimeAxis`, `PropertyKind::Time`, field key states and theme
colors for the scrubber. The scene and inspector learn which object types are spatial. The studio attaches the timeline
and deletes `StudioAnimation`, the check-only `check.key` and `CanvasDiagnosticsView`.

**Tech Stack:** C++17 (C++20 inside `gpu_dawn` and `viewport` sources), CMake ≥ 3.22, RmlUi (pinned), GLFW,
nlohmann_json (private to `project`), Dawn from the staged native SDK, MSVC 2022 x64 Release, CTest, `uv run` for the
icon generator.

**Spec:** `docs/superpowers/specs/2026-12-02-creative-tools-f1-design.md`, sections 6 (Operators), 7 (Transport and
time), 8 ("Timeline view" and "Scrubber colors and property fields"), 9 (Module services), 11 (Studio) and what section
12 assigns to lane F and G, over the roadmap `docs/superpowers/specs/2026-12-01-creative-tools-design.md`. The finished
plans `docs/superpowers/plans/2026-12-02-creative-tools-f1a.md` and
`docs/superpowers/plans/2026-12-02-creative-tools-f1-canvas.md` hold the conventions, the decisions this plan builds
on and the execution rulings it inherits (R1–R18, C1–C13).

## Decisions

The spec leaves these to the plan, or the code and the earlier phases force them. Reviewers hold tasks to them. A
decision marked "(open to the owner)" is a product call the owner may reverse; its cost is named.

**Editing driven values**

1. **The commit operators rest on one builder, `commit_value()`.** `animation.set_transform` and
   `animation.set_color` call `commit_value(document, index, {object, property, value, time})` in `core/animation`. It
   reads the value the animation shows at `time` through the module's `AnimationIndex` (`AnimationIndex::value()`, new),
   and per component of the stored value: a component that the index *animates* (an unmuted animation track of the
   index's sequence holds a channel for it with a key the index reads; `AnimationIndex::animates()`, new) and whose new
   number differs from the shown one is keyed through `key_property()` (rules a–c and clip growth unchanged); a
   component that is not animated and differs from the stored number is written to the stored value. Both go into one
   `Change`. Equal numbers change nothing, so an empty change adds no undo step. It refuses with `key_property()`'s
   reasons in its order, so a time beyond `time_limit` is refused before anything is built. The gesture parameter merges
   commits outside a group; the viewport's keyed group merges a drag into one step (F1a ruling R15 keeps the time a
   drag began at while paused; while playing each move keys the view's time at that move, Decision 11).
2. **Commit and key operators key into the timeline's current sequence.** The schemas stay the spec's (no "sequence"
   parameter); the current sequence is view state, as the selection is for the scene's operators. Cost: an F5 agent
   cannot pick a sequence until a parameter is added.
3. **The driven-edit refusal stays "The property is animated. Edit its keys instead."** With the timeline attached,
   every animated property has a commit operator, so the sentence now reaches only a driver without one (a check's
   provider; F2's graphs). Its wording still fits that case.
4. **A group never applies part of its runs.** The inspector and the viewport poll every run before they open a
   group. A commit operator's poll depends only on its own object, value and time, which no earlier run of the group
   changes (the carry rule keeps targets distinct), and a run that creates the sequence leaves the next run's poll
   true. The timeline's own multi-run commits (drags, Decision 16) order their runs so that every intermediate state
   is valid. `OperatorGroup` gains no rollback. Task 8's `a_group_of_commits_never_stops_halfway` pins it.
5. **Spatial types.** `ObjectTypeInfo` gains `bool spatial = true;` and `ObjectTypes` gains `spatial(type)` (true for
   an unregistered type). The timeline registers its five types with `spatial = false`. A non-spatial object has no
   transform, color or parent in the scene's sense:
   - `object.set_transform` and `object.set_color` with an explicit non-spatial "object" refuse with "The object has no
     transform." and "The object has no color."; acting on the selection or the context item, they skip non-spatial
     members, and "Select an object." holds when none is left.
   - `object.set_parent` refuses a non-spatial object with "Only scene objects can be parented." and a non-spatial
     parent with "Only scene objects can be parents."; `object.clear_parent` skips non-spatial members.
   - `object.delete` and `object.rename` act on every type; Select All still selects shown objects (the spec's rule),
     so a selected sequence is deleted or renamed with the rest and ignored by the spatial operators.
   - Properties shows only the name for a selection without a spatial object; with one, the transform and color fields
     cover the spatial members only, and a commit of those fields writes only them.
   Cost if wrong: a per-operator type list later.
6. **References and Delete.** F1b writes one kind of `Ref`, `channel.target`, whose cascade (a channel goes with its
   target) is right. A reference whose holder must survive its target, such as a sequence's camera in F4, will be
   declared by the module that owns the property and unset by the deleting operator in the same change; that is
   designed with its first consumer. Delete does not report the extra removals: its undo label stays "Delete Object"
   and undo restores them. (open to the owner) Cost: a status message or an "optional reference" list later.
7. **Every pre-existing owner call stays as F1a decided it**: R12 (where a key goes, rule b versus a new clip) and R13
   (clip growth) keep their behavior; this plan neither reopens nor builds on a change to them.

**Timeline state**

8. **The timeline selection** is a `Selection` owned by `TimelineModule`. Its members are document IDs of keys, clips
   and tracks; a key diamond on the canvas stands for a set of keys (Decision 21). A key or clip click changes only the
   timeline selection; a click on an object row's header selects its target in the object selection (the spec's
   channel-header rule, at the row level). It is pruned from each change (`prune(document, change)`) and cleared on a
   replace. Operators acting without an ID parameter take the members of their type, or the context item alone when it
   is not selected, with the F0 carry rule.
9. **Current sequence.** The first root `sequence` in document order, until the header's sequence picker or the view's
   "Add Sequence" button chooses another; it follows creates, removals, moves and replaces as `StudioAnimation` did. A
   palette run of `sequence.add` does not switch. None of it persists (spec section 7). A new sequence, from
   `sequence.add` or a first key, covers frames 1 to 250 at 24 fps (Blender's defaults: start 1 frame, duration 250
   frames), as does the fallback range of a sequence without a valid one; without a sequence the playhead rests on
   frame 1, so the first key lands on the frame shown. Stored sequences keep their ranges.
10. **The clock is lent.** `TimelineOptions::clock` returns seconds on a monotonic clock; empty uses
    `std::chrono::steady_clock` inside the module, and headless code reads no clock. Playback is anchored: `play(now)`
    records the playhead and the clock, and each `advance(now)` computes the playhead from the anchor, so frames never
    drift. It floors to the sequence's frame grid (`frame_floor`, `frame_time`). Loop is on by default. At the range end
    a loop wraps; without a loop playback stops on the last frame, and Play from the last frame starts at the first.
    Speed is fixed at 1: the spec's "rate" has no setter until an action needs one.
11. **An edit during playback does not pause (Blender).** The execute of `animation.set_transform` and
    `animation.set_color` never pauses: while playing it keys the run's "time" and leaves the playhead playing where it
    is; while paused, when the playhead differs from the run's "time", it seeks there without snapping and then builds
    the change, so the frame shown is the frame keyed. The seek is view state: no undo step. Callers that edit during
    playback pass the view's current time with each edit, so each edit keys the frame shown when it was made. A viewport
    drag of a driven object while playing records, as Blender's auto-keying does: each move re-reads the object's
    evaluated pose at the view's current time, applies the drag's accumulated offset and commits at that time, all in
    the drag's one undo step; while paused the time does not move, so a drag keys one time as before. This replaces
    the F1a rule that a drag keys the time it began at for the playing case; its test becomes: while playing, each
    run's time is the view's time at that move and its untouched components equal the evaluated values at that time.
    The hazard: the base pose must come from the animation as it stood when the drag began, never from the live
    evaluated pose, which already holds the drag's own earlier keys and would count the offset twice. The viewport
    copies the document at a driven drag's start and reads it through `EvaluatedView::bound_to()` (each provider's
    `bind` gives the copy its own, such as an `AnimationIndex` of the copy), so a constant pointer offset gives a
    constant offset from the original curve at every recorded frame; with the pointer still, its `tick()` keys each new
    time the view shows. Escape (Ctrl held or not) or a lost focus cancels the drag, and `UndoStack::discard()` takes
    back everything it recorded, leaving no undo or redo step. A drag start costs a copy of the document and the
    binding; a move at a new time one evaluation of the copy plus the commits. A poll never seeks, so a refused run (a time beyond `time_limit`, say) does not seek either.
    `commit_operator(property)` only names the operator and has no side effect, so the inspector, a tooltip or an agent
    may ask for it any number of times while playing. The key actions, `animation.key_property` and the `key.*`
    operators neither pause nor seek. (open to the owner)
12. **Inexact rates.** A sequence whose rate is not `exact()` (only a hand-edited file holds one) shows frames through
    `frame_at()`. Play, the frame and key steps and First/Last Frame are disabled with "A frame rate must give whole
    flicks per frame."; seeks on the ruler take the unsnapped time.
13. **The key actions read the selection, not the key.** `timeline.key_transform` keys all nine transform components
    and `timeline.key_color` all four color components of every spatial selected object at the playhead. Their status
    reads the object selection directly, so `scene.selectionCount`, published one frame late in the scene's tick, stays
    as it is. The studio maps a plain I (Blender's Insert Keyframe; K is Stop in Resolve's J-K-L shuttle) to
    `timeline.key_transform` unless a form field or the workbench holds keyboard input.
14. **Keys while the timeline has focus.** The canvas reports keys only while it has focus, so the module maps them
    itself: Space, Left, Right, Home, End, Up and Down run the spec's transport actions, and Shift+Left and Shift+Right
    run First Frame and Last Frame too (Blender; Home and End stay, as in Resolve); Ctrl with an arrow, Home or
    End moves item focus with `Canvas::neighbor()`; Enter's `Activate` selects the focused item (Shift adds, Ctrl
    toggles); Delete runs `timeline.delete`; Escape cancels a drag, else clears the timeline selection. The transport
    actions therefore carry their shortcut labels but no `when` clause, so the palette always lists them;
    `timeline.focus` is still published.

**The view**

15. **Canvas layout.** Content x is the frame (`frame_at()` of the sequence time; `canvas_min_scale` rules out
    flicks) and content y is dp at `scale_y` 1. Two canvases: `timeline-ruler` (24 dp, never scrolled vertically) above
    `timeline` (the rows). Track headers are RmlUi elements in a 180 dp column left of the rows, placed with `set_px()`.
    The rows canvas's view is the master: after each event batch the module copies its `origin.x` and `scale_x` into a
    `TimeAxis` and the ruler's view, and offsets the header column by `origin.y`. The ruler layer (ticks and labels for
    the visible range) is rebuilt on each pan or zoom, which is cheap. `navigate_canvas()` zooms x about the pointer
    and pans; the module clamps `origin.y` to the rows' height. There are no scroll bars (Not in this plan).
16. **Drags preview, then commit once.** At a drag's start the dragged items leave the main layers and are drawn in a
    small `drag` layer that each move replaces; nothing changes in the document until the Up. The Up runs one
    `OperatorGroup` with one gesture: `key.set_time` per key, or `clip.set_range` per clip, ordered so that each run
    leaves a valid state (moving or growing right: descending start; left: ascending). A cancelled Up or Escape
    discards the preview. The viewport does not follow a key drag live. (open to the owner) Cost: per-move commits
    with live viewport feedback, which cost a full set of runs per move.
17. **Snapping** as the spec says: whole frames, the playhead and every clip edge of the sequence within 6 dp
    (`timeline_snap_distance = 6; // dp`), Alt off. A key drag snaps the key under the pointer and moves the others by
    the same time; a clip drag snaps the moved edge. The preview clamps clips at their neighbors, so the commit never
    meets an overlap.
18. **Far keys get their own layer.** The canvas's grid spans a layer's bounds, so one far item degrades it. Keys whose
    frame lies outside the sequence's range widened by its duration on each side go to the layer `keys.outside`.
19. **Rows.** One track row (28 dp) per track with its clips, the later (winning) track on top as in Blender's NLA and
    Resolve, so the tracks run in reverse sibling order; under each track one object row (20 dp) per target object of
    the track's channels, then one property row (20 dp) per animated property of that object. Rows group a track's clips:
    a clip's keys appear at their sequence times in the track's rows (the spec says "under a clip"; per-clip rows would
    stack a track's clips vertically). Every row starts expanded; collapse state is a set of row IDs, view state,
    cleared on a replace. Row sizes are C++ policy constants with a `// dp` comment.
20. **Colors** (all in `vscode_color_registry()` today): clip `charts.blue`, a muted track's clips `disabledForeground`,
    selected clips and keys `list.activeSelectionBackground` with a `focusBorder` stroke, keys `charts.yellow`, summary
    diamonds `charts.orange`, clip labels `editor.foreground`, row separators `panel.border`, ruler ticks
    `editorRuler.foreground`, ruler labels `descriptionForeground`, the playhead `focusBorder`, the box-selection
    marquee `editor.inactiveSelectionBackground` with a `focusBorder` stroke. A muted look comes from color IDs, since
    items have no alpha.
21. **Item IDs.** `clip/<clip>` (RoundedRect, accessible "<clip name>"), `label/<clip>` (Text), `keys/<row id>/<flicks>`
    (a Marker for the keys of a property row at one sequence time, accessible "Key at frame <n>"), `summary/<row
    id>/<flicks>` (a Marker on an object row), `separator/<row id>`, `playhead`, `ruler.tick/<n>`,
    `ruler.label/<n>`, `marquee`. Row IDs: `track/<track>`, `object/<track>/<object>`,
    `property/<track>/<object>/<property>`. A diamond is selected when every key it stands for is.
22. **Cursor hint.** A `Move` within 4 dp of a clip's left or right edge (`item_bounds()`) sets the canvas element's
    `cursor` to `ew-resize`, which the workbench's system interface maps to GLFW's horizontal resize cursor; any other
    Move clears it.
23. **The context menu** raises `TimelineMenuRequest{timeline_context_surface, anchor, context}` on a right Click,
    after selecting the item under the pointer when it is not selected. The surface holds `timeline.delete`,
    `timeline.interpolation.constant`, `.linear`, `.bezier` and `timeline.insert_key` (keys the property row under the
    pointer, or every animated property of an object row, at the pointer's snapped frame through
    `animation.key_property`). The host opens it as a menu bar menu.
24. **The timeline's sheet is the host's to include.** `timeline_stylesheet.hpp` exports the RCSS for the timeline pane;
    a host appends it to its content document's sheet after the theme sheet, as the studio does with its own. The key
    button classes of property fields are host-styled like the rest of the property panel (Decision 26).
25. **One lent view for the attachment.** The timeline adds its provider to `ModuleContext::evaluated` at attach and
    removes it at detach; a host changes that pointer only while the timeline is detached. Without a lent view the
    timeline drives a fallback view of its own, which only it reads.

**Installed additions (`model`, `workbench`)**

26. **Field key state has four values**, not the spec's three: `enum class PropertyKeyState { None, Unkeyed, Animated,
    Keyed };` — `None` draws no key button, and `Unkeyed` draws one for a property that can be keyed but is not
    animated, which is how a stored property gets its first key. The button's ID is `<field id>-key` for a field and
    `<field id>-<suffix>-key` for a Vector component; its classes are `property-key` plus `property-animated` or
    `property-keyed`; it shows the key glyph of Decision 30 (`$(diamond)` unless a fallback was recorded). The studio's sheet tints them `charts.green` (animated) and
    `charts.yellow` (keyed); both IDs are in `color_ids.txt` already. Vector fields carry a button per component and
    none at field level; Color fields one at field level. `PropertyKeyState` is a new enum in
    `core/workbench/include/rmlui_visual/property_panel.hpp`, target `rmlui_visual::workbench`, which is installed
    (`cmake/InstallPackage.cmake` installs the `model`, `jobs`, `extensions` and `workbench` headers). It does not exist
    in any release, so its four values break no host's `switch`; the existing `PropertyKind` gaining `Time` does
    (Decision 27 and "Source changes for hosts").
27. **`PropertyKind::Time`** drafts a time as frames of `PropertyField::frame_rate` with up to three decimals
    (`time_draft()`), and `validate_property()` returns `std::int64_t` flicks rounded to the nearest flick. It refuses a
    non-finite number and one whose flicks leave int64 with "Enter a finite number"; operators refuse beyond
    `time_limit`. The workbench cannot see `flicks_per_second`, so `property_panel.hpp` defines
    `property_flicks_per_second`, and a timeline test asserts the two are equal. `PropertyKind` is an existing enum of
    the installed `property_panel.hpp`; a host's `switch` over it without a `default` misses `Time` (a warning under
    `/W4` or `-Wswitch`, and a field drawn by the host's fallback), so README's migration section names it.
28. **Scrubber colors:** the range reads `--vscode-scrollbarSlider-activeBackground`, `-background` when disabled; the
    handle `--vscode-foreground`, `--vscode-focusBorder` when focused; the track, which the spec does not name,
    `--vscode-input-background`. Each is read from the element per render, as the canvas reads its colors.
29. **`TimeAxis` ticks.** The step is the first of 1, 2, 5, 10 frames, then 1, 2, 5, 10, 15, 30 seconds, then 1, 2, 5,
    10, 15, 30, 60 minutes (seconds times `frames_per_second`) whose spacing is at least `min_spacing_dp`; ticks lie at
    the step's multiples in the visible range, and every fifth one (index divisible by 5) is major and labelled.
30. **Icons.** Four names join `third_party/material-symbols/icons.txt`, and `uv run tools/material_symbols/subset.py`
    regenerates the committed subset and `codepoints.txt` from the files of the pinned upstream commit that
    `third_party/material-symbols/README.md` records (`10ecc14790612ca8fd164e3f4ffe9c16fc50d5b7`), with no version bump;
    the build never runs the generator. The script looks each name up in the upstream `.codepoints` file and exits with
    "Not in the codepoints file: <names>" for a missing one, so a missing name is replaced by the first of its fallbacks
    that the script accepts, and the choice is recorded in the commit message and the ledger:
    - the key glyph: `diamond`, then `change_history`, then `stat_0`, then `circle` (already in the subset);
    - first frame: `skip_previous`, then `first_page`, then `arrow_back` (in the subset);
    - last frame: `skip_next`, then `last_page`, then `arrow_forward` (in the subset);
    - loop: `repeat`, then `loop`, then `refresh` (in the subset).
    The code names the glyphs through constants in one place (`timeline_view.cpp` for the transport, `property_panel.cpp` for
    the key button), so a fallback changes one line each.

**Builders and naming**

31. **Names count per type.** A new sequence is "Sequence N" with N = 1 + the document's root sequences; a track "Track
    N" with N = 1 + its sequence's tracks; a clip "Clip N" with N = 1 + its track's clips. IDs keep F1a's probe from
    `document.size() + 1` (Decision 13 of F1a). `key_property()` changes to this rule too.
32. **`clip.split`** copies every channel and key of the clip into the new right-hand clip, whose offset continues the
    content time, so evaluation is unchanged at every time. It refuses a time not strictly inside the clip with "The
    time must lie inside the clip."
33. **Bezier handles.** `key.set_interpolation` to bezier gives a key whose four handle numbers are all zero flat
    handles a third of each neighboring segment long (a missing neighbor mirrors the other side; a lone key keeps
    zeros), and gives the next key a left handle a third of their segment when its left handle is zero. Handles set
    earlier are kept. New keys are Bezier (Blender's default): `key_property()`, `insert_key()` and so `key.insert`,
    `animation.key_property`, the commit operators and the key actions give a new key `bezier` unless an explicit
    interpolation chooses another, with the same flat thirds per side at insertion, and fill the facing handle of a
    neighbour with a zero facing side whatever its interpolation (as `key.set_interpolation` fills the next key), never
    overwriting a non-zero handle, so a new key never evaluates as a kinked linear segment and eases into an older
    linear key; switching a neighbour's interpolation keeps its handles. Stored
    keys keep their interpolation; an absent property still reads as linear, and nothing migrates.
34. **`timeline.delete`** removes the topmost of its items (carry rule) with their descendants; a channel left without
    keys goes too, and a clip left without channels stays. A non-timeline ID refuses with "The item does not exist.";
    nothing to act on refuses with "Select a key, clip or track."
35. **`animation.key_property` on several objects** builds each object's edit against a working copy of the document
    to which the earlier edits were applied, so one sequence is created; its cost is a copy of the document per run
    with more than one object, which a key action pays once.

**Interim wiring and docs**

36. **Interim removals.** Task 16 deletes `StudioAnimation`, `check.key` and `CanvasDiagnosticsView` (and the
    `studio.canvasDiagnostics` action) in the change that attaches the timeline: `StudioAnimation` registers the
    timeline's types, and a second registration throws. `canvas_diagnostics.hpp` stays as the scene of the example
    check and the canvas tests, no longer interim.
37. **The studio's shown state gains the editor tabs** (`StudioShown::editors`: each group's tabs and selected tab,
    and the focused group), so a tab closed between frames asks for a frame.

**Operator and action table** (titles, categories and palette placements; the spec leaves them to the plan):

| ID | Title | Category | Placements |
|---|---|---|---|
| `sequence.add` | Add Sequence | Timeline | `palette` 5, 0 |
| `sequence.set_range` | Set Sequence Range | Timeline | — |
| `sequence.set_rate` | Set Frame Rate | Timeline | — |
| `track.add` | Add Track | Timeline | — |
| `track.set_mute` | Mute Track | Timeline | — |
| `clip.add` | Add Clip | Timeline | — |
| `clip.set_range` | Set Clip Range | Timeline | — |
| `clip.split` | Split Clip | Timeline | — |
| `key.insert` | Insert Key | Timeline | — |
| `key.set_time` | Set Key Time | Timeline | — |
| `key.set_value` | Set Key Value | Timeline | `palette` 5, 1 (prompts the value) |
| `key.set_interpolation` | Set Interpolation | Timeline | `palette` 5, 2 (prompts the choice) |
| `key.set_handles` | Set Key Handles | Timeline | — |
| `timeline.delete` | Delete Timeline Items | Timeline | `palette` 5, 3; `timeline.context` 1, 0 |
| `animation.key_property` | Key Property | Animation | — |
| `animation.set_transform` | Set Transform at Time | Animation | — |
| `animation.set_color` | Set Color at Time | Animation | — |
| `timeline.play_pause` | Play/Pause | Timeline | `palette` 4, 0; shortcut label "Space" |
| `timeline.stop` | Stop | Timeline | `palette` 4, 1 |
| `timeline.loop` | Loop Playback | Timeline | `palette` 4, 2; checked |
| `timeline.next_frame`, `timeline.previous_frame` | Next Frame, Previous Frame | Timeline | `palette` 4, 3 and 4; "Right", "Left" |
| `timeline.first_frame`, `timeline.last_frame` | First Frame, Last Frame | Timeline | `palette` 4, 5 and 6; "Home", "End" |
| `timeline.next_key`, `timeline.previous_key` | Next Key, Previous Key | Timeline | `palette` 4, 7 and 8; "Up", "Down" |
| `timeline.key_transform` | Key Transform | Timeline | `palette` 4, 9; "I" |
| `timeline.key_color` | Key Color | Timeline | `palette` 4, 10 |
| `timeline.interpolation.constant`, `.linear`, `.bezier` | Constant, Linear, Bezier Interpolation | Timeline | `timeline.context` 0, 0–2 |
| `timeline.insert_key` | Insert Key Here | Timeline | `timeline.context` 2, 0 |
| `studio.timeline` (studio) | Timeline | View | `menubar.view` 2, 1; `palette` 2, 1 |

The transport actions are disabled with "Add a sequence first." without a current sequence. The key actions create a
sequence when there is none, so they are disabled only without a spatial selected object, with "Select an object to
key."

## Global Constraints

- **Language and layering.** C++17 everywhere except `gpu_dawn` and `viewport` sources (C++20); public headers stay
  C++17; MSVC builds every target with `/utf-8`. Headless targets (`model`, `extensions`, `operators`, `jobs`,
  `project`, `animation`) never include RmlUi, GLFW or Dawn. Public headers under `include/` never include RmlUi or
  GLFW. Every new target gets a boundary-map entry in `cmake/CheckBoundaries.cmake`; Task 8 adds
  `timeline=model+extensions+workbench+operators+module+scene+animation+canvas+timeline`.
- **Installed components** (`model`, `jobs`, `extensions`, `workbench`: `cmake/InstallPackage.cmake` installs their
  headers) change by addition only. Tasks 5–7 add to them. `core/module`, `core/animation`, `core/canvas` and every
  `modules/*` target are not installed, but README's "Migrating from earlier releases" also lists their source
  changes for module hosts, as F1a did.
- **Source changes for hosts.** Every public signature or behavior this plan changes, whether it breaks a host's
  source, and whether Task 18 writes a "Migrating from earlier releases" bullet for it:

  | Change | Header (target) | Installed | Breaks host source | Bullet |
  |---|---|---|---|---|
  | `PropertyKind` gains `Time` (Task 7) | `core/workbench/.../property_panel.hpp` (`workbench`) | yes | a `switch` without `default` misses it | yes |
  | `PropertyField` gains trailing `frame_rate` and `key`, `PropertyComponent` a trailing `key` (Task 7) | `property_panel.hpp` (`workbench`) | yes | no: positional brace initialization still compiles; a prebuilt host relinks | yes (rebuild against the new header) |
  | New `PropertyKeyState`, `PropertyFrameRate`, `property_flicks_per_second`, `time_draft()` (Task 7) | `property_panel.hpp` (`workbench`) | yes | no (new names) | no |
  | The scrubber draws theme colors instead of fixed ones (Task 6) | `media_widgets.cpp` (`workbench`) | yes | no; its pixels change | yes |
  | Four new glyph names in the embedded icon font (Task 7) | `icons.txt`, `codepoints.txt` (`model`, `workbench`) | yes | no; a host label with `$(repeat)` or another new name now shows an icon where it showed the literal text | yes |
  | New `TimeAxis`, `TimeTick` (Task 5) | `core/model/.../time_axis.hpp` (`model`) | yes | no (new names) | no |
  | `ObjectTypeInfo` gains trailing `spatial`, `ObjectTypes` gains `spatial()` (Task 4) | `core/module/.../object_types.hpp` (`module`) | no | no: `{label, outliner}` still compiles and defaults to spatial | no |
  | Set Transform, Set Color, Set Parent and Clear Parent refuse or skip non-spatial objects (Task 4) | `modules/scene` | no | no; behavior only for types registered non-spatial | yes |
  | `property_fields()` and `commit_property()` take a trailing `const ObjectTypes*` (Task 4) | `modules/inspector/.../inspector.hpp` | no | no (defaulted) | yes (Properties shows only the name for a non-spatial selection) |
  | `key_property()` names new objects per type ("Sequence 1", not "Sequence 3") (Task 1) | `core/animation/.../animation.hpp` | no | no; names change | yes |
  | New `AnimationIndex::value()`/`animates()`, `time_at()`, `commit_value()`, `animation_edits.hpp` (Tasks 1–3) | `core/animation` | no | no (new names) | no |
  | New `key_property_field()` (Task 11) | `inspector.hpp` | no | no | no |
  | New `modules/timeline` (Tasks 8–15) | `modules/timeline` | no | no | no |
  | The timeline's provider drives animated properties with commit operators, so a driven edit keys instead of being refused when the timeline is attached (Task 8) | `modules/timeline` | no | no | yes |
  | `canvas_diagnostics.hpp` is no longer interim (Task 16) | `core/canvas` | no | no; comment only | no |
  | New keys are Bezier with flat third handles: `KeyRequest::interpolation` and `insert_key()` default to Bezier, `key.insert` without "interpolation" too (standards alignment) | `core/animation`, `modules/timeline` | no | no; values between new keys ease instead of moving linearly | yes |
  | A new sequence covers frames 1 to 250 at 24 fps; without a sequence the playhead rests on frame 1 (standards alignment) | `core/animation`, `modules/timeline` | no | no; stored sequences keep their ranges | yes |
  | `add_clip()` and `clip.add` put a clip without room on a new track right after the full one instead of refusing (standards alignment) | `core/animation`, `modules/timeline` | no | no | yes |
  | The commit operators no longer pause playback; paused, they still seek (standards alignment) | `modules/timeline` | no | no | yes |
  | Key Transform's shortcut label is "I"; Shift+Left and Shift+Right go to the first and last frame (standards alignment) | `modules/timeline` | no | no | yes |
  | New `Transport(Time playhead)` constructor (standards alignment) | `modules/timeline/.../transport.hpp` | no | no (new) | no |
  | `EvaluationProvider` gains trailing `bind`, `EvaluatedView` gains `bound_to()`; the animation provider binds a copy to an index of its own (standards alignment) | `core/operators/.../evaluated_view.hpp`, `core/animation` | no | no: brace-initialized providers still compile | no |
  | `UndoStack::discard()` and `OperatorRegistry::discard()` (standards alignment) | `core/operators/.../operators.hpp` | no | no (new) | no |
  | The viewport's driven Ctrl+drag records each time the view shows from the curve it began with; Escape or a lost focus cancels a Ctrl+drag and takes back its edits; new `ViewportView::on_object_drag_cancel()` (standards alignment) | `modules/viewport` | no | no | yes |
  | Tracks draw with the later (winning) track on top; Add Clip without a selected track takes the top track (standards alignment) | `modules/timeline` | no | no; row order changes | yes |
- **Stable string IDs** for views, controls, actions, operators, canvas items and rows; everything dispatches by ID.
- **Errors.** Contract violations throw `std::invalid_argument`; user-level conditions return results with
  full-sentence reasons through the host's translate (`ModuleContext::translate`); exception messages are fragments,
  usually ending with the offending ID.
- **Design tokens.** Embedded RCSS reads colors only from `--vscode-<id>` variables and sizes from metric tokens
  (`design_tokens_literals`); a new sheet is listed in `cmake/CheckDesignTokens.cmake` as an `R"rcss(` raw string.
  Canvas items name color IDs, never values. C++ sizes that exist only as policy are named `constexpr` values with a
  `// dp` comment.
- **Platform rules** (F0 rulings). Every user-reachable document change is an operator (the one exception is
  `Document::replace`), declared with a schema that a test checks against what `execute` and `poll` read. View state
  (selections, the playhead, the current sequence, play state, zoom, scroll, collapse state) never enters the document
  or undo. An operator that takes a time refuses one beyond `time_limit` with "A time must lie within about 74 days of
  zero."
- **Replace.** Every holder of per-document state handles `DocumentChange::replaced` (the timeline selection, the
  current sequence, the playhead, collapse state, drags, menu requests, the key strip's draft); a task that adds a
  holder adds a replace test.
- **Frames.** Anything that changes the picture after the frame's snapshot requests a frame (a module's `tick()`
  returns true, or `StudioShown` grows a field). The studio idles otherwise; while playing, the timeline asks for
  exactly one frame per frame drawn and none when paused.
- **Exceptions.** No exception reaches the frame loop: polls are guarded at the registry, runs from input go through
  `run_guarded`, and RmlUi event handlers never let one cross the dispatch.
- **Code style.** `CLAUDE.md` "Code style": snake_case, `struct` for data and `class` for invariants, trailing `_` on
  private members, anonymous namespaces, the `place_*`/`take_*`/`set_*`/`register_*` verbs, no `[[nodiscard]]` or
  Doxygen, rare full-sentence comments.
- **Tests.** `tests/check.hpp` cases; deterministic, with seeded generators (`std::mt19937(1)`). Cost cases follow
  `tests/cost.hpp`: linear-versus-quadratic compares n against 8n with a bound of 24 on the best of five interleaved
  runs; constant-versus-linear compares 8n against n with a bound of 3; each small run takes at least 2 ms in Release.
  Every check hides its windows and never shows, minimizes or restores one; the studio check's log collector stays
  empty.
- **Process.** Logs and scratch files go in a per-task directory under the session scratchpad, never in the tree.
  Commands report their real exit status: no unguarded pipes. Stage only the files a task names, never `git add -A`.
- **Public repository.** No personal absolute paths, no downstream host names, no AI or co-author trailers, and no plan
  references ("Task N", "Decision N", "F1b") in source, tests, README.md or CLAUDE.md; commit messages read `<area>:
  <summary>`.

Shell variables (Git Bash, worktree root):

```bash
CM="/c/Program Files/Microsoft Visual Studio/2022/Community/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe"
CT="/c/Program Files/Microsoft Visual Studio/2022/Community/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/ctest.exe"
F=examples/notes/resources/IBMPlexSans-Regular.ttf
```

`VERIFY`:

```bash
"$CM" --build build --config Release -- -m -v:minimal && \
"$CM" --build build-notes --config Release -- -m -v:minimal && \
./build/Release/rmlui_visual_example.exe $F --check && \
./build-notes/Release/workbench_notes.exe $F --extensions examples/notes/extensions --check && \
"$CT" --test-dir build -C Release --output-on-failure
```

`VERIFY_DAWN`:

```bash
"$CM" --build build-dawn --config Release -- -m -v:minimal && \
./build-dawn/Release/rmlui_visual_example.exe $F --check && \
./build-dawn/Release/rmlui_visual_studio.exe $F --check && \
"$CT" --test-dir build-dawn -C Release --output-on-failure
```

Every task ends with both, 100% passed; a skip in `build-dawn/` counts as a failure on this machine. A task that
touches the studio or the studio check runs the studio check five times in a row, each exiting 0. A task that adds a
test executable re-runs CMake's configure for the tree that builds it.

## Review Focus

1. **A driven edit where only some components animate, or during playback.**
   - A Properties commit of Location Y on a cube whose X alone is keyed writes Y to the stored transform and keys
     nothing; a commit of X keys X at the view's time; one commit is one undo step and undoes exactly.
   - While playing, the commit operator's run keys its own time and leaves the transport playing; paused, it seeks
     the playhead to the committed time, so the frame shown is the frame keyed; asking for the operator's name or
     polling it never seeks, and a refused run does not.
   - Tests: Task 1 `commit_keys_changed_animated_components_and_stores_the_rest`; Task 8
     `driven_commits_key_through_the_timeline`; Task 10 `asking_for_the_commit_operator_never_pauses`,
     `a_driven_edit_records_while_playing_and_seeks_when_paused`, `a_refused_commit_does_not_pause`; Task 17 step
     2b.
2. **A drag that ends without a release over the canvas.**
   - Escape, a focus loss, a hidden view or a replace in the middle of a key or clip drag leaves the document and undo
     untouched, removes the drag layer and puts the items back.
   - A drag whose Up the operators would refuse (a key moved beyond `time_limit`) changes nothing and reports one
     refusal.
   - Test: Task 14 `interrupted_drags_change_nothing`.
3. **Times at the edges.**
   - Negative clip starts and key times work everywhere; `time_limit` is accepted and `time_limit + 1` refused with the
     sentence by every operator that takes a time.
   - An inexact rate disables stepping without a crash and still draws.
   - Tests: Task 2 `structure_edits_refuse_at_the_time_limit`; Task 3 `key_edits_refuse_at_the_time_limit`; Task 10
     `inexact_rates_disable_stepping`.
4. **New or Open while the timeline shows, plays or drags.**
   - The current sequence becomes the new document's first, the playhead its start, play stops, the timeline
     selection, collapse state, drag and menu request go, and nothing names an ID of the old document.
   - Tests: Task 13 `replace_resets_the_timeline`; Task 17 studio step "Timeline files".
5. **Thousands of keys.**
   - Building the scene, mapping a selection and box-selecting cost what the keys cost, linearly.
   - One key at `time_limit` keeps hit tests cheap.
   - Dragging 1,000 keys previews in a small layer and commits once, linearly.
   - Tests: Task 12 `scene_cost_follows_the_keys`; Task 13 `a_far_key_keeps_hits_cheap`; Task 14
     `a_drag_of_many_keys_commits_once`.

## Task graph and lanes

```
Lane A (animation)   T1 ─► T2 ─► T3 ──────────┐
Lane S (scene)       T4 ──────────────────────┤
Lane W (workbench)   T5 ─► T6 ─► T7 ──────────┼─► M1 ─► T8 ─► T9 ─► T10 ─► T12 ─► T13 ─► T14 ─► T15 ─┬─► M2 ─► T16 ─► T17 ─► T18
Lane K (inspector)                            └─► (from M1) T11 ──────────────────────────────────────┘
```

| Task | Title | Lane | Depends on |
|---|---|---|---|
| 1 | `commit_value()`, `AnimationIndex::value()` and `animates()`, `time_at()`, names per type | A | — |
| 2 | Structure builders: sequences, tracks, clips, split, delete | A | 1 |
| 3 | Key builders and adjacent key times | A | 2 |
| 4 | Spatial object types in the scene and Properties | S | — |
| 5 | `TimeAxis` in `model` | W | — |
| 6 | Scrubber colors | W | 5 |
| 7 | `PropertyKind::Time`, field key states and icons | W | 6 |
| 8 | `modules/timeline`: types, the provider and the commit operators | T | M1 |
| 9 | The timeline operators and the timeline selection | T | 8 |
| 10 | Transport | T | 9 |
| 11 | Key buttons in Properties | K | M1 |
| 12 | Rows and the canvas scene | T | 10 |
| 13 | The timeline view | T | 12 |
| 14 | Drags | T | 13 |
| 15 | Key strip and context menu | T | 14 |
| 16 | The studio attaches the timeline | G | M2 |
| 17 | The studio's done-when check | G | 16 |
| 18 | Documentation and coverage | G | 17 |

**Worktrees and merge points.**
- Base: `creative-f1` after the canvas lane's final fix wave is merged into it.
- Lane A: `.worktrees/f1b-animation` on `creative-f1b-animation` (`core/animation`, `tests/animation_test.cpp`).
- Lane S: `.worktrees/f1b-scene` on `creative-f1b-scene` (`core/module`, `modules/scene`, `modules/inspector`,
  `tests/module_test.cpp`, `scene_test.cpp`, `inspector_test.cpp`).
- Lane W: `.worktrees/f1b-workbench` on `creative-f1b-workbench` (`core/model`, `core/workbench`,
  `third_party/material-symbols`, `examples/workbench.cpp`, `tests/time_axis_test.cpp`, `property_panel_test.cpp`,
  `icons_test.cpp`, and an additive block in `tests/CMakeLists.txt`).
- All three branch from the base and start at once. Their files are disjoint.
- **M1** merges lanes A, S and W into `creative-f1`. Task 8's step 0 runs `VERIFY`, `VERIFY_DAWN` and the studio
  check five times on the merge and commits any reconciliation separately as `build: reconcile the animation, scene and workbench branches`.
- Lane T runs in the integration worktree `.worktrees/f1` on `creative-f1` (`modules/timeline`, `tests/timeline_test.cpp`,
  `tests/canvas_harness.hpp`, `cmake/*`, the top-level and `tests/CMakeLists.txt`).
- Lane K: `.worktrees/f1b-inspector` on `creative-f1b-inspector`, branching from `creative-f1` at M1, parallel to
  lane T; it touches only `modules/inspector` and `tests/inspector_test.cpp`. Task 11's step 0 runs the suite.
- **M2** merges lane K into `creative-f1` after Task 15. Task 16's step 0 verifies it.
- Lane G (the studio files and the docs) is serial in the integration worktree.

---

### Task 1: `commit_value()`, `AnimationIndex::value()` and `animates()`, `time_at()`, names per type

**Files:** Modify `core/animation/include/rmlui_visual/animation.hpp`, `core/animation/src/animation.cpp`,
`core/animation/src/animation_index.cpp`, `tests/animation_test.cpp`.

**Interfaces:**
- Consumes: `key_property()`, `KeyRequest`, `AnimationEdit`, `AnimationIndex`, `components()`, `component_value()`,
  `set_component()`, `frame_time()`, `within_time_limit()` (F1a).
- Produces (`animation.hpp`):

```cpp
// The time nearest to a fractional frame, rounded to the nearest flick: nothing for a frame that is not finite, a rate
// whose parts are not both positive, or a time beyond time_limit. A whole frame of an exact rate gives frame_time().
std::optional<Time> time_at(double frame, FrameRate rate);

// AnimationIndex
// The stored value with this index's channels at the time laid over it, as evaluate() would set it, or the stored value
// when no channel writes it. Nothing when the document does not store the property. Costs the pair's channels.
std::optional<DocumentValue> value(Time time, std::string_view object, std::string_view property) const;
// Whether an unmuted animation track of the sequence holds a channel for the component with a key the index reads,
// at any time.
bool animates(std::string_view object, std::string_view property, std::string_view component) const;

struct CommitRequest {
    std::string object, property;
    DocumentValue value;   // the whole new value, of the stored type
    Time time;             // sequence time
};
// Records an edit of a driven property at the time in one change: each component that the index animates and whose
// number differs from the one value() shows is keyed through key_property() in the index's sequence (an empty sequence
// creates one); each other component whose number differs from the stored one is written to the stored value. Equal
// numbers change nothing. Refuses with key_property()'s reasons, in its order.
AnimationEdit commit_value(const Document& document, const AnimationIndex& index, const CommitRequest& request);
```

`key_property()`'s naming follows Decision 31; update its header paragraph ("the first sequence of a document of two
objects is "Sequence 1"").

- [ ] **Step 1: Write the failing tests** (`tests/animation_test.cpp`):

```cpp
{"commit_keys_changed_animated_components_and_stores_the_rest", [] {
    Document document;
    document.apply(Change().create("cube-1", "cube", {{"transform", Transform{}}}));
    document.apply(key_property(document, {"cube-1", "transform", {"translation.x"}, Transform{}, Time{0}}).change);
    AnimationIndex index(document, document.roots().back());
    const auto at48 = *frame_time(48, {24, 1});
    Transform moved;
    moved.translation = {4, 5, 0};
    const auto edit = commit_value(document, index, {"cube-1", "transform", moved, at48});
    check(edit.refusal.empty(), "refused");
    const auto inverse = document.apply(edit.change);
    const auto& stored = std::get<Transform>(*document.get("cube-1", "transform"));
    check(stored.translation.y == 5 && stored.translation.x == 0, "y was not stored, or x was");
    check(std::get<Transform>(*index.value(at48, "cube-1", "transform")).translation.x == 4, "x was not keyed");
    check(std::get<Transform>(*index.value(Time{0}, "cube-1", "transform")).translation.x == 0, "the first key moved");
    document.apply(inverse);
    check(std::get<Transform>(*document.get("cube-1", "transform")) == Transform{}, "the inverse is not exact");
}},
{"commit_of_the_shown_value_changes_nothing", [] {
    // cube-1 keyed at frames 0 (x = 0) and 48 (x = 4): committing value(at 24) gives an empty change
    check(commit_value(document, index, {"cube-1", "transform", *index.value(at24, "cube-1", "transform"),
        at24}).change.empty(), "an unchanged value changed the document");
}},
{"commit_refuses_in_key_propertys_order", [] {
    check(commit_value(document, index, {"gone", "transform", Transform{}, Time{0}}).refusal ==
        "The object does not exist.", "missing object");
    check(commit_value(document, index, {"cube-1", "transform", DocumentColor{}, Time{0}}).refusal ==
        "The component does not fit the property.", "wrong type");
    Transform bad;
    bad.scale.z = std::nan("");
    check(commit_value(document, index, {"cube-1", "transform", bad, Time{0}}).refusal ==
        "A value must be a finite number.", "NaN");
    check(commit_value(document, index, {"cube-1", "transform", Transform{}, Time{time_limit + 1}}).refusal ==
        "A time must lie within about 74 days of zero.", "time");
    check(commit_value(document, index, {"cube-1", "transform", Transform{}, Time{time_limit}}).refusal.empty(),
        "the limit itself was refused");
}},
{"value_and_animates_read_one_sequence", [] {
    // a channel on a muted track and one in another sequence animate nothing and leave value() stored
    check(!index.animates("cube-1", "transform", "translation.y"), "a muted channel animates");
    check(*index.value(Time{0}, "cube-1", "transform") == *document.get("cube-1", "transform"), "value");
    check(!index.value(Time{0}, "cube-1", "missing"), "a missing property has a value");
}},
{"new_animation_objects_are_named_per_type", [] {
    // two cubes, then key_property: "Sequence 1", "Track 1", "Clip 1"; the IDs still probe from size + 1
    check(name(document, "sequence-3") == "Sequence 1" && name(document, "track-4") == "Track 1" &&
        name(document, "clip-5") == "Clip 1", "names counted the document's size");
}},
{"time_at_rounds_to_the_nearest_flick", [] {
    check(time_at(24, {24, 1}) == Time{flicks_per_second} && time_at(-1, {24, 1}) == Time{-flicks_per_second / 24},
        "whole frames");
    check(*time_at(0.5, {30000, 1001}) == Time{11'771'760}, "an inexact half frame did not round");
    check(!time_at(std::nan(""), {24, 1}) && !time_at(1, {0, 1}) && !time_at(1e20, {24, 1}), "invalid input");
}},
```

(`11'771'760` is half of one 29.97 fps frame, 705,600,000 × 1001 / 30000 = 23,543,520 flicks, exactly.)

- [ ] **Step 2: Confirm the failure.** Run `"$CM" --build build-dawn --config Release --target animation_test --
  -v:minimal`. Expected: compile errors on `commit_value`, `CommitRequest`, `time_at`, `value` and `animates`.

- [ ] **Step 3: Implement** the produced signatures. `value()` and `animates()` find the object's channels through
  `Document::referrers()` as `key_property()` does, so their cost follows the object's channels. `commit_value()`
  lists the changed animated components into one `KeyRequest` (`sequence = index.sequence()`) and appends one `Set` of
  the stored value with the changed unanimated components.

- [ ] **Step 4: Verify.**
  - Run: `"$CT" --test-dir build-dawn -C Release -R "^animation$" --output-on-failure`, then `VERIFY` and `VERIFY_DAWN`.
  - Expected: PASS. The studio check's "Animation" step reads names only through IDs, so it passes unchanged.

- [ ] **Step 5: Commit.** `git commit -m "animation: commit an edit of a driven value as keys and stored writes"`

---

### Task 2: Structure builders: sequences, tracks, clips, split, delete

**Files:** Create `core/animation/include/rmlui_visual/animation_edits.hpp`, `core/animation/src/structure_edits.cpp`;
modify `core/animation/CMakeLists.txt`, `tests/animation_test.cpp`.

**Interfaces:**
- Consumes: `AnimationEdit`, the schema names in `animation.hpp`, `exact()`, `within_time_limit()`, Decision 31's names.
- Produces (`animation_edits.hpp`, which includes `animation.hpp`). Every builder is a pure function of the document,
  returns an empty change with the first reason that applies, and its change passes `Document::apply` with an exact
  inverse.

```cpp
// A root sequence of 24 fps over frames 1 to 250 (Blender's defaults) with one animation track. An empty or blank
// name is "Sequence N".
AnimationEdit add_sequence(const Document& document, std::string_view name = {});
AnimationEdit set_sequence_range(const Document& document, std::string_view sequence, Time start, Time duration);
// Keeps every time in flicks; nothing is retimed.
AnimationEdit set_sequence_rate(const Document& document, std::string_view sequence, FrameRate rate);
// Appended last, of kind "animation". An empty or blank name is "Track N".
AnimationEdit add_track(const Document& document, std::string_view sequence, std::string_view name = {});
AnimationEdit set_tracks_mute(const Document& document, const std::vector<std::string>& tracks, bool mute);
// Named "Clip N", offset 0. Without room on the track it goes on a new track right after it (Blender's NLA).
AnimationEdit add_clip(const Document& document, std::string_view track, Time start, Time duration);
// Each clip gets the range, and the offset when one is given. The result is judged as a whole, so clips that trade
// places on one track are accepted when the end state has no overlap.
struct ClipRange {
    std::string clip;
    Time start, duration;
    std::optional<Time> offset;
};
AnimationEdit set_clip_ranges(const Document& document, const std::vector<ClipRange>& ranges);
AnimationEdit split_clip(const Document& document, std::string_view clip, Time time);
// Decision 34.
AnimationEdit delete_items(const Document& document, const std::vector<std::string>& items);
```

**Refusals** (each builder uses those that apply, in this order): "The sequence does not exist.", "The track does not
exist.", "The clip does not exist.", "Select a track.", "Select a clip.", "Select a key, clip or track.", "The item does
not exist.", "A time must lie within about 74 days of zero." (start, duration, offset and end), "A duration must be
longer than zero.", "A frame rate must give whole flicks per frame.", "Clips on one track cannot overlap.", "The time
must lie inside the clip."

- [ ] **Step 1: Write the failing tests:**

```cpp
{"add_sequence_holds_one_animation_track", [] {
    Document document;
    const auto edit = add_sequence(document);
    document.apply(edit.change);
    const auto sequence = document.roots().front();
    check(name(document, sequence) == "Sequence 1" && document.children(sequence).size() == 1, "shape");
    check(time_of(document, sequence, duration_property) == *frame_time(240, {24, 1}), "range");
    check(string_of(document, document.children(sequence)[0], kind_property) == animation_track_kind, "kind");
}},
{"structure_edits_refuse_at_the_time_limit", [] {
    check(set_sequence_range(document, sequence, Time{-time_limit}, Time{time_limit}).refusal.empty(), "limit");
    check(set_sequence_range(document, sequence, Time{0}, Time{time_limit + 1}).refusal ==
        "A time must lie within about 74 days of zero.", "beyond");
    check(add_clip(document, track, Time{time_limit - 10}, Time{20}).refusal ==
        "A time must lie within about 74 days of zero.", "an end beyond the limit");
    check(set_sequence_range(document, sequence, Time{0}, Time{0}).refusal == "A duration must be longer than zero.",
        "zero duration");
    check(set_sequence_rate(document, sequence, {7, 1}).refusal == "A frame rate must give whole flicks per frame.",
        "inexact");
}},
{"clips_on_one_track_cannot_overlap", [] {
    // clip A [0, 48), clip B [48, 96) on one track
    check(add_clip(document, track, *frame_time(40, rate), *frame_time(10, rate)).change.edits().size() == 2,
        "an overlap did not go on a new track");
    check(set_clip_ranges(document, {{a, f(48), f(48)}, {b, f(0), f(48)}}).refusal.empty(), "a swap was refused");
    check(add_clip(document, track, f(-48), f(48)).refusal.empty(), "a negative start was refused");
}},
{"split_keeps_every_value", [] {
    // a clip with offset 12 frames and keys at content frames 0, 30 and 60; split at sequence frame 25
    const auto before = sample(document, sequence, -10, 120);   // index values at every frame
    document.apply(split_clip(document, clip, f(25)).change);
    check(sample(document, sequence, -10, 120) == before, "the split changed a value");
    check(split_clip(document, clip, start_of(clip)).refusal == "The time must lie inside the clip.", "edge");
}},
{"delete_carries_and_drops_empty_channels", [] {
    // delete {clip-x, key-of-clip-x, the only key of channel-y}: clip-x goes with its subtree, channel-y with its key
    check(!document.contains(channel_y) && document.contains(clip_of_y), "channel or clip");
    check(delete_items(document, {"cube-1"}).refusal == "The item does not exist.", "a cube");
    check(delete_items(document, {}).refusal == "Select a key, clip or track.", "empty");
}},
```

`sample`, `name`, `time_of`, `string_of` and `f` are file-local helpers of the test.

- [ ] **Step 2: Confirm the failure.** Compile errors: `animation_edits.hpp` does not exist.
- [ ] **Step 3: Implement** as produced.
- [ ] **Step 4: Verify.** The `animation` test, then `VERIFY` and `VERIFY_DAWN`.
- [ ] **Step 5: Commit.** `git commit -m "animation: change builders for sequences, tracks and clips"`

---

### Task 3: Key builders and adjacent key times

**Files:** Modify `core/animation/include/rmlui_visual/animation_edits.hpp`, `core/animation/CMakeLists.txt`; create
`core/animation/src/key_edits.cpp`; modify `tests/animation_test.cpp`.

**Interfaces:**
- Consumes: Task 2's header and conventions; `parse_interpolation()`.
- Produces:

```cpp
// A key at the channel's content time; an existing key at that exact time gets the value and keeps its
// interpolation and handles.
AnimationEdit insert_key(const Document& document, std::string_view channel, Time time, double value,
    Interpolation interpolation = Interpolation::Bezier);
struct KeyTime {
    std::string key;
    Time time;   // clip-content time
};
AnimationEdit set_key_times(const Document& document, const std::vector<KeyTime>& times);
AnimationEdit set_key_values(const Document& document, const std::vector<std::string>& keys, double value);
// Decision 33 for bezier.
AnimationEdit set_key_interpolation(const Document& document, const std::vector<std::string>& keys,
    Interpolation interpolation);
AnimationEdit set_key_handles(const Document& document, const std::vector<std::string>& keys, Time left_time,
    Time right_time, double left_value, double right_value);
// The nearest key time of the sequence strictly after (forward) or before the time, in sequence time: each clip's
// keys mapped through its start and offset, every animation track included. Nothing when there is none.
std::optional<Time> adjacent_key_time(const Document& document, std::string_view sequence, Time time, bool forward);
```

**Refusals:** "Select a key.", "The key does not exist.", "The channel does not exist.", "A time must lie within about
74 days of zero.", "A value must be a finite number.", "The left handle must lie before its key and the right handle
after it."

- [ ] **Step 1: Write the failing tests:**

```cpp
{"insert_replaces_at_an_equal_time", [] {
    document.apply(insert_key(document, channel, f(24), 1).change);
    document.apply(insert_key(document, channel, f(24), 3, Interpolation::Constant).change);
    check(keys_of(document, channel).size() == 1 && value_of(document, keys_of(document, channel)[0]) == 3 &&
        interpolation_of(document, keys_of(document, channel)[0]) == "linear", "a second key, or it lost linear");
}},
{"bezier_gets_flat_third_handles", [] {
    // keys k0, k1, k2 at content frames 0, 24 and 72, all linear with zero handles
    document.apply(set_key_interpolation(document, {k1}, Interpolation::Bezier).change);
    check(time_of(document, k1, left_time_property) == Time{-f(24).flicks / 3} &&
        time_of(document, k1, right_time_property) == Time{f(48).flicks / 3}, "k1's handles");
    check(time_of(document, k2, left_time_property) == Time{-f(48).flicks / 3}, "the next key's left handle");
    check(double_of(document, k1, left_value_property) == 0 && double_of(document, k1, right_value_property) == 0,
        "not flat");
    document.apply(set_key_handles(document, {k1}, Time{-5}, Time{7}, 1, -1).change);
    document.apply(set_key_interpolation(document, {k1}, Interpolation::Linear).change);
    document.apply(set_key_interpolation(document, {k1}, Interpolation::Bezier).change);
    check(time_of(document, k1, right_time_property) == Time{7}, "handles set earlier were replaced");
}},
{"key_edits_refuse_at_the_time_limit", [] {
    check(set_key_times(document, {{k0, Time{time_limit + 1}}}).refusal ==
        "A time must lie within about 74 days of zero.", "time");
    check(set_key_times(document, {{k0, Time{-time_limit}}}).refusal.empty(), "the negative limit");
    check(set_key_values(document, {k0}, INFINITY).refusal == "A value must be a finite number.", "value");
    check(set_key_handles(document, {k0}, Time{1}, Time{0}, 0, 0).refusal ==
        "The left handle must lie before its key and the right handle after it.", "handles");
    check(set_key_values(document, {}, 1).refusal == "Select a key." &&
        set_key_values(document, {"clip-1"}, 1).refusal == "The key does not exist.", "targets");
}},
{"adjacent_key_times_map_through_clips", [] {
    // a clip starting at frame 10 with offset 4 holds a key at content frame 6: sequence frame 12
    check(adjacent_key_time(document, sequence, f(0), true) == f(12) &&
        !adjacent_key_time(document, sequence, f(12), true) &&
        adjacent_key_time(document, sequence, f(20), false) == f(12), "neighbors");
}},
```

- [ ] **Step 2: Confirm the failure.** Compile errors on the new builders.
- [ ] **Step 3: Implement** as produced.
- [ ] **Step 4: Verify.** The `animation` test, then `VERIFY` and `VERIFY_DAWN`.
- [ ] **Step 5: Commit.** `git commit -m "animation: change builders for keys and the nearest key time"`

---

### Task 4: Spatial object types in the scene and Properties

**Files:**
- Modify: `core/module/include/rmlui_visual/object_types.hpp`, `core/module/src/object_types.cpp`,
  `core/module/include/rmlui_visual/module.hpp` (a comment: the `std::logic_error` of `evaluated_view()` can escape
  through RmlUi's event dispatch when a module calls it from an event handler, so such a handler guards it);
  `modules/scene/include/rmlui_visual/scene.hpp` (the operator comment table), `modules/scene/src/scene.cpp`;
  `modules/inspector/include/rmlui_visual/inspector.hpp`, `modules/inspector/src/inspector_model.cpp`,
  `modules/inspector/src/properties_pane.cpp`.
- Test: `tests/module_test.cpp`, `tests/scene_test.cpp`, `tests/inspector_test.cpp` (convert
  `fields_cost_what_the_selection_holds` to `tests/cost.hpp`'s `constant_cost()`: it is the first task of this plan
  that touches the file, F1a ruling R18).

**Interfaces:**
- Consumes: `ObjectTypeInfo{label, outliner}`, `ObjectTypes`, the scene's memoized polls (their key gains the
  registry's revision wherever the poll now reads `spatial`), `property_fields`, `commit_property`.
- Produces:

```cpp
struct ObjectTypeInfo {
    std::string label;
    bool outliner = true;
    // Whether objects of the type have a place in the scene: a transform, a color and a parent that the scene's
    // operators, Properties and a viewport act on.
    bool spatial = true;
};
// ObjectTypes
bool spatial(std::string_view type) const;   // true for an unregistered type

// inspector.hpp: a trailing types parameter; null treats every type as spatial
std::vector<PropertyField> property_fields(const EvaluatedView& view, const Selection& selection,
    const Translate* translate = nullptr, const ObjectTypes* types = nullptr);
OperatorResult commit_property(OperatorRegistry& operators, const EvaluatedView& view, const Selection& selection,
    std::string_view control, std::string_view draft, const Translate* translate = nullptr,
    const ObjectTypes* types = nullptr);
```

The scene and the Properties pane read `context.types`. Decision 5 gives every rule and reason.

- [ ] **Step 1: Write the failing tests:**

```cpp
// scene_test.cpp; the fixture registers {"sequence", {"Sequence", true, false}} in a lent ObjectTypes
void spatial_operators_skip_or_refuse_other_types() {
    Fixture f(true, nullptr, true, &types);
    f.add(1);
    f.document.apply(Change().create("sequence-1", "sequence"));
    f.selection.replace({"cube-1", "sequence-1"});
    check(bool(f.operators.run(set_color_operator, {{"color", DocumentColor{1, 0, 0, 1}}})), "Set Color refused");
    check(!f.document.get("sequence-1", object_color_property), "the sequence got a color");
    check(f.operators.run(set_transform_operator, {{"object", std::string("sequence-1")},
        {"transform", Transform{}}}).reason == "The object has no transform.", "transform");
    check(f.operators.run(set_color_operator, {{"object", std::string("sequence-1")},
        {"color", DocumentColor{}}}).reason == "The object has no color.", "color");
    check(f.operators.run(set_parent_operator, {{"object", std::string("cube-1")},
        {"parent", std::string("sequence-1")}}).reason == "Only scene objects can be parents.", "parent");
    check(f.operators.run(set_parent_operator, {{"object", std::string("sequence-1")},
        {"parent", std::string("cube-1")}}).reason == "Only scene objects can be parented.", "child");
    f.selection.select("sequence-1");
    check(f.operators.poll(set_color_operator).reason == "Select an object.", "a lone sequence");
    check(bool(f.operators.run(delete_object_operator)) && !f.document.contains("sequence-1"), "Delete");
}
// inspector_test.cpp
void properties_show_spatial_fields_for_spatial_objects() {
    // a selection of only sequence-1 shows the name alone; cube-1 + sequence-1 shows the transform and color of cube-1;
    // a Location X commit over both writes cube-1 alone, as one step
    check(property_fields(f.view, sequence_only, nullptr, &types).size() == 1, "a sequence shows transform fields");
    check(bool(commit_property(f.operators, f.view, both, "inspector-location-x", "2", nullptr, &types)) &&
        !f.document.get("sequence-1", object_transform_property), "the commit wrote the sequence");
}
// module_test.cpp
{"unregistered_types_are_spatial", [] {
    ObjectTypes types;
    types.add("sequence", {"Sequence", true, false});
    check(types.spatial("cube") && !types.spatial("sequence"), "spatial");
}},
```

- [ ] **Step 2: Confirm the failure.** Compile errors on `spatial` and the new parameters.
- [ ] **Step 3: Implement** as produced, and convert `fields_cost_what_the_selection_holds`.
- [ ] **Step 4: Verify.** Run `VERIFY`, `VERIFY_DAWN` and the studio check five times. The studio's version 2 fixture
  step still selects key-1 with Location fields: no type in that studio is registered non-spatial until Task 16.
- [ ] **Step 5: Commit.** `git commit -m "module, scene, inspector: spatial object types"`

---

### Task 5: `TimeAxis` in `model`

**Files:** Create `core/model/include/rmlui_visual/time_axis.hpp`, `core/model/src/time_axis.cpp`,
`tests/time_axis_test.cpp`; modify `core/model/CMakeLists.txt`, `tests/CMakeLists.txt` (`time_axis`, top level,
links `rmlui_visual::model`).

**Interfaces:**
- Produces (installed, an addition; `TimelineAxis` in `media_widgets.hpp` stays):

```cpp
struct TimeTick {
    double frame = 0;
    bool major = false;
};
// A horizontal frame axis in dp: frame first_frame sits at x = left, and one dp spans frames_per_dp frames.
struct TimeAxis {
    double first_frame = 0, frames_per_dp = 1;
    float left = 0, width = 0;
    float x(double frame) const;
    double frame_at(float x) const;
    // Divides frames_per_dp by the factor, keeping frame_at(x). A factor that is not positive and finite changes nothing.
    void zoom_at(float x, double factor);
    // Moves the axis by a distance in dp: a positive distance shows later frames.
    void scroll(float dp);
    // Decision 29's ticks for the frames from frame_at(left) to frame_at(left + width), in order.
    std::vector<TimeTick> ticks(float min_spacing_dp, double frames_per_second) const;
};
```

- [ ] **Step 1: Write the failing tests** (`tests/time_axis_test.cpp`):

```cpp
{"x_and_frame_at_invert", [] {
    TimeAxis axis{10, 0.5, 100, 400};
    check(axis.x(10) == 100 && axis.x(12) == 104 && axis.frame_at(104) == 12, "mapping");
}},
{"zoom_keeps_the_frame_under_the_point", [] {
    TimeAxis axis{0, 1, 0, 400};
    const auto before = axis.frame_at(150);
    axis.zoom_at(150, 2);
    check(axis.frame_at(150) == before && axis.frames_per_dp == 0.5, "zoom");
    axis.zoom_at(150, 0);
    axis.zoom_at(150, std::nan(""));
    check(axis.frames_per_dp == 0.5, "an invalid factor changed the axis");
    axis.scroll(20);
    check(axis.first_frame == 10, "scroll");
}},
{"ticks_step_through_frames_seconds_and_minutes", [] {
    TimeAxis axis{0, 0.25, 0, 100};                       // 25 frames visible
    auto ticks = axis.ticks(8, 24);                      // 1 frame = 4 dp < 8, 2 frames = 8 dp
    check(ticks.front().frame == 0 && ticks[1].frame == 2 && ticks.front().major && !ticks[1].major &&
        ticks[5].major && ticks[5].frame == 10, "frame steps");
    axis.frames_per_dp = 2;                              // 10 frames = 5 dp; 1 s = 12 dp
    check(axis.ticks(8, 24)[1].frame == 24, "seconds");
    axis.frames_per_dp = 1000;                           // minutes
    check(axis.ticks(8, 24)[1].frame == 24 * 60 * 10, "minutes");  // 5 minutes = 7.2 dp < 8, 10 minutes = 14.4 dp
    check(TimeAxis{0, 1, 0, 0}.ticks(8, 24).size() <= 1, "an empty width");
}},
```

- [ ] **Step 2: Confirm the failure.** Configure `build`, then build `time_axis_test`: compile errors.
- [ ] **Step 3: Implement** as produced.
- [ ] **Step 4: Verify.** `VERIFY` (22 tests in `build`) and `VERIFY_DAWN`.
- [ ] **Step 5: Commit.** `git commit -m "model: a time axis with frame, second and minute ticks"`

---

### Task 6: Scrubber colors

**Files:** Modify `core/workbench/src/media_widgets.cpp`, `examples/workbench.cpp` (a scrubber check in `verify()`).

**Interfaces:**
- Consumes: `append_timeline_scrubber()`, `update_timeline_scrubber()`, `Workbench::theme_color()`,
  `set_color_theme()` with the built-in dark and light themes.
- Produces: the scrubber draws the colors of Decision 28, read from its element's `--vscode-*` variables when it
  renders, so a theme change shows in the next frame. Literal colors leave `media_widgets.cpp`.

- [ ] **Step 1: Write the failing check** (`examples/workbench.cpp`, a function `verify_scrubber()` called from `run()`'s
  check path): mount a scrubber of 100 frames at position 50 in a pane, draw, and for the dark and then the light
  built-in theme read the pixels at the range's middle and the handle's center:

```cpp
check(near(pixel_at(range_center), theme_color("scrollbarSlider.activeBackground"), 2),
    "Scrubber: the range does not read scrollbarSlider.activeBackground");
check(near(pixel_at(handle_center), theme_color("foreground"), 2), "Scrubber: the handle does not read foreground");
// disabled: options.enabled = false, update, draw
check(near(pixel_at(range_center), theme_color("scrollbarSlider.background"), 2),
    "Scrubber: a disabled range does not read scrollbarSlider.background");
```

  Translucent theme colors are compared after blending over the pane's background, as the canvas check does.
- [ ] **Step 2: Confirm the failure.** `./build/Release/rmlui_visual_example.exe $F --check` fails with "Scrubber: the
  range does not read scrollbarSlider.activeBackground".
- [ ] **Step 3: Implement** the reads in `media_widgets.cpp`; the handle reads `--vscode-focusBorder` while the
  scrubber has focus.
- [ ] **Step 4: Verify.** `VERIFY` and `VERIFY_DAWN`.
- [ ] **Step 5: Commit.** `git commit -m "workbench: the timeline scrubber draws theme colors"`

---

### Task 7: `PropertyKind::Time`, field key states and icons

**Files:**
- Modify: `core/workbench/include/rmlui_visual/property_panel.hpp`, `core/workbench/src/property_panel.cpp`,
  `third_party/material-symbols/icons.txt`, `third_party/material-symbols/MaterialSymbolsOutlined-subset.ttf` and
  `codepoints.txt` (generated by `uv run tools/material_symbols/subset.py` and committed; the build never runs the
  generator, and `core/model/CMakeLists.txt` builds the icon table from `codepoints.txt` at configure time, so no
  source changes), `third_party/material-symbols/README.md` only if a fallback glyph was taken (it lists none today;
  the pinned commit stays `10ecc14790612ca8fd164e3f4ffe9c16fc50d5b7`). `third_party/material-symbols/LICENSE` and
  `cmake/InstallNotices.cmake`, which installs it, stay as they are: the glyphs come from the same pinned commit under
  the same Apache-2.0 notice; the step checks that `InstallNotices.cmake` still names that file.
- Test: `tests/property_panel_test.cpp`, `tests/icons_test.cpp`.

**Interfaces:**
- Produces (installed: `property_panel.hpp` ships with `rmlui_visual::workbench`; Global Constraints' "Source changes
  for hosts" lists which of these need a migration bullet):

```cpp
enum class PropertyKind { Text, Integer, Real, Boolean, Choice, Vector, Color, Time };
// Decision 26.
enum class PropertyKeyState { None, Unkeyed, Animated, Keyed };
struct PropertyFrameRate {
    std::int64_t numerator = 24, denominator = 1;
};
// Flicks per second, as rmlui_visual::flicks_per_second in operators, which the workbench does not include.
inline constexpr std::int64_t property_flicks_per_second = 705'600'000;

struct PropertyComponent {
    std::string suffix, label, draft, placeholder;
    PropertyKeyState key = PropertyKeyState::None;               // trailing
};
struct PropertyField {
    // ... existing members unchanged, then:
    PropertyFrameRate frame_rate;                                // Time only
    PropertyKeyState key = PropertyKeyState::None;               // trailing
};
// The draft of a Time field: the frame of the flicks at the rate with up to three decimals, trailing zeros and a
// trailing point removed, "-0" written as "0". An empty string for a rate whose parts are not both positive.
std::string time_draft(std::int64_t flicks, PropertyFrameRate rate);
```

  `validate_property()` for a Time field returns `std::int64_t` flicks (Decision 27). The markup writes the key button
  of Decision 26 after the field's input (or the component's) and a Time field as a numeric input.
- Icons: `diamond`, `skip_previous`, `skip_next`, `repeat`, or their recorded fallbacks (Decision 30), named once as
  `inline constexpr` glyph constants: `property_key_icon` in `property_panel.cpp` (private) and the timeline's
  transport glyphs in Task 13.

- [ ] **Step 1: Write the failing tests:**

```cpp
// property_panel_test.cpp
{"time_fields_draft_frames_and_validate_flicks", [] {
    check(time_draft(705'600'000, {24, 1}) == "24" && time_draft(705'600'000 / 48, {24, 1}) == "0.5" &&
        time_draft(-1, {24, 1}) == "0" && time_draft(1, {0, 1}).empty(), "drafts");
    PropertyField field{"t", "Time", "", PropertyKind::Time};
    field.frame_rate = {30000, 1001};
    check(std::get<std::int64_t>(*validate_property(field, "1").value) == 23'543'520, "one frame at 29.97");
    check(!validate_property(field, "nan") && !validate_property(field, "1e30"), "invalid frames");
}},
{"key_buttons_follow_the_key_state", [] {
    PropertyField color{"inspector-color", "Color", "#FF0000FF", PropertyKind::Color};
    color.key = PropertyKeyState::Keyed;
    const auto markup = property_field_markup(color);
    check(markup.find("id=\"inspector-color-key\"") != std::string::npos &&
        markup.find("property-keyed") != std::string::npos, "keyed button");
    PropertyField location{"inspector-location", "Location", "", PropertyKind::Vector};
    location.components = {{"x", "X", "0", ""}, {"y", "Y", "0", ""}};
    location.components[0].key = PropertyKeyState::Animated;
    location.components[1].key = PropertyKeyState::Unkeyed;
    const auto vector = property_field_markup(location);
    check(vector.find("id=\"inspector-location-x-key\"") != std::string::npos &&
        vector.find("id=\"inspector-location-y-key\"") != std::string::npos &&
        vector.find("property-animated") != std::string::npos && vector.find("id=\"inspector-location-key\"") ==
        std::string::npos, "component buttons");
    check(property_field_markup(PropertyField{"n", "Name", "A"}).find("-key\"") == std::string::npos, "None");
}},
// icons_test.cpp
// The names this task added (recorded fallbacks substituted) join the "known names" case's loop of host icon names,
// and a new case checks that labels now treat them as icons.
{"timeline icons", [] {
    for (const char* name : {"diamond", "skip_previous", "skip_next", "repeat"})
        check(icon_codepoint(name).has_value(), "an icon of the timeline is missing");
    check(strip_icons("$(repeat) Loop") == "Loop", "a new name is not an icon in labels");
}},
```

  (`23'543'520` is `std::llround(705'600'000.0 * 1001 / 30000)`.)
- [ ] **Step 2: Confirm the failure.** Compile errors on `PropertyKind::Time`, `PropertyKeyState` and `time_draft`.
- [ ] **Step 3: Regenerate the icon subset.** The build never runs the generator; its outputs are committed.
  - Download the three files that `third_party/material-symbols/README.md` lists, from the pinned commit
    `10ecc14790612ca8fd164e3f4ffe9c16fc50d5b7` (no other commit, no version bump), into a new empty directory in the
    session scratchpad.
  - Add `diamond`, `skip_previous`, `skip_next` and `repeat` to `third_party/material-symbols/icons.txt`.
  - Run, from the repository root: `uv run tools/material_symbols/subset.py <that directory>`.
  - If it exits with "Not in the codepoints file: <names>", replace each missing name by the next fallback of
    Decision 30 and run it again, until it exits 0. Record each substitution in the commit message and the ledger, and
    use the substituted names in the tests and the glyph constants.
  - Confirm that `cmake/InstallNotices.cmake` still installs `third_party/material-symbols/LICENSE` and that the
    downloaded `LICENSE` is byte-identical to the committed one; neither file changes.
- [ ] **Step 4: Implement** the panel additions.
- [ ] **Step 5: Verify.** `VERIFY` and `VERIFY_DAWN` (re-run CMake's configure for both trees first, because the
  icon table is built from `codepoints.txt` at configure time).
- [ ] **Step 6: Commit.** Two commits: `git commit -m "icons: key, skip and repeat glyphs"` (`icons.txt`, the
  regenerated subset and `codepoints.txt`, and `icons_test.cpp`), then
  `git commit -m "workbench: time fields and key buttons in the property panel"`.

---

### Task 8: `modules/timeline`: types, the provider and the commit operators

**Step 0:** merge lanes A, S and W (M1) into `creative-f1`, then run `VERIFY`, `VERIFY_DAWN` and the studio check five
times. Commit any reconciliation separately as `build: reconcile the animation, scene and workbench branches`.

**Files:**
- Create: `modules/timeline/CMakeLists.txt` (static `rmlui_visual_timeline`, alias `rmlui_visual::timeline`, PUBLIC
  `rmlui_visual::module rmlui_visual::scene rmlui_visual::animation rmlui_visual::canvas`, PRIVATE `RmlUi::Core`,
  `/utf-8`, PIC), `modules/timeline/include/rmlui_visual/timeline.hpp`, `modules/timeline/src/timeline_module.cpp`,
  `modules/timeline/src/timeline_operators.cpp`, `modules/timeline/src/timeline_operators.hpp` (private),
  `tests/timeline_test.cpp`.
- Modify: `CMakeLists.txt` (`add_subdirectory(modules/timeline)` under `RMLUI_VISUAL_BUILD_MODULES`),
  `cmake/CheckBoundaries.cmake` (the map entry), `tests/CMakeLists.txt` (`timeline`, MODULES, linking
  `rmlui_visual::timeline rmlui_visual::inspector glfw OpenGL::GL RmlUi::Core`, with the test font definition and
  `core/canvas/src` on the include path, as `canvas_test`).

**Interfaces:**
- Consumes: `commit_value()`, `key_property()`, `AnimationIndex`, `animation_provider()` (Tasks 1 and F1a);
  `ObjectTypeInfo::spatial` (Task 4); `ModuleContext`, `evaluated_view()`, `RefusalQueue`, `run_guarded()`.
- Produces (`timeline.hpp`; later tasks add to it):

```cpp
inline constexpr auto timeline_module_id = "timeline";
inline constexpr auto key_property_operator = "animation.key_property";
inline constexpr auto animated_transform_operator = "animation.set_transform";
inline constexpr auto animated_color_operator = "animation.set_color";

struct TimelineOptions {
    // Seconds on a monotonic clock. Empty: std::chrono::steady_clock.
    std::function<double()> clock;
};

class TimelineModule final : public Module {
    struct Impl;
    std::unique_ptr<Impl> impl_;
public:
    explicit TimelineModule(TimelineOptions options = {});
    ~TimelineModule() override;
    std::string_view id() const override;              // "timeline"
    void attach(ModuleContext& context) override;
    void detach(ModuleContext& context) override;
    bool tick(ModuleContext& context) override;
    // The current sequence (Decision 9); empty without one.
    const std::string& sequence() const;
    // The next refused or failed run of the timeline's own input, once, oldest first.
    std::optional<OperatorResult> take_refusal();
};
```

- On attach: registers the types `sequence` {"Sequence", shown, not spatial} and `track`, `clip`, `channel`, `key`
  (hidden, not spatial) in `context.types` (std::invalid_argument when one is taken; a throwing attach registers
  nothing); builds the index on the current sequence and adds `animation_provider(index)` to the lent view (or its
  fallback) with `commit_operator` returning `animated_transform_operator` for `transform`, `animated_color_operator`
  for `color` and "" otherwise, and `key_operator = key_property_operator`; registers the three operators below.
  Detach removes all of it. `commit_operator` is a pure lookup with no side effect (Decision 11); the seek of a
  paused transport on a commit operator's run arrives with the transport in Task 10.
- Operators (schemas in the spec's table):
  - `animation.set_transform`: "object" String required, "transform" Transform required, "time" Time required,
    "gesture" Integer; execute and poll through `commit_value()`; merge key `animation.set_transform:<gesture>`.
  - `animation.set_color`: "object", "color" Color, "time", all required.
  - `animation.key_property`: "object" String, "property" String required, "component" String, "time" Time required.
    Without "object" it keys the spatial members of the object selection (Decision 35); the value is
    `index.value(time, ...)`; refuses with `key_property()`'s reasons and "Select an object to key.".

- [ ] **Step 1: Write the failing tests** (`tests/timeline_test.cpp`; a `Fixture` like `scene_test`'s with an
  `ObjectTypes`, an `EvaluatedView view{document}` lent as `context.evaluated`, the scene and the timeline attached):

```cpp
void attach_registers_types_and_the_provider() {
    Fixture f;
    const auto* sequence = f.types.find("sequence");
    check(sequence && sequence->outliner && !sequence->spatial && !f.types.shown("key") && !f.types.spatial("key"),
        "types");
    f.add_cube_keyed_at({0, 0}, {48, 4});              // key_property through the operator, two runs
    const auto* driver = f.view.driver("cube-1", object_transform_property);
    check(driver && driver->commit_operator("transform") == "animation.set_transform" &&
        driver->commit_operator("name").empty() && f.view.keying()->key_operator == "animation.key_property", "provider");
    f.timeline.detach(f.context);
    check(!f.types.find("sequence") && !f.view.driver("cube-1", object_transform_property), "detach left something");
    f.timeline.attach(f.context);
}
void driven_commits_key_through_the_timeline() {
    Fixture f;
    f.add_cube_keyed_at({0, 0}, {48, 4});
    f.view.set_time(f.frame(24));
    f.selection.select("cube-1");
    const auto steps = f.undo_steps();
    check(bool(commit_property(f.operators, f.view, f.selection, "inspector-location-x", "1", nullptr, &f.types)),
        "the driven commit was refused");
    check(f.shown_x(24) == 1 && f.shown_x(48) == 4 && f.undo_steps() == steps + 1, "not one key at frame 24");
    check(bool(commit_property(f.operators, f.view, f.selection, "inspector-location-y", "3", nullptr, &f.types)) &&
        f.stored(object_transform_property).translation.y == 3 && f.key_count() == 3, "y was keyed, not stored");
    check(f.undo.undo() && f.undo.undo() && f.shown_x(24) == 2, "undo");
}
void a_group_of_commits_never_stops_halfway() {
    Fixture f;
    f.add(2);                                          // two plain cubes, no sequence
    OperatorGroup group(f.operators, "Move", "check.drag:1");
    for (const char* cube : {"cube-1", "cube-2"})
        check(bool(f.operators.run("animation.key_property", {{"object", std::string(cube)},
            {"property", std::string("transform")}, {"time", Time{0}}})), "a run was refused");
    check(f.sequences() == 1, "each run made a sequence");
}
void key_property_keys_the_selection_in_one_step() {
    Fixture f;
    f.add(2);
    f.selection.replace({"cube-1", "cube-2"});
    check(bool(f.operators.run("animation.key_property", {{"property", std::string("transform")},
        {"time", Time{0}}})) && f.sequences() == 1 && f.undo_steps() == 1, "one sequence in one step");
}
void commit_operators_declare_what_they_read() {
    // describe() of the three operators lists exactly the parameters their execute and poll read
}
void the_timeline_follows_root_sequences() {
    // a second root sequence before the first, the first deleted, a replace: sequence() follows each
}
```

- [ ] **Step 2: Confirm the failure.** Configure `build-dawn`; the build fails: `timeline.hpp` does not exist.
- [ ] **Step 3: Implement** as produced.
- [ ] **Step 4: Verify.** `"$CT" --test-dir build-dawn -C Release -R "^timeline$"`, `VERIFY`, `VERIFY_DAWN` (33 tests:
  the studio does not attach the timeline yet).
- [ ] **Step 5: Commit.** `git commit -m "timeline: a module with the animation types, provider and commit operators"`

---

### Task 9: The timeline operators and the timeline selection

**Files:** Modify `modules/timeline/include/rmlui_visual/timeline.hpp`, `modules/timeline/src/timeline_operators.cpp`
and `.hpp`, `modules/timeline/src/timeline_module.cpp`, `tests/timeline_test.cpp`.

**Interfaces:**
- Consumes: Tasks 2 and 3's builders.
- Produces: the operator ID constants of the table in "Decisions" (`add_sequence_operator`, `set_sequence_range_operator`,
  `set_sequence_rate_operator`, `add_track_operator`, `set_track_mute_operator`, `add_clip_operator`,
  `set_clip_range_operator`, `split_clip_operator`, `insert_key_operator`, `set_key_time_operator`,
  `set_key_value_operator`, `set_key_interpolation_operator`, `set_key_handles_operator`,
  `delete_timeline_items_operator`), each registered with the spec's schema, the table's title, category and
  placements, a "gesture" merge key on `clip.set_range`, `key.set_time` and `key.set_value`, and:

```cpp
// TimelineModule
// Keys, clips and tracks chosen in the timeline: view state, pruned from each change and cleared on a replace.
Selection& selection();
const Selection& selection() const;
```

  Target resolution (one helper in `timeline_operators.cpp`): the operator's ID parameter, else the members of the
  timeline selection of the operator's type, or `ActionContext::item` alone when it is not selected; then the carry rule
  (an item whose ancestor is also acted on is dropped). Sequence operators default to the current sequence ("Add a
  sequence first." without one). `key.set_interpolation`'s "interpolation" has the choices `constant`, `linear`,
  `bezier`; `key.insert`'s defaults to `bezier`.

- [ ] **Step 1: Write the failing tests:**

```cpp
void every_timeline_operator_is_one_undoable_step() {
    // for each operator of the table, one run on a prepared document: done, one undo step, undo restores
    // write_project(document) byte for byte, redo brings the result back
}
void operators_act_on_the_timeline_selection() {
    Fixture f;
    f.add_cube_keyed_at({0, 0}, {48, 4});
    f.timeline.selection().replace(f.keys());
    check(bool(f.operators.run("key.set_value", {{"value", 7.0}})) && f.key_values() == std::vector<double>{7, 7},
        "set_value on the selection");
    f.timeline.selection().clear();
    check(f.operators.run("key.set_value", {{"value", 1.0}}).reason == "Select a key.", "empty selection");
    ActionContext item;
    item.item = f.keys()[0];
    check(bool(f.operators.run("key.set_value", {{"value", 2.0}}, item)) && f.key_values()[1] == 7, "context item");
}
void delete_carries_selected_descendants() {
    // a clip and two of its keys selected: timeline.delete removes the clip once, one step
}
void the_selection_prunes_and_clears_on_replace() {
    // a deleted key leaves the selection; document.replace(Document()) empties it
}
```

- [ ] **Step 2: Confirm the failure.** Compile errors on `selection()` and the constants.
- [ ] **Step 3: Implement** as produced.
- [ ] **Step 4: Verify.** The `timeline` test, `VERIFY`, `VERIFY_DAWN`.
- [ ] **Step 5: Commit.** `git commit -m "timeline: sequence, track, clip and key operators on the timeline selection"`

---

### Task 10: Transport

**Files:** Create `modules/timeline/include/rmlui_visual/transport.hpp`, `modules/timeline/src/transport.cpp`; modify
`timeline.hpp`, `timeline_module.cpp`, `modules/timeline/CMakeLists.txt`, `tests/timeline_test.cpp`.

**Interfaces:**
- Consumes: `frame_floor()`, `frame_time()`, `exact()`, `adjacent_key_time()`, `ModuleContext::keys`/`actions`.
- Produces:

```cpp
struct SequenceRange {
    Time start, duration;
    FrameRate rate;
};
// The playhead and play state of one sequence (Decision 10). Pure: the caller passes the clock's seconds.
class Transport {
    std::optional<SequenceRange> range_;
    Time playhead_;
    bool playing_ = false, loop_ = true;
    double anchor_seconds_ = 0;
    Time anchor_time_;
public:
    // A new range keeps the playhead when it lies inside, else moves it to the start; none pauses.
    void set_range(std::optional<SequenceRange> range);
    const std::optional<SequenceRange>& range() const;
    Time playhead() const;
    bool playing() const;
    bool loop() const;
    void set_loop(bool loop);
    // False, changing nothing, without a range or for an inexact rate. From the last frame without a loop, play starts
    // at the first frame.
    bool play(double now);
    void pause();
    // Pauses and moves to the start.
    void stop();
    // Clamps into [start, start + duration); with snap, moves to the frame that holds the time unless the rate is
    // inexact, and without it to the time itself. Returns whether the playhead moved.
    bool seek(Time time, bool snap = true);
    // False for an inexact rate or no range; clamps at the ends.
    bool step(std::int64_t frames);
    bool first();
    bool last();
    // While playing: the playhead from the anchor, floored to a frame, wrapped by a loop or stopped on the last frame
    // without one. Returns whether it is still playing.
    bool advance(double now);
};

// timeline.hpp
inline constexpr auto play_pause_action = "timeline.play_pause";   // and stop_action, loop_action,
// next_frame_action, previous_frame_action, first_frame_action, last_frame_action, next_key_action,
// previous_key_action, key_transform_action, key_color_action, as the table in "Decisions"
inline constexpr auto timeline_playing_key = "timeline.playing";
inline constexpr auto timeline_loop_key = "timeline.loop";
inline constexpr auto timeline_focus_key = "timeline.focus";
inline constexpr auto timeline_has_sequence_key = "timeline.hasSequence";
// TimelineModule
const Transport& transport() const;
```

- `tick()`: advances the transport with the clock, calls `evaluated.set_time()` when the playhead moved, publishes the
  four keys, and returns `playing()`. Every playhead change made by an action also calls `set_time()` at once. A
  replace, a change of the current sequence or its range or rate calls `set_range()`; an opened project shows its
  first sequence at its start (Decision 9).
- The execute of `animation.set_transform` and `animation.set_color` (Task 8) gains Decision 11's first step: it calls
  the module's private `seek_for_edit(Time time)`, which does nothing while playing and, paused, when the playhead
  differs, calls `seek(time, false)` and `evaluated.set_time(time)` once; then it builds the change. Their polls and
  `commit_operator()` do not call it, and neither do `animation.key_property`, the `key.*` operators or the key
  actions.
- The actions of the table in "Decisions" with Decision 12's and 13's states.

- [ ] **Step 1: Write the failing tests:**

```cpp
{"playback_follows_the_clock_on_whole_frames", [] {
    Transport transport;
    transport.set_range(SequenceRange{Time{0}, *frame_time(240, {24, 1}), {24, 1}});
    check(transport.play(100), "play");
    check(transport.advance(100 + 1.5 / 24) && transport.playhead() == *frame_time(1, {24, 1}), "1.5 frames");
    check(transport.advance(100 + 10 + 2.5 / 24) && transport.playhead() == *frame_time(2, {24, 1}), "the loop");
    transport.set_loop(false);
    transport.play(0);
    check(!transport.advance(1000) && transport.playhead() == *frame_time(239, {24, 1}), "stop on the last frame");
    check(transport.play(1000) && transport.playhead() == Time{0}, "play from the last frame restarts");
}},
{"stepping_clamps_and_stop_returns", [] {
    // step(-1) at 0 stays; last() is frame 239; stop() pauses at the start; seek() snaps to the frame's start
}},
{"inexact_rates_disable_stepping", [] {
    Transport transport;
    transport.set_range(SequenceRange{Time{0}, Time{flicks_per_second}, {7, 1}});
    check(!transport.play(0) && !transport.step(1) && transport.seek(Time{12345}) &&
        transport.playhead() == Time{12345}, "an inexact rate stepped or snapped");
}},
// module cases with a fake clock: double now = 0; TimelineOptions{[&now] { return now; }}
void ticks_ask_for_frames_only_while_playing() {
    Fixture f(clock);
    f.add_cube_keyed_at({0, 0}, {48, 4});
    check(!f.timeline.tick(f.context), "a paused tick asked for a frame");
    check(f.actions.invoke(play_pause_action) && f.keys.get(timeline_playing_key) == ContextValue(true), "play");
    now = 1.0;
    check(f.timeline.tick(f.context) && f.view.time() == *frame_time(24, {24, 1}), "one second is frame 24");
    check(f.actions.invoke(play_pause_action) && !f.timeline.tick(f.context), "paused but asking");
}
void playback_runs_with_the_view_hidden() {
    // no content element and the panel collapsed: play, advance the clock, tick: the view's time moves
}
void asking_for_the_commit_operator_never_pauses() {
    Fixture f(clock);
    f.add_cube_keyed_at({0, 0}, {48, 4});
    f.play_to(30);                                     // play, advance the clock to frame 30, tick
    const auto* driver = f.view.driver("cube-1", object_transform_property);
    for (int i = 0; i < 100; ++i) check(driver->commit_operator("transform") == "animation.set_transform", "name");
    Transform moved = f.shown(30);
    moved.translation.x = 9;
    const OperatorParams params{{"object", std::string("cube-1")}, {"transform", moved}, {"time", f.frame(30)}};
    check(bool(f.operators.poll("animation.set_transform", params)), "the poll refused");
    check(f.timeline.transport().playing(), "asking for the operator or polling it paused playback");
}
void a_driven_edit_records_while_playing_and_seeks_when_paused() {
    // playing: each commit keys its own time and playback goes on; two moves of one gesture at frames 30 and 33
    // are one step; paused, a commit at another time seeks there unsnapped
}
void a_refused_commit_does_not_pause() {
    Fixture f(clock);
    f.add_cube_keyed_at({0, 0}, {48, 4});
    f.play_to(30);
    check(f.operators.run("animation.set_transform", {{"object", std::string("cube-1")},
        {"transform", f.shown(30)}, {"time", Time{time_limit + 1}}}).reason ==
        "A time must lie within about 74 days of zero.", "the time was not refused");
    check(f.timeline.transport().playing() && f.timeline.transport().playhead() == f.frame(30), "a refusal paused");
}
void key_actions_do_not_pause() {
    // playing at frame 30: timeline.key_transform and animation.key_property key frame 30 and playback goes on
}
void a_properties_commit_keys_the_shown_frame_while_playing() {
    // playing at frame 30: commit_property of Location X (the inspector asks commit_operator, then runs it) keys frame
    // 30, playback goes on, and the transport is not paused by the inspector's earlier calls to commit_operator
}
void key_actions_read_the_selection() {
    // select cube-1 without a tick in between: key_transform is enabled at once and keys nine components at the
    // playhead; with nothing selected it is disabled with "Select an object to key."
}
void next_and_previous_key_seek() { /* Up and Down's actions move to frames 48 and 0 */ }
```

- [ ] **Step 2: Confirm the failure.** Compile errors: `transport.hpp` does not exist.
- [ ] **Step 3: Implement** as produced.
- [ ] **Step 4: Verify.** The `timeline` test, `VERIFY`, `VERIFY_DAWN`.
- [ ] **Step 5: Commit.** `git commit -m "timeline: transport, playback on a lent clock and key actions"`

---

### Task 11: Key buttons in Properties

**Step 0:** create `.worktrees/f1b-inspector` from `creative-f1` at M1 and run `VERIFY` and `VERIFY_DAWN`.

**Files:** Modify `modules/inspector/include/rmlui_visual/inspector.hpp`, `modules/inspector/src/inspector_model.cpp`,
`modules/inspector/src/properties_pane.cpp`/`.hpp`, `tests/inspector_test.cpp`.

**Interfaces:**
- Consumes: `PropertyKeyState`, the key button IDs (Task 7); `EvaluatedView::state()`, `keying()`.
- Produces:
  - `property_fields()` fills `key` on the location, rotation and scale components and on the color field from
    `view.state(primary, property, component)`: `Keyed` → `Keyed`, `Animated` → `Animated`, `Stored` → `Unkeyed`;
    `None` everywhere when `view.keying()` is null or no selected object is spatial. The name field stays `None`.
  - A function the pane calls on a key button click, tested headless:

```cpp
// Keys the control's property ("inspector-location-x-key" keys transform's translation.x, "inspector-color-key" every
// color component) of every selected spatial object at view.time(), through view.keying()->key_operator, as one undo
// step. Refuses with "The property cannot be keyed." when no provider keys, and with the operator's reason.
OperatorResult key_property_field(OperatorRegistry& operators, const EvaluatedView& view, const Selection& selection,
    std::string_view control, const Translate* translate = nullptr, const ObjectTypes* types = nullptr);
```

  The pane runs it through `run_guarded` and queues a refusal as a commit refusal is queued.

- [ ] **Step 1: Write the failing tests** with a test provider `"keys"` whose `key_operator` is a test operator
  `"test.key"` (declared: "object" String, "property" String, "component" String, "time" Time) that records its
  parameters and writes a marker property:

```cpp
void key_buttons_show_and_run_the_keying_operator() {
    Fixture f;
    f.add(1);
    f.selection.select("cube-1");
    check(f.field("inspector-location").components[0].key == PropertyKeyState::None, "a button without a keyer");
    f.view.add_provider(keying_provider());            // drives translation.x and keys through test.key
    check(f.field("inspector-location").components[0].key == PropertyKeyState::Animated &&
        f.field("inspector-location").components[1].key == PropertyKeyState::Unkeyed &&
        f.field("inspector-color").key == PropertyKeyState::Unkeyed && f.field("inspector-name").key ==
        PropertyKeyState::None, "states");
    f.view.set_time(Time{7});
    check(bool(key_property_field(f.operators, f.view, f.selection, "inspector-location-y-key")), "refused");
    check(f.recorded == OperatorParams{{"object", std::string("cube-1")}, {"property", std::string("transform")},
        {"component", std::string("translation.y")}, {"time", Time{7}}}, "parameters");
}
```

- [ ] **Step 2: Confirm the failure.** Compile errors on `key_property_field`.
- [ ] **Step 3: Implement** as produced.
- [ ] **Step 4: Verify.** `VERIFY`, `VERIFY_DAWN`, the studio check five times.
- [ ] **Step 5: Commit.** `git commit -m "inspector: key buttons on animatable fields"`

---

### Task 12: Rows and the canvas scene

**Files:** Create `modules/timeline/include/rmlui_visual/timeline_scene.hpp`, `modules/timeline/src/timeline_scene.cpp`;
modify `modules/timeline/CMakeLists.txt`, `tests/timeline_test.cpp`.

**Interfaces:**
- Consumes: `TimeAxis`, `TimeTick` (Task 5); `CanvasLayer`, `CanvasItem` (canvas); `frame_at()`.
- Produces (pure functions, no RmlUi):

```cpp
inline constexpr float timeline_track_height = 28;    // dp
inline constexpr float timeline_row_height = 20;      // dp
inline constexpr float timeline_ruler_height = 24;    // dp
inline constexpr float timeline_header_width = 180;   // dp
inline constexpr float timeline_key_size = 9;         // dp

enum class TimelineRowKind { Track, Object, Property };
struct TimelineRow {
    std::string id;                        // Decision 21
    TimelineRowKind kind = TimelineRowKind::Track;
    std::string track, object, property;
    std::string label;                     // the track's name, the object's name, the property's label
    double top = 0, height = 0;            // dp
    bool expandable = false, expanded = true;
};
struct TimelineRows {
    std::vector<TimelineRow> rows;
    double height = 0;
};
// The rows of a sequence (Decision 19). A row whose ID is in collapsed hides the rows under it.
TimelineRows timeline_rows(const Document& document, std::string_view sequence,
    const std::unordered_set<std::string>& collapsed);

// The canvas items of the rows: layers "rows" (0), "clips" (1), "keys" (2), "keys.outside" (3), with Decision 20's
// colors and Decision 21's IDs. Content x is the frame of the sequence's rate, content y the rows' dp. Items of
// left_out (clips and key diamonds) are not drawn: a drag draws them.
struct TimelineScene {
    CanvasLayer rows, clips, keys, outside;
    // The document objects an item stands for: a clip's ID, a diamond's keys.
    std::unordered_map<std::string, std::vector<std::string>> members;
    // The items whose members are all selected, in no set order. Costs the members of the items.
    std::vector<std::string> selected_items(const Selection& selection) const;
};
TimelineScene timeline_scene(const Document& document, std::string_view sequence, const TimelineRows& rows,
    const std::unordered_set<std::string>& left_out = {});
// The ruler's ticks and labels for the axis (Decision 29), from y 0 to timeline_ruler_height.
CanvasLayer ruler_layer(const TimeAxis& axis, double frames_per_second);
// A focusBorder line at the frame over the height, item "playhead".
CanvasLayer playhead_layer(double frame, double height);
```

- [ ] **Step 1: Write the failing tests:**

```cpp
void rows_follow_tracks_objects_and_properties() {
    // one track with cube-1's x and color channels in two clips: rows track, object cube-1, properties transform and
    // color; collapsing "object/<track>/cube-1" hides the two property rows and shrinks the height by 40 dp
}
void diamonds_stand_for_keys_at_one_time() {
    // keys of translation.x and translation.y at frame 24: one diamond "keys/property/<track>/cube-1/transform/<flicks>"
    // whose members are both keys, at content x 24; a summary diamond on the object row; a selection of one of the two
    // keys does not select the diamond, both do
}
void muted_tracks_and_far_keys() {
    // a muted track's clip fills disabledForeground; a key at time_limit lands in the outside layer only
}
void scene_cost_follows_the_keys() {
    // linear_cost(timed(setup n keys, timeline_scene), timed(setup 8n keys, timeline_scene)) with n = 2,000; and the
    // same for selected_items() with every key selected
}
void left_out_items_are_not_drawn() { /* a left-out clip and its diamonds are absent from every layer */ }
```

- [ ] **Step 2: Confirm the failure.** Compile errors: `timeline_scene.hpp` does not exist.
- [ ] **Step 3: Implement** as produced.
- [ ] **Step 4: Verify.** The `timeline` test, `VERIFY`, `VERIFY_DAWN`.
- [ ] **Step 5: Commit.** `git commit -m "timeline: rows and canvas items of a sequence"`

---

### Task 13: The timeline view

**Files:**
- Create: `modules/timeline/src/timeline_view.hpp`, `modules/timeline/src/timeline_view.cpp`,
  `modules/timeline/include/rmlui_visual/timeline_stylesheet.hpp`.
- Modify: `timeline.hpp`, `timeline_module.cpp`, `modules/timeline/CMakeLists.txt`, `cmake/CheckDesignTokens.cmake`
  (the new sheet), `tests/canvas_harness.hpp` (a `Frame` accessor and a hook to present a controller, if missing),
  `tests/timeline_test.cpp`.

**Interfaces:**
- Consumes: `Canvas`, `navigate_canvas()`, `RmlPanes`, `ViewPaneDescriptor`, Task 12's scene, Task 10's transport.
- Produces:

```cpp
inline constexpr auto timeline_view = "timeline";            // the ViewArea::Panel view, titled "Timeline"
inline constexpr auto timeline_canvas_id = "timeline";        // controls "host/canvas/timeline/..."
inline constexpr auto timeline_ruler_id = "timeline-ruler";
// TimelineModule
// The accessibility controls of the rows canvas while the view shows; the host passes the frame on to
// Workbench::publish_accessibility().
void describe_accessibility(AccessibilityFrame& frame, float framebuffer_scale) const;
// Handles a request for one of the rows canvas's controls: Select, AddSelection and RemoveSelection change the
// timeline selection by the item's members before the canvas moves item focus; Invoke activates. False for any
// other control.
bool handle_accessibility(const AccessibilityRequest& request);
// The canvases while the view shows, else null; hosts and checks read them.
Canvas* canvas();
Canvas* ruler();
// timeline_stylesheet.hpp
inline constexpr char timeline_stylesheet[] = R"rcss( ... )rcss";
```

- The view (needs `ModuleContext::content`): a header with the transport buttons (first frame, previous frame,
  `$(play_arrow)`/`$(pause)`, next frame, last frame and loop, checked by the loop state; the first frame, last frame
  and loop glyphs are `inline constexpr` constants in `timeline_view.cpp` holding Decision 30's names or their recorded
  fallbacks), the frame readout
  (the playhead's frame; `frame_at()` with three decimals for an inexact rate) and the sequence picker; the header
  column with a disclosure per expandable row, the row's label and, on track rows, a mute toggle running
  `track.set_mute`; the ruler and rows canvases (Decision 15). With no sequence: "No sequence yet." and an "Add
  Sequence" button that runs `sequence.add` and makes the result current. The view applies the canvases' events in
  `tick()`, before the content's update, so a frame draws what its input changed.
- Input: Decision 14's keys; a click selects (Shift adds, Ctrl toggles) through the item's members, on empty space
  clears; a drag from empty space draws the `marquee` and box-selects with `hit_rect()`; a click or drag on the ruler
  seeks (snapped; Alt unsnapped); a click on an object row's header selects its object in the object selection;
  Focus events publish `timeline.focus`. A replace resets the view state (Review Focus 4).

- [ ] **Step 1: Write the failing tests** (`tests/timeline_test.cpp`, a `ViewFixture` on `CanvasHarness` with the
  module attached to a content element in `harness.body()` and a controller presenting the panel):

```cpp
void the_view_draws_rows_and_follows_the_playhead() {
    ViewFixture f;
    check(f.shows_text("No sequence yet."), "the empty state");
    f.click_button("Add Sequence");
    f.add_cube_keyed_at({0, 0}, {48, 4});
    f.draw();
    check(f.timeline.canvas()->item_bounds("clip/" + f.clip()).has_value(), "no clip item");
    f.ruler_click(24);
    check(f.timeline.transport().playhead() == f.frame(24) && f.view.time() == f.frame(24), "a ruler click");
    check(f.timeline.canvas()->item_bounds("playhead")->x == f.x_of(24), "the playhead");
}
void clicks_boxes_and_escape_select() { /* click, Shift, Ctrl, box over both diamonds, Escape clears */ }
void navigation_keeps_the_ruler_in_step() {
    // Ctrl+wheel over the rows zooms x about the pointer: the ruler's view origin and scale equal the rows'; a wheel
    // pans y, clamped to the rows' height minus the view's
}
void keys_drive_the_transport_while_focused() {
    // focus the canvas: Space plays, Right steps, Home and End, Up to the next key; Ctrl+Right moves item focus;
    // Enter selects the focused diamond; timeline.focus is true while focused and false after a blur
}
void accessibility_changes_the_timeline_selection() {
    // describe publishes "host/canvas/timeline/item/keys/..."; AddSelection on a diamond adds its keys
}
void replace_resets_the_timeline() {
    // while playing, with a selection, a collapsed row and the view shown: document.replace(other) gives other's
    // first sequence at its start, paused, an empty timeline selection, expanded rows and no event naming an old ID
}
void a_far_key_keeps_hits_cheap() {
    // constant_cost: hit() at a diamond with n = 2,000 keys against 8n, each document holding one key at time_limit
}
```

- [ ] **Step 2: Confirm the failure.** Compile errors on `timeline_view`, `canvas()` and the stylesheet.
- [ ] **Step 3: Implement** as produced. The sheet reads only `--vscode-*` colors and metric tokens.
- [ ] **Step 4: Verify.** The `timeline` test, `VERIFY` (the token check lists the sheet), `VERIFY_DAWN`.
- [ ] **Step 5: Commit.** `git commit -m "timeline: the timeline view on a ruler and a rows canvas"`

---

### Task 14: Drags

**Files:** Modify `modules/timeline/src/timeline_view.cpp`/`.hpp`, `tests/timeline_test.cpp`.

**Interfaces:**
- Consumes: `CanvasEvent` (`Drag`, `Up` with `cancelled`, `Move` with `left`, `alt`), `set_layer("drag", 4, ...)`,
  `timeline_scene(..., left_out)`, `set_key_times`' operator and `clip.set_range`.
- Produces (behavior, no new public names beyond `timeline_snap_distance`):
  - `inline constexpr float timeline_snap_distance = 6; // dp` and `timeline_clip_edge = 4; // dp` in
    `timeline_scene.hpp`.
  - Decision 16's preview and commit, Decision 17's snapping and clamping, Decision 22's cursor.
  - A drag on a selected diamond moves every selected key; on an unselected one, selects it first. A drag on a clip's
    body moves the selected clips (or that one); within `timeline_clip_edge` of an edge it trims: the left edge moves
    the start and the offset by the same time so keys keep their sequence times, the right edge the duration.

- [ ] **Step 1: Write the failing tests:**

```cpp
void a_key_drag_is_one_step() {
    ViewFixture f;
    f.add_cube_keyed_at({0, 0}, {48, 4});
    const auto steps = f.undo_steps();
    f.drag_diamond(48, 60);                            // Down, three Drags, Up
    check(f.undo_steps() == steps + 1 && f.shown_x(60) == 4 && f.shown_x(48) < 4, "not one step to frame 60");
    check(f.undo.undo() && f.shown_x(48) == 4, "undo");
}
void a_drag_previews_without_changing_the_document() {
    // between the first Drag and the Up: document.revision() unchanged, the "drag" layer holds the diamond, the keys
    // layer does not
}
void clip_moves_and_trims_snap_and_clamp() {
    // a clip [0, 48) beside [60, 100): a body drag by +20 frames stops at 60 - 48 = 12; a left-edge trim to frame 10
    // keeps every key's sequence time; a drag ending 4 dp from the playhead at frame 30 lands on 30; with Alt it lands
    // on the pointer's fractional frame; two adjacent selected clips moved right by one frame are one step
}
void interrupted_drags_change_nothing() {
    // Escape, a blur (cancelled Up), hiding the view and document.replace() during a key drag and a clip drag: no undo
    // step, the drag layer gone, the items back; a drag that would move a key beyond time_limit refuses once at the Up
}
void a_drag_of_many_keys_commits_once() {
    // 1,000 selected keys dragged by 5 frames: one step; linear_cost of the Up's commit, n = 1,000 against 8n
}
void edges_set_the_resize_cursor() { /* a Move 2 dp inside a clip's left edge sets cursor ew-resize, the body clears it */ }
```

- [ ] **Step 2: Confirm the failure.** `a_key_drag_is_one_step` fails: "not one step to frame 60" (drags do nothing).
- [ ] **Step 3: Implement** as produced.
- [ ] **Step 4: Verify.** The `timeline` test, `VERIFY`, `VERIFY_DAWN`.
- [ ] **Step 5: Commit.** `git commit -m "timeline: key and clip drags with a preview layer and snapping"`

---

### Task 15: Key strip and context menu

**Files:** Modify `timeline.hpp`, `timeline_module.cpp`, `timeline_view.cpp`/`.hpp`, `timeline_operators.cpp`,
`tests/timeline_test.cpp`.

**Interfaces:**
- Consumes: `PropertyKind::Time`, `PropertyFrameRate`, `time_draft()`, `property_panel_markup()` (Task 7).
- Produces:

```cpp
inline constexpr auto timeline_context_surface = "timeline.context";
inline constexpr auto constant_interpolation_action = "timeline.interpolation.constant";
inline constexpr auto linear_interpolation_action = "timeline.interpolation.linear";
inline constexpr auto bezier_interpolation_action = "timeline.interpolation.bezier";
inline constexpr auto insert_key_here_action = "timeline.insert_key";

struct TimelineMenuRequest {
    std::string surface;     // timeline_context_surface
    Rect anchor;             // the pointer, in the window's logical coordinates, as MenuBarRequest's anchor
    ActionContext context;   // view timeline_view, item: the item under the pointer or empty
};
// TimelineModule
std::optional<TimelineMenuRequest> take_menu_request();

// The key strip for a key: "timeline-key-time" (Time, the key's sequence time at the sequence's rate),
// "timeline-key-value" (Real), "timeline-key-interpolation" (Choice: constant, linear, bezier, labelled "Constant",
// "Linear", "Bezier") and, for bezier, "timeline-key-left-time", "timeline-key-left-value",
// "timeline-key-right-time", "timeline-key-right-value" (handle times as Time fields of frames relative to the key).
// Empty for an ID that is not a key.
std::vector<PropertyField> key_fields(const Document& document, std::string_view key,
    const Translate* translate = nullptr);
// Commits one control through key.set_time (converting back to content time), key.set_value,
// key.set_interpolation or key.set_handles (the other three handle numbers from the document). Refuses an invalid draft
// with the field's message as a sentence, "The key does not exist." and the operator's reasons.
OperatorResult commit_key_field(OperatorRegistry& operators, const Document& document, std::string_view key,
    std::string_view control, std::string_view draft, const Translate* translate = nullptr);
```

- The strip shows below the rows for the primary selected key (the first member of the primary diamond); a draft
  commits on Enter and on blur, as Properties does, and is dropped on a replace. The context menu follows Decision 23.

- [ ] **Step 1: Write the failing tests:**

```cpp
void key_fields_show_and_commit() {
    Fixture f;
    f.add_cube_keyed_at({0, 0}, {48, 4});              // clip offset 0, start 0
    const auto key = f.key_at(48);
    const auto fields = key_fields(f.document, key);
    check(fields.size() == 3 && fields[0].kind == PropertyKind::Time && fields[0].draft == "48" &&
        fields[0].frame_rate.numerator == 24, "fields");
    check(bool(commit_key_field(f.operators, f.document, key, "timeline-key-time", "36")) && f.shown_x(36) == 4,
        "time");
    check(bool(commit_key_field(f.operators, f.document, key, "timeline-key-interpolation", "bezier")) &&
        key_fields(f.document, key).size() == 7, "bezier adds the handles");
    check(commit_key_field(f.operators, f.document, key, "timeline-key-value", "x").reason == "Enter a finite number.",
        "draft");
    check(property_flicks_per_second == flicks_per_second, "the panel's flicks differ");
}
void a_right_click_raises_the_context_menu() {
    ViewFixture f;
    // a right Click on an unselected diamond selects it and raises one request on timeline.context with that item;
    // capture_actions(surface, context) lists Delete, the three interpolations and Insert Key Here; Insert Key Here on
    // a property row at frame 30 keys that property at 30 in one step
}
```

- [ ] **Step 2: Confirm the failure.** Compile errors on `key_fields` and `take_menu_request`.
- [ ] **Step 3: Implement** as produced.
- [ ] **Step 4: Verify.** The `timeline` test, `VERIFY`, `VERIFY_DAWN`.
- [ ] **Step 5: Commit.** `git commit -m "timeline: key strip and context menu"`

---

### Task 16: The studio attaches the timeline

**Step 0:** merge lane K (M2) into `creative-f1`, then run `VERIFY`, `VERIFY_DAWN` and the studio check five times.

**Files:**
- Modify: `apps/studio/CMakeLists.txt` (link `rmlui_visual::timeline`; drop `canvas_diagnostics_view.cpp`),
  `apps/studio/src/studio.hpp`, `apps/studio/src/studio.cpp`, `apps/studio/src/studio_stylesheet.hpp` (key button
  tints; the canvas diagnostics rule goes), `apps/studio/src/studio_check.cpp`,
  `core/canvas/include/rmlui_visual/canvas_diagnostics.hpp` and `examples/workbench.cpp` (the scene is no longer
  interim: comments only).
- Delete: `apps/studio/src/canvas_diagnostics_view.hpp`, `apps/studio/src/canvas_diagnostics_view.cpp`.

**Interfaces:**
- Consumes: `TimelineModule` and everything it produces (Tasks 8–15), `key_property_field` (Task 11).
- Produces:
  - `StudioOptions::clock` (`std::function<double()>`, empty: steady clock) passed to `TimelineModule`.
  - `Studio::timeline`, attached after the inspector and before the viewport, so its tick sets the time before the
    viewport's tick in the same frame. `StudioAnimation`, `Studio::animation`, `canvas_diagnostics`,
    `canvas_diagnostics_action` are gone.
  - `inline constexpr auto timeline_action = "studio.timeline";` reveals the timeline view, expands the panel and
    requests focus; in the View menu and the palette (table in "Decisions").
  - `Studio::shortcut()` maps plain I to `key_transform_action` (Decision 13).
  - The content sheet is `theme sheet + studio_stylesheet + timeline_stylesheet`, in `content_markup()` and
    `follow_theme()`.
  - `take_menu_request()` opens through the menu path with the request's surface, anchor and captured context;
    `take_refusal()` joins the alert path; `describe_accessibility()` and `route_accessibility()` go to the timeline.
  - `StudioShown::editors` (Decision 37), compared in `same()`.
- The studio check changes:
  - "Animation" keys with `timeline.key_transform` (I through the window's key callback) at frames 0 and 48 instead of
    `check.key`, sets times through the timeline's actions, and expects a driven Properties edit and a driven Ctrl+drag
    to key through the commit operators instead of being refused; `check.key` and its removal are gone.
  - The version 2 fixture step expects `studio.timeline.sequence() == "sequence-1"`, and for `key-1`, `channel-1`,
    `sequence-1`, `clip-1` and `track-1` a Properties pane with the name field only.
  - "Canvas" becomes "Timeline view": the timeline's colors, that it idles, a click, Ctrl+wheel about the pointer, the
    published controls, Ctrl+arrows and Enter, keyboard focus moving to the workbench and back, routed accessibility
    requests and a theme switch.
  - "Driven drag", "Evaluated" and "Time redraws" keep their own providers, which have no commit operator, so their
    refusals stand.
  - A new assertion: closing the viewport's tab between frames makes `frame_needed()` true.

- [ ] **Step 1: Write the failing check changes** above, then run the studio check. Expected: a build error on
  `studio.timeline`.
- [ ] **Step 2: Implement** as produced; delete the interim files.
- [ ] **Step 3: Verify.** `VERIFY`, `VERIFY_DAWN`, the studio check five times. Then
  `git grep -nE "StudioAnimation|check\.key|CanvasDiagnosticsView|canvasDiagnostics" -- . ":!docs"` finds nothing.
- [ ] **Step 4: Commit.** `git commit -m "studio: the timeline replaces the interim animation and canvas views"`

---

### Task 17: The studio's done-when check

**Files:** Modify `apps/studio/src/studio_check.cpp` (new steps "Timeline" and "Timeline files", run after
"Animation"; the check passes a fake clock through `StudioOptions::clock`).

**Interfaces:**
- Consumes: Task 16's studio; `tint_centroid()`, `shows_at()`, `expect_idle()`, `idle_frame_is_stable()`,
  `ctrl_drag()`, `finish_file_job()`.
- Produces: the spec's done-when, in this order, on an empty document with cube-1 added and selected:
  1. I at frame 1, where an empty document's playhead rests, keys x = 0: one step that creates `Sequence 1` (24 fps,
     frames 1 to 250), one track, one clip and nine channels; the Outliner shows cube-1 and the sequence.
  2. At frame 49 (`timeline.next_frame` 48 times through Right on the focused canvas), a Ctrl+drag to x = 4 keys
     through `animation.set_transform`: one step.
  2b. While playing from frame 1, a Ctrl+drag of cube-1 that begins at frame 13 and moves after the clock advanced
     two more frames records: playback goes on, each move keys the view's time at that move (frames 13 and 15) with
     the pose evaluated there plus the drag's offset, its untouched components equal to the evaluated values at that
     time, the drag is one step, and the studio idles after a pause. Opening the palette and Properties while playing
     (both ask for the commit operator) leave playback running.
  3. Play: with the fake clock advanced by 1/24 s per frame, each of 24 frames is drawn with `frame_needed()` true and
     the playhead one frame further; pause: `idles()` and a pixel-stable idle frame.
  4. Seek by ruler clicks to frames 1, 25 and 49: the cube's tint centroid at x = 0, 2 and 4 within 1 px.
  5. Loop: from frame 250 one more frame of clock gives frame 1; with Loop off, playback stops on 250 and idles.
  6. Playback with the panel collapsed still moves the cube.
  7. A key drag (frame 49 to 61) and a clip drag (by 12 frames) are one step each, and each undoes.
  8. Save and Open: the file holds version 2, `"ref"` and `"time"`; the sequence, the references, the times and the
     pixels at frame 24 return; the timeline shows the first sequence at its start, paused ("Timeline files").
  9. New while playing, with a timeline selection and a drag in progress: no sequence, "No sequence yet.", paused,
     empty timeline selection, idle.
  10. Delete cube-1: its channels go in the same step; undo restores them and the pixels at frame 48.
  11. Undo every edit to the empty document, then redo every one, comparing `write_project()` at each end.

- [ ] **Step 1: Write the steps,** run the studio check: each passes. Prove the steps can fail: make the timeline's
  tick return false while playing, and step 3 fails with "Timeline: playback did not ask for a frame"; restore it.
- [ ] **Step 2: Verify.** `VERIFY`, `VERIFY_DAWN`, the studio check five times.
- [ ] **Step 3: Commit.** `git commit -m "studio: check keying, playback, seeking, drags and files through the timeline"`

---

### Task 18: Documentation and coverage

**Files:** Modify `README.md`, `CLAUDE.md`, `docs/feature-coverage.md`.

- **README.**
  - "Animation core": `time_at()`, `AnimationIndex::value()` and `animates()`, `commit_value()`, the builders of
    `animation_edits.hpp`, per-type names.
  - "Modules": `ObjectTypeInfo::spatial` and the scene's refusals; Properties' key buttons and `key_property_field()`;
    a new "Timeline" subsection: `TimelineModule`, `TimelineOptions`, the operators and actions (the table), the
    transport, the timeline selection, the view, its keys, `timeline_stylesheet`, `take_menu_request()`,
    accessibility, and what a host does each frame.
  - Property panel: `PropertyKind::Time`, `PropertyFrameRate`, `time_draft()`, `PropertyKeyState` and the button IDs
    and classes; `TimeAxis` beside `TimelineAxis`.
  - "Studio": the timeline, I, the View menu's Timeline, the clock option; the Canvas Diagnostics view is gone.
  - "Migrating from earlier releases": one bullet for each row of Global Constraints' "Source changes for hosts" whose
    Bullet column says yes, in that order, saying what a host does about it (add the `PropertyKind::Time` case,
    rebuild against `property_panel.hpp`, escape a `$(` that should stay text, and so on). Step 2 checks the list
    against the table row by row.
- **CLAUDE.md.** `modules/timeline` in the target list and layering (with its boundary entry), `animation` now has a
  module consumer, the canvas diagnostics scene no longer interim, the `time_axis` and `timeline` tests, the counts
  (22 tests in `build`, 33 in `build-dawn`), the studio check's new steps.
- **`docs/feature-coverage.md`.** An "F1b" coverage table, R9's row, the F1 roadmap row as done except workspace pages
  and the curve editor.

- [ ] **Step 1:** Write the sections, then compile-check every new code block by pasting it into a temporary test file
  and building it, as F1a's documentation task did. Restore the files afterwards.
- [ ] **Step 2:** Check every name the docs use against the headers (`git grep` each).
- [ ] **Step 3:** Run `VERIFY` and `VERIFY_DAWN`.
- [ ] **Step 4:** `git commit -m "docs: the timeline, its operators and transport, and the studio's timeline"`

---

## Not in this plan

| Item | Reason |
|---|---|
| Curve editor | Spec section 8 defers it to its own phase; the key strip edits values and handles. |
| Workspace pages, timecode display | Spec sections 10 and 12. |
| `ModuleContext::jobs` and `settings` | Spec section 9: evaluation is synchronous and no setting exists; the timeline's clock is lent through `TimelineOptions`. |
| A Quick Pick owner helper; `Workbench` in `ModuleContext` | Spec section 8: the host opens the context menu. |
| A playback speed setter | Decision 10: no action needs it. |
| A canvas replace-items-by-ID path | Decision 16's drag layer needs none. |
| Scroll extents and scroll bars | The canvas has none; wheel panning with a clamped y covers F1. |
| Sticky clip labels, level of detail for sub-pixel clips | Canvas limits recorded in its final review; a label is elided to its clip, and dense far zoom draws solid columns. |
| Per-item alpha, dashed lines, textured items, waveforms | No F1 consumer; muted looks use color IDs (Decision 20). F4 brings the rest. |
| Live viewport feedback during key drags | Decision 16 (open to the owner). |
| Optional references that survive their target; reporting Delete's extra removals | Decision 6 (open to the owner); no F1b reference needs it. |
| Moving `scene.selectionCount` out of the scene's tick | Decision 13: no F1b command reads it. |
| Auto-key, keying sets, cyclic extrapolation, "Clean Keys", NLA, drivers, onion skinning, a saved playhead, a document-wide rate | Spec section 12. |
| Rollback inside `OperatorGroup` | Decision 4 makes a partial group unreachable. |

---

## Self-review

**Spec coverage.**

| Spec requirement | Task |
|---|---|
| §6 builders and poll checks in `core/animation`, tested headless | 1, 2, 3 |
| §6 operators registered with schemas and fallbacks; selection, context item and carry rule | 8, 9 |
| §6 `animation.key_property` creates what it lacks, keys the object selection without "object" | 8 (builder from F1a, Decision 35) |
| §6 one commit operator per property type; `gesture` merging | 1, 8 |
| §6 refusal sentences | 1, 2, 3 (every listed sentence is a test value) |
| §7 view state, nothing persists, the first sequence at its start on open | 9 (Decision 9), 10, 13, 17 |
| §7 transport actions, keys, context keys, key actions at the playhead | 10, 13 (keys), 16 (I) |
| §7 the clock, frame flooring, loop, stop on the last frame, `tick()` true only while playing, `set_time` on every change | 10, 17 |
| §8 panel view, header, ruler on `TimeAxis`, track names, canvas | 5, 12, 13 |
| §8 rows, collapse state | 12, 13 |
| §8 playhead, ruler seek, click, Shift, Ctrl, box, Escape | 13 |
| §8 drags, snapping, Alt, Delete | 14, 13 |
| §8 key strip | 15 (fields from 7) |
| §8 context menu through `take_menu_request()`; "No sequence yet." and "Add Sequence" | 15, 13 |
| §8 scrubber colors, example pixels in two themes | 6 |
| §8 `PropertyField`/`PropertyComponent` key state, `<field>-key`, classes, colors, inspector fill and button | 7, 11, 16 (tints) |
| §2 `PropertyKind::Time` with `frame_rate` (deferred to F1b by F1a's Decision 14) | 7, 15 |
| §9 `evaluated` and `types` consumed by the timeline; `jobs`/`settings` deferred | 8; Not in this plan |
| §11 studio lends view and types, attaches the timeline, View menu "Timeline", context menu path, done-when | 16, 17 |
| §11 the example's 1,000-item canvas | existing `verify_canvas()`, kept (Decision 36) |
| §12 lane F/G contents, boundary entry, token check lists the timeline sheet | 8, 13, 16–18 |

**Carried items.** Every line of the earlier ledgers that names this plan or the owner is placed: the commit operator
and the reason text (Decisions 1–4; Tasks 1, 8); delete and references (Decision 6); shown timeline types in the
scene, Properties and Set Parent (Decision 5; Task 4); the timeline selection, unsaved playhead, frame playback, Bezier
default and flat Bezier handles (Decisions 8–10, 33; Tasks 3, 9, 10); the transport, idle behaviour, the lent clock,
no pause on an edit, loop and inexact rates (Decisions 10–12; Task 10); the canvas's limits (Decisions 15–22; Not in
this plan); the inspector's cost helper and the logic_error note (Task 4); `scene.selectionCount` (Decision 13); the
studio's editor tabs (Decision 37); per-type names (Decision 31); the Quick Pick helper and `jobs`/`settings` (Not in
this plan); `StudioAnimation` deleted with the attach (Decision 36); `neighbor()` (Decision 14); the two-context blur
(the studio's existing `follow_keyboard()`, exercised in Task 16's "Timeline view" step).

**Type consistency.** `commit_value`/`CommitRequest`, `AnimationIndex::value`/`animates`, `time_at` (1, 8, 13, 14);
the builders of `animation_edits.hpp` (2, 3, 9, 14, 15); `ObjectTypeInfo::spatial`, `ObjectTypes::spatial` and the
trailing `types` parameters (4, 8, 11, 16); `TimeAxis`/`TimeTick` (5, 12, 13); `PropertyKind::Time`,
`PropertyKeyState`, `PropertyFrameRate`, `time_draft`, `property_flicks_per_second` (7, 11, 15);
`TimelineModule`, `TimelineOptions`, `selection()`, `transport()`, `sequence()`, `take_refusal()`,
`take_menu_request()`, `canvas()`, `ruler()`, `describe_accessibility()`, `handle_accessibility()` (8–17);
`Transport`/`SequenceRange` and `Transport::seek(Time, bool snap = true)` (10, 13, 17); the private `seek_for_edit(Time)` (10, called from the commit operators of 8); `TimelineRows`, `TimelineScene`, `timeline_scene`, `ruler_layer`,
`playhead_layer` (12–14); `key_fields`, `commit_key_field`, `TimelineMenuRequest` (15, 16); `key_property_field`
(11, 16); `StudioOptions::clock`, `timeline_action`, `StudioShown::editors` (16, 17).

**Review Focus coverage.** 1: Tasks 1, 8, 10. 2: Task 14. 3: Tasks 2, 3, 10. 4: Tasks 13, 17. 5: Tasks 12, 13, 14.

**Proportion.** About 1,800 lines, of which the Decisions (about 250) settle the spec's open calls and the carried
items, against about 250 lines of spec sections plus two ledgers of carried items; F1a's plan ran 1,950 lines for 18
tasks. Code blocks are signatures and assertions; no function body is given.

**Fixes made in this review.**
- Task 4 originally changed the version 2 fixture step; no type is registered non-spatial until the timeline attaches,
  so that change moved to Task 16.
- The key actions' `when` clause would have hidden them from the palette; Decision 14 drops it.
- `clip.set_range` over several clips needed a valid intermediate state; Decision 16 orders the runs, and Task 2's
  builder judges the end state for direct callers.
- Task 5's minute case expects 10 minutes, because 5 minutes at 1,000 frames per dp is 7.2 dp, under 8.
- The test counts are 22 in `build` (adding `time_axis`) and 33 in `build-dawn` (adding `time_axis` and `timeline`).
- Decision 11 moved the pause from `commit_operator()` to the commit operators' execute, with a seek to the committed
  time; Tasks 8, 10 and 17 and Review Focus 1 follow it, with tests that a name lookup, a poll and a refused run never
  pause. The standards alignment then removed the pause: an edit during playback keys its own time and plays on
  (Blender), and only a paused transport seeks to a commit's time.
- Global Constraints list every host-facing source change with its header, target and whether it is installed, and
  Task 18 writes the migration bullets from that table.
- Task 7 regenerates the icons with `uv run` from the pinned commit, commits the outputs, keeps the notice and applies
  Decision 30's fallback order for a missing name.
- Task 10 publishes the context keys in `tick()`; the studio's shown-state snapshot already carries the key revision,
  so a play or pause asks for the next frame.

## Self-review notes

- **Not placed:** none of sections 6, 7, 8 (timeline view, scrubber, fields), 9 and 11. The spec's "under a clip" rows
  are grouped per track instead (Decision 19), which a reviewer may hold against §8.
- **Least sure:**
  - Decision 11 (a commit operator's run pauses and seeks): a view-state side effect inside an operator's execute.
    Undo and redo never run execute, so they do not pause, which is intended; a host that runs a commit operator
    from a script while playing pauses playback too.
  - Decision 16 (commit at the Up, no live viewport during key drags) departs from the viewport's per-move commits.
  - Decision 26 (four key states instead of the spec's three) shapes a new enum of the installed `property_panel.hpp`
    before it ships; it breaks no host, but it cannot change later without a migration bullet.
  - Task 7's icon regeneration needs the pinned upstream files downloaded; whether `diamond`, `skip_previous`,
    `skip_next` and `repeat` are in the pinned codepoints could not be verified offline, so Decision 30 gives a
    fallback order the implementer applies and records.
