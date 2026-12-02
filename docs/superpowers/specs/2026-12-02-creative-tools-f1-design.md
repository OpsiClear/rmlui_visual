# Creative tools F1: timeline and animation

Status: draft for the plan. It refines "F1. Timeline and animation" of
`2026-12-01-creative-tools-design.md` and builds on F0 as built (`creative-f0`). Every decision
marked **Call** was made without the owner and names what it costs if wrong. Where this document
and the roadmap differ, this document is right; the roadmap gets an "as built" note at the end.

**Goal.** A user keys a cube's position at two frames, plays, scrubs and loops it in a timeline,
drags keys, saves, reopens and undoes every edit. The phase also leaves what F2 and F4 need: `Ref`
and `Time` values, an evaluated view, a canvas element and a selection that scales.

**Principles applied.** Sequences, tracks, clips, channels and keys are document objects; the
playhead, current sequence, play state, zoom and scroll are view state. Every edit is an operator,
and transport is actions. An animated value is computed from the document and a time through
`EvaluatedView`, so playing writes nothing. Workspace pages, the curve editor,
`ModuleContext::jobs` and `settings` and a Quick Pick owner helper have no F1 consumer, so they
wait. Operators follow the scene's schema and fallback rules, views are `ViewPaneDescriptor`s,
colors are `--vscode-*` variables, and installed components change by addition.

## Where things live

| Target | Kind | Depends on | Installed | New in F1 |
|---|---|---|---|---|
| `core/operators` | headless | model | no | `Ref`, `Time`, reference index, `EvaluatedView` |
| `core/project` | headless, JSON private | operators | no | format version 2 |
| `core/animation` | headless | operators | no | new: rates, evaluation, change builders |
| `core/canvas` | RmlUi element | model, workbench | no | new |
| `core/module` | static | workbench, operators | no | `Selection` class, `ObjectTypes` |
| `modules/scene` | module | module | no | evaluated reads, world cache, typed Select All |
| `modules/inspector` | module | module, scene | no | evaluated fields, key buttons, type filter |
| `modules/viewport` | GPU module | module, scene, gpu_dawn | no | evaluated reads |
| `modules/timeline` | module | module, scene, animation, canvas | no | new |
| `core/model` | headless | — | yes | `TimeAxis` (addition) |
| `core/workbench` | RmlUi | model, extensions | yes | `PropertyKind::Time`, field key state, scrubber colors |

`core/animation` and `modules/timeline` build with `RMLUI_VISUAL_BUILD_MODULES`; `core/canvas`
builds with the workbench, so the OpenGL example can draw it. **Call:** the canvas is its own
non-installed target, because an installed API changes by addition only and the canvas API will
move during F2; promote it after F2. Cost if wrong: one move and a boundary-map edit.
`cmake/CheckBoundaries.cmake` gains `animation=model+operators+animation`,
  `canvas=model+extensions+workbench+canvas` and `timeline=` the module set plus `scene`,
  `animation`, `canvas`. `animation` joins `headless_targets`. `cmake/CheckDesignTokens.cmake`
  lists the canvas and timeline sheets.

## 1. Scale pass (first)

F0 left O(n·k) and O(k²) paths that F1 multiplies, because a timeline box-selects thousands of
keys. **`Selection`** in `module.hpp` becomes a class with an index and a revision:

```cpp
class Selection {
    std::vector<std::string> order_;                         // each ID once, in the order chosen
    std::unordered_map<std::string, std::size_t> position_;  // ID -> index in order_
    std::string primary_;                                    // empty or a member, the last chosen
    std::uint64_t revision_;                                 // advances on every effective change
public:
    const std::vector<std::string>& objects() const;
    std::string_view primary() const;
    std::size_t size() const; bool empty() const; std::uint64_t revision() const;
    bool contains(std::string_view id) const;                // O(1)
    void select(std::string id);                             // just this one; empty clears
    void toggle(std::string id); void clear();
    void add(std::string id);                                // moves it last, makes it primary
    // O(size + ids). Duplicates and empty IDs are skipped; the primary defaults to the last.
    void replace(std::vector<std::string> ids, std::string primary = {});
    void add_all(const std::vector<std::string>& ids, std::string primary = {});
    bool prune(const Document& document);                    // O(size)
    bool operator==(const Selection&) const;                 // members and primary, not revision
};
```

Removing one ID from the middle stays O(size); boxes and Select All use the bulk forms. Revisions
come from a process-wide counter, so two instances never share one, and consumers compare
`revision()` instead of copying. Call sites that change: field reads become calls; Select All, the
Outliner's Shift range and box selection use `replace`/`add_all`; the viewport's
`seen_selection_`, the inspector's `outliner_selection_` and `StudioShown::selection` keep a
revision; the Properties pane keeps its rendered IDs, because commits target them, plus the
revision; tests and the studio check use the methods.

**One selection type, one instance per scope. Call:** the `ModuleContext::selection` instance is
the **object selection** (cubes, sequences), and the timeline owns a second instance for **timeline
items** (tracks, clips, channels, keys).
Selecting keys never deselects the object they animate, as in Blender, After Effects and Resolve,
so the viewport tint, Properties and the scene operators keep acting on objects while the user
edits keys. Cost if wrong: a shared mixed selection later means filtering by type everywhere.

Clicking a channel's header selects its target in the object selection; a key click changes only
the timeline selection. F5's context reports both selections. Operators keep taking explicit IDs,
so the assistant never depends on either.

**Object types and the Outliner.** `module.hpp` gains a registry, lent through a trailing
`ObjectTypes* types = nullptr` in `ModuleContext`:

```cpp
struct ObjectTypeInfo { std::string label; bool outliner = true; };
class ObjectTypes {
public:
    void add(std::string type, ObjectTypeInfo info);    // throws for an empty or duplicate type
    bool remove(std::string_view type);
    const ObjectTypeInfo* find(std::string_view type) const;
    bool shown(std::string_view type) const;            // unregistered types are shown
};
```

The scene registers `cube`; the timeline registers `sequence` (shown) and `track`, `clip`,
`channel` and `key` (hidden). The Outliner lists an object when its type and every ancestor's type
are shown, so a sequence is one row and its keys are none. Select All selects shown objects only.

| Hot path | F0 | F1 |
|---|---|---|
| `in_document_order`, `topmost` | O(n·k), O(k²·depth) | one O(n + k) pass; an O(k·depth) set walk |
| Scene polls per palette frame | recomputed | memoized per (document rev., selection rev., item) |
| World matrices | O(n·depth) per render | `WorldMatrices` cache per evaluated revision |
| `Document::objects()` | a new vector per call | `const std::vector<std::string>& preorder() const`, cached |
| Removing k of n siblings | O(k·n) in `apply` | one compaction per parent per change |
| Tint and row-highlight membership | O(k) | O(1) |

`objects()` stays and copies `preorder()`. **Scale test:** `tests/scale_test.cpp` (MODULES) uses
`document_test`'s ratio style: the best of three runs at n = 5,000 and 2n, asserting `ratio < 3`.
It covers Select All, box-selecting 1,000, `prune`, 100 Delete and Set Parent polls, deleting 1,000
selected objects in one change, every world matrix, a transform-only change seen by the Outliner,
a merged drag of 100 objects over 200 commits, and 5,000 channels evaluated at 100 times. Absolute
budgets in Release: Select All of 10,000 under 20 ms, each poll after the first under 0.1 ms.

## 2. Shared base: `Ref` and `Time`

```cpp
struct Ref { std::string id; };             // with == and !=
struct Time { std::int64_t flicks = 0; };   // comparisons, Time ± Time, Time * int64
inline constexpr std::int64_t flicks_per_second = 705'600'000;
// Beyond 2^52 flicks (about 74 days) a time is refused, so arithmetic in double stays exact.
inline constexpr std::int64_t time_limit = std::int64_t(1) << 52;
using DocumentValue = std::variant<bool, std::int64_t, double, std::string, Vec3, Transform,
    DocumentColor, Ref, Time>;
```

- The `static_assert` becomes 9, and `ParameterType` gains `Ref` and `Time` with `has_type` cases.
  **Call:** neither is promptable in F1; a time comes from the playhead and a reference from a
  selection. Cost if wrong: two prompt types later.
- **Reference integrity.** `Document::apply` refuses a change that leaves a `Ref` naming a missing
  object ("Dangling reference: <object>.<property>"): a Ref the change sets or creates, or a
  removed object that a surviving object references. A reverse index `target -> [(object,
  property)]`, kept by `apply` and `replace`, finds referrers without a scan, so the cost follows
  the touched objects. `Document` gains
  `std::vector<std::pair<std::string, std::string>> referrers(std::string_view id) const`.
- **Removal helper.** `Change remove_with_referrers(const Document&, std::string_view id)` in
  `operators` removes the object and every object that refers to it, transitively, skipping
  descendants of removed objects. **Call:** every `Ref` is a dependency, so a referrer goes with
  its target: a channel with its cube, in F2 a link with its node. An operator that wants to unset
  a reference does so explicitly. Cost if wrong: an "optional reference" flag later. The scene's
  `object.delete` uses the helper, so deleting an animated cube deletes its channels in one step.
  Structured parts stay child objects; there is still no list or map value.
- **Project format version 2** adds the tags `"ref": "<id>"` and `"time": <integer flicks>`.
  Migration 1 → 2 only rewrites `version`. Version 1 readers refuse version 2 files. The `version1`
  fixture keeps loading; a `version2` fixture with a sequence, references and times is added, and
  a fixture with a dangling reference must refuse.
- **Fields** (installed `workbench`, by addition): `PropertyKind::Time` with a trailing
  `PropertyField::frame_rate` ({numerator, denominator}, default 24/1). The draft shows frames with
  up to three decimals; validation returns `std::int64_t` flicks, rounded to the nearest flick. A
  reference uses the existing `Choice` kind.

## 3. `EvaluatedView`

`core/operators/include/rmlui_visual/evaluated_view.hpp`:

```cpp
class OverrideSink {                      // a later set for the same pair wins
public:
    virtual ~OverrideSink() = default;
    virtual void set(std::string_view object, std::string_view property, DocumentValue value) = 0;
};
enum class PropertyState { Stored, Animated, Keyed };    // Keyed: a key sits at this time
struct EvaluationProvider {
    std::string id;
    int order = 0;                        // later applies later and wins: animation 100, graphs 200
    std::function<void(const Document&, Time, OverrideSink&)> evaluate;
    std::function<PropertyState(const Document&, Time, std::string_view object,
        std::string_view property, std::string_view component)> state;
    // The operator recording an edit of a driven property, or empty. It takes "object", the whole
    // new value in the property's own parameter ("transform", "color"), "time" and "gesture".
    std::function<std::string(std::string_view property)> commit_operator;
    // Takes "object", "property", optional "component" and "time", and keys that property.
    std::string key_operator;
};
class EvaluatedView {
public:
    explicit EvaluatedView(const Document& document);   // subscribes; the document outlives it
    void add_provider(EvaluationProvider provider);     // throws for an empty or duplicate ID
    bool remove_provider(std::string_view id);
    void set_time(Time time); Time time() const;
    // The last provider's override at the time, else the stored value.
    const DocumentValue* get(std::string_view object, std::string_view property) const;
    PropertyState state(std::string_view object, std::string_view property,
        std::string_view component = {}) const;
    const EvaluationProvider* driver(std::string_view object, std::string_view property) const;
    const EvaluationProvider* keying() const;           // the provider with a key_operator
    std::uint64_t revision() const;       // advances on a document change, a time or a provider
};
```

- It lives in `operators`, because F2's graphs and F4 also provide overrides and it needs only the
  document. The host owns one and lends it through a trailing `EvaluatedView* evaluated` in
  `ModuleContext`. **Call:** one time per host: every viewport and Properties show the current
  sequence's playhead. Cost if wrong: a second instance per view later.
- Evaluation is lazy: `get()` recomputes the override table once after the revision changed.
  Providers fill whole (object, property) values, so a component channel overrides a whole
  `Transform` built from the stored one.
- Reads switch to the view: `property_fields(const EvaluatedView&, const Selection&, const
  Translate*)`, `commit_property`'s reads of shown values, the renderer, picking, box selection, the
  Ctrl+drag start transforms, `object_world_matrix(const EvaluatedView&, id)` and the
  `WorldMatrices` cache. Operators' `execute` and `poll` keep reading the document.
- **Editing a driven value.** **Call:** an edit of an animated property records a key, as After
  Effects does with an armed stopwatch. A Properties commit or a Ctrl+drag on a driven property
  runs `driver->commit_operator(property)` with the whole new value and the time; it inserts or
  replaces a key for each animated component that changed and sets the stored value of components
  without a channel, in one change, and a drag's `gesture` merges it into one step. Cost if wrong:
  one operator's behavior. Blender's unkeyed edit that snaps back on the next frame surprises users.
- **Invalidation.** The viewport's tick compares `evaluated.revision()` instead of the document
  revision. The Properties pane refreshes values when it changed and rebuilds only for a new
  selection or form shape. The Outliner ignores time, because names are not animatable.
- **Cost.** The animation provider indexes each channel's target, address and keys sorted by time
  in flat arrays, updated per channel from `DocumentChange` detail and rebuilt on a replace. One
  time binary-searches each active channel; 5,000 channels take well under a millisecond. A key
  drag touches only the moved keys' channels. A time change costs one evaluation, not one per read.

## 4. Timeline schema

| Type | Parent | Property | Type | Default | Constraint (refused by operators) |
|---|---|---|---|---|---|
| `sequence` | root | `name` | string | "Sequence N" | non-empty after trim |
| | | `frame_rate_numerator`, `_denominator` | int | 24, 1 | > 0; a frame is whole flicks |
| | | `start`, `duration` | Time | frame 1, 250 frames (frames 1–250, Blender) | duration > 0; within `time_limit` |
| `track` | `sequence` | `name` | string | "Track N" | |
| | | `kind` | string | "animation" | `animation` (F4 adds `video`, `audio`) |
| | | `mute` | bool | false | |
| `clip` | `track` | `name` | string | "Clip N" | |
| | | `start`, `duration` | Time | the sequence's range | duration > 0; no sibling overlap |
| | | `offset` | Time | 0 | where content time 0 falls |
| `channel` | `clip` | `target` | Ref | — | required |
| | | `property`, `component` | string | —, "" | a numeric property; a valid address |
| `key` | `channel` | `time` | Time | — | clip-content time |
| | | `value` | double | — | finite |
| | | `interpolation` | string | "linear" when absent; new keys "bezier" | `constant`, `linear` or `bezier` |
| | | `left_time`, `right_time` | Time | 0 | left ≤ 0 ≤ right |
| | | `left_value`, `right_value` | double | 0 | finite |

- **Ordering.** Track sibling order is priority: a later track wins where two drive one property,
  and it is drawn above the earlier ones, as Blender's NLA and Resolve stack tracks. **Call:** the
  sibling order of clips and keys means nothing; the evaluator and
  the view sort clips by start and keys by (time, sibling order). A key drag is then only Set
  edits, which the undo coalescing keeps linear; reordering would add Move edits to every commit.
  Cost if wrong: a reorder pass in the operators.
- **Validation.** `Document::apply` checks structure and references only. Operator polls refuse
  overlapping clips, wrong parents, inexact rates, non-finite values, times beyond `time_limit` and
  addresses that do not fit. The evaluator tolerates hand-edited files: overlapping clips resolve
  to the later sibling, and an address that no longer fits is skipped.
- **Duplicate key times.** **Call:** inserting at an existing time replaces that key's value; a key
  moved or dragged onto another key of its channel replaces it in the same change (the listed key that
  comes last among its siblings stays), and `key.set_time` refuses to put two keys of one channel at one
  time. Keys at one time in a hand-edited file evaluate as a step to the later sibling. Cost if wrong:
  a merge rule, or a later "Clean Keys" operator.
- **Addresses.** **Call:** one channel per scalar, as Blender's F-curves: `""` for a `double`, `x`,
  `y`, `z` for a `Vec3`, `translation.x` through `scale.z` for a `Transform`, `r`, `g`, `b`, `a`
  for a `DocumentColor`. Integers, booleans, text and references are not animatable in F1. Cost if
  wrong: a new address form, which a string admits without a format change. A key sits at depth 5,
  far below the 256 cap.

## 5. Evaluation (`core/animation`)

```cpp
struct FrameRate { std::int64_t numerator = 24, denominator = 1; };
bool exact(FrameRate rate); Time frame_time(std::int64_t frame, FrameRate rate);
double frame_at(Time time, FrameRate rate);              // fractional
enum class Interpolation { Constant, Linear, Bezier };
struct Key { Time time; double value = 0; Interpolation interpolation = Interpolation::Linear;
    Time left_time, right_time; double left_value = 0, right_value = 0; };
double evaluate_keys(const std::vector<Key>& sorted, Time time);
class AnimationIndex {           // one document, one sequence; subscribes and updates per change
public:
    AnimationIndex(const Document& document, std::string sequence);
    void set_sequence(std::string sequence);                 // rebuilds
    void evaluate(const Document& document, Time time, OverrideSink& out) const;
    PropertyState state(Time time, std::string_view object, std::string_view property,
        std::string_view component) const;
};
EvaluationProvider animation_provider(std::shared_ptr<AnimationIndex> index);
```

- The segment from key i to i+1 uses key i's interpolation. Constant holds key i's value; linear
  interpolates on time; bezier uses P0 = (t0, v0), P1 = (t0 + right_time, v0 + right_value),
  P2 = (t1 + left_time, v1 + left_value), P3 = (t1, v1), with handle times clamped to the segment
  so time is monotonic, solved for the curve parameter by Newton's method (at most 8 steps, then
  bisection). Times become doubles relative to the segment start; `time_limit` keeps them exact.
  Values are summed relative to v0, so flat handles (zero values) give a segment that is monotone
  between its keys and holds two equal values exactly; such a flat segment is clamped into its two
  values, so rounding near a key never carries it past them.
- **Extrapolation.** **Call:** constant: the first key's value before it and the last key's after
  it, Blender's default. Cost if wrong: a per-channel mode later.
- A clip is active for `start <= t < start + duration`, with content time `t - start + offset`.
  Muted tracks are skipped. A property no active clip drives keeps its stored value.
- Headless `animation_test`: each interpolation at ends and midpoint, bezier monotonicity with
  extreme handles, extrapolation, clip windows and offsets, track priority, component writes that
  leave the other components stored, exact frames at 24, 25, 30, 24000/1001, 30000/1001 and
  60000/1001, an incremental index that matches a full rebuild after random edits, and scale.

## 6. Operators

`core/animation` holds pure change builders and poll checks, tested headless. `modules/timeline`
registers them with schemas and fallbacks, as `scene` does. Without a "key", "clip", "track" or
"item" parameter an operator acts on the timeline selection, or on the context item alone when
that item is not selected. The F0 carry rule holds: an item whose ancestor is also acted on is
carried by it.

| Operator | Parameters (required in bold) | Notes |
|---|---|---|
| `sequence.add` | `name` String | with one animation track |
| `sequence.set_range` | `sequence` String, **`start`**, **`duration`** Time | |
| `sequence.set_rate` | `sequence` String, **`numerator`**, **`denominator`** Integer | refuses inexact |
| `track.add` | **`sequence`** String, `name` String | appended last |
| `track.set_mute` | `track` String, **`mute`** Bool | |
| `clip.add` | **`track`** String, **`start`**, **`duration`** Time | without room, on a new track right after it (Blender's NLA) |
| `clip.set_range` | `clip` String, **`start`**, **`duration`** Time, `offset` Time, `gesture` Integer | move, trim |
| `clip.split` | `clip` String, **`time`** Time | keys keep content times |
| `key.insert` | **`channel`** String, **`time`** Time, **`value`** Real, `interpolation` String | replaces at equal time; bezier when omitted, flat third handles |
| `key.set_time` | `key` String, **`time`** Time, `gesture` Integer | a drag sets each key |
| `key.set_value` | `key` String, **`value`** Real, `gesture` Integer | |
| `key.set_interpolation` | `key` String, **`interpolation`** String (choices) | bezier: flat third handles |
| `key.set_handles` | `key` String, **`left_time`**, **`right_time`** Time, **`left_value`**, **`right_value`** Real | |
| `timeline.delete` | `item` String | keys to sequences |
| `animation.key_property` | `object` String, **`property`** String, `component` String, **`time`** Time | creates what it lacks |
| `animation.set_transform` | **`object`** String, **`transform`** Transform, **`time`** Time, `gesture` Integer | commit operator |
| `animation.set_color` | **`object`** String, **`color`** Color, **`time`** Time | commit operator |

- `animation.key_property` creates the sequence, track, clip and channel it needs and extends the
  clip to cover the key, in one step. Without "object" it keys the object selection.
- **Call:** one commit operator per animatable property type, matching `object.set_transform` and
  `object.set_color`, so every operator keeps a declared schema for F5; a single operator would
  need a value of any type. Cost if wrong: one generic operator later.
- Refusals are full sentences: "Select a key.", "The key does not exist.", "Clips on one track
  cannot overlap.", "A frame rate must give whole flicks per frame.", "A time must lie within
  about 74 days of zero.", "A value must be a finite number.", "The property cannot be animated."
- Drags pass `gesture`, so a drag is one step, and F0's undo coalescing keeps it linear.

## 7. Transport and time

- `TimelineModule` owns the current sequence, a playhead per sequence, play state, loop and rate:
  all view state. **Call:** none of it persists in F1; an opened project shows its first sequence
  at its start. Cost if wrong: a stored "current frame" later, as Blender keeps.
- Transport is actions with `palette` placements; the keys work while the timeline has focus:

  | Action | Key | When / enablement |
  |---|---|---|
  | `timeline.play_pause` | Space | `timeline.focus` |
  | `timeline.stop` (pause, go to start), `timeline.loop` (checked) | — | |
  | `timeline.next_frame`, `timeline.previous_frame` | Right, Left | `timeline.focus` |
  | `timeline.first_frame`, `timeline.last_frame` | Home, End; also Shift+Left, Shift+Right | `timeline.focus` |
  | `timeline.next_key`, `timeline.previous_key` | Up, Down | `timeline.focus` |
  | `timeline.key_transform`, `timeline.key_color` | I, — | `scene.selectionCount > 0` |

  The context keys are `timeline.playing`, `timeline.loop`, `timeline.focus` and
  `timeline.hasSequence`. The key actions run `animation.key_property` at the playhead, filling the
  time as Ctrl+drag fills a transform.
- **The clock.** While playing, `TimelineModule::tick` advances the playhead by wall time times
  the rate. **Call:** it rounds down to the sequence's frame grid, so playback shows whole frames
  and drops frames on a slow display. Cost if wrong: one line for sub-frame playback. At the range
  end, loop wraps; otherwise play stops on the last frame. `tick` returns true while playing, so
  the host draws every frame, paced by presentation; paused, it returns false and the host idles.
  Every playhead change calls `evaluated.set_time`. Times show as frames; timecode waits.
- **Edits during playback.** **Call:** an edit never pauses (Blender). A commit keys its own time,
  the view's time when the edit was made, and playback goes on; a viewport drag of a driven object
  records, keying each move at the view's time then with the pose evaluated there plus the drag's
  offset, in one undo step. Paused, a commit at another time seeks the playhead there. The base
  pose comes from the animation as it stood when the drag began, never from the live evaluated
  pose, which already holds the drag's own keys and would count the offset twice; Escape or a lost
  focus cancels the drag and takes back what it recorded.

## 8. Views

### Canvas requirements (`core/canvas`)

The timeline needs an element that draws and hit-tests many simple items in a zoomable plane. This
section says what it must do; the spike decides how.

- **Coordinates.** Content space is (x, y) in doubles. The view transform has independent x and y
  scale and offset, so time zooms without stretching rows. `to_view()` and `to_content()` convert.
- **Items.** Each has a stable string ID, a layer and a role: rectangles and rounded rectangles,
  polylines with a dp width, small markers such as diamonds sized in dp regardless of zoom, and
  text runs clipped to a rectangle. A host replaces a layer's items; only items in the visible
  rectangle plus a margin produce geometry.
- **Hit testing.** `hit(view_point)` returns the topmost item ID, with a dp slop for markers and
  lines; `hit_rect(view_rect)` returns IDs for box selection. Both cost O(visible items) or less.
- **Theming.** A role names a `--vscode-*` color read from the element: selections use the list
  selection colors, the playhead `focusBorder`; high contrast adds `contrastBorder` outlines.
  Lengths follow the dp ratio. No layers, filters, shadows or gradients, so OpenGL and Dawn draw
  the same and log nothing. The token check covers the sources.
- **Input and accessibility.** It reports pointer down, drag (after the 3 dp slop), up and click in
  content coordinates with modifiers, the wheel (Ctrl zooms x at the pointer) and keys, and never
  acts on them. Items with an accessible name are published as host controls (role, name,
  selected); arrow keys move between them and Enter activates.
- **Pending the spike:** (1) text: pooled RmlUi text elements over a mesh, or glyph quads in the
  element; (2) retained versus rebuilt geometry and the update granularity; (3) anti-aliasing of
  lines and markers; (4) per-frame item and text limits and the culling margin; (5) whether rounded
  rectangles are meshes or RmlUi boxes.

### Timeline view (`modules/timeline`)

- A `ViewPaneDescriptor` in `ViewArea::Panel`, titled "Timeline": a header with transport buttons
  and the time readout, a ruler, track names on the left and the canvas on the right.
- The ruler uses a new `TimeAxis` in `model` (installed, by addition); `TimelineAxis` stays:

  ```cpp
  struct TimeTick { double frame; bool major; };
  struct TimeAxis {
      double first_frame = 0, frames_per_dp = 1;
      float left = 0, width = 0;                              // dp
      float x(double frame) const; double frame_at(float x) const;
      void zoom_at(float x, double factor);                   // keeps frame_at(x)
      void scroll(float dp);
      std::vector<TimeTick> ticks(float min_spacing_dp, double frames_per_second) const;
  };
  ```

  Ticks fall on 1, 2, 5 or 10 frames and on whole seconds and minutes.
- **Rows.** A row per track with its clips; under a clip, expandable rows per target object, then
  per property, with key markers. Collapse state is view state.
- **Playhead and selection.** A line across the rows; a click or drag on the ruler seeks. A click
  selects a key, clip or track in the timeline selection; Shift adds, Ctrl toggles, an empty-area
  drag boxes and Escape clears, as in the viewport and the Outliner.
- **Drags.** Selected keys move in time with one `key.set_time` per key and one gesture; a clip's
  body moves it and an edge trims it. **Call:** drags snap to whole frames, and to the playhead and
  clip edges within 6 dp; Alt disables snapping. Cost if wrong: one modifier. Delete runs
  `timeline.delete`, and the transport keys of section 7 apply.
- **Key strip.** For the primary selected key, a row of property-panel fields shows time, value,
  interpolation and, for bezier, the four handle numbers. This edits values and handles without a
  curve editor.
- **Context menu.** A right-click raises a request through `TimelineModule::take_menu_request()`
  for the action surface `timeline.context` (interpolation, Delete, Insert Key). The host opens it
  with `capture_actions(surface, context)`, as it opens a menu bar menu. **Call:** no Quick Pick
  owner helper and no `Workbench` in `ModuleContext`; the host keeps owning the Quick Pick. Cost if
  wrong: the helper later. With no sequence the view shows "No sequence yet." and "Add Sequence".

### Scrubber colors and property fields

`TimelineScrubber` draws literal colors in `media_widgets.cpp`. It reads from its element
`--vscode-scrollbarSlider-activeBackground` for the range, `-background` when disabled, and
`--vscode-foreground` (`--vscode-focusBorder` focused) for the handle; the example checks its pixels
in a dark and a light theme.

`PropertyField` and `PropertyComponent` each gain a trailing `PropertyKeyState key` (`None`,
`Animated`, `Keyed`; default `None`). The markup adds a key button with the ID
`<field>-key` and the class `.property-animated` or `.property-keyed`, tinted from color IDs added
through `color_ids.txt`. The inspector fills the state from `evaluated.state()`, and the button runs
`evaluated.keying()->key_operator` at the time.

**Curve editor. Call:** deferred to its own phase after F1. The key strip edits values and handles,
and the timeline is usable without curves; a curve editor is a second canvas view with its own
selection and handle drags, about a third of this phase again. Cost if wrong: numeric easing.

## 9. Module services

`ModuleContext` gains trailing `EvaluatedView* evaluated` and `ObjectTypes* types`, consumed by the
scene, inspector, viewport and timeline. **Call:** `jobs` and `settings` are deferred again:
evaluation is synchronous and cheap, and the only setting candidate, timecode display, is out of
scope. Cost if wrong: two trailing pointers. The Quick Pick owner helper is deferred (section 8),
and polls are already safe at the registry.

## 10. Workspace pages

**Call:** pages become a phase of their own after F1. They change the layout format to version 5
on the installed `model`; they need a shortcut layer per page from `Settings`, whose two scopes are
fixed in an installed header; and they need a switcher in the title bar. None of that touches
animation, so it would only widen F1's risk. F1 puts the timeline in the bottom panel, which a user
can resize and hide. Cost if wrong: the Animation page arrives a phase later.

## 11. Studio

- The studio lends the `EvaluatedView` and the `ObjectTypes` and attaches the timeline module. New
  documents stay empty; the first Insert Key creates a sequence (24 fps, frames 1 to 250), a track, a
  clip and a channel in that key's step. The timeline is in the bottom panel, open by default, and
  the View menu gains "Timeline". The context menu uses the existing menu path.
- **Done when** `rmlui_visual_studio --check`: with cube-1 selected, I at frame 1 keys x = 0, and
  at frame 49 a Ctrl+drag to x = 4 keys through the commit operator; play draws each frame and pause
  idles (`idles()`) on a pixel-stable frame; seeking to 1, 25 and 49 puts the cube, read from
  pixels, at x = 0, 2 and 4; loop wraps; Save and Open restore the sequence, references, times and
  pixels from version 2; every edit undoes to the empty document and redoes; deleting cube-1
  deletes its channels and undo restores them; a key drag and a clip drag are one step each.
- The OpenGL example draws a canvas of 1,000 items and checks hit tests, culling, a text run's
  pixels and both themes; the studio draws the timeline on Dawn.

## 12. Phase boundaries

**Not in F1:** video and audio clips and decoding (F4); node graphs and graph providers (F2); the
curve editor, workspace pages and timecode display (later phases); onion skinning, clip blending,
NLA strips, drivers and expressions; auto-key modes, keying sets, cyclic extrapolation and "Clean
Keys"; multiple playheads and a saved playhead; a document-wide frame rate.

**Lanes.**

```
A scale pass ──────────┬─► C EvaluatedView, consumers ─┬─► F timeline module ─► G studio
B Ref, Time, format 2 ─┼─► D animation core ───────────┤
E canvas (after spike) ────────────────────────────────┘
```

| Lane | Contents | Depends on | Tasks |
|---|---|---|---|
| A | `Selection`, call sites, `ObjectTypes`, Outliner filter, scene helpers, `preorder()`, sibling compaction, scale test | — | 5 |
| B | `Ref`, `Time`, parameter types, reference index, `remove_with_referrers`, format 2, `PropertyKind::Time` | A's `document.cpp` edits | 5 |
| C | `EvaluatedView`, evaluated reads in scene, inspector and viewport, `WorldMatrices`, field key state | A, B | 4 |
| D | `core/animation`: rates, interpolation, index, provider, change builders, tests | B, C's header | 4 |
| E | `core/canvas`: element, items, hit tests, culling, theming, accessibility, example check | the spike | 5 |
| F | timeline module: operators, transport, view, key strip, context menu, `TimeAxis`, scrubber | C, D, E | 7 |
| G | studio, the done-when check, README, CLAUDE.md, coverage | all | 3 |

A and E start at once; B follows A's `document.cpp` changes or shares A's worktree; D starts on C's
agreed header. **Size:** about 33 tasks against F0's 20, so 1.5 to 2 times F0's effort; the canvas
and the timeline view are the least predictable.

**Risks.**

| Risk | Response |
|---|---|
| Canvas text is slow or blurry | the spike decides; pooled RmlUi text is the fallback |
| The `Selection` change touches every module and check | lane A first, with the scale test |
| Reference checks slow `apply` | the reverse index and a ratio test in `document_test` |
| Playback stutters | `tick` asks for every frame while playing; a check measures the advance |

## 13. Approaches considered

**Selection model.** (1) One mixed selection, F0's: keys would deselect cubes and every consumer
would filter by type. (2) One type, an instance per scope: **picked**, as animation tools behave.
(3) A registry of named selections in `ModuleContext`: general, but no third scope before F2.

**Where overrides apply.** (1) An `EvaluatedView` with ordered providers: **picked**, one read path
that F2 and F4 extend. (2) Writing evaluated values into the document on each time change: it
dirties the document and floods undo. (3) Each consumer calling the evaluator: it couples the
inspector and viewport to animation and gives graphs a second path.

**Canvas ownership.** (1) Inside the installed `workbench`: it freezes an API that F2 will bend.
(2) A non-installed `core/canvas`: **picked**, free to change until F2, then promoted. (3) Pooled
RmlUi elements alone: too slow for thousands of keys; it stays the spike's text fallback.

## Left to the plan

- Task boundaries per lane, whether A and B share a worktree, and the order in which tests and the
  studio check move to the `Selection` methods.
- The canvas item structs and update calls, after the spike.
- Palette placements, groups, orders and titles of the new operators and actions.
- Where `ObjectTypes` lives, the `WorldMatrices` cache's shape and the key-state color IDs.
- The scale test's absolute budgets, and how the check reads the cube's position from pixels.

## Open to the owner

1. Editing an animated value keys it at the playhead (After Effects), not an unkeyed edit (Blender).
2. Workspace pages and the curve editor are split out of F1.
3. Timeline items have their own selection, separate from objects.
4. Every `Ref` is a dependency: deleting a target deletes its referrers.
5. The playhead and current sequence are not saved with the project.
6. Playback snaps to whole frames.
7. New keys are Bezier with flat third handles (Blender), not linear; an absent interpolation reads as linear.
8. The canvas is a non-installed target until F2.
9. Duplicate key times may remain after a drag.
10. Timecode display, `ModuleContext::jobs` and `settings` wait.
