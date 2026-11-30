# rmlui_visual

`rmlui_visual` is a C++17 RmlUi workbench for desktop applications. Its
VS Code-inspired layout has a left activity rail, a utility area at the foot
of the rail, and grouped commands above the main content. Hosts can reserve
these regions around their own sidebar, editor and tool panels.

## Build and try the example

Use CMake 3.22 or later, a C++17 compiler and a desktop OpenGL 3.3 context
(OpenGL 4.1 core on macOS). On Linux install the GLFW development
dependencies for your display server.

```sh
cmake -S . -B build
cmake --build build --config Release --target rmlui_visual_example
```

Pass a local TTF or OTF font to `rmlui_visual_example` in the build output.
With multi-config generators the executable is under `build/Release`.
The example has two activity destinations, an appearance command and toolbar
commands for a secondary inspector, bottom details panel and layout reset.
Add `--check` after the font filename to exercise contributed commands and
view behavior in a hidden window.

## Embed in an application

Build and install the library from its own checkout. Use the same
architecture, compiler ABI and build configuration in the consuming project.

```sh
cmake -S . -B build/sdk -DCMAKE_BUILD_TYPE=Release -DRMLUI_VISUAL_BUILD_EXAMPLE=OFF
cmake --build build/sdk --config Release
cmake --install build/sdk --config Release --prefix /path/to/sdk
```

The installed package includes the static libraries, public headers,
matching bundled GLFW, RmlUi and FreeType, and their notices. Its default
workbench document and styles are embedded. The resource directory supplies
the Notes source, its extension manifests, and IBM Plex Sans Regular with
its SIL Open Font License.

Pass the installation prefix through `CMAKE_PREFIX_PATH` and link the
imported targets. `rmlui_visual_RESOURCE_DIR` resolves to the resources
within that prefix.

```cmake
find_package(rmlui_visual 0.1 CONFIG REQUIRED COMPONENTS workbench)
target_link_libraries(my_app PRIVATE rmlui_visual::workbench)
# If the app creates its own GLFW window:
target_link_libraries(my_app PRIVATE glfw OpenGL::GL)
```

Request the `model` component for the headless API, `extensions` for
the model and manifest loader, or `jobs` for the background job system
(`find_package(rmlui_visual 0.1 CONFIG REQUIRED COMPONENTS model jobs)`).
These components load without finding OpenGL. The `operators` target
(document, undoable operators and undo stack) is built in tree and is not
part of the installed package yet. Use `RMLUI_VISUAL_BUILD_WORKBENCH=OFF` to
build an installation containing only the headless `model` and `jobs`
components.

Build the installed Notes example as a separate project and run its
desktop check. The check uses the installed font and manifests, including
Document Tools. The runtime needs a desktop OpenGL context.

```sh
cmake -S /path/to/sdk/share/rmlui_visual/examples/notes -B build/installed-notes \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=/path/to/sdk
cmake --build build/installed-notes --config Release
ctest --test-dir build/installed-notes -C Release --output-on-failure
```

For source integration, add the workbench as a subdirectory. Package
installation defaults to on for a standalone build and off for a
subdirectory build.

```cmake
add_subdirectory(path/to/rmlui_visual)
target_link_libraries(my_app PRIVATE rmlui_visual::workbench)
```

Public headers live in `core/<target>/include/rmlui_visual/`, one directory
per target. In a source build the include directories are per target, so
link every target whose headers the host includes, for example
`rmlui_visual::model` for `views.hpp` and `rmlui_visual::workbench` for
`workbench.hpp`. Linking `rmlui_visual::workbench` also provides the model and
extensions headers. An installed SDK keeps the flat `include/rmlui_visual/`
layout, so includes do not change.

The headless model requires a C++ compiler and CMake. For the renderer, the build uses existing
`glfw`, `Freetype::Freetype` and `RmlUi::Core` targets when the host provides
them. Otherwise it builds the pinned dependencies. Dependency options for the
default build are scoped to this directory. If the existing RmlUi target comes
from an installed package, set `RMLUI_VISUAL_RMLUI_SOURCE_DIR` to the source
revision that the target was built from to supply the matching GLFW and OpenGL
backend files.

The default vertical activity bar uses 48 dp targets with centered icons. Choose
one icon per destination from the same family and give each control a descriptive
label for its tooltip and accessibility name. Use muted icons at rest, a brighter
icon and a 2 × 24 dp edge marker for the selected destination, and a background
fill on hover. Keep utility actions such as Settings at the bottom.

- Use `WorkbenchController` with `ContextKeyService` and `WhenClause` to register
  containers and `ViewPaneDescriptor`s once, manage dynamic per-container
  `ViewStack`s, synchronize workbench context keys for `ActionRegistry`
  `when`/`enablement` rules, and expose whole-region layout options
  (`PanelPosition`, `PanelAlignment`, `ActivityBarPosition`, `SideBarPosition`).
- Use `SplitView`, `Grid`, and `Workbench::place_sashes()` / `take_sash_deltas()`
  for interactive region splitters and arbitrary N-way horizontal/vertical
  `EditorGroups<Id>` splits, with cross-group and split-edge tab drag-and-drop
  via `set_editor_drop_zones()` and Activity Bar container drag-and-drop via
  `set_container_drop_zones()` / `take_container_placement()`.
- Use `place_breadcrumbs()`, `place_overlay()`, and `place_action_bar()` for
  managed retained breadcrumbs, toast/status overlays, and action bars.
- Register controls with stable IDs, their activity, utility or toolbar section
  and their toolbar group. The generated toolbar orders groups by group number
  and preserves the declaration order within each group. Each frame, supply
  labels and enabled, selected and visible states in the registered control order.
  Read activated IDs with `take_commands()` and dispatch them through the
  application's command handler.
- Build a `WorkbenchLayout` from the logical viewport, command bar height,
  Activity Bar width and status bar height. Restore sidebar fractions from
  `ViewLayout` and use `place_panel()` for the saved alignment. Mount each
  retained or native body in the resulting rectangle. A native dock adapter
  can give `WorkbenchLayout` its measured editor rectangle before placing
  an editor-width Panel. `workbench_view_body()` reserves each measured
  header or toolbar. Supply logical scale and framebuffer scale independently.
- Use `EditorGroups<Id>` to select, close, pin and reorder tabs and move a
  document to the other group. `workbench_editor_columns()` gives both bodies
  their bounds. Mount each `editor_tab_header()` with a unique name, dispatch
  its close and select commands, and use `take_editor_tab_gestures()` for drag
  and context actions. Hosts retain their document state and can validate a
  saved group snapshot with `restore()`. Notes demonstrates the same actions
  on two drafts with matching titles.
- Mount `PreferencesEditor` when opening Settings or Keyboard Shortcuts.
  Supply the typed values and shortcut profiles, pass the host's physical
  chord to `record()`, and commit a successful edit through the host's normal
  persistence callback. `Extensions::use_shortcuts()` attaches the same
  layered profile to contributed actions. The shortcut label and invocation
  resolve from that profile, including extension disable and reinstall.
- Place the command center in the free part of the app's top bar with
  `place_command_center()`. Pass the localized search and command labels.
  It uses compact captions in a narrow slot and keeps the full accessible
  names. Route `take_command_center_actions()` to the same actions as the
  host's Quick Open and Command Palette shortcuts. Use
  `focus_view_header(command_center_mount)` to include it in keyboard
  navigation. The top bar's bottom edge bounds tab tooltip placement.
- Quick Pick, collections and settings use `fold_search_text()` for canonical
  Unicode matching with case folding. The public helper gives native host
  filters the same search keys. Keep the original captions, paths and IDs
  when displaying rows and dispatching actions. The model includes
  [utf8proc](third_party/utf8proc/UPSTREAM.md), with its notice in the installed SDK.
- Supply a localized `QuickPickPrompt::accept_selection` to enable multiple
  selection. Map the host's toggle chord to `QuickPickKey::ToggleSelection`.
  The picker keeps checked IDs across queries, removes choices that become
  unavailable and returns `QuickPickResult::ids` in check order on acceptance.
  Use `dismissed()` to handle cancellation. Notes uses the same API for
  **Open Several Drafts**.
- Reserve a status slot with `WorkbenchInsets::status_height` and pass it to
  `place_status_bar()`. Give each action a stable ID, an optional compact
  label and the exact target to open. `take_status_actions()` returns the
  captured target. Check that it still belongs to the host before opening it.
  Use `focus_status_bar()` when cycling through the workbench regions.
- Use `CollectionRow::progress` with the host's measured counts and expose a
  short phase or count in the row detail. `CollectionSnapshot::empty_action`
  adds a keyboard and pointer action to an empty or error view. The returned
  interaction carries the collection scope and action ID. Notes uses these
  controls for **Outline Checks**.
- Pass an editor title and a localized overflow label to `place_toolbar()`
  for a single row. `toolbar_overflow()` lists the commands that do not fit.
  When `take_commands()` yields `toolbar_overflow_id`, present those same
  commands with the application's normal availability and dispatch. A lower
  `Control::overflow_priority` keeps a command visible sooner.
- Send pointer events and Tab, Enter and Space through `input()`. Respect
  `keyboard_active()` when sharing those keys with host controls. Draw the
  workbench after the main content and before any host overlays that cover it.
- Use `cycle_workbench_focus()` for Next and Previous Region. Its callback
  transfers focus to the native body or calls `focus_section()`,
  `focus_view_header()` or `focus_collection()` for retained controls.
  Return false for a closed or unavailable region.
  `focused_control()` reports the stable ID to remember while a host picker
  owns focus. Use `clear_focus()` on transfer and `focus_control()` to restore
  the control when the picker closes. Hidden and disabled controls refuse focus.
- Supply font bytes that live through workbench destruction. Default controls
  use a short text glyph or an optional icon provider. For retained icon meshes
  supply triangle indices and premultiplied RGBA colors and texture data. Advance
  the frame's icon revision when the provider's underlying assets change.

Pass a `std::unique_ptr<RenderBackend>` as a third argument to draw with
another renderer, such as the `DawnBackend` described in
[Dawn renderer and modules](#dawn-renderer-and-modules). The two-argument
constructor uses OpenGL 3.3.

With the two-argument constructor, keep the window's OpenGL context current
when constructing, rendering and destroying the workbench. The framework owns
a single active RmlUi runtime.
For an app with its own RML documents, create a content context after the
workbench and remove it before destroying the workbench. Update the content
context at framebuffer dimensions, leave the workbench regions transparent,
and call `render(width, height, content)` to draw both contexts. Set
`Frame::blocked` while a host modal is open so the host draws over the
workbench. Route input to the context that owns the pointer press or keyboard
focus. The GLFW backend supports the `ew-resize` cursor for host controls.
Pass `Options::log` to receive the errors and warnings that RmlUi logs outside
the workbench's own document loading, such as features the render backend
does not support. They include the load diagnostics of the host's content
documents and, with a Debug build of RmlUi, its asserts. Without it they go to
RmlUi's default log, which is the debugger output on Windows and stderr on
other platforms. An assert is logged there as text instead of opening a
dialog. The callback can run inside `~Workbench`, so keep everything it
captures alive until the workbench is destroyed.

For a custom theme and layout, pass an RML and RCSS file in `DocumentFiles`.
To follow Windows contrast themes, sample `system_contrast_colors()` on the
host's appearance refresh and pass the same optional `ContrastColors` to
`Frame::contrast` and any native controls. The workbench applies the colors
to its retained controls and open Quick Pick in place. Clearing the palette
restores `Frame::light`.
The document defines a `workspace` body, a numeric schema, and elements with
the IDs `activity`, `toolbar` and `tooltip`. Put each registered button under
its corresponding region. Set a control's `required_since` to admit older
layouts that omitted it. Reload swaps in a validated document and keeps the
prior live one if validation fails.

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
- `RMLUI_VISUAL_BUILD_MODULES` builds the `module` contract and the `scene`
  and `inspector` modules, and the `viewport` module when Dawn is on.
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

These targets build in the source tree only. The installed package does not
include them yet.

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
- the shared `Selection`, which is view state and never enters the document;
- the `WorkbenchController` and `ViewLayout` for registering views;
- the positioned element of the host's content document that module panes
  mount under, and the `Frame` being presented, which the host updates before
  `WorkbenchController::present()`;
- the `GpuDevice` and `DawnBackend`, which are null without Dawn.

A module contributes nothing that needs a missing field. These modules use
the contract:
- `SceneModule` registers the undoable object operators `object.add`,
  `object.delete`, `object.set_transform` and `object.rename`. Transform
  commits from one drag merge into one undo step. A transform or name equal
  to the stored one adds no undo step.
- `InspectorModule` adds the Outliner to the primary side bar and Properties
  to the secondary side bar. Properties needs the content element. A field
  commits on Enter or when it loses focus, and only after the user edits it.
  A focused field without an edit follows undo and redo.
- `ViewportModule` shows the document's cubes in a `ViewportView`, drawn on
  the shared device by a `TestSceneRenderer`. It needs the device, the backend
  and the content element. Place its `view()` in the editor area every frame.
  Dragging orbits the camera, Shift+drag pans and the wheel zooms. Once a
  click has given the view keyboard focus, the arrow keys orbit and the keys
  `+` and `-` zoom. Ctrl+drag moves the selected object as one undo step.
  Camera input is view state and is never undoable.

Module panes live in the host's content document. Put
`design_tokens_stylesheet()` from `rmlui_visual/design_tokens.hpp` first in
that document, so the panes use the workbench's tokens. That sheet holds the
dark values on `body` and the light values on `body.light`, so give the
content body the `light` class while `Frame::light` is set and
`Frame::contrast` is empty, the rule the workbench applies to its own body.
Keep the content context at the framebuffer size with a dp ratio of the
frame's scale times its framebuffer scale, and call `refresh_design_metrics()`
on the document body when that ratio changes.

The panes bring markup but no stylesheet. Style the Properties form with
rules for `.property`, `.property label` and `.property input`, and its empty
message with `.properties-empty`. The studio's sheet in
`apps/studio/src/studio_stylesheet.hpp` styles them with tokens only.

### Studio

`apps/studio` assembles all of this into one window: the viewport in the
editor area, the Outliner and Properties in the side bars, Add Cube, Undo and
Redo in the toolbar, and the last operator in the status bar. Selecting that
status item undoes it. The command center and Ctrl+Shift+P open the Command
Palette. Ctrl+Z undoes and Ctrl+Shift+Z redoes.

```sh
build-dawn/Release/rmlui_visual_studio examples/notes/resources/IBMPlexSans-Regular.ttf
```

Add `--check` after the font to run its scenario in a hidden window with
offscreen frames. CTest runs it as `studio`. It adds, selects, drags, renames
and deletes a cube through the studio's controls, reads back viewport and
frame pixels, and checks each undo step.

## View and command contributions

Application modules can assemble descriptors when constructing `ViewLayout`
and register additional containers and views with `add_container()` and
`add_view()`. A descriptor supplies a stable ID, title, default area and
initial open state. The model tracks selection independently in each region
and retains each view's open state through area collapse and reopen.
Declare `move_targets` when the host can mount a view in specific containers
across regions. The default container stays available for moving back and
resetting. `view_destinations()` supplies the same targets for menus and pickers.

Use `ViewHeader` to render a region's containers, view tabs and view actions.
The host calls `present()` with its label translator and places the items with
`Workbench::place_view_header()`. Reserve the returned height, then mount the
native body identified by `content_view()`. Dispatch `take_view_commands()`
through the header's `invoke()` to select, collapse, reorder, move or reset a
view. A region can display controls from the application's `ActionRegistry`
alongside those built-in actions. `focus_view_header()` enters the selected
tab and `hide_view_header()` releases the header's hit area and focus.
Use compact placement to keep each declared header row on one line. A
`ViewHeaderItem` can display a short glyph while retaining its full label
for hover and keyboard focus. A host can use the returned control bounds
to expose overflowed tabs in its action picker.

Use `ViewLayout::set_stacked()` and `ViewStack` when a container presents
several bodies at once. Mount each view in its returned `StackSection::body`
and leave the heading and sash to the workbench. Forward pointer events to
`ViewStack::input()` before general workbench input and forward the view
commands through `dispatch()`. `tab_to_body()` identifies the native or
retained content to focus after the last heading action. Layout version 3
saves the stack presentation, section order, collapse state, preferred view
and relative sizes. Earlier snapshots load with tabbed containers.

For drag placement, pass the current layout to `input()` and publish available
body or edge drop targets with `set_view_drop_zones()`. The workbench previews
valid drops and returns a stable view, destination and optional tab anchor
through `take_view_placement()`. Apply it with `ViewLayout::place_view()` and
call `focus_view_tab()` after mounting its destination. Set
`Input::cancel_view_drag` on Escape or window focus loss, and set
`ViewHeaderItem::draggable` to false for a tab handled by the host's own docking.

`serialize()` saves stable IDs, container and child order, selection, extents
and collapse state. Register current contributions before calling `restore()`.
Hosts can save native window coordinates alongside the portable state when
they need exact geometry.

`Workbench::place_collection()` displays a provider's ordered snapshot. Pass
a stable mount name for each concurrently visible instance. Each mount has
its own selection, keyboard cursor, and scroll position. Include the mount
name when building a row's control ID for bounds or focus operations.
The Ready state has rows. Loading, Empty and Error show a localized message.
Publish a `shared_ptr<const CollectionSnapshot>` and replace it when the
provider changes to avoid scanning unchanged data on every frame. The widget
renders rows around the viewport and retains an offscreen keyboard cursor.

Arrow keys, Home and End move focus. Enter, Space and pointer clicks choose a
row. Hosts can read the selection or consume a row activation and resolve it
against their own data before applying the confirmed selection. Refresh and
reload keep surviving row IDs and the visible scroll anchor. Call
`finish_collections()` after the frame's placements to release input for
omitted mounts, or hide an individual mount explicitly.

For a tree, give the provider rows to `CollectionTree` with a parent ID for
each child. The projection keeps sibling order and includes the ancestors
of a search match. Clearing the search restores the user's branch
positions. A disclosure click and the Left and Right keys use the same
branch interaction. Up and Down move through the current visible order.
Use a distinct snapshot scope when the same mount changes documents.
Controlled multi-selection lets the host apply its own modifier and range
rules, then supply membership for the rendered rows.

The independent Notes example uses the same rendered controls with its own
containers, views, draft and outline providers, and command handler.

```sh
cmake -S examples/notes -B build/notes
cmake --build build/notes --config Release
build/notes/Release/workbench_notes path/to/font.ttf --check
```

`Workbench::open_quick_pick()` starts a search session over a host's snapshot
of `CommandContribution` entries. Use `place_quick_pick()` to publish the
current entries and set the available space. The view renders an editable
search field, results, disabled reasons and the empty state. Send committed
Unicode text and keys through `input_quick_pick()` while the picker is open.
`quick_pick_caret()` provides a logical position for the host's IME window.
Render the picker in the host's popup layer with `render_quick_pick()`.

The matcher searches titles, categories, keywords, IDs and shortcut hints,
with case-insensitive matching for ASCII text. Arrow keys skip disabled rows.
Enter or a click accepts a stable ID from `take_quick_pick_result()`. Escape,
an outside click or `close_quick_pick()` releases input to the previous
retained control. Hosts can use the picker for command and view placement
choices. Notes uses it to open a draft by ID.

### Header overflow and menus

Compact view headers can include a `ViewHeaderAction::Overflow` button in the
same row as their tabs. The workbench shows it when tabs are omitted and moves
focus to it if a focused tab is hidden. The host handles the mounted overflow
command and supplies the omitted choices with their original action IDs.

Open Quick Pick with `QuickPickPresentation::Menu` and use `place_view_menu()`
with the triggering control's rectangle and the available viewport. It
returns the positioned hit area and presents the supplied order. Arrow keys
skip disabled rows. Hosts can route the result through the same action as a
direct tab or header button.

## Windows accessibility

The workbench exposes its visible controls through Windows UI Automation.
Drain `take_accessibility_requests()` after `update()`, before dispatching
retained commands, and call `publish_accessibility()` after placing and
updating the frame's controls. The framework handles its own buttons, tabs,
collections and Quick Pick. The returned requests target application-owned
controls supplied in an `AccessibilityFrame`. Use stable `host/` IDs, with
the current document or view identity when a control can change targets.
Submit parents before their children and route requests through the existing
application actions. The open Quick Pick exposes its own dialog, field and
choices while it owns input.

The Notes example includes a Windows `workbench_notes_accessibility_check`
target. With the example's Command Palette open, pass its process ID to the
check. It uses the Windows client API to read and edit the search field,
invoke a command and verify that an old result cannot invoke it again.

## Local UI extensions

An `Extensions` session loads `*.rvis.json` packages from the absolute
directory supplied by the host. Each package owns a named container, one or
more views, and commands. The
[Session Checklist](examples/notes/extensions/org.rmlui-visual.session-checklist.rvis.json)
shows the version 1 static format.
The `provider` field in version 2 selects a live capability registered by the host.
Version 3 accepts an optional `moveTargets` list per view. The list can name
`primarySidebar`, `secondarySidebar`, or both. The package's Panel container
is the home for versions 1–4. The workbench qualifies local view and command
IDs with the package ID.

Version 4 can bind a command to a named host capability through `handler`.
Set `editor` to true, supply a package-local `view` ID, or use both. The
same command can appear in the editor's tools menu, its view's action menu
and the Command Palette. Register the capability with `register_action()`.
The host publishes the editor's scope and stable document ID using
`set_editor_target()`. For live view commands, the provider supplies
the scope in its snapshot and can supply a document ID through
`view_action_item`.

Capture menu actions with `ActionRegistry::capture_actions()` and the
source view's `action_context()` before moving focus into the menu. Use
`present()` to refresh availability and invoke the captured `ActionTarget`.
Disabling a package invalidates the binding. A changed source or document
disables the captured action. A fresh menu picks up the current target.

Version 5 adds a declarative container, context conditions, settings and
default shortcuts. [Document Tools](examples/notes/extensions/org.rmlui-visual.document-tools.rvis.json)
uses one stacked container and the same host capability ID in Notes and other hosts. The container uses the package ID and title. Its area can be
`primarySidebar`, `secondarySidebar` or `panel`. Presentation can be
`tabs` or `stacked`. A primary sidebar can supply an `activityGlyph`
using one capital letter. Without a container declaration the package opens
in the Panel with tabs. Hosts register sidebar support and add the declared
rail entries from `activity_destinations()`.

Commands accept `when` for visibility and `enablement` for availability.
Each object requires every declared comparison to match. Use boolean values
with `editor.hasDocument`, `target.hasItem` or `target.isEditor`. Use a
choice string with `config.<local-setting-id>`. A contextual command can
supply a `disabledReason` and set `palette` to false. The captured action
includes `document_scope` and `document_item` for the editor document,
alongside the existing view target. Bind the command in each host to the
operation appropriate for its document.

Settings declare an ID, title, default choice and available choices.
Add `setting_definitions()` to the host's `Settings` model before reading
its saved layers. Attach that model with `use_settings()`. Its setting IDs
are `extension.<package-id>.<local-id>`. The default shortcut accepts F1–F24
or a letter or digit with Ctrl, Alt or Super. Write modifiers in
Ctrl, Alt, Shift, Super order. Use `reserve_shortcuts()` for host bindings and
`invoke_shortcut()` with the active view when keyboard input is available.
Host bindings take priority. Conflicting active package defaults are suppressed
until the conflict clears. The menu and palette use the same effective label
and action availability as keyboard dispatch.

Version 6 allows a package to implement a live collection in a native module.
The [Draft Index](examples/notes/extensions/org.rmlui-visual.draft-index.rvis.json)
declares its source and local context under `nativeProvider`. It binds its
view and editor command to a module action through `providerAction`. The
module also supplies the draft row menu. Conditions on that view and its
commands can use `provider.<key>` with a Boolean or a declared choice. The
workbench reads the current values when presenting and invoking an action.

Use [provider_plugin.h](core/extensions/include/rmlui_visual/provider_plugin.h) to build a
native module. Export `rvis_provider_get_api_v1` with the package and source
IDs. The module projects the flat source rows, supplies typed context and
decides action availability. The workbench copies display rows and retains
the source IDs. An action can ask the host to open the exact item through the
source capability. The host owns the source, its scope and the open operation.
An editor command requires a matching source scope and item ID.

Before discovery, the host calls `register_native_provider()` with the
package ID, an absolute path to the trusted binary and the named source
capability. Native modules run in the host process. Deploy the module with the
host and only register trusted code. The local package store manages manifests
and uses the same authorized binary across manifest updates and rollback.
A disabled package starts without loading the module. Disabling or removing
the package disposes its instance and invalidates captured commands. The
Notes build places its module beside the executable.

Construct the session with the host's `ViewLayout` and `ActionRegistry`.
Restore the host's disabled IDs, discover the packages, then restore the saved
layout. Expose `installed()` in settings and use `set_enabled()` for live
enablement. Persist `disabled_ids()` in the host's UI preferences. Resolve
the visible view with `collection_snapshot()` and mount the returned snapshot
under that view's ID so its collection state follows placement.
Use `set_blocked()` when a host dialog owns input. The optional reveal
callback runs synchronously on the host UI thread.

Hosts can offer local package changes with `install()`, `remove()` and
`rollback()`. Call these on the UI thread between presentations when
`can_manage()` is true. Pass the absolute path of a `.rvis.json` file to
`install()`. An optional `version` field uses `major.minor.patch`. Once the
installed manifest declares a version, a changed manifest must declare a
newer version. Roll Back reopens the previously retained manifest. Attach a
mutable `Settings` model with `use_settings()` to refresh the schemas during
package changes and keep user and workspace overrides.

Use `ExtensionManager` for a retained package browser. Package rows use the
installed title, exact ID, version, rollback target and diagnostics. Call
`present()` and `dispatch()` with the host's retained Quick Pick input. At
the host's next safe presentation boundary, call `apply()` to validate the
captured package revision and update the shared store. If
`take_install_request()` returns true, open the host's local chooser, pass
the chosen path to `queue_install()` and reopen the manager after applying.

The shared store stages contribution and settings validation before replacing
the record in `.packages` under the host's extensions directory. It retains one
previous manifest. A refused edit leaves the working package and its saved
placement intact. If another session changed a package, reopen the workbench
before editing it again. Removal leaves a restorable record and preserves
disabled IDs, overrides and layout for a later reinstall. Existing drop-in
manifests and files chosen for installation stay intact.

Register each live capability with `register_provider()` before discovery.
Use `register_sidebar()` to map each supported sidebar to a fixed host
container. A manifest can use the declared destinations supported by its host.
Each provider factory returns a `LiveCollection` with a snapshot reader and
optional row actions. The host owns the data and operations. Publish immutable
snapshots on the UI thread and reuse the current pointer until the data changes.
Set a nonempty `scope` for each document or list instance and assign stable row
IDs within that scope. Providers can hold subscriptions in the active callbacks.
Disabling the package removes the bindings and releases those callbacks. Missing
and disabled packages retain their layout records for later restore.

Forward a right-click or **Shift+F10** through `Input::context_click` or
`Input::context_key`. The collection emits a `ShowActions` interaction carrying
the exact row and scope. Pass it to `capture_row()` and use the returned
context for both `row_actions()` and `invoke_row()`, even after moving focus
to a menu. Invocation checks current visibility, enablement, provider activation,
source scope and row membership. Keep the snapshot and availability callbacks
read-only. Invalid manifests, unknown capabilities, and conflicting IDs are
reported through `installed()`.

Run Notes with `--extensions examples/notes/extensions`. From the Command
Palette, use **Open Session Checklist** or **Open Draft Index**. Right-click
a draft and choose **Open draft**. Use **Manage UI Extensions** to search
packages and open their details. The package actions toggle a package for
the current session or roll back or remove it. To install or update, choose
**Install or update UI extension** and enter the full manifest path.

## Source and licenses

The workbench is AGPL-3.0-only and includes presentation code extracted from an earlier desktop application. CMake pins the RmlUi (MIT), GLFW (zlib/libpng) and FreeType (FTL)
sources and the JSON parser (MIT). Set `RMLUI_VISUAL_NOTICE_DIRECTORY` before adding the subdirectory to
install their notices and the workbench license with your application. Include
the matching companion source when distributing a build that uses this workbench.
The Notes Draft Index module is AGPL-3.0-only. The SDK includes its matching
[C source](examples/notes/draft_index.c) and the workbench license. The module
uses the provider ABI and the platform C runtime.
For an installed host dependency, supply `RMLUI_VISUAL_GLFW_SOURCE_DIR` or
`RMLUI_VISUAL_FREETYPE_SOURCE_DIR` if CMake cannot locate its matching notices.
