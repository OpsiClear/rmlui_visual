# Canvas and Modules Reference

> Deep reference extracted from `README.md`. Start with [`README.md`](../../README.md) and [`docs/NATIVE_UI_INTEGRATION.md`](../NATIVE_UI_INTEGRATION.md) for the concise native integration guide and starter example.

## Documents, operators and project files

The `operators` target holds the data that modules edit and the evaluated view
that shows it at a time, and the `jobs` target runs work off the UI thread.
Both are headless and build in every configuration. The `project` target reads
and writes documents as files, and the `animation` target evaluates and keys
animation stored in documents. Both are headless and build with
`RMLUI_VISUAL_BUILD_MODULES`. The modules in
[Dawn renderer and modules](#dawn-renderer-and-modules) edit documents
through these targets.

### Documents and operators

A `Document` from `rmlui_visual/document.hpp` holds objects. Each has an ID, a
type, typed properties, an optional parent and ordered children.
`preorder()` returns every ID in pre-order, roots first in their order, from a
cache that stays valid until the next `apply()` that changes the document, a
`replace()` or a move from it. `objects()` returns a copy of it. Both fill the
cache, so two threads must not call them on one document at the same time.
`parent()`, `children()`, `roots()` and `is_ancestor()` read the hierarchy. A
property value is a `DocumentValue`: `bool`, `std::int64_t`, `double`,
`std::string`, `Vec3`, `Transform`, `DocumentColor`, `Ref` or `Time`.
`DocumentColor` is straight-alpha RGBA with channels nominally from 0 to 1,
and a value outside that range is kept as it is. `parse_color()` reads
`#RRGGBB` or `#RRGGBBAA`, and `format_color()` writes upper-case `#RRGGBBAA`,
clamping each channel.

A `Change` lists edits: `create()`, `create_child()`, `remove()`, `set()`,
`unset()` and `move()`. `remove()` takes the object's descendants with it. A
`move()` position is the object's final index among its new siblings, counted
with the object taken out. `Document::apply()` validates every edit before
changing anything, so a refused change throws `std::invalid_argument` and
leaves the document untouched, and it returns the `Change` that reverses it.
One undo of a removal restores the subtree with its properties and sibling
positions. `apply()` refuses an edit that would place an object deeper than
`document_max_depth`, 256 levels with a root at depth 1, so every document can
be saved. Its cost follows what the change touches, not the document's size.
When a change's only edits of a parent's children list are removals of its
direct children, the list is compacted once instead of shifting once per
removal, so removing a tenth of many siblings stays linear.

A `Ref` names another object by ID, or the object itself. A `Time` is a whole
number of flicks, `flicks_per_second` (705,600,000) to the second, so every
common frame rate has whole-flick frames. `Time` compares, adds, subtracts and
multiplies by an integer, and overflow is the caller's to avoid. The document
and project files hold any `std::int64_t` time. `time_limit` is 2^52 flicks,
about 74 days, and `within_time_limit()` is true from `-time_limit` to
`time_limit`. Refuse a time beyond it in an operator that takes one;
`key_property()` refuses with "A time must lie within about 74 days of zero."
The animation evaluator ignores keys and clips beyond it, so its arithmetic
never overflows.

`apply()` keeps references whole. It judges them on the state after the whole
change, so a change may create a target after its referrer, or remove a target
with its referrers in any order. A change that leaves a `Ref` naming a missing
object throws `std::invalid_argument("Dangling reference: <object>.<property>")`
and changes nothing. `referrers(id)` returns the `Referrer`s, an object and a
property each, whose `Ref` names the ID, in no set order. The document keeps
them in a reverse index, so a reference edit costs the same whatever the
number of referrers and a lookup costs what it returns, and copies, moves and
`replace()` carry it. `remove_with_referrers(document, ids)` returns a
`Change` that removes the objects and, transitively, every object that refers
to one of them or to one of their descendants, in one change. Unknown IDs are
skipped.

`subscribe()` registers a listener, which a module holding the read-only
document may do. It receives a `DocumentChange`: `changes` lists each touched
object once, in first-touch order, with the properties set or unset on it and
whether it was `created`, `removed` or `moved`, and `revision` is the
document's revision after the change. A set to the stored value and an unset
of an absent property touch nothing. `revision()` increases on every apply
that touched something. A listener must not call `apply()` or `replace()` on
the document that notifies it; both throw `std::logic_error` then. Every
listener runs even when one throws, and the first exception then reaches the
caller, whose change has already been made.

`Document::replace()` is the one change that bypasses operators, for New and
Open. It takes another document's objects, keeps this document's listeners,
raises the revision past both documents' revisions, and notifies with
`DocumentChange::replaced` set and empty object lists. A document can be
copied, which copies its objects and revision but not its listeners, and
moved, but it has no assignment, so `replace()` is the one way to swap an
observed document's content. Do not move from a document that has listeners;
`listener_count()` tells whether it has any.

`UndoStack` subscribes to its document. Construct it right after the document,
so it is notified before other listeners. A `replace()` drops every step and any
open group, and the replaced content becomes the saved state. `state()`
identifies the document state at the cursor, and a commit that changes the
document, one that merges into a step included, gives a new state. Take
`state()` when a save copies the document and pass it to `mark_saved()` when the
save completes, so edits made while it ran stay unsaved. `modified()` is true
while the state differs from the saved one. When a listener throws, or calls
`clear()`, during a commit, undo or redo, the change stays in the document, the
stack drops every step, the document stays modified until the next save, and the
exception reaches the caller. `clear()` drops every step and any open group and
keeps `modified()` as it was, so a Clear Undo History command never makes
unsaved work read as saved; only a `replace()` and `mark_saved()` mark the
document saved. `clear_count()` counts the clears, those of a `replace()` and of
a throwing listener included, so a guard can tell whether a run dropped the
steps.

`begin_group(label, merge_key)` and `end_group()` make the commits between them
one step, and the commits' own merge keys are ignored. A group with a merge key
continues the last step instead when that step has the same key and nothing
came between, as consecutive commits with one key merge, so a gesture whose
every move is a group stays one step. While a group is open, `can_undo()` and
`can_redo()` are false and both labels are unspecified. Each commit, in a group
too, is applied by itself and must leave the document consistent, so a group
removes a referrer before its target. Undo and redo apply a whole step at once
and are never refused, because every state a step joins was consistent.

`discard(merge_key)` takes back a cancelled gesture without a trace. When the
last step was made by commits or groups with that merge key and no step came
after it, it applies the step's inverse and drops it, so redo cannot bring it
back, and the redo steps that the gesture's first commit dropped come back
after the cursor as they were. A commit outside the step, an undo, a redo or a
clear in between keeps those redo steps dropped. It returns false and changes
nothing for any other last step or an empty key, and throws
`std::logic_error` while a group is open, as `undo()` does.

Every document edit goes through an operator in `OperatorRegistry`, and every
operator is also an action, so the palette, menus and shortcuts reach it.

### Running operators

Construct the document first, then its `UndoStack`, then the
`OperatorRegistry` with `OperatorRegistry(Document&, UndoStack&,
ActionRegistry&)`. The registry adds `edit.undo` and `edit.redo` to the action
registry, and its destructor removes them with every operator, so destroy it
before the other three. `document()` and `undo()` return the document and the
stack it was given, for observers such as a guard that must notice a clear.

An operator is up to three functions:
- `Execute`, `Change(const Document&, const OperatorParams&, const
  ActionContext&)`, returns the change to make. It reads the document and does
  not apply the change: `run()` commits it through the `UndoStack`, which
  applies it and records its inverse.
- `Poll`, `ActionStatus(const Document&, const OperatorParams&, const
  ActionContext&)`, is optional. It says whether the operator can run, with a
  full-sentence `disabled_reason` when it cannot. It gets the parameters with
  the initial values filled in, and an action's status calls it without the
  other parameters, so it must not assume that a parameter is present.
- `MergeKey`, `std::string(const OperatorParams&, const ActionContext&)`, is
  optional. Consecutive commits with the same non-empty key merge into one
  undo step, as the events of a drag do. A merged or grouped step costs time
  and memory in proportion to the objects and properties it touches.

`OperatorParams` maps parameter names to `DocumentValue`s. Pass text as
`std::string`, not as a string literal, which would become a `bool`.

```cpp
Document document;
UndoStack undo(document);
ActionRegistry actions;
OperatorRegistry operators(document, undo, actions);

operators.add(OperatorDefinition{{"object.resize", "Resize Object", "Object"}, "Sets the size of an object.",
        {{"object", "The object to resize.", ParameterType::String, true},
            {"size", "The new edge length.", ParameterType::Real, false, DocumentValue(1.0)}}},
    [](const Document&, const OperatorParams& params, const ActionContext&) {
        Change change;
        change.set(std::get<std::string>(params.at("object")), "size", params.at("size"));
        return change;
    },
    [](const Document& document, const OperatorParams& params, const ActionContext&) {
        ActionStatus status;
        const auto object = params.find("object");
        if (object != params.end() && !document.contains(std::get<std::string>(object->second))) {
            status.enabled = false;
            status.disabled_reason = "The object does not exist.";
        }
        return status;
    });

const auto result = operators.run("object.resize", {{"object", std::string("cube-1")}, {"size", 2.0}});
if (!result) std::cerr << result.reason << '\n';
```

Add an operator with an `OperatorDefinition`: its `ActionDefinition`, a
one-sentence description and its `OperatorParameter`s. A parameter has a name,
a one-sentence description, a `ParameterType` (`Bool`, `Integer`, `Real`,
`String`, `Vec3`, `Transform`, `Color`, `Ref` or `Time`, one per
`DocumentValue` alternative, so a `Time` parameter refuses a plain
`std::int64_t`), whether it is required, an optional initial value for an
optional parameter, and, for a String, the choices it allows. `add()` throws
`std::invalid_argument` for a bad declaration. An `ActionDefinition` alone
adds an undeclared operator, whose runs pass their parameters through
unchecked. `describe()` returns an operator's `OperatorDescription`, with
`declared` false for an undeclared one, and `list()` returns the declared
operators sorted by ID, so tools built from the list always have a schema.
`is_promptable()` tells which parameter types a prompt can ask for: String,
Integer, Real and Color.

`run()` returns an `OperatorResult`, which converts to `bool` like
`PropertyValidation`. It holds `done`, a full-sentence `reason` when the run
was refused, the `created` IDs in edit order, and `error`, the message of an
exception that was turned into the refusal, for the host's log. `run()` fills
omitted parameters with their initial values, then refuses an unknown
operator, parameters that break the declaration and a disabled poll, with the
reason. A change that alters nothing succeeds without an undo step. An
exception from `Execute` reaches the caller and leaves the document and the
undo stack unchanged. A poll is a query, so its exceptions are caught: the
action is disabled with "The operator is not available.", and `run()` and
`poll()` refuse with that reason and the exception's message in `error`. The
action's status, which hosts ask for every frame, carries no message, so log
`error` from a run or an explicit `poll()` only. `poll()` answers as `run()`
would without running. An `OperatorGroup` makes the runs made during its
lifetime one undo step, and ends the group even when a run throws. Pass it a
merge key to continue the step of the group before it with the same key, as a
drag whose every move runs several operators does. `begin_group()`,
`end_group()` and `discard()` forward to the `UndoStack` for a module that
holds only the registry.

### Evaluated values

A document stores values. What a user sees at a time can differ where an
animation drives a property. `EvaluatedView` from
`rmlui_visual/evaluated_view.hpp` lays the overrides of its
`EvaluationProvider`s over the document at its `time()`, computes them on
demand and never writes them to the document. Read shown values with
`get(object, property)`, which returns the override of the provider with the
highest `order`, the latest added among equal orders, else the stored value,
or null when neither exists. The pointer stays valid until the view's revision
changes. Edits still write stored values through operators.

```cpp
EvaluatedView view(document);
EvaluationProvider drift;
drift.id = "example.drift";
drift.order = 100;
drift.evaluate = [](const Document& document, Time time, OverrideSink& sink) {
    const auto* stored = document.get("cube-1", "transform");
    if (!stored || !std::holds_alternative<Transform>(*stored)) return;
    auto transform = std::get<Transform>(*stored);
    transform.translation.x += double(time.flicks) / flicks_per_second;
    sink.set("cube-1", "transform", transform);
};
view.add_provider(std::move(drift));
view.set_time(Time{2 * flicks_per_second});
// The stored transform moved two units along x.
const auto& shown = std::get<Transform>(*view.get("cube-1", "transform"));
```

A provider has an `id`, an `order` (the animation provider's is 100), and an
`evaluate` function of the document and the time that sets whole values
through the `OverrideSink`. A provider that drives one component, such as a
transform's x translation, builds the whole value from the stored one. Order
resolves conflicts and does not compose them: a later provider's whole value
replaces an earlier one's. An override counts only where the document stores
the property with a value of the same type, so a reader's `std::get_if` sees
the type the document holds, and a property the document does not store
cannot be driven. `Ref` overrides are ignored, because references are not
animatable. `add_provider()` throws `std::invalid_argument` for an empty or
duplicate ID or a missing `evaluate`, and `remove_provider()` returns whether
the ID was there.

The other members are optional:
- `state` returns a `PropertyState` for a pair and a component: `Stored`,
  `Animated` or `Keyed` (a key sits at this time). Without it a driven pair is
  `Animated`. `EvaluatedView::state()` is `Stored` for an undriven pair, and
  an empty component asks about the whole property.
- `commit_operator(property)` returns the ID of the operator that edits that
  driven property. Leave the function empty, or return `""`, to refuse edits.
  Consumers call it directly and guard it, because it may throw.
- `key_operator` names the operator that keys values, and `keying()` returns
  the last provider, by order, that has one.
- `revision` changes whenever something outside the document and the time
  changes what `evaluate` sets. Leave it empty for a provider that depends on
  the document and the time only. The view calls it on every read, so it must
  cost O(1) and should not throw: a throw drops the provider's overrides until
  it answers again.
- `bind` returns the provider for another document, normally a copy of this
  one, that evaluates it as this provider evaluates its own.
  `EvaluatedView::bound_to(document)` returns a view of that document at this
  view's time with every provider bound through its `bind`, in the same
  order, or added as it is without one. The document must outlive that view,
  and the call costs what each `bind` costs, such as indexing the copy.

`driver(object, property)` returns the provider whose override `get()` returns,
or null. It and `keying()` stay valid until a provider is added or removed.
A consumer that edits a property asks `driver()` first. For an undriven
property it runs the usual operator, which writes the stored value. For a
driven one it runs the driver's commit operator with "object", the whole new
value in the property's own parameter ("transform", "color" or "name"), "time"
with the view's time when the edit is made (for a drag, the time of each
move) and, for a drag, "gesture" when the operator declares it or is
undeclared. A drag that keys while the time moves reads each move's base
through `bound_to()`, as the viewport's Ctrl+drag does (see
[Modules](#modules)). Without a commit operator the edit is refused with "The
property is animated. Edit its keys instead."

`revision()` is never 0. It advances on a document change, a different time,
an added or removed provider and a change of a provider's revision, so compare
it with the one a frame used to know whether to draw again. Revisions come from
one process-wide counter, so no two views ever report the same one, and a
consumer that stores a view's address and revision sees every change, even
when a new view takes a destroyed one's address. The view folds the document's
revision in lazily and does not subscribe to the document, so listener order
never hands a reader a stale value. A provider that throws contributes nothing
for that revision, and its message waits in `take_errors()` for the host's
log, once while it waits. A provider must not use the view it is registered
with: such a call throws `std::logic_error`, and the provider contributes
nothing. The view reads the document by reference and must not outlive it. A
view over a document that is later moved from, or passed as the source of
`replace()`, is stale; discard it. A view neither copies nor moves, and it
belongs to the UI thread.

### Background jobs

`JobSystem` from `rmlui_visual/jobs.hpp` runs work on worker threads, one
fewer than the hardware threads and at least one, unless the constructor gets
a count. `submit<T>(work, on_complete)` takes a work function
`T(JobProgress&)`, which runs on a worker, and a completion
`void(JobResult<T>)`, which runs on the thread that calls `drain()`. Call
`drain()` once per frame on the UI thread. A `JobResult<T>` holds the `value`
when the work returned, the exception's message in `error` when it threw, and
`cancelled` when the job was cancelled before its completion ran. The work
never touches the document, RmlUi or the GPU: hand it copies, and apply its
result in the completion. `JobProgress::report()` publishes a fraction and a
phase, and long work stops when `cancelled()` turns true. The `JobHandle` that
`submit()` returns gives `status()`, `cancel()`, `finished()` and `wait()`,
which waits for the work but not for its completion. The destructor cancels
every job, joins the workers and runs no pending completion. A host that waits
for events sets a wake callback (see
[Embed in an application](WORKBENCH_REFERENCE.md#embed-in-an-application)).

Save a document by copying it and taking `state()` on the UI thread. The
work saves the copy, and the completion marks that state saved, unless the
document was replaced meanwhile, which `clear_count()` shows.

```cpp
auto copy = std::make_shared<const Document>(document);
const auto state = undo.state(), clears = undo.clear_count();
jobs.submit<bool>([copy, path](JobProgress&) {
    save_project(*copy, path);
    return true;
}, [&undo, state, clears](JobResult<bool> result) {
    if (result.value) {
        // After a replace or a clear while the save ran, the open document is not what the file holds.
        if (undo.clear_count() == clears) undo.mark_saved(state);
    } else if (!result.cancelled) {
        show_error(result.error);
    }
});
```

Load a document in the work and replace the open one in the completion, unless
the document changed while the file loaded. Report that instead of losing the
change.

```cpp
const auto state = undo.state(), clears = undo.clear_count();
jobs.submit<Document>([path](JobProgress&) { return load_project(path); },
    [&document, &undo, state, clears](JobResult<Document> result) {
        if (result.cancelled) return;
        if (!result.value) return show_error(result.error);
        if (undo.state() != state || undo.clear_count() != clears)
            return show_error("The document changed while the file was loading.");
        document.replace(std::move(*result.value));
    });
```

### Project files

The `project` target reads and writes a `Document` as versioned JSON. It
builds with `RMLUI_VISUAL_BUILD_MODULES` and uses the JSON library privately,
so the headless build still fetches nothing.

`write_project()` returns the document as project JSON, and the same document
always gives the same bytes. `read_project()` builds a new document from it.
`save_project()` writes a temporary file beside the path, named after the
path with the process ID, a serial number and `.tmp`, flushes it to the disk
and moves it over the path, so the path holds the old file or all of the new
one. A failed save removes the temporary file. `load_project()` reads a file
and calls `read_project()`. Use `project_extension`, `.rvis-project`, for the
file name.

A file is one JSON object with `format` (`rmlui-visual-project`), `version`
and `objects`. Each object has `id`, `type`, `properties` and `children`, and
array order is sibling order. Properties are sorted by name. Each value is an
object with one key, its tag: `bool`, `int`, `double`, `string`, `vec3`
(`[x, y, z]`), `transform` (`translation`, `rotation_degrees` and `scale`),
`color`, `ref` or `time`. A color is four exact doubles, `[r, g, b, a]`, so it
reads back unchanged, a channel outside 0 to 1 included. A `ref` is the
target's ID as a JSON string, `{"ref": "cube-1"}`, and a `time` is its flicks
as a JSON integer, `{"time": 705600000}`, any `std::int64_t`. A document with
one named and colored object writes these bytes:

```json
{
  "format": "rmlui-visual-project",
  "version": 2,
  "objects": [
    {
      "id": "cube-1",
      "type": "cube",
      "properties": {
        "color": {
          "color": [
            0.78,
            0.78,
            0.78,
            1.0
          ]
        },
        "name": {
          "string": "Cube 1"
        }
      },
      "children": []
    }
  ]
}
```

Reading is strict, so a load and a save never lose data. An unknown key or
tag, a wrong JSON type, a duplicate key or a duplicate object ID fails the
whole read, and nothing is built. References are judged on the whole file,
so a `ref` may name an object that comes later. Every failure throws
`std::runtime_error` with a short message:
- `Damaged project file at byte <offset>`, or `Damaged project file` and
  `Damaged project file: number out of range`, for text that is not valid
  JSON;
- `Not a project file`, for another JSON document;
- `Unsupported project version: <version>`, for a version below 1 or one that
  is not a whole number, and `Unsupported project version: none`, for a file
  without one;
- `The project needs a newer version: <version>`, for a file a later release
  wrote;
- `Unknown project key: <key>`, `Duplicate project key: <key>`,
  `Unknown value tag: <tag>`, `Invalid value for property: <id>.<name>` and
  `Invalid project object: <id>`, for content that breaks the format, and
  `Duplicate object ID: <id>`. A version 1 file that holds a `ref` or `time`
  tag is invalid, because those tags came with version 2;
- `Dangling reference: <object>.<property>`, for a `ref` that names an object
  the file does not hold;
- `Project hierarchy too deep: <id>`, beyond `project_max_depth`, which equals
  `document_max_depth`;
- `Cannot save a non-finite number: <id>.<name>` and
  `Cannot save text that is not UTF-8: <where>`, from a save, for text or a
  `ref` that JSON cannot hold;
- `Cannot write the project file: <path> (<reason>)` and
  `Cannot read the project file: <path>`, for I/O failures.

`project_version` is the version this build writes, now 2. Each format change
raises it and adds a step that rewrites the previous version's JSON before it
is read, so every older file still loads, and a save writes the current
version. Version 2 added the `ref` and `time` tags, so its step changes
nothing but the version, and a version 1 file saves back as version 2 with the
same objects and values.

### Animation core

The `animation` target, `rmlui_visual/animation.hpp`, evaluates and keys
animation that a document stores. It links `operators` and is available as
the headless `animation` component.

A `FrameRate` is frames per second as `numerator / denominator`, such as
24000 / 1001 for 23.976. `exact(rate)` is true when both parts are positive and
one frame is a whole number of flicks, which holds for 24, 25, 30, 60 and their
1001 variants. Only an exact rate has frame times, so frames never drift from
the flick grid. `frame_time(frame, rate)` returns the frame number times the
flicks of one frame, or nothing for an inexact rate or a time beyond
`time_limit`. Frame 0 starts at time 0. `frame_floor(time, rate)` returns the
frame that holds a time, in exact integers for any `std::int64_t` time and any
rate with positive parts, so one flick before zero is frame -1.
`frame_at(time, rate)` returns the fractional frame as a `double`, exactly the
frame for a time on one, and NaN for a rate whose parts are not both positive.
Use `frame_floor()`, not a conversion of `frame_at()`, for an integer frame.
`time_at(frame, rate)` goes the other way for a fractional frame: the time
rounded to the nearest flick, half away from zero, from an exact product. It
returns nothing for a frame that is not finite, a rate whose parts are not
both positive or a time beyond `time_limit`, and a whole frame of an exact rate
gives `frame_time()`.

A channel animates one number, a component of a property's value.
`components(value)` lists the addresses a value has: `""` for a `double`; `x`,
`y` and `z` for a `Vec3`; `translation.x` to `translation.z`,
`rotation_degrees.x` to `rotation_degrees.z` and `scale.x` to `scale.z` for a
`Transform`; `r`, `g`, `b` and `a` for a `DocumentColor`; and none for the other
types. `component_value()` reads one and `set_component()` writes one, and both
refuse an address that does not fit the value.

A `Key` has a `time`, a `value`, the `Interpolation` of the segment that starts
at it (`Constant`, `Linear` or `Bezier`, default `Linear`) and bezier handles
relative to it: `left_time`, `right_time`, `left_value` and `right_value`.
`parse_interpolation()` reads `"constant"`, `"linear"` or `"bezier"`.
`evaluate_keys(keys, time)` returns the value of keys sorted by time at a time,
by binary search. Before the first key the value is the first key's, and from
the last key on it is the last key's. Between two keys the earlier key's
interpolation applies, and keys at one time step to the last of them. A handle
time beyond its segment is clamped into it, so time stays monotonic along the
curve, and its value offset scales by the same factor, as Blender corrects a
handle, so the handle keeps its direction. The stored handle stays as it is,
so undoing the move of a neighbour gives the curve back exactly. A Bezier
segment whose handle values are 0, the flat handles new keys get, stays
between its two values and moves monotonically from one to the other. Keys
beyond `time_limit` are left out, and a time beyond it, or a list with no key
inside it, gives nothing.

Animation lives in the document as objects of five types, each a child of the
one before. The header names each type and property with a constant:
`sequence_type`, `track_type`, `clip_type`, `channel_type` and `key_type`;
`frame_rate_numerator_property`, `frame_rate_denominator_property`,
`start_property`, `duration_property`, `offset_property`, `kind_property`,
`mute_property`, `target_property`, `channel_property_property` (the
channel's `property`), `component_property`, `time_property`,
`value_property`, `interpolation_property`, `left_time_property`,
`right_time_property`, `left_value_property` and `right_value_property`; and
`animation_track_kind`, the track kind `"animation"`.

| Type | Properties |
|---|---|
| `sequence`, a root | `frame_rate_numerator` and `frame_rate_denominator` (`std::int64_t`), `start` and `duration` (`Time`) |
| `track` | `kind` (`std::string`, `"animation"` when absent), `mute` (`bool`, false when absent) |
| `clip` | `start` and `duration` (`Time`), `offset` (`Time`, 0 when absent) |
| `channel` | `target` (`Ref`), `property` (`std::string`), `component` (`std::string`, `""` when absent) |
| `key` | `time` (`Time`), `value` (`double`), `interpolation` (`std::string`, linear when absent), `left_time` and `right_time` (`Time`), `left_value` and `right_value` (`double`), each handle 0 when absent |

`AnimationIndex(document, sequence)` indexes one sequence for evaluation.
`evaluate(time, sink)` sets one whole value per driven object and property:
- Unmuted animation tracks apply in sibling order. A track's active clip at a
  time is the last sibling with `start <= t < start + duration`, and its
  channels apply at the content time `t - start + offset`.
- Each channel writes its component into a working copy of the target
  property, which starts from the stored value, so channels on different
  components of one property compose into one value. Where two channels write
  the same component, the later one wins: a later track over an earlier one,
  and a later sibling within a clip.
- A channel contributes nothing when its target or property is missing, when
  its component does not fit the stored value's type, or when its value at the
  time is missing or not finite.

The index reads only the shapes the schema allows, so nothing malformed
reaches the evaluator. It skips a track whose kind is not `"animation"` with
its clips; a clip without a start or a duration, whose duration is not
positive, or whose start, duration, offset or end lies beyond `time_limit`; a
channel without a target or a property; and a key without a time or a `double`
value, whose time lies beyond `time_limit`, or whose value or handle value is
not finite. A property of the wrong type counts as absent and takes its
default, and an unknown interpolation name is linear. `state(time, object,
property, component)` returns `Keyed` when the winning channel has a key at the
content time, `Animated` when it writes, and `Stored` otherwise. An empty
component asks about the whole property, which is `Keyed` when any winning
channel is keyed.

`value(time, object, property)` returns the stored value with the index's
channels at the time laid over it, as `evaluate()` would set it, or the stored
value when no channel writes it, and nothing when the document does not store
the property. It costs a search per unmuted track that holds a channel of the
property. `animates(object, property, component)` says whether an unmuted
animation track of the sequence holds a channel for the component with a key
the index reads, at any time; it is false for a component that does not fit
the stored value.

The index subscribes to the document, which outlives it, and keeps itself
current from each change: a key edit reads its channel's keys again, so it
costs its channel, and another change under a clip rebuilds that clip. A replace
rebuilds everything. The index also compares the document's revision when it
is read, and rebuilds fully when its listener has not seen the change yet, as
when a listener subscribed before it reads it. Read values in a frame or a
module's tick, not in document listeners. `set_sequence()` picks another
sequence; an ID that names no sequence evaluates nothing until a sequence with
that ID appears. `revision()` advances when `set_sequence()` picks another
one. Use the index from the UI thread only.

`animation_provider(index)` returns the provider `"animation"`, order 100,
with the index's evaluation, state and revision. It has no commit or key
operator, so the view refuses edits of the values it drives. It throws
`std::invalid_argument` for a null index, and its functions throw
`std::logic_error` when the view's document is not the index's. Its ID is
fixed, so one view takes one animation provider. Its `bind` gives another
document, such as a copy taken when a drag began, a provider over an index of
its own on the sequence with the same ID. The timeline module adds a provider
of the same ID that also names commit and key operators (see
[Timeline](#timeline)).

`key_property(document, request)` builds the change that keys a property, for
an operator to return. A `KeyRequest` names the `object` and `property`, the
`components` to key (empty for every component of the value), the whole
`value` as the view shows it, the sequence `time`, the `sequence` (empty for
the first root sequence, or a new one) and the `interpolation` of new keys. It
returns an `AnimationEdit` with the `change`, or with an empty change and the
full-sentence `refusal`:
- It creates what is missing in one change: a sequence of 24 fps over frames
  1 to 250 (Blender's defaults), an animation track, a clip covering the
  sequence and the time, and a channel per component. New objects get the ID
  `<type>-<N>`, with N counted up from the document's size + 1 to the first
  free ID. A new sequence, track or clip is also named "Sequence N", "Track N"
  or "Clip N", with N counted per type: one more than the root sequences, the
  sequence's tracks or the track's clips, stepped past a name one of them
  already has. So the first sequence of a document of two objects is
  "Sequence 1".
- Each component's key goes, among the sequence's unmuted animation tracks,
  (a) to the channel that drives the component at the time, as the index picks
  it; else (b) to a channel of the component that writes nothing at the time,
  in the clip that holds the time on its track, on the last such track; else
  (c) to a new channel on the last unmuted animation track, in the clip that
  holds the time there, or in a new clip, on a new track when none qualifies.
- On each track one clip holds the time for every component: its active clip,
  else the clip that ends last before the time, or else the first that starts
  after it. That clip grows to the time without overlapping another clip: one
  that ends before it grows to the later of the sequence's end and one flick
  past the time, but no further than the next clip's start, and one that
  starts after it starts at the time, with its offset moved so its keys keep
  their sequence times. A grown clip's other channels also write in the range
  it gained, which can override earlier tracks there. Clips that overlap in a
  hand-edited document never block a key.
- A key at the same content time gets the new value and keeps its
  interpolation and handles. A new key has the request's interpolation,
  Bezier unless the request names another, as Blender keys. A new Bezier key
  gets flat handles a third of each neighbouring segment long (a missing
  neighbour mirrored, a lone key none), and a neighbour's facing handle that
  is zero gets the same third, so a new key eases in and out of its
  neighbours. A handle already set is kept.
- It keys every listed component without comparing it with the value shown,
  so compare against the evaluated value and list what changed. It never
  writes stored values: setting the stored value of a component without a
  channel is a commit operator's work.

It refuses with the first of these reasons that applies: "The object does not
exist.", "The property cannot be animated." (absent, or a type without
components), "The component does not fit the property.", "A value must be a
finite number.", "A time must lie within about 74 days of zero." (also when
the clip that would hold the key would reach beyond `time_limit`) and "The
sequence does not exist." The change passes `Document::apply()`, and its
inverse restores the document exactly.

```cpp
auto index = std::make_shared<AnimationIndex>(document, "sequence-1");
view.add_provider(animation_provider(index));

// Keys the x location of an object at the view's time, as the view shows the transform.
const auto key_x = [&view](const Document& document, const OperatorParams& params) {
    const auto object = params.find("object");
    if (object == params.end()) return AnimationEdit{{}, "Choose an object."};
    KeyRequest request;
    request.object = std::get<std::string>(object->second);
    request.property = "transform";
    request.components = {"translation.x"};
    request.time = view.time();
    if (const auto* shown = view.get(request.object, request.property)) request.value = *shown;
    return key_property(document, request);
};
operators.add(OperatorDefinition{{"animation.key_x", "Key Location X", "Animation"},
        "Keys the x location of an object at the current time.",
        {{"object", "The object to key.", ParameterType::String, true}}},
    [key_x](const Document& document, const OperatorParams& params, const ActionContext&) {
        return key_x(document, params).change;
    },
    [key_x](const Document& document, const OperatorParams& params, const ActionContext&) {
        const auto edit = key_x(document, params);
        ActionStatus status;
        status.enabled = edit.refusal.empty();
        status.disabled_reason = edit.refusal;
        return status;
    });
```

`commit_value(document, index, request)` records an edit of a driven
property, for a commit operator to return. A `CommitRequest` names the
`object` and `property`, the whole new `value` of the stored type and the
sequence `time`. In one change, each component that the index `animates()` and
whose number differs from the one `value()` shows is keyed through
`key_property()` in the index's sequence, and each other component whose
number differs from the stored one is written to the stored value. An
unchanged value gives an empty change, so it adds no undo step. When keying
grows a clip whose other channels would change a shown component of the
property, that component is keyed too, so the result evaluates to exactly the
requested numbers. It refuses with `key_property()`'s reasons in their order,
and every component must be finite, keyed or not. No key can lie at exactly
`time_limit`, so a commit there that keys is refused while one that only
writes the stored value is accepted. It throws `std::invalid_argument` when the
index reads another document, and it costs the object's channels, never a
copy of the document.

`rmlui_visual/animation_edits.hpp` has the pure builders of the other edits,
each returning an `AnimationEdit` whose change passes `Document::apply()` and
undoes exactly, or an empty change with a full-sentence refusal. A change that
alters nothing is empty without a reason. Times are flicks, and a clip holds
the half-open range `[start, start + duration)`.
- `add_sequence()` makes a root sequence of 24 fps over frames 1 to 250 with
  one animation track. `set_sequence_range()` and `set_sequence_rate()` keep
  every clip and key time, and the rate must be exact.
- `add_track()` appends an unmuted animation track, and `set_tracks_mute()`
  mutes or unmutes tracks.
- `add_clip()` appends a clip with offset 0. Where it would overlap a clip of
  the track, it goes as "Clip 1" on a new track placed right after the full
  one, as Blender's NLA does, so the new clip wins where the two meet.
- `set_clip_ranges()` sets clip ranges and offsets, judged on the end state,
  so clips that trade places are accepted; an overlap that involves a listed
  clip refuses with "Clips on one track cannot overlap."
- `split_clip()` ends a clip at a time strictly inside it and copies every
  channel and key into a new clip after it with an offset that continues the
  content time, so every value stays as it was.
- `delete_items()` removes sequences, tracks, clips, channels and keys with
  their descendants and referrers; a channel left without keys goes too.
- `insert_key()` keys a channel at a content time, Bezier by default, with the
  same flat third handles as `key_property()`. `set_key_times()` judges the
  end state, and a key that lands on another key of its channel replaces it.
  `set_key_values()`, `set_key_interpolation()` and `set_key_handles()` edit
  the listed keys; Bezier fills only the handle sides that are zero.
- `adjacent_key_time()` returns the nearest key time of a sequence after or
  before a time, as the timeline shows the keys.

A key's time is a content time of its clip, which shows it at sequence time
`start - offset + time`. The refusals name what is wrong in a fixed order,
such as "Select a clip.", "A duration must be longer than zero.", "A frame rate
must give whole flicks per frame." and "The time must lie inside the clip.";
the header lists them. New objects are named per type, as `key_property()`
names them.

## Dawn renderer and modules

The workbench can also draw with Dawn, the WebGPU implementation in the
VispyNativeSDK that a `vispy_vulkan` checkout stages. One application-owned
GPU device then draws the workbench and the application's 3D content, and the
content reaches the screen without a copy. OpenGL hosts are unaffected.

### Build

Three options enable this path. Each defaults to off, and nothing detects the
SDK, so a subdirectory build stays on OpenGL.

- `RMLUI_VISUAL_BUILD_DAWN` builds `rmlui_visual::gpu_dawn`. Pass
  `VispyNativeSDK_DIR` with the absolute path of the SDK's
  `lib/cmake/VispyNativeSDK` directory.
- `RMLUI_VISUAL_BUILD_MODULES` builds the `project` file format, the
  `animation` core, the `module` contract, a static library that also holds
  the parameter prompt, and the `scene`, `inspector` and `timeline` modules,
  and the `viewport` module when Dawn is on.
- `RMLUI_VISUAL_BUILD_STUDIO` builds the `rmlui_visual_studio` reference app.
  It needs both other options.

The SDK holds one Release build for MSVC x64 with the `/MD` runtime, so
configure fails unless the build matches it. Use MSVC for x64 and make Release
the only configuration: `CMAKE_CONFIGURATION_TYPES` for multi-config
generators, `CMAKE_BUILD_TYPE` otherwise. Leave `CMAKE_MSVC_RUNTIME_LIBRARY`
unset or set it to `MultiThreadedDLL`. Every target in that build gets the
SDK's `_DISABLE_CONSTEXPR_MUTEX_CONSTRUCTOR` definition, and
`rmlui_visual::gpu_dawn` passes it on to the targets that link it.

```sh
cmake -S . -B build-dawn -G "Visual Studio 17 2022" -A x64 -DCMAKE_CONFIGURATION_TYPES=Release \
  -DRMLUI_VISUAL_BUILD_DAWN=ON -DRMLUI_VISUAL_BUILD_MODULES=ON -DRMLUI_VISUAL_BUILD_STUDIO=ON \
  -DVispyNativeSDK_DIR=/path/to/native-sdk/lib/cmake/VispyNativeSDK
cmake --build build-dawn --config Release
ctest --test-dir build-dawn -C Release
```

An installation built with Dawn exports `gpu_dawn`. Enable modules as well
to install `viewport` and `viewport2d`.

### Device and renderer

Create one `GpuDevice` per process on the UI thread, before every backend and
module that uses it, and destroy it after them. It owns the Dawn instance,
adapter, device and queue, and it uses a Vulkan adapter. Without one it throws
`GpuUnavailable`. Pass `GpuDeviceOptions::window` to draw into that window's
surface. Create the window with `GLFW_CLIENT_API` set to `GLFW_NO_API`,
because Dawn owns its surface.

Pass a `DawnBackend` on that device to the three-argument workbench
constructor. The workbench owns the backend, so keep a raw pointer to it for
registering textures.

```cpp
GpuDevice gpu({window});
auto owned = std::make_unique<DawnBackend>(gpu);
DawnBackend* backend = owned.get();
Workbench workbench(window, std::move(options), std::move(owned));
```

Each frame, call `gpu.begin_frame()` with the framebuffer size, then draw the
workbench and the content context, then call `gpu.end_frame()` to present.
`begin_frame()` returns false for an empty size or a surface with nothing to
draw. Skip the frame then. The workbench's render calls need that active
frame, at the same size.

For a check, create the device without a window. Frames then go to an
offscreen texture that stays in `frame()` after `end_frame()`. `read_pixels()`
returns RGBA8 rows from it, top row first, and `take_errors()` returns the
validation errors and device loss reported since the last call. Exit with 77
on `GpuUnavailable` and register the test with `SKIP_RETURN_CODE 77`, so CTest
reports a skip on a machine without Vulkan.

`register_texture()` turns a texture from the same device into an RmlUi
texture handle without copying it. Draw the handle with `TextureViewport`.
The texture needs an `RGBA8Unorm` or `BGRA8Unorm` format and `TextureBinding`
usage, or the call throws `std::invalid_argument`. Register plain 2D,
single-sample textures only. The backend samples the texture with linear
filtering and clamp-to-edge addressing and composites it as premultiplied
alpha. Call `release_texture()` before destroying the texture.

`DawnBackend` draws compiled geometry, generated, TGA file and registered
textures, scissor regions, transforms and clip masks. RmlUi's layers, filters
and shaders are unsupported, and each kind logs one RmlUi warning per
backend, which `Options::log` receives. Geometry drawn while a layer is
pushed reaches nothing. An element with `filter` draws nothing. An element
with `mask-image` draws nothing. Gradient decorators draw nothing. An element
with `backdrop-filter` draws without the effect. An element with `box-shadow`
loses its shadow, and it also loses its own background and border, which
RmlUi draws into the shadow's layer. The workbench's own stylesheets use none
of these.

### Modules

A `Module` from `rmlui_visual/module.hpp` is a feature that the application
links, constructs and attaches. `attach()` registers its contributions and
`detach()` removes every one of them, so a module can attach again. Attach
modules after creating the workbench and detach them in reverse order before
destroying it.

`ModuleContext` lends a module what the host owns, and everything it refers to
outlives every attached module:
- the `OperatorRegistry`, through which every document edit runs;
- the `Document`, which modules read but change only through operators;
- the shared `Selection` from `rmlui_visual/selection.hpp`, which is view
  state and never enters the document. `objects()` lists each ID once in the
  order chosen, and `primary()` is the last one chosen. `contains()` costs
  O(1), and `size()` and `empty()` count the members. `select()` chooses one
  object, `toggle()` adds or removes one, `add()` adds one or moves it to the
  end, and each makes the added ID the primary. `clear()` empties it.
  `replace(ids, primary)` and `add_all(ids, primary)` change many at once in
  time linear in the selection and the IDs, skipping empty IDs and repeats.
  `revision()` advances on every change of the members or the primary, from
  one process-wide counter, and a copy keeps it, so compare it with the one
  you stored instead of comparing contents. A moved-from selection is empty
  with revision 0, as a new one is. `prune(document)` drops IDs the
  document no longer holds and passes a removed primary to the last remaining
  ID. A document listener calls `prune(document, change)` instead, which
  prunes in full on a replace and otherwise drops only the IDs the change
  removed, at a cost in proportion to the change and the part of the order
  after the first ID that goes. An ID the document never
  held stays selected until the host removes it or the document is replaced,
  and an object later created with that ID is then selected;
- the `WorkbenchController` and `ViewLayout` for registering views;
- the positioned element of the host's content document that module panes
  mount under, and the `Frame` being presented, which the host updates before
  `WorkbenchController::present()`;
- the `GpuDevice` and `DawnBackend`, which are null without Dawn;
- the `ActionRegistry` for commands that are not undoable, and the
  `ContextKeyService` that modules publish keys to, both null when the host
  lends none. Call `ActionRegistry::use_context_keys()` with that service, so
  the modules' `enablement` clauses take effect;
- a `Translate` callback for built-in English labels, which stay in English
  when it is null;
- the `ObjectTypes` registry from `rmlui_visual/object_types.hpp`, which
  decides what the Outliner lists and Select All selects. Modules `add()` the
  types they create on attach, with an `ObjectTypeInfo` label, whether the
  Outliner lists them and whether they are `spatial`, and `remove()` them on
  detach. `add()` throws `std::invalid_argument` for an empty or registered
  type. `find()` returns a type's info, and `shown()` and `spatial()` are true
  for an unregistered type. A hidden type hides its objects' whole subtrees:
  `shown_objects()` lists the objects whose type and every ancestor's type are
  shown, in pre-order. `revision()` advances on every add and remove, and a
  moved-from registry is empty with revision 0. The host may change the
  registry between frames, and null lists and selects every object and treats
  every type as spatial. The timeline requires a registry. Set Parent refuses
  a hidden parent. A spatial object has a transform, a color and a parent in
  the scene's sense: Set Transform,
  Set Color, Set Parent and Clear Parent skip or refuse a non-spatial object,
  Properties shows only its name, a viewport's Ctrl+drag leaves it in place,
  and the timeline's Key Property, Key Transform and Key Color refuse or skip
  it. Nothing else reads the registry: the selection takes any ID, Delete
  and Rename act on any object, Delete removes hidden descendants with their
  parent, and a viewport draws what its renderer draws;
- the `EvaluatedView` (see [Evaluated values](#evaluated-values)) whose values
  the modules show and edit at the host's time. Without one, each module reads
  through a pass-through view of its own: `evaluated_view(context, fallback)`
  returns the context's view, or else `fallback`, created over the document on
  first use, which the module keeps as a member and resets on detach. The host
  may change the pointer between frames, and modules read it each time they
  need it, except the timeline, which keeps driving the view it attached to
  until it detaches (see [Timeline](#timeline)). Lend a view of the context's
  document: `evaluated_view()` throws `std::logic_error` for a view of another
  one.

The module functions that show values read them through a view:
`property_fields()`, `commit_property()`, `object_world_matrix()`,
`parent_world_matrix()` and the `SceneRenderer` constructor take a
`const EvaluatedView&`, and `outliner_rows()` takes an optional
`const ObjectTypes*` after the document.
`property_fields()`, `commit_property()` and `key_property_field()` take an
optional `const ObjectTypes*` last, which decides the spatial objects.
A module gets its view from `evaluated_view(context, fallback)`.

Call `Module::tick()` on every attached module once per frame, after
dispatching that frame's input, and never on a detached one. Inside it a
module may change the selection, run operators and publish context keys. A
module returns true to ask for another frame, and returns true once after it
queued a refusal for its `take_refusal()`, in the tick or since the last one,
so a host that waits for events draws the frame that shows it. Take the
refusals after the ticks. Tick the modules that move the
time or edit the document before those that show it. The studio ticks the
scene, the timeline, the viewport and the inspector in that order and detaches
them in reverse: the timeline sets the time and applies its input, the
viewport draws that time and keys what a drag records at it, and the
inspector shows both in the same frame. A context key a tick publishes, or an
edit it makes, reaches the toolbar, menus, status bar and the undo label in
the next frame, because the workbench placed them before the ticks.

An operator invoked as an action runs without parameters. Its action's
status is its poll with the parameters' initial values filled in, as a run
fills them. A declared operator that lacks a required parameter is disabled
with "The parameter <name> is required." To ask for such parameters instead,
construct a `ParameterPrompt` from `rmlui_visual/parameter_prompt.hpp` and
pass `OperatorRegistry::set_prompt()` a callback that calls its `begin()` and
opens `prompt()` in the Quick Pick with `Workbench::open_quick_pick()`. When
`query()` is not empty, the question starts with that text: seed the Quick
Pick with `update_quick_pick(prompt.prompt(), {}, prompt.query())` right after
opening it, as the studio does. An operator whose missing required
parameters are all String, Integer, Real or Color is then enabled as its
poll allows, and invoking it calls the callback instead of running. Place
`items(query)` with the Quick Pick's query each frame and pass each result
to `accept()`: a choice parameter offers its choices, and other parameters
offer one "accept" row that is disabled with a reason, such as "Type a
number.", until the query is a valid value. `accept()` asks the next question
and returns the run's result after the last answer. Escape cancels without
running anything. Compare `Workbench::quick_pick_session()` with the session
the question opened, and call `cancel()` when another picker replaced it. The
run gets the context captured when the action was invoked, so a target removed
meanwhile makes it refuse with the operator's reason, and it reads the selection
as it is when the last answer is accepted. `Document::replace()` cancels the
prompt. Invoke palette and menu actions through `ParameterPrompt::invoke()`,
which returns the disabled reason of an action that cannot run. For an operator
whose poll threw, its refusal also carries the poll's message in `error`, so the
host logs it once per invocation. Both `invoke()` and `accept()` turn an
exception from the operator or a document listener into a refusal with the
exception's message, so it never reaches the frame loop. Show a refusal's reason
to the user, as the studio does in its status bar with a `StatusItem` whose
`alert` is set, which draws the item in the status bar's warning colors and
announces it to screen readers.

`ParameterPrompt::ask()` asks the host's own `PromptQuestion`s in the same
way, without an operator: a file path, or a choice such as Save, Don't Save
or Cancel. Each question is a required String, Integer, Real or Color
parameter, the text its query starts with, and an optional check that returns
a full sentence refusing a typed value. The answers go to the accept callback
after the last one, and the cancel callback runs instead when the questions
end without them, as on Escape, `cancel()`, a later `begin()` or `ask()`, or a
`Document::replace()`. The prompt has ended before either callback runs, so
accept may start another prompt or replace the document. Use it for commands
that are not document changes, so they stay plain actions and out of
`OperatorRegistry::list()`.

`run_guarded()` runs a callable that returns an `OperatorResult` and turns an
exception into a refusal. Its `reason` is the exception's message as a
sentence, or "The command failed." without one, and its `error` keeps the
message for the host's log. When the document changed before the exception,
the reason says that the change was made, and that the undo history was
cleared when the `UndoStack` was cleared meanwhile. A module keeps the runs
that its own input refused or that failed in a `RefusalQueue`, which hands
them out one per `take()` in the order they happened, so a second refusal
before the host takes the first still reaches the host. `applied()` drops the
queued refusals without an error, whose reasons a run that applied outdates,
and keeps those whose error the log must see.

A module contributes nothing that needs a missing field. These modules use
the contract:
- `SceneModule` registers the undoable object operators `object.add`,
  `object.delete`, `object.set_transform`, `object.rename`,
  `object.set_parent`, `object.clear_parent` and `object.set_color`, each
  with a declared parameter schema that `OperatorRegistry::describe()`
  returns. `object.add` creates `cube-N` with the smallest unused N from 1,
  named "Cube N", with an identity transform and `default_object_color`, and
  a "name" parameter overrides the name. An operator finds its object in the
  "object" parameter. Without one, Set Transform and Rename use
  `ActionContext::item`, and Delete, Clear Parent and Set Color use the
  selection, unless the item is outside the selection, such as the row a
  context menu opened on, which then acts alone. Set Parent moves "object"
  under "parent", or, without parameters, moves the other selected objects
  under the primary in document order, so select the children first and the
  parent last. Clear Parent moves its targets to the end of the roots. Delete
  removes its targets with their descendants and, through
  `remove_with_referrers()`, every object that refers to a removed one, such
  as an animation channel that targets a deleted cube, in one undo step, and
  undo brings them all back. Set Color colors its targets in one undo step.
  The operators read and write stored values, whatever a view shows.
  Transforms are relative to the parent, and a move keeps the transform, so
  the object moves with its new parent. `transform_matrix()`,
  `matrix_product()`, `object_world_matrix(view, object)` and
  `parent_world_matrix(view, object)` compose them into column-major `Matrix4`
  world matrices, with each transform as the view shows it. `WorldMatrices`
  caches them for one view, each computed once from its parent's, until the
  view's revision changes, so a time change leaves no stale matrix.
  `world(object)` returns an object's world matrix, the identity for an
  unknown ID, valid until the view's revision changes, and
  `parent_world(object)` its parent's. It is bound to its view for life, so
  build a new one when the context's view changes. An object whose ancestor is
  acted on too is carried by that ancestor and left alone by Delete, Set
  Parent, Clear Parent and the viewport's Ctrl+drag. Set Color colors it
  anyway, because a child does not inherit its parent's color. A run that names
  a missing object or parent is refused with "The object does not exist." or
  "The parent does not exist.". Set Parent is disabled with a reason when it
  would make a cycle, change nothing, or place an object or one of its
  descendants deeper than `document_max_depth`: "The hierarchy cannot be deeper
  than 256 levels." It refuses a parent whose type, or an ancestor's type,
  `ModuleContext::types` hides, with "An object cannot go under a parent that
  the Outliner hides." Acting on the selection or the context item, Set
  Transform, Set Color, Set Parent and Clear Parent skip a non-spatial object,
  and the carry rule counts spatial objects only. An "object" parameter that
  names one is refused with "The object has no transform.", "The object has no
  color." or "Only scene objects can be parented.", and Set Parent refuses a
  non-spatial parent with "Only scene objects can be parents." before it asks
  whether the Outliner hides it. A transform or color that holds NaN or an
  infinity is refused with "A transform must hold finite numbers." or "A
  color must hold finite numbers.", because a project file cannot hold it.
  Transform commits
  that share a "gesture" parameter merge into one undo step. A transform, name
  or color equal to the stored one adds no undo step. The selection drops the
  objects that stop existing, pruned from each change. Polls without
  parameters, which a palette, menu or toolbar asks every frame, are remembered
  until the document, the selection, the context item or, for Set Parent, the
  type registry changes. With `ModuleContext::types` the module registers the
  shown type `cube`, labelled "Cube", and removes it on detach. Rename Object
  and Set Color are on the palette, where a host's prompt asks for the name or
  the color. With the action registry the module adds Select All
  (`selection.all`), which selects the objects `shown_objects()` lists, and
  Clear Selection (`selection.clear`) to the palette, and with the context keys
  its tick publishes the selection's size as `scene.selectionCount`, which then
  enables Clear Selection, and its `detach()` removes that key. Its titles,
  categories and disabled reasons go through the `Translate` callback.
  `rmlui_visual/scene.hpp` names every ID: the operators `add_object_operator`,
  `delete_object_operator`, `set_transform_operator`, `rename_object_operator`,
  `set_parent_operator`, `clear_parent_operator` and `set_color_operator`, the
  actions `select_all_action` and `clear_selection_action`, the key
  `selection_count_key`, the properties `object_name_property`,
  `object_transform_property` and `object_color_property`, and the type
  `cube_object_type`.
- `InspectorModule` adds the Outliner to the primary side bar and Properties to
  the secondary side bar. The Outliner is a tree of the document's hierarchy,
  projected by a `CollectionTree`, whose rows start expanded. It lists the
  objects of the types that `ModuleContext::types` shows (`outliner_rows()`),
  and a hidden type cuts its whole subtree, so the parent of a row always has
  a row. Rows show the stored names, because names are not animatable. A
  disclosure or the Left and Right keys collapse and expand a row, and a row
  that disappears, loses its last child or is hidden by a type forgets that it
  was collapsed. The rows are rebuilt only when an object is created, removed,
  moved or renamed, the document is replaced or the type registry changes, so
  a drag that changes transforms leaves
  `InspectorModule::outliner()`, the snapshot the view shows, as it was. A
  `Document::replace()` also forgets every collapsed row and the anchor, because
  the new document can reuse the IDs. A click selects a row and Ctrl+click
  toggles it, and both make the row the anchor. Shift+click selects the rows
  that show, from the anchor to the clicked one, which becomes the primary. Rows
  inside a collapsed row are not selected, and an anchor whose type is hidden
  acts as no anchor. `select_outliner_row()` applies one
  such click to a `Selection` and an anchor, for a host that shows the
  Outliner's rows itself. Pass the selection to
  `Workbench::select_collection_rows()` after dispatching each frame's input and
  ticking the modules, so the rows show it in the same frame. The inspector's
  tick asks for another frame after a row collapses or expands, after a change
  of the type registry rebuilt the Outliner, after Properties commits a draft
  while it is placed, and once after a refusal was queued. Properties
  refreshes its values in place when the host places the pane and again in
  the tick, so a view, a time or a type
  registry that moved after the side bars, as an earlier module's tick moves
  the time, shows in the same frame without another one. When the tick cannot
  show it in place, as when the selection changed after the pane was placed,
  it asks once for another frame, so an idle host stays idle.
  Properties needs the content element. A field commits on Enter or when it
  loses focus, and only after the user edits it. A focused field without an
  edit follows undo, redo and the time, and keeps its focus and caret.
  `property_fields(view, selection)` builds the form for the selection: the
  name, then location, rotation and scale as vector fields with X, Y and Z,
  then the color, with the values the view shows at its time. The name covers
  every selected object, and the transform and color fields cover the spatial
  ones, so a selection without a spatial object, such as a sequence, shows the
  name alone, and a commit of those fields writes only the spatial objects; it
  is refused with "The field does not exist." when there is none. It shows the
  primary's values, relative to its parent. A value that differs
  across the selected objects shows an empty field with the placeholder "Mixed",
  where colors compare as their `#RRGGBBAA` text. Building the form, which
  Properties does after every time change during playback, is linear in the
  selection: it reads each selected object's transform and color once, and
  stops comparing a component or the color at its first difference. With
  several objects selected,
  the name is disabled with the placeholder "Multiple objects". A commit sets
  the field, or the vector component, on every selected object that still
  exists, keeps each object's other components, and makes one undo step. An
  operator that refuses any of them refuses the whole commit, and nothing
  changes. A draft is never committed to other objects than the ones its form
  showed. When the selection changes while a field keeps an edited draft, as on
  an Outliner click, the pane commits the draft to the objects it was typed for,
  then shows the new selection, and a refused draft goes to the refusals as
  usual. Like leaving the field, a draft committed this way after an undo
  records a new step and drops the redo history. The commit happens while the
  host places the side bars, so the inspector's tick then asks for another
  frame. A draft whose objects have all gone is dropped without a refusal. A
  `Document::replace()` drops the drafts too, because the objects belong to the
  old document. A selection made elsewhere, such as a click in the viewport,
  moves the anchor to the selection's primary. A commit of a stored property
  writes the stored value, the same at any time. When a selected object's
  property is driven, `commit_property()` runs the driver's commit operator
  instead, with "object", the property's parameter ("transform", "color" or
  "name") holding the whole value the view shows with the edit applied, and
  "time" holding the view's time. When the driver has none, nothing changes
  and the reason is "The property is animated. Edit its keys instead.", at
  any time. `commit_property()` returns an
  `OperatorResult` whose reason says in a full sentence why a commit was
  refused, such as "Enter a finite number." or the operator's reason.
  While the view has a keying provider (`EvaluatedView::keying()`), each
  location, rotation and scale component and the color field carry a key
  state from `view.state()` for the object whose values they show: `Keyed`
  and `Animated` as the view says, `Unkeyed` for a stored value. The form then
  shows a key button after each of them, and the name never has one. Without
  a keying provider every state is `None` and the form has no key button. A
  click on a button, or Enter or Space on a focused one, runs
  `key_property_field(operators, view, selection, control)`, which keys the
  button's property of every selected spatial object at `view.time()` through
  the keying provider's `key_operator` in one undo step: `"<field id>-key"`
  keys the whole color, and `"<field id>-<suffix>-key"` one transform
  component, such as `inspector-location-x-key` for `translation.x`. It polls
  every run first and refuses, changing nothing, with "The field does not
  exist.", "Select an object.", "The property cannot be keyed." or the
  operator's reason. Pressing a button takes the focus from a field first,
  which commits its edit. A button that appears or goes builds the form again
  and keeps the focused field's edit and caret, and a state change flips the
  button's class in place.
  `InspectorModule::take_refusal()` gives the refusals of Properties and
  Controls commits and keys and of the Outliner's Add Cube one per call, in the
  order they happened. Show each reason and log each error. A commit that
  applies drops the earlier refusals without an error. `InspectorModule` also
  mounts `ControlsPane` (`inspector.controls`, styled by
  `inspector_stylesheet.hpp` and backed by headless `document_gui_model.hpp`) in
  `SecondarySideBar` to render all 12 canonical `gui_*` control types (folder,
  button, checkbox, number, slider, vector3, text, dropdown, color, markdown,
  plot, and premultiplied RGBA image). `ViewportModule::take_refusal()` gives
  the refusals of Ctrl+drag commits and failed copies the same way.
- `ViewportModule` shows the document's cubes in `ViewportView`s, drawn on
  the shared device by one `SceneRenderer` at their world matrices, in
  each object's color or `default_object_color`, and in the selection tint
  when selected, each as `ModuleContext::evaluated` shows it at its time, or
  as the module's own pass-through view shows it without one. Clicks and boxes
  pick through the same view. A `SceneRenderer` takes the device, the
  `const EvaluatedView&` it draws through, the selection and an optional clear
  color; the device, the view, its document and the selection outlive it.
  `use_view()` makes it draw and pick through another view, as when the host
  lends another one. Its picks read the world matrices of the last frame drawn
  while the document is unchanged, so a pick after a time change that no frame
  shows yet finds what the user sees. The module needs the device, the
  backend and the content element.
  `attach()` registers `viewport_view` (`"viewport"`, titled "Viewport") as
  an editor-area view (see [Editor-area views](WORKBENCH_REFERENCE.md#editor-area-views)), so
  `WorkbenchController::place_editors()` places it in an editor group below
  its tab strip and hides it when its tab stops showing. Split Right and
  Split Down on its lone tab copy it as `viewport.N`, with the smallest free
  N from 2. A copy has its own camera, which starts as the source's, and
  shares the document, the selection and the renderer. Closing a copy's tab
  destroys it. `view()` returns the first view and `views()` all of them. A
  tab click or a split focuses the view, so its keys reach it.
  Tick the module before placing the editors in the same frame, so the views
  render what changed. `place()` renders only when the view never rendered,
  its size or camera changed, or it was invalidated, and otherwise the frame
  shows the last texture. The module invalidates the views when the view it
  reads through, the view's revision, the selection or the clear color
  changes, so a time change redraws them as a document change does, and its
  tick returns whether a view that shows needs a render, which the
  `place()` that follows answers, or whether a refusal was queued since the
  last tick. A view that does not show asks for
  nothing, and renders what it missed when it shows again.
  A click selects the cube that the frame shows under the pointer,
  Ctrl+click toggles it and Shift+click adds it, and a click on empty space
  without a modifier clears the selection. `SceneRenderer::pick()` casts
  a ray against each cube as an oriented box, so a cube whose world matrix
  is singular cannot be picked. A pointer that moves less than 3 dp between
  press and release still clicks, and a drag starts from the press once the
  pointer moves farther. `B` arms a box for the next drag, which shows a
  `div.viewport-marquee` child and selects the cubes whose origins it covers
  (`pick_rect()`, which returns each ID once, in the document's pre-order),
  or adds them with Shift. Escape disarms it or cancels the
  box being dragged, and an armed box disarms when the view loses focus.
  While a box is armed or dragged, the view element has the class
  `box-select` and the cursor `cross`. Style the marquee in the content
  document's sheet. Dragging
  orbits the camera, Shift+drag pans and the wheel zooms. Once a click has
  given the view keyboard focus, the arrow keys orbit and the keys `+` and
  `-` zoom. Ctrl+drag moves the selected objects with the pointer as one
  undo step, on the view plane through the primary, whatever their depth
  and their parents' rotation and scale, which a move reads at the view's
  time then, so an object under an animated parent stays under the pointer
  when the time changes during the drag. It skips an object whose ancestor
  is also selected, which moves with it, and one whose parent is scaled to
  nothing. It moves the spatial objects only: a non-spatial member stays put,
  and the plane goes through the primary when it is spatial, or else through
  the last spatial member. A drag starts from the transforms and world
  matrices the view shows. A stored transform is written through
  `object.set_transform`. A driven one goes through its driver's commit
  operator with "object", "transform" holding the whole new transform, "time"
  holding the view's time at that move, and "gesture" when the operator
  declares it or is undeclared. A drag records, as Blender's auto-keying does
  during playback: each move sends the pose that the values as they stood when
  the drag began show at the view's time now, plus the offset so far, and keys
  that time. While the time stands still, as when paused, that is the
  drag-start pose plus the offset at one time. With the pointer still, the
  module's tick sends the last offset again whenever the view's time differs
  from the one the drag last keyed, so playback keys every frame it shows. The
  base never comes from the live view, which already holds the drag's own
  keys: a drag with a driven object copies the document at its start and
  reads the copy through `EvaluatedView::bound_to()`, so its start costs a copy
  of the document and indexing the copy's sequence. A driven object whose
  driver has no commit operator is left out of the drag, which reports "The
  property is animated. Edit its keys instead." once, and the other objects
  still move. Each move polls every commit first and runs none when one is
  refused, and every move of a drag is an `OperatorGroup` with the drag's
  merge key, so the drag is one undo step. Escape, with or without Ctrl, or a
  lost focus cancels the drag: `OperatorRegistry::discard()` takes back
  everything it recorded, leaves no undo step and restores the redo steps its
  first commit dropped, and the rest of the gesture edits nothing. A cancel
  after another step was committed on top cannot take the drag back; the drag
  then stays as recorded, and the cancel reports nothing. A
  `Document::replace()` during the drag ends it. Camera input is
  view state and is never undoable. A host that drives a `ViewportView`
  without `ViewportModule` mounts it with `mount()`, places it each frame and
  handles its input itself: `on_pointer()` receives a `ViewportPointer` for a
  click (`Kind::Click`, the pressed pixel) or a box (`Kind::Box`, its `box`),
  in framebuffer pixels of the view's texture, with the Ctrl and Shift state,
  and `on_object_drag()` receives a Ctrl+drag's world offset and gesture.
  `on_object_drag_cancel()` receives the gesture that Escape or a lost focus
  ended, after which the rest of the gesture reports nothing.
  `invalidate()` makes the next `place()` render, `needs_render()` says
  whether it would, `shown()` says whether the view shows, and `focus()`
  gives it keyboard focus. The views clear to (31, 31, 31) unless
  the host passes another opaque color to `set_clear_color()`. The studio
  passes `theme_color("editor.background")` and passes it again after a
  theme change.

Module panes live in the host's content document. Put
`Workbench::theme_stylesheet()` first in that document, so the panes use the
workbench's metric tokens and `--vscode-*` colors. After `update()`, compare
it with the sheet the document holds and replace the document's style sheet
when it changed, as it does when the theme, the customizations,
`Frame::light` or `Frame::contrast` change. Keep the content context at the
framebuffer size with a dp ratio of the frame's scale times its framebuffer
scale, and call `refresh_design_metrics()` on the document body when that
ratio changes.

The panes bring markup but no stylesheet. Properties uses
`property_panel_markup()` from `rmlui_visual/property_panel.hpp`, which writes
native RmlUi controls with stable IDs, and `validate_property()`, which checks
a draft on commit. Its values stay workbench-neutral `PropertyValue`s. A
`PropertyKind::Vector` field has one numeric input per `PropertyComponent`,
whose control ID is `<field id>-<suffix>` and whose draft validates as a Real
against the field's range. A `PropertyKind::Color` field accepts `#RRGGBB` or
`#RRGGBBAA` in either case, and its value is the upper-case `#RRGGBBAA`
string. Each field is a `div.property`. A vector field adds the class
`property-vector` and a color field `property-color`, and their inputs sit in
a `div.property-controls` row. A color field's row starts with a
`span.property-swatch` filled with the draft's color, and the swatch has no
size of its own, so give it a width and a height in the host's sheet. Style
the form with rules for `.property`, `.property label`, `.property input` and
those classes, and its empty message with `.properties-empty`. The studio's
sheet in `apps/studio/src/studio_stylesheet.hpp` styles them with tokens only:
a pane paints `sideBar.background`, a field `input.background` with an
`input.border` that turns `focusBorder` under focus, and the swatch is
`--size-icon-s` square. The viewport's marquee has a `focusBorder` outline
over `editor.inactiveSelectionBackground`, which VS Code requires to be
translucent.

A `PropertyKind::Time` field drafts a time as frames of its `frame_rate`, a
`PropertyFrameRate` of numerator and denominator (24 / 1 by default).
`time_draft(flicks, rate)` writes the draft: the frame rounded once to the
nearest thousandth, without trailing zeros, so a time on a frame shows that
frame's number, and an empty string for a rate whose parts are not both
positive. `validate_property()` reads a decimal number of frames, with an
optional sign and exponent, and returns `std::int64_t` flicks: the first flick
at or after the exact time of that many frames, so a typed whole frame lands
in that frame at every rate. It refuses a number that is not finite, one whose
flicks leave `std::int64_t`, and a draft longer than 100 characters, unread,
with "Enter a finite number". `property_flicks_per_second` equals
`flicks_per_second` for hosts that link the workbench without `operators`.

`PropertyField::key` and `PropertyComponent::key` take a `PropertyKeyState`:
`None` shows no key button, `Unkeyed` one for a value that can be keyed but is
not animated, `Animated` one for a value that keys drive, and `Keyed` one for
a value with a key at the time the form shows. A Vector field takes its
components' states and has no button of its own. The button follows the
field's input as a `button` with the classes `property-key`, then
`property-animated` or `property-keyed`, then `has-icon`; its ID is
`<field id>-key`, or `<field id>-<suffix>-key` for a component, and it is
named "Key <label>". It holds only the `$(diamond)` glyph, which
`theme_stylesheet()` styles and centers, and has no size, color or tab index
until the host's sheet gives it them. A click on the glyph targets the button,
and a disabled field's button carries `disabled`. The `-key` suffix is
reserved: a field ID must not end in `-key`. A field with a key state puts
its input and button in a `div.property-controls` row; a field without key
states writes the markup it wrote before key states. The studio's sheet sizes
the button as a `--size-row` square and tints it `charts.green` when animated
and `charts.yellow` when keyed.

### Timeline

`modules/timeline` builds `rmlui_visual::timeline`, a linked module that
depends on `scene`, `animation` and `canvas`.
`TimelineModule` owns the animation of the document's current sequence, the
operators that edit animation, the transport and the timeline selection, and
draws a `ViewArea::Panel` view on two canvases. Construct it with
`TimelineOptions`, whose `clock` returns seconds on a monotonic clock; empty
uses `std::chrono::steady_clock`, and the module reads the clock only while
playing.

The timeline follows Blender for animation, as the workbench follows VS Code.
I inserts a key. New keys are Bezier with flat handles a third of each
neighbouring segment long, and a neighbour's facing handle that is zero is
filled the same way. An edit never pauses playback: it keys the time shown
when it was made. A Ctrl+drag in the viewport during playback records each
frame it moves at, and Escape or a lost focus cancels it and gives back the
redo history. Add Clip on a full track puts the clip on a new track. A later
track draws on top and wins where tracks meet. A new sequence covers frames 1
to 250 at 24 fps. Shift+Left and Shift+Right jump to the range's ends, Space
pauses on the frame shown, and Insert Key Here keys the channels the row under
the pointer already animates.

**What it borrows.** On attach the module:
- registers the types `sequence` (shown) and `track`, `clip`, `channel` and
  `key` (hidden) in `ModuleContext::types`, all non-spatial, and throws
  `std::invalid_argument` when one is taken. Lend a registry: without one the
  scene's operators and Properties would treat the timeline's objects as scene
  objects, so attach throws `std::invalid_argument` and registers nothing;
- indexes the current sequence and adds its provider, `"animation"`, to
  `ModuleContext::evaluated`, or to a view of its own that only it reads when
  the host lends none. The provider names `animation.set_transform` as the
  commit operator of "transform", `animation.set_color` as that of "color" and
  `animation.key_property` as its key operator, so with the timeline attached
  an edit of a driven value keys instead of being refused. The module keeps
  the view it attached to until it detaches: a host may lend the other
  modules another view meanwhile, which the timeline neither drives nor reads,
  while it goes on driving the one it attached to. A lent view of another
  document at attach throws `std::logic_error`;
- registers its operators, and with `ModuleContext::actions` its actions, with
  `ModuleContext::keys` the context keys `timeline.playing`, `timeline.loop`,
  `timeline.focus` and `timeline.hasSequence`, and with
  `ModuleContext::content` the view `timeline` (titled "Timeline").

Detach removes all of it, clears the timeline selection and pauses. Titles,
labels and refusals go through `ModuleContext::translate`.

**Operators.** Each has a declared schema and a poll that refuses with the
reason of the builder it wraps. Runs that share a "gesture" merge into one
undo step. Without its item parameter an operator acts on
`ActionContext::item` alone when the timeline selection does not hold it, or
else on the selection's members of its type, with the carry rule. No timeline
operator changes the object selection or selects what it creates.

| ID | Title | Parameters (required in bold) | Builds |
|---|---|---|---|
| `animation.key_property` | Key Property | "object", **"property"**, "component", **"time"** | `key_property()`; without "object" the selection's spatial members, in one change |
| `animation.set_transform` | Set Transform at Time | **"object"**, **"transform"**, **"time"**, "gesture" | `commit_value()` |
| `animation.set_color` | Set Color at Time | **"object"**, **"color"**, **"time"** | `commit_value()` |
| `sequence.add` | Add Sequence | "name" | `add_sequence()` |
| `sequence.set_range` | Set Sequence Range | "sequence", **"start"**, **"duration"** | `set_sequence_range()` |
| `sequence.set_rate` | Set Frame Rate | "sequence", **"numerator"**, **"denominator"** | `set_sequence_rate()` |
| `track.add` | Add Track | **"sequence"**, "name" | `add_track()` |
| `track.set_mute` | Mute Track | "track", **"mute"** | `set_tracks_mute()` |
| `clip.add` | Add Clip | **"track"**, **"start"**, **"duration"** | `add_clip()` |
| `clip.set_range` | Set Clip Range | "clip", **"start"**, **"duration"**, "offset", "gesture" | `set_clip_ranges()` |
| `clip.move` | Move Clips | "clip", **"delta"**, "gesture" | `set_clip_ranges()`, every clip by the delta with its keys |
| `clip.split` | Split Clip | "clip", **"time"** | `split_clip()` |
| `key.insert` | Insert Key | **"channel"**, **"time"**, **"value"**, "interpolation" | `insert_key()` |
| `key.set_time` | Set Key Time | "key", **"time"**, "gesture" | `set_key_times()` |
| `key.move` | Move Keys | "key", **"delta"**, "gesture" | `set_key_times()`, every key by the delta |
| `key.set_value` | Set Key Value | "key", **"value"**, "gesture" | `set_key_values()` |
| `key.set_interpolation` | Set Interpolation | "key", **"interpolation"** | `set_key_interpolation()` |
| `key.set_handles` | Set Key Handles | "key", **"left_time"**, **"right_time"**, **"left_value"**, **"right_value"** | `set_key_handles()` |
| `timeline.delete` | Delete Timeline Items | "item" | `delete_items()` |

The first three are in the category "Animation" without placements, the rest
in "Timeline". Add Sequence, Set Key Value, Set Interpolation and Delete
Timeline Items are on the palette, and Delete Timeline Items also on the
`timeline.context` surface. The sequence operators act on the current
sequence without "sequence" and refuse with "Add a sequence first." without
one. `key.insert` and `key.set_time` take a content time of the key's clip.
`key.set_time` aligns keys of different channels at the time, and refuses two
keys of one channel there with "Two keys of one channel cannot move to one
time."; `key.move` drops a key onto another, which it replaces. A poll without
parameters is remembered until the document, the timeline selection, the
context item or the current sequence changes.

`animation.set_transform` and `animation.set_color` record the whole shown
value at their "time". While the transport plays they key that time and leave
the playhead playing; while paused, a run whose time is not the playhead first
seeks there without snapping, so the frame shown is the frame keyed. Asking a
provider for the commit operator, a poll and a refused run never seek.

**Actions and keys.** These are in the category "Timeline" with shortcut
labels but no `when` clause, so the palette always lists them and the host
maps the keys: Play/Pause ("Space"), Stop, Loop Playback (checked while
looping), Next Frame ("Right"), Previous Frame ("Left"), First Frame ("Home"),
Last Frame ("End"), Next Key ("Up"), Previous Key ("Down"), Key Transform
("I") and Key Color, as `timeline.play_pause` to `timeline.key_color` on the
palette. Without a current sequence the transport actions are disabled with
"Add a sequence first."; at a rate that is not exact, Play/Pause, the frame
steps and First and Last Frame are disabled with "A frame rate must give whole
flicks per frame." Key Transform and Key Color run `animation.key_property` at
the playhead for every component of the transform or the color of the
selection's spatial members, creating the sequence when there is none, and are
disabled with "Select an object to key." Next Key and Previous Key seek to the
adjacent key's time without snapping, at any rate, and stop at the range's
last flick or its start when that key lies beyond the range. The menu actions
`timeline.interpolation.constant`, `.linear` and `.bezier` and
`timeline.insert_key` (Insert Key Here) sit on `timeline.context` beside
`timeline.delete`.

**Transport and time.** The transport is view state: nothing of it enters the
document or undo. `transport()` returns the module's `Transport` from
`rmlui_visual/transport.hpp`, a pure class over a `SequenceRange` that takes
the clock's seconds and reads no clock. A host that drives its own transport
constructs one, or `Transport(Time playhead)` to start paused at a time, gives
it a range with `set_range()`, and calls `play(now)`, `pause()`, `stop()`,
`advance(now)`, `seek(time, snap)`, which clamps into the range and with
`snap` moves to the frame that holds the time, `step(frames)`, `first()` and
`last()`; the stepping calls return false for an inexact rate or no range.
Playback is anchored, so an hour of playback lands on exactly the frame an
hour holds, it floors to the sequence's frames, and loop is on by default.
Without a loop it stops on the last frame, and Play from the last frame starts
at the first. The range is the current sequence's start, duration and rate, or
frames 1 to 250 at 24 fps when it has none valid. The module owns the view's
time while attached: every move of the playhead sets it at once, and nothing
else does, so a host's own `set_time()` on that view holds only until the next
move. Without a sequence the playhead rests on frame 1, where a new sequence
starts. The current sequence, `sequence()`, is the document's first root
sequence until the view's sequence picker or its Add Sequence button chooses
another; a replace, the removal of the current one, or, while there is none, a
change that creates or moves a root sequence chooses the first again. A
replace pauses at the start of the new document's first sequence.

The timeline selection, `selection()`, holds keys, clips and tracks, apart
from the object selection. It is pruned from each change and cleared on a
replace, on detach and when the current sequence changes.

**Each frame.** Call `tick()` before the content context's `Update()`. It
applies the view's queued input before the playhead advances, so Space pauses
on the frame shown, and a frame draws everything its input and the document
changed. It asks for another frame only while playing, after a menu action
ran, when a right click or the Menu key raised a menu, when a draft that a
hide held committed, and once after a refusal was queued, such as a refused
drag's release; an open, paused, unchanged timeline draws nothing.
Playback goes on while the view is hidden. Then drain:
- `take_menu_request()`, once per request, and open the menu of its
  `surface` as a menu bar menu at its `anchor` with the actions
  `ActionRegistry::capture_actions(surface, context)` lists, invoking the one
  chosen with that context. The anchor is the pointer as an empty rectangle,
  or the focused item's bounds, in the content context's pixels divided by the
  framebuffer scale, which are the window's logical coordinates when the
  content context's origin is the window's. A replace, a hide, detach, and a
  change that removes the menu's item or a channel of the row it was raised on
  drop a request not yet taken, and Insert Key Here with it;
- `take_refusal()`, the refused or failed runs of the timeline's own input,
  oldest first.

Call `commit_draft()` before a command that must see what the key strip
shows, such as a save. It commits the strip's pending draft now and returns
the refusal's sentence, which it does not also queue, or empty.

**The view.** The pane holds a toolbar (First Frame, Previous Frame, Play or
Pause, Next Frame, Last Frame and Loop Playback, the playhead's frame, the
sequence picker, Add Sequence, Add Track and Add Clip), a column of track
headers, the ruler canvas `timeline-ruler` above the rows canvas `timeline`,
and a key strip below. Without a sequence it shows "No sequence yet." and an
Add Sequence button. Append `timeline_stylesheet` from
`rmlui_visual/timeline_stylesheet.hpp` to the content document's sheet after
`theme_stylesheet()`, and replace both after a theme change. `canvas()` and
`ruler()` return the canvases while the view shows.
- Rows, from the top: one track row per track in reverse sibling order, so the
  later track, which wins, is on top; under it one object row per target
  object and one property row per animated property. Row IDs are
  `track/<track>`, `object/<track>/<object>` and
  `property/<track>/<object>/<property>`. A disclosure collapses a row, a
  mute toggle runs `track.set_mute`, a track's header selects the track and an
  object's or property's header selects the object in the object selection.
  Each row's label is a button named by the label and a Tab stop: Enter or
  Space selects as a click does, and Delete runs `timeline.delete`.
- Items: `clip/<clip>` and its `label/<clip>`, `keys/<property row>/<flicks>`
  (a diamond for the keys of a property row at one sequence time, named "Key
  at frame <n>") and `summary/<object row>/<flicks>` ("Keys at frame <n>"),
  `separator/<row>`, the `playhead`, and on the ruler `ruler.tick/<frame>` and
  `ruler.label/<frame>`. Every document ID and property name in a row or item
  ID is escaped, `%` as `%25` and `/` as `%2F`, so map an ID back through
  `TimelineScene::members` and the rows, never by splitting it. The layers are
  `rows`, `clips`, `clips.outside`, `keys`, `keys.outside`, `playhead` and,
  during a drag, `drag`; clips and keys far outside the sequence's range go to
  the `.outside` layers, so one far key does not spread the main ones.
- Pointer: Ctrl+wheel zooms the frames about the pointer and a wheel pans; a
  click selects a clip or a diamond's keys (Shift adds, Ctrl toggles), empty
  space clears, and a drag from empty space draws a box. A drag on a diamond
  or a clip moves the selected items, and one within `timeline_clip_edge` (4
  dp) of a clip's edge trims it, which shows the horizontal resize cursor. The
  time the item under the pointer moves to snaps to the playhead or a clip
  edge within `timeline_snap_distance`, and otherwise to a whole frame; Alt or
  an inexact rate leaves it unsnapped. The release commits once through
  `key.move`, `clip.move` or `clip.set_range`, one undo step. Until then the
  dragged items draw in the `drag` layer and nothing changes in the document.
  Escape, a lost focus, a hide, a selection change, a replace and detach end a
  drag without a commit; so does a change to what the timeline draws, which
  `take_refusal()` reports once as "The drag was cancelled because the
  timeline changed." A press or drag on the ruler seeks to the nearest frame
  and gives the rows canvas keyboard focus.
- Keys, while the rows canvas has keyboard focus (`timeline.focus`): Space,
  Left, Right, Home, End, Up and Down run the transport actions above,
  Shift+Left and Shift+Right run First and Last Frame, Ctrl with an arrow,
  Home or End moves item focus, Enter selects the focused item, Delete runs
  `timeline.delete`, and Escape ends a drag or a box or clears the timeline
  selection. A right click, the Menu key or Shift+F10 selects the item under
  the pointer, or the focused one, and raises a `TimelineMenuRequest`.
- The key strip names the selected key, `key_caption()` with "<index> of
  <count>" when its diamond stands for more keys, and shows `key_fields()`:
  time, value and interpolation, and the handles of a Bezier key. It edits the
  one key it names, through `commit_key_field()`, on Enter, on blur, before it
  shows another key, before a hide and before detach; the menu's
  interpolation actions act on the selection. When a clip rather than a key
  is selected, the strip names its track and clip. On narrower panels the
  Bézier handles move together to a second line, leaving the tracks above
  them scrollable.

RmlUi keeps one focus element per context, so a host whose content context
sits beside the workbench's blurs the content's focus when keyboard input
moves to the workbench, or the rows canvas keeps reporting focus and
`timeline.focus` stays true.

**Accessibility.** `describe_accessibility(frame, framebuffer_scale)` adds the
rows canvas's controls, `host/canvas/timeline` and its items, while the view
shows; the ruler publishes none and is no Tab stop. Pass requests whose IDs
start with `host/canvas/` to `handle_accessibility()`: Select, AddSelection
and RemoveSelection change the timeline selection by the item's members, and
Invoke activates. Only the rows canvas reaches UI Automation. The toolbar, the
header rows, the sequence picker and the key strip's fields carry their names
in `aria-label` attributes, which nothing publishes yet, as for the fields of
Properties.

**Scenes and axes.** `timeline_rows()`, `timeline_scene()`, `ruler_layer()`,
`playhead_layer()` and `TimelineLayers` in `rmlui_visual/timeline_scene.hpp`
build the rows and canvas layers from a document, for a host that draws its
own timeline. `TimelineScene::members` maps an item to the document objects it
stands for and `labels` a clip's item to its label's item, and
`timeline_property_label()` gives a property row's label.
`TimelineLayers::affected_by()` says whether a change can alter what the last
`update()` built. It does not count an edit of a key's value, handles or
interpolation that leaves the key's values finite, or not finite, because the
scene reads only a key's time and whether its values are finite, so the
commits of a recording drag build no scene. `TimeAxis` in
`rmlui_visual/time_axis.hpp`, part of the installed `model`, maps frames to dp
with `first_frame` and `frames_per_dp`, zooms about a point and scrolls.
`ticks(min_spacing_dp, frames_per_second)` returns `TimeTick`s at the first
step whose spacing is wide enough: 1, 2, 5 and 10 frames, then frame steps up
to half a second, then 1, 2, 5, 10, 15 and 30 seconds, the same in minutes,
then hours, with majors on round values such as every fifth frame, and at most
`time_axis_max_ticks`. A tick keeps its `index` across pans. It covers any
frame range in doubles, where the workbench's `TimelineAxis` in
`media_widgets.hpp` maps a fixed count of integer frame slots for
`TimelineScrubber`.

### Studio

`apps/studio` starts with the viewport as an editor tab, the Outliner and
Properties in the side bars, the timeline in the panel,
Add Cube, Undo and Redo in the toolbar, and the last operator in the status
bar. Selecting that status item undoes it. The window uses `TitleBar::Custom`
by default; pass `--system-frame` to let the OS draw the window controls.
Its title bar holds the File, Edit and View menus, which list the actions on
`menubar.file`, `menubar.edit` and `menubar.view`, the command center, and
layout controls that toggle the side bars. The command center opens Quick Open
or the Command Palette (see [Using the workbench in Studio and Web](WEB_AND_BRIDGE.md#using-the-workbench-in-studio-and-web)).
Ctrl+Z undoes and Ctrl+Shift+Z redoes. `OperatorRegistry` places Undo and
Redo on `menubar.edit` as well as
on `palette`. The viewport's tab splits from its context menu or when it is
dragged to its group's edge. The Viewport action in the View menu and the
palette opens the viewport's tab again after it was closed, or selects and
focuses it. The Timeline action (`studio.timeline`), in the View menu and the
palette, reveals the timeline in the panel, expanding the panel, and focuses
its rows. The panel starts expanded, as a `ViewLayout` region does, and the
timeline view opens by default, so the timeline shows from the first frame. A
plain I runs Key Transform, as Blender's I inserts a keyframe, except while a
form field in the content or the workbench holds keyboard input, where it is
typed; so I does nothing while the Outliner or another workbench control has
focus. `StudioOptions::clock` lends the timeline its clock, which the check
moves by hand. The timeline's context menu opens as a menu bar menu at the
request's anchor, and the studio closes it when the pane hides, the timeline
detaches or the document is replaced. The studio passes the timeline's
controls to `publish_accessibility()` and routes their requests to it. When
the workbench takes keyboard input, through a focused control or the open
Quick Pick, a content element other than a field loses keyboard focus, so the
timeline's rows report the loss, and they get the focus back when the
workbench lets go unless the content focused something else or took a press
meanwhile. A field keeps its focus, so a command run meanwhile commits its
draft first. Rename Object and Set Color from the palette ask for the name or
the color in the Quick Pick. A refused palette or menu run, prompt, Properties
commit or key, or timeline run shows its reason as an alert in the status bar,
a `StatusItem` with `alert` set, until a click dismisses it, a run applies or
the undo state changes.

Closing a viewport tab leaves the project open. Copies and splits show the
same scene. Use **File → Open** to change projects, not **Quick Open**.

The File menu and the palette hold New (Ctrl+N), Open (Ctrl+O), Save (Ctrl+S)
and Save As (Ctrl+Shift+S), and the File menu holds Exit. They are plain
actions, not operators, so they never appear in `OperatorRegistry::list()`,
and their questions go through `ParameterPrompt::ask()`. Open and Save As ask
for a path in the Quick Pick. A relative path resolves against the working
directory when it is answered. Save As adds `.rvis-project` to a path without
it and asks Replace or Cancel before it replaces another existing file. Save
of an untitled document asks for a path as Save As does. Save commits a
focused Properties field's draft and the timeline key strip's pending draft,
through `TimelineModule::commit_draft()`, first. New, Open, Exit and closing
the window commit them too, then ask Save, Don't Save or Cancel while the
document has unsaved changes, and Save continues with the command once the
save succeeded.
A refused draft stops the command and shows its reason. New and Open clear the
selection, because the opened document can reuse the IDs. Saves and loads run on
the `JobSystem`, one at a time. While one runs, the file commands are disabled
with "A file operation is in progress.", the status bar shows "Saving…" or
"Opening…", and a close request waits for it. A save writes a copy of the
document taken when it starts and marks only that state saved. A load whose
document changed while it loaded is refused with "Could not open <file>
because the document changed while it was loading." A failed save or load
shows its reason as the alert and changes nothing. The command center and the
window title show the file's name without its extension, or "Untitled".
A leading bullet (•) indicates unsaved changes.

The studio owns an `EvaluatedView` over its document and an `ObjectTypes`
registry and lends both to its modules, so the Outliner, Properties and the
viewport show values at the view's time. The timeline registers the animation
types, drives the view from the current sequence and owns its time, so edits
of driven values key through its commit operators. `Studio` declares the view
after the document and before the modules. `~Studio()` detaches the modules
in the reverse of their tick order, the inspector, the viewport, the timeline
and the scene, before it removes the content context and before the view and
the registry go, so the timeline removes its provider and types while they
exist; the view goes before the document it reads.

The studio draws frames only when something changed. After each frame,
`next_step()` tells the loop to close, poll, wait for events or wait with a
timeout. `frame_needed()` says whether to draw the next frame at once: a
module's tick asked for one, a job completion is ready, a window event
arrived, or the document, undo state, selection, object types, the lent
view's revision (as on a time change), alert, layout, context keys, toolbar
states, open Quick Pick, theme, document title, file job, editor tabs or a
pending focus request changed since the frame placed its side bars and status
bar. Otherwise the loop waits for events for `idle_timeout()` seconds, the
time until the workbench's or the content's RmlUi context needs an update,
which is infinite when nothing animates. A text caret keeps blinking and
transitions finish. `loop_wait()` turns a NaN or negative delay into one
immediate frame and then a wait for input, so it never spins. Input wakes the
loop by itself. The `JobSystem` wake callback and the window's refresh, size,
framebuffer size, content scale, focus and close callbacks post an empty
event. While the timeline plays, its tick asks for each next frame; paused, it
asks for none.

A frame dispatches its input, then ticks the modules in the order
[Modules](#modules) gives, and takes the lent view's revision as shown after
the inspector's tick. It then places the editor groups, so a viewport renders
what that frame changed, opens a menu the timeline asked for, and updates the
content context twice: the second update finds the element under a still
pointer with this frame's layout, so content that the ticks rebuilt under the
pointer gets its hover state in the same frame; the second update never asks
for a frame of its own. While the editor tab's menu holds the Quick Pick, the
studio neither places the Quick Pick nor takes its result.

```sh
build-dawn/Release/rmlui_visual_studio examples/notes/resources/IBMPlexSans-Regular.ttf
```

Add `--check` after the font to run its scenario in a hidden window with
offscreen frames, on a clock it moves by hand. CTest runs it as `studio`, and
it exits 77 without a Vulkan adapter. It drives the studio through its window
callbacks and reads back pixels: idle frames draw nothing, and each change
asks for the frame that shows it; Outliner, Properties, viewport and palette
edits each make one undo step; menus, themes and high-DPI frames draw their
expected colors and sizes; I keys a cube, playback and seeks move it, drags
in the viewport and the timeline record and undo, and Escape takes a
recording drag back; and New, Open, Save, Save As and Exit work on files in a
temporary directory, including the version 2 fixture, which saves back to its
bytes. It fails on any RmlUi error or warning, and after the studio is gone it
checks that the modules removed their panes before the content context went.
CLAUDE.md lists its steps.

## Native node inspection

With `rmlui_visual::node_graph`, include `rmlui_visual/node_graph.hpp` and
append `workbench_views_stylesheet` from `workbench_views_stylesheet.hpp`
after the theme in the graph's RmlUi document. These options are independent
and off by default:

```cpp
rmlui_visual::NodeGraphOptions options;
options.show_node_details = true;
options.show_node_context_menu = true;
options.node_secondary_action = "Compare"; // Omit for just Zoom to Node.
rmlui_visual::NodeGraphView graph(parent, "diagram", options);
```

Supply the full `GraphNode::title` and `subtitle`, using `compact_title` and
`compact_subtitle` only for paint alternatives. The scrollable inspection
card shows the original text, tags, badges, rows and optional plain-text
`full_description` after `node_details_delay_ms` (450 by default). Move the
pointer into the card to read more, use Page Up or Page Down with keyboard
focus, or press Escape to dismiss. Dragging suppresses inspection.

Use arrows to step through cards, Space to select and Enter to activate.
With a movable selection, arrows still nudge it; use Ctrl+Arrow for focus.
Right-click, the Menu key or Shift+F10 opens the node menu. Its **Zoom to
Node** command uses `zoom_to_node(id)` without changing selection or edit
history. A nonempty secondary label adds a host command reported by
`take_events()` as `NodeGraphEventType::NodeSecondaryAction` with the original
`node_id`. Leave `show_node_context_menu` off for host-managed menus.

`visible_labels()` lists the card titles and tags, group titles and route
captions on screen with their final shortened text, size and bounds. Pass the `guide_index`
from a `SelectionChanged` event to `set_selection()` to restore a picked
interval after replacing the scene.

Call `update()` each frame. For separate shortcut routing, let RmlUi handle
menu keys while `node_menu_open()` and Escape while `node_details_visible()`.
Use the graph's `describe_accessibility()` and `handle_accessibility()` in
place of the canvas equivalents to include the card and menu. Mirror hover
into another graph with `set_preview_node(id)`; pass an empty ID to clear
the temporary emphasis without moving its camera or committing a selection.

## Canvas

`core/canvas` builds `rmlui_visual::canvas`, a static library for drawing
thousands of simple items in a zoomable plane: rectangles, rounded rectangles,
polylines, curves, diamond markers, text runs and polygons, with hit testing,
input events, item widgets and accessibility. `CanvasShape::Polygon` uses an
outer ring in `CanvasItem::points` and optional inner rings in `CanvasItem::holes`.
`CanvasStyle` supports `fill_rgba`, `stroke_rgba`, `selected_fill_rgba`, and
`selected_stroke_rgba` overrides. The SDK exports `canvas` with the workbench.
The timeline module draws its ruler and rows on
it (see [Timeline](#timeline)). `rmlui_visual/canvas_diagnostics.hpp`
(`show_canvas_diagnostics()`, `set_diagnostic_playhead()`) holds a fixed
scene of many clips that exercises every kind of item; the example's
`--check` and the canvas tests draw it to hold the canvas to its picture,
hits, culling and cost on both renderers.

Construct a `Canvas` with a parent element in a document and an ID without a
`/`. It appends its own element, which is `position: relative`,
`overflow: hidden` and `clip: always`, so widget containers clip at every
edge, and the destructor removes it. Size the element with RCSS.
A canvas whose element RmlUi destroyed is detached: it stays safe to use and
destroy and draws nothing. The canvas clips its own drawing to its element. A
CSS transform on the canvas or an ancestor is not supported, and CSS opacity
does not apply to its drawing.

### Layers and items

`set_layer(name, order, items)` replaces a layer with an immutable
`CanvasLayer`, a `shared_ptr<const vector<CanvasItem>>`, as collections take
snapshots. Replace the pointer only when the items change. Layers draw in
ascending order, then by name. Within a layer the shapes draw in vector order
and the layer's `Text` items above all of them, so put a shape that must cover
text in a higher layer. Hit testing takes the later item of a layer as the
topmost, text or not. Item IDs are unique
across all layers. `set_layer()` throws `std::invalid_argument` for an empty
name, a null layer, an empty or duplicate item ID, a wrong point count, a
non-finite point or size, a negative size or an unknown color ID, and keeps
the previous items. `remove_layer()` drops one. Put fast-changing items, such
as a playhead or a drag preview, in a small layer of their own.

An item's `points` are in content coordinates: two opposite corners for
`Rect`, `RoundedRect` and `Text`, two or more points for `Polyline`, start,
two controls and end for `Bezier`, and the centre for `Marker`. Stroke widths
(`CanvasStyle::stroke_dp`), `radius_dp` and a marker's `size_dp` are in dp and
keep their size under zoom. Rects are snapped to whole device pixels and drawn
with hard edges. Rounded rectangles, markers, polylines and curves get a
feathered edge one device pixel wide. `set_selection()` names the selected
items, which draw with `selected_fill` and `selected_stroke`. The canvas keeps
the selection sorted without duplicates, so passing the same selection in that
order again costs one comparison per ID and rebuilds nothing.

### The view

`CanvasView` maps content to view coordinates: content `(x, y)` shows at
`((x - origin.x) * scale_x, (y - origin.y) * scale_y)` dp from the top-left
of the content box, so x and y zoom independently. `to_view()` and
`to_content()` convert points, `zoom_x_at()` and `zoom_y_at()` zoom about a
view coordinate, and `pan()` moves the content by a view distance. Scales are
clamped to `canvas_min_scale` (1e-6) and `canvas_max_scale` (1e6), and
`set_view()` throws `std::invalid_argument` for a non-finite origin or a scale
outside them. Content coordinates are doubles, so large content coordinates
keep their precision. Device pixels count from content 0, not from the view's
origin: while the origin times the scale and the dp ratio, plus the content
box and `canvas_cull_margin`, reaches 2^52 device pixels on either axis, the
canvas draws nothing, hits nothing, reports no presses or wheels and publishes
no controls until the view comes back.

The canvas builds its meshes in 512-pixel tiles (`canvas_tile_px`) per layer,
for the tiles that meet the visible content box grown by `canvas_cull_margin`
(64 dp). A change of the origin only moves the built tiles. A change of a
scale or of the dp ratio rebuilds the visible tiles. A replaced layer rebuilds
its own tiles, and a selection change the tiles of the items it changed.

### Text

A `Text` item draws one line of UTF-8 in the canvas element's font family, in
its fill color. Its size is `size_dp`, fixed under zoom, drawn at
`round(size_dp * ratio)` pixels clamped to 6 to 96. Glyphs come from RmlUi's
font engine at that pixel size and are never scaled. Each pixel size adds a
font atlas that RmlUi keeps for the process, so a canvas keeps at most eight
sizes per dp ratio, and an item that needs a ninth uses the nearest kept size.
Text is left-aligned and vertically centred. Set `CanvasItem::text_inset_dp`
to reserve space on both sides of a label, for example beside clip handles.
The inset defaults to zero and stays fixed under zoom. A line too long for
the remaining width ends in "…"; if even that cannot fit, no text is drawn.
Shaping uses the same fonts as the workbench. A family without a font face
draws no text and logs one warning.

### Theme colors

Item colors are VS Code color IDs, such as `charts.blue`, never values.
`set_layer()` refuses an ID that `vscode_color_registry()` lacks. Each rendered
frame the canvas reads the IDs in use from its element's `--vscode-*`
variables, so a theme change, a customization or a host's own value for a
variable draws in the frame it takes effect, and rebuilds every tile only when
a value changed. Start the content document with
`Workbench::theme_stylesheet()` and replace it after a theme change, as the
studio does. An ID the theme leaves unset draws nothing. A variable the
element does not have, or one RmlUi cannot resolve, is read again only after
the document's style sheets or the canvas element's own properties change, so
it logs once per sheet. When the theme gives `contrastBorder` a color, as only
high-contrast themes do, filled rects, rounded rectangles and markers draw a
1 dp outline in it, and selected ones in `contrastActiveBorder` when that has a
color.

### Stats

`stats()` returns the last rendered frame's `CanvasStats`: `visible_tiles`,
`tiles_built`, `items_built`, `vertices_built` and `draws`; `strings_generated`
and `text_sizes`; `text_size_fallbacks`, the text lookups that took the nearest
kept size, and `dropped_items`, the items left out at the vertex cap, both
summed over the drawn tiles; `deferred_tiles`, visible tiles left undrawn
because a font atlas changed while the frame built them; `colors_resolved`,
the `--vscode-*` variables the frame read (the IDs in use and the two contrast
borders); and `widgets`, the widget containers on the canvas. A frame with
deferred tiles asks its context for another update, so read the content
context's `GetNextUpdateDelay()` when waiting for events. Tests count work
through these fields instead of timing it.

One mesh holds at most `canvas_max_mesh_vertices` (1,048,576) vertices, below
Dawn's buffer limit. A tile that would pass it draws the items that fit, counts
the rest in `dropped_items` and logs one warning, "Canvas tile exceeds the
vertex limit: <canvas ID>", per `set_layer()` of that layer.

### Hit testing and events

`hit(view)` returns the topmost hit-testable item at a view point, by layer
order then item order: inside a rect, rounded rectangle or text rectangle,
snapped as drawn, or within `canvas_hit_slop` (3 dp) of a marker, polyline or
curve. `hit_rect(view)` returns every hit-testable item whose bounds meet a
view rectangle, in drawing order, and `item_bounds(id)` an item's bounds in
view dp. Points outside the visible content box hit nothing. Set
`hit_testable` to false for labels and decorations.

The canvas reports input and never acts on it. Drain `take_events()` each
frame. Each `CanvasEvent` carries view and content points, computed with the
view as RmlUi dispatched it, the item it captured and the modifiers:
- `Down` for a press of any button, with the topmost item. The primary
  button's `Drag` follows once the pointer leaves `canvas_drag_slop` (3 dp),
  and goes on outside the canvas until the release.
- `Up` ends every press. `cancelled` is set when the press ended without a
  release over the live canvas: the canvas lost keyboard focus, to a widget
  on it too, was hidden or removed, or RmlUi destroyed its element. A press
  of a button other than the primary one, whose release RmlUi sends to the
  element under the pointer, ends cancelled when the pointer leaves the
  canvas or at the next press on it. Revert what the gesture changed instead
  of committing it.
- `Click` follows an `Up` without a drag within the slop, with `clicks` 2 for
  the second click of a double click on the same item.
- `Move` reports the item under the pointer while no press is in progress, and
  `left` set when the pointer leaves the canvas. A change of the view under a
  still pointer gives no `Move`, so call `hit()` after changing the view.
- `Wheel` with RmlUi's wheel deltas in lines. It does not scroll the document.
- `Activate` for Enter on the focused item, and `Key` for every other key the
  canvas element receives while it has keyboard focus. Its `CanvasKey` names
  Escape, Delete, Backspace, Enter, Space, the arrows, Home, End, `Menu`, the
  context menu key, and `F10`, so Shift+F10 arrives as `F10` with Shift held;
  any other key is `Other`.
- `Focus` when the canvas element gains keyboard focus, or loses it with
  `left` set, and when an accessibility request moves item focus. A loss
  during a press comes after the press's cancelled `Up`, and RmlUi
  destroying a focused canvas's element reports the loss too.

An event keeps the item ID it captured, so check the ID against your data
when acting on it.

`rmlui_visual/canvas_navigation.hpp` has the view-changing part of a host's
input. Keep one `CanvasNavigation` per canvas and pass each event to
`navigate_canvas()` before your own handling. It zooms the axes that
`zoom_x` and `zoom_y` allow about the pointer on Ctrl+wheel, by `zoom_step`
per line, pans by `wheel_step` dp per line on a wheel without Ctrl
(horizontally with Shift), and pans with a primary drag that starts on empty
space while `drag_pans` is set. It returns true for the events it consumed: a
navigation wheel and the `Drag` and `Up` events of its pan. A `Down` is never
consumed, and an `Up`, cancelled or not, ends the pan where it is. Selection
and item focus stay yours.

### Keyboard navigation

Items with an `accessible_name` are reachable from the keyboard. The canvas
never moves item focus on a key by itself, so choose the keys: call
`neighbor(from, key)` with Left, Right, Up, Down, Home or End to find the
next item and `focus_item()` to move there. `focused_item()` names the item,
and `clear_item_focus()` forgets it, so an item that a new document draws
under the same ID is not focused.
Item focus queues no `Focus` event, because you moved it. The canvas does not
draw item focus: draw your own highlight at `item_bounds()` in the theme's
`focusBorder` color.

### Widgets

Set `CanvasItem::widget` and call `set_widget_builder()` for a real RmlUi
element over an item, such as a text field. The canvas calls the builder when
the item becomes visible, with a container div placed over the item's pixels,
and removes the container when the item leaves the visible area, unless the
container holds focus, and when the item goes. The canvas places the
containers during the context's update, so call nothing per frame. The update
uses the content box of the last layout, so when a frame's layout moves or
resizes the canvas, or the dp ratio changes, the canvas asks its context for
another update as it draws, and the next frame puts the containers on their
items. A host that waits for events reads the content context's
`GetNextUpdateDelay()` and draws that frame. The builder may not call
`set_layer()`, `remove_layer()` or `set_widget_builder()`, which then throw
`std::logic_error`, and may not destroy the canvas. An exception that leaves
the builder is logged once as an RmlUi error with the item's ID, and the item
is built again only after its layer is replaced or the builder changes.

### Accessibility

Call `describe_accessibility(frame, parent, framebuffer_scale)` while building
the `AccessibilityFrame` you pass to `publish_accessibility()`. It appends the
list `host/canvas/<id>` and one list item per visible item with an accessible
name, `host/canvas/<id>/item/<item id>`, selected as `set_selection()` says,
focusable and invokable, with bounds in the frame's logical pixels: framebuffer
pixels divided by `framebuffer_scale`. The canvas measures bounds in its own
RmlUi context's pixels, so a canvas in a content context publishes window
bounds only when that context's origin is the window framebuffer's origin.
While the canvas element has keyboard focus, `frame.focused` names the focused
item, or the list. Pass the requests from `take_accessibility_requests()`
whose IDs start with `host/canvas/` to `handle_accessibility()`. Focus,
Select, AddSelection and RemoveSelection on an item move item focus there and
keyboard focus to the canvas element and queue a `Focus` event that names the
item and carries no action. You own the selection: when
`handle_accessibility(request)` returns true, apply `request.action` to your
selection for the item that `Focus` event names, and pass the result to
`set_selection()`. Invoke queues `Activate`. Focus on the list focuses the
canvas element.

RmlUi keeps one focus element per context. A host with a content context
beside the workbench's blurs the content context's focus when keyboard input
moves to the workbench, or the canvas keeps reporting focus. The studio does
this when the workbench takes keyboard input, a focused control or the open
Quick Pick, and gives the canvas its focus back when the workbench lets go,
unless a press reached the content meanwhile, which a capture-phase
`mousedown` listener on the content document notes. Clear the workbench's
focus with `clear_focus()` when a request focuses the canvas.

### OpenGL and Dawn

The canvas draws the same picture on both renderers within a stated
tolerance. RmlUi's OpenGL renderer draws into a 2-sample framebuffer and
`DawnBackend` into a single-sample one, so the pixels a feathered edge crosses
differ slightly. Text, snapped rects and every pixel farther than two device
pixels from a feathered edge draw identically. The `canvas_backends` test
compares the diagnostics scene on both renderers.
