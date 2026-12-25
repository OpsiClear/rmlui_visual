# Migration Reference

> Deep reference extracted from `README.md`. Start with [`README.md`](../../README.md) and [`docs/NATIVE_UI_INTEGRATION.md`](../NATIVE_UI_INTEGRATION.md) for the concise native integration guide and starter example.

## Migrating from earlier releases

These changes can affect a host that worked with an earlier release. See
[Embed in an application](WORKBENCH_REFERENCE.md#embed-in-an-application) for the installed components.

**Installed targets.**
- `WorkbenchController::register_view()` with `ViewArea::Editor` no longer
  creates an editor-area container in `ViewLayout`. Such a view shows only
  through `place_editors()` (see [Editor-area views](WORKBENCH_REFERENCE.md#editor-area-views)).
- `Workbench::render()` and `render_quick_pick()` update their contexts before
  drawing, so a restyle made after the placements shows in the same frame.
- `PropertyKind` in `rmlui_visual/property_panel.hpp` gains `Vector`, `Color`
  and `Time`. A `switch` over `PropertyKind` without a `default` no longer
  covers every value: compilers warn under `/W4` or `-Wswitch`, and such a
  field falls to the host's fallback. Add the cases (see
  [Modules](CANVAS_AND_MODULES.md#modules) for each kind's draft and value).
- Structs of the installed headers gained trailing members, such as
  `PropertyField` (`components`, `frame_rate`, `key`) and
  `ViewPaneDescriptor` (`duplicate`, `on_close`), and `WorkbenchController`
  gained members. Brace initialization by position still compiles, but the
  layouts changed, so rebuild the host against the new headers instead of
  linking objects built against the old ones.
- The timeline scrubber of `media_widgets.hpp` draws theme colors instead of
  fixed ones: its track reads `--vscode-input-background`, its range
  `--vscode-scrollbarSlider-activeBackground` (`-background` when disabled),
  and its handle `--vscode-foreground`, `--vscode-focusBorder` when focused
  and `--vscode-disabledForeground` when disabled, and under high contrast it
  outlines its track in `contrastBorder`. Its pixels change with the theme. A
  scrubber in a document without the theme sheet now draws nothing, so put
  `Workbench::theme_stylesheet()` first in that document.
- The embedded icon font gains `diamond`, `skip_previous`, `skip_next` and
  `repeat`. A label that wrote one of them as `$(name)` now shows the icon
  where it showed the literal text; write `\$(name)` to keep the text.
- `Workbench::theme_stylesheet()` ends with the icon rule, which styles
  `.icon` and sets `display: flex` on `body button.has-icon`, so a content
  document that puts it first draws `$(name)` glyphs without rules of its
  own; drop a copied `.icon` rule from a host sheet. In RmlUi a tag weighs
  10,000 and a class 100,000, and a later rule wins a tie, so
  `body button.has-icon` (120,000) outranks a one-class host rule
  (100,000), such as one that hides `.property-key`; write such a rule as
  `body button.property-key` after the theme sheet.

**Document and module APIs.**
- `OperatorRegistry::run()` returns an `OperatorResult` where it returned
  `bool`. Its conversion to `bool` is explicit, so `if (operators.run(...))`
  still compiles, but `bool ok = operators.run(...)` and a `return` of it from
  a function that returns `bool` do not: read `.done`, and show `reason` when
  it is false (see [Running operators](CANVAS_AND_MODULES.md#running-operators)).
- An exception from an operator's poll no longer reaches the caller. The
  operator is disabled with "The operator is not available."
- `Change::Kind` gains `Move`, and `Change::Edit` gains `parent` between
  `property` and `properties`. Add the `Move` case to an exhaustive `switch`
  over the edits, and rewrite an `Edit` brace-initialized by position, or
  build edits through `Change`'s functions instead.
- `Document` has no assignment, where it was implicitly copy-assignable with
  its listeners. Swap an observed document's content with
  `document.replace(std::move(other))`, which keeps the listeners, notifies
  them with `DocumentChange::replaced` and clears an `UndoStack` on it. A copy
  no longer takes the listeners. A listener that calls `apply()` or
  `replace()` on the document that notifies it now throws
  `std::logic_error`, and every listener runs even when one throws, after
  which the first exception reaches the caller.
- `UndoStack` subscribes to its document and can be neither copied nor
  assigned. Construct it right after the document, so it is notified before
  other listeners, and keep the document alive longer than the stack.
- `DocumentValue` has three new alternatives, `DocumentColor`, `Ref` and
  `Time`. Add the new cases to an exhaustive `std::visit` or `switch`.
- `Selection` is a class in `selection.hpp`, which `module.hpp` includes: an
  ordered set of IDs with a primary, where it was a struct with one `object`
  field. Read `std::string(selection.primary())` or `selection.objects()`
  where you read `selection.object`, and replace a write of `object` with
  `select(id)`, or `clear()` for an empty one.
- `Module` gains `tick()`. Call it once per frame on every attached module,
  after dispatching the frame's input, in the order
  [Modules](CANVAS_AND_MODULES.md#modules) gives, and draw another frame while any returns true.
  Without it the viewport is not invalidated when the view, the time or the
  selection changes, Properties does not follow a view moved after the
  placement nor ask for the frame after a draft it committed, and the scene
  does not publish `scene.selectionCount`.
- `property_fields()` and `commit_property()` take a `const EvaluatedView&`
  and a `const Selection&` where they took the `Document` and one object ID,
  and optional `const Translate*` and `const ObjectTypes*` parameters last.
  `commit_property()` returns an `OperatorResult`, whose `reason` says why a
  commit was refused, where it returned `bool`. Pass the context's view, or an
  `EvaluatedView` over the document for stored values.
- `property_fields()` returns the name, three Vector fields
  (`inspector-location`, `inspector-rotation` and `inspector-scale`, whose
  components keep the control IDs `inspector-location-x` and so on) and
  `inspector-color`, where it returned the name and nine Real fields.
- The scene's Delete removes its targets with their descendants and every
  object that refers to one of them, in one undo step, where it removed one
  object. Without "object" it acts on the selection, or on the context item
  alone when that lies outside the selection, where it acted on the context
  item.
  `object.add` also writes a color, `default_object_color`.
- The scene's operators declare their parameters, where they passed any
  through: a run with a parameter the operator does not declare is refused
  with "The operator has no parameter named <name>.", and one of the wrong
  type with "The parameter <name> has the wrong type." Pass `"gesture"` as
  `std::int64_t` and text as `std::string`.
- The viewport's Ctrl+drag moves every selected object, where it moved the
  selected one.
- `ViewportModule` registers its view as an editor-area view, which
  `WorkbenchController::place_editors()` places, where the host placed
  `view()` in its editor area. `ViewportView::place()` renders only when the
  view needs it, where it rendered every call: a host that drives a
  `ViewportView` with its own renderer calls `invalidate()` when what the
  renderer draws changes.
- The `SceneRenderer` constructor takes a `const EvaluatedView&` where
  it took the `Document`.
- Escape, with or without Ctrl, or a lost focus cancels a `ViewportView`
  Ctrl+drag, where Escape did nothing to it: the view reports the gesture to
  `on_object_drag_cancel()` and the rest of the gesture reports nothing, and
  `ViewportModule` takes back the drag's edits. A host that drives a
  `ViewportView` itself sets that callback to revert what the drag changed.

**Settings and language.**
- `appearance.language` and the optional settings listed under
  [Settings panel](WORKBENCH_REFERENCE.md#settings-panel) now belong to the framework. `Settings`
  throws `std::invalid_argument` for a definition of one of them with another
  default or other choices. Take the rows from `framework_settings()` instead.
- `SettingScope` gains `Session`. Add the case to an exhaustive `switch`.
- `Settings::restore()` keeps the saved values of settings that the host does
  not define, where it dropped them. `restore_valid()` also takes a payload with
  invalid values, keeps the others and returns the IDs of the invalid ones.
- Portable profiles can hold `language` and `previousTheme`. An earlier release
  refuses such a file.
