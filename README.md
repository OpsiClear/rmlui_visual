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

Pass `--theme` with the folder of an unpacked VS Code theme extension, such
as a marketplace theme extracted from its `.vsix`, to draw the example in one
of its themes. The example reads the folder with `read_theme_extension()`,
loads the first contributed theme with `load_color_theme()` and applies it
with `set_color_theme()`. Add `--theme-id` with a contribution's `id` to load
that theme instead. The example prints the load error and the file's
diagnostics. In `--check` mode the theme check reads
`tests/theme_fixtures/ext`, or the folder `--theme` names.

```sh
build/Release/rmlui_visual_example font.ttf --theme path/to/extension --theme-id my-theme
```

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
part of the installed package yet. Neither are the `project`, `module`,
`scene`, `inspector` and `viewport` targets, which
`RMLUI_VISUAL_BUILD_MODULES` builds (see
[Documents, operators and project files](#documents-operators-and-project-files)
and [Dawn renderer and modules](#dawn-renderer-and-modules)). Use
`RMLUI_VISUAL_BUILD_WORKBENCH=OFF` to build an installation containing only
the headless `model` and `jobs` components. It configures without fetching
anything.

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
label for its tooltip and accessibility name. Icons are muted at rest. The
selected destination gets the full icon color and a 2 dp indicator in
`activityBar.activeBorder` along the full height of its item, on the window
edge. Hover only brightens the icon. Keyboard focus also draws the indicator,
in `activityBar.activeFocusBorder` on the selected item and in `focusBorder`
on the others. Keep utility actions such as Settings at the bottom.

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
  managed retained breadcrumbs, toast/status overlays, and action bars. An
  overlay shows its severity as a `$(info)`, `$(warning)` or `$(error)` icon in
  the matching `notifications*Icon.foreground` color, and a dismissible one
  closes from a `$(close)` icon. Breadcrumbs are one 22 px line of 13 px text
  with 16 px `$(chevron_right)` separators. Items shrink to fit the slot, and
  their labels end in an ellipsis.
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
  and context actions. A host that lets `WorkbenchController` present its editor
  views calls `place_editors()` instead (see
  [Editor-area views](#editor-area-views)), and the controller's `dispatch()`
  then takes those gestures. A tab's close button is a `$(close)` icon or a
  dirty tab's dot. A pinned tab's close button shows a `$(push_pin)` icon until
  the pointer is over it, then its `$(close)` icon, and it still closes the tab.
  The strip's overflow is `$(more_horiz)`. Hosts retain their document state and
  can validate a saved group snapshot with `restore()`. Notes demonstrates the
  same actions on two drafts with matching titles.
- Pass the editor's actions to `editor_tab_header()` as `Command` items with
  an icon glyph such as `$(add)` and a title. They follow the overflow at the
  strip's end as 22 px icon buttons, 4 px apart, with the strip's line under
  them. Narrowing the strip keeps the overflow first, then the actions, then
  the selected tab, then the other tabs. When the overflow's command arrives,
  call `open_view_header_overflow()`: its menu lists the tabs that do not
  fit, with the selected one checked, and after a separator the actions that
  do not fit, with their enabled state and disabled reason. A choice arrives
  from `take_view_commands()` as the item's own ID, so dispatch an action when
  it yields `view_header_id(ViewHeaderAction::Command, id)`, whether from its
  button or the menu. Its accessible name is its title. Notes places
  **New note** and **More tools** in every group's strip instead of a toolbar
  row, and each acts on its own group. Its editor body starts directly below
  the strip.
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
  navigation. The top bar's bottom edge bounds tab tooltip placement. The
  command center is one pill: a search icon and label, then a palette icon
  button. A host that calls `place_title_bar()` does not call
  `place_command_center()`, because the title bar places the command center.
- Call `place_title_bar()` each frame to draw VS Code's title bar across the
  top of the window, and use its returned height as the top inset. It places
  the app icon, the command center and the `layout_controls`, which name
  registered controls and report through `take_commands()`. Set
  `Options::title_bar` to `TitleBar::Custom` to replace the native caption on
  Windows: the workbench subclasses the window, draws minimize, maximize and
  close, and answers hit testing so dragging, snapping, the snap layout flyout
  and resizing work. Under `TitleBar::Custom` only the parts the bar places are
  interactive over the caption area; the rest of the bar drags the window.
  Pass `translate` to name the window controls. Other
  platforms, and `TitleBar::Native`, keep the native caption and draw the bar
  without window controls.
- Fill `TitleBarContent::menus` to draw a menu bar after the app icon. Each
  `MenuBarMenu` has a stable ID, a title and an `ActionRegistry` surface such
  as `menubar.file`. Drain `take_menu_bar_request()` each frame. Open the
  request with `open_menu_bar_menu()`, list the actions on the request's
  surface, and call `place_view_menu(items, request.anchor, limits)` each
  frame while it is open. Use placement groups as row categories to separate
  groups. A menu opened this way belongs to the menu bar: it opens at its
  title's left edge, Left and Right move to the adjacent menu, moving the
  pointer onto another title opens that menu, and Escape returns focus to the
  title. A request opened from the keyboard starts with the keyboard selection
  shown. A menu opened with `open_quick_pick()` never takes this behavior.
  `open_menu_bar_menu()` returns false and opens nothing for a request whose
  menu or surface the bar no longer has.
- Drain the request and the open menu's `take_quick_pick_result()` in either
  order. A switch to another menu and a menu chosen in the collapsed menu
  hand the session on: closing the old menu keeps the bar focused and the
  focus to return. Open the next menu in the same frame or the next one; a
  handoff that is not opened by then, or whose menu cannot open, ends the
  session.
- When the titles would leave the command center less than its minimum
  width, they collapse into one `$(menu)` title, `application_menu_id`. Its
  request has an empty `menu` and the surface `menu_bar_surface`. List the
  menus in it. Open the chosen one with `open_menu_bar_menu()`, passing its ID
  and surface with the collapsed request's anchor and `keyboard`, so it keeps
  the menu bar's behavior under the collapsed title. Titles are UI Automation
  menu items in a menu bar, and the open menu is a menu.
- On a focused menu title, `input()` takes Left and Right to move between
  titles, Down, Enter and Space to request the menu, and `Input::escape` to
  leave the bar. Call `focus_menu_bar()` when Alt is pressed and released
  alone. It remembers the focused workbench control. Escape on a title, Alt
  again (send `Input::escape`) and a closed menu leave the bar and restore
  that control. When there was none, `take_menu_bar_return()` turns true once:
  restore the host's own focus from before `focus_menu_bar()`. `GlfwInput`
  does all of this, including its content context's focus.
- Under `TitleBar::Custom` the window still takes Alt+F4, and Alt+Space opens
  the window menu: the frame sends its `WM_SYSCHAR` and `SC_KEYMENU` to the
  default window handling, which GLFW otherwise drops. Alt alone never enters
  the system's menu mode. A unit check covers this routing
  (`route_key_menu()`); opening the window menu itself is not automated,
  because it starts a modal menu loop.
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
  short phase or count in the row detail. The row draws only the
  `progressBar.background` fill along its bottom, because VS Code's progress
  bar has no track. `CollectionSnapshot::empty_action`
  adds a keyboard and pointer action to an empty or error view. The returned
  interaction carries the collection scope and action ID. Notes uses these
  controls for **Outline Checks**.
- Pass an editor title and a localized overflow label to `place_toolbar()`
  for a single toolbar row outside the editor strips. `toolbar_overflow()`
  lists the commands that do not fit. When `take_commands()` yields
  `toolbar_overflow_id`, present those same commands with the application's
  normal availability and dispatch. A lower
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
  draw a `$(name)` icon (see [Icons](#icons)), a short text glyph or an
  optional icon provider's mesh. For retained icon meshes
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
and call `render(width, height, content)` to draw both contexts. `render()`
and `render_quick_pick()` update their own contexts first, so a change made
after the frame's placements, such as `select_collection_rows()`, shows in
the same frame. Update the content context yourself. Set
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
The Quick Pick, menus, tooltips and notifications cast VS Code's shadows on
OpenGL. A backend whose `RenderBackend::supports_layers()` returns false, as
`DawnBackend`'s does, draws them without shadows. Return false from a custom
backend that does not implement RmlUi layers and filters.

A host may wait for events instead of drawing continuously. It then draws a
frame when input arrives, when something its parts show changed, and when
RmlUi needs an update. `Workbench::next_update_delay()` returns the seconds
until the workbench's context needs one, for a caret blink or a transition,
and infinity when it needs none. Read it after the frame's updates, because
it counts from the last one, and wait for the smaller of it and the content
context's `Rml::Context::GetNextUpdateDelay()`, which it does not include. An
open Quick Pick counts, so keep placing it each frame while it is open, or
its caret stops blinking. Draw another frame for these changes too:
- `WorkbenchController::present()` syncs the context keys, so a control's
  enablement can change after `update()` received its state. Compare the
  states after `present()`.
- A Quick Pick that opens or closes during dispatch changes the context keys
  and the workbench's focus, which the next frame's placements show.
- While `WorkbenchController::editor_menu_open()` is true, the next
  `dispatch()` after a frame that did not call `place_editors()` closes the
  menu.

`render()` and `render_quick_pick()` update their contexts before drawing, so
a restyle made after the placements shows in the same frame.

Pass `JobSystem::set_wake()` a callback that wakes the loop, such as one that
calls `glfwPostEmptyEvent()`. It runs on a worker thread each time a
completion becomes ready for `drain()`. Set it before the first submit. It
must be thread-safe and quick, must not block, wait on jobs or throw, and
everything it captures must outlive the `JobSystem`. A job that finishes after
the destructor has begun does not call it, and the destructor returns only
after every call in progress has returned. A job's result is built in place,
so a result type that moves but cannot be assigned, such as `Document`, works.

For a custom layout and stylesheet, pass an RML and RCSS file in `DocumentFiles`.
To follow Windows contrast themes, sample `system_contrast_colors()` on the
host's appearance refresh and pass the same optional `ContrastColors` to
`Frame::contrast` and any native controls. The workbench applies the colors
to its retained controls and open Quick Pick in place. Clearing the palette
restores the host's color theme, or the built-in theme that `Frame::light`
picks.
The document defines a `workspace` body, a numeric schema, and elements with
the IDs `activity`, `toolbar` and `tooltip`. Put each registered button under
its corresponding region. Set a control's `required_since` to admit older
layouts that omitted it. Reload swaps in a validated document and keeps the
prior live one if validation fails.

## Theming and VS Code parity

The workbench follows VS Code 1.148.0: its color themes and color IDs, its
part sizes, its title bar and menu bar, and its icon placement, with Material
Symbols in place of VS Code's codicons. This section is the theming guide.
[Migrating from the previous look](#migrating-from-the-previous-look) lists
what changed for existing hosts.

### Color themes

The workbench draws with a VS Code color theme. Without a host theme it uses
the built-in Dark 2026 theme, or Light 2026 when `Frame::light` is set. Pass a
`ColorTheme` to `set_color_theme()` to use another theme, and pass null to
return to the built-in themes. `vscode_color_registry()` registers the color
IDs the workbench uses, with VS Code 1.148.0's defaults. Each resolves as VS
Code resolves it: the customization first, then the theme's own color, then
the registry default for the theme's type.

Load a VS Code theme file with `load_color_theme()` from
`<rmlui_visual/color_theme_loader.hpp>`. It reads JSONC, follows the file's
`include` chain, and reports a file it cannot use in `error` and its invalid
colors in `diagnostics`. For an unpacked VS Code extension, list its themes
with `read_theme_extension()`, then load the file of the chosen contribution
with that contribution's type and label.

```cpp
auto loaded = load_color_theme(path, ColorThemeType::Dark, "My Theme");
if (loaded.theme)
    workbench.set_color_theme(std::make_shared<const ColorTheme>(std::move(*loaded.theme)));
```

`read_theme_extension()` takes the folder of an unpacked extension, such as a
marketplace theme extracted from its `.vsix`, and maps each contribution's
`uiTheme` to a `ColorThemeType`: `vs` is light, `vs-dark` dark, `hc-black`
high-contrast dark and `hc-light` high-contrast light.

`set_color_customizations()` is the equivalent of VS Code's
`workbench.colorCustomizations` and replaces the previous set. A color
overrides the theme's color for its ID. A `std::nullopt` value is VS Code's
`"default"`: it hides the theme's color, so the registry default applies.

`Frame::contrast` wins over a host theme, as VS Code's
`window.autoDetectHighContrast` does. A palette whose window color has a
relative luminance below 0.5 selects the built-in high-contrast dark theme,
and any other palette selects high-contrast light. The palette then customizes
that theme after the host's customizations: the window color sets its
backgrounds, the text color its foregrounds and contrast borders, the
highlight its focus border, selection and button backgrounds, the highlight
text its selection and button text, and the disabled text its disabled and
description text.

`theme_color(id)` returns the active theme's resolved color for a registered
ID, for example to draw native controls beside the workbench. It returns
`std::nullopt` for an unknown ID or an ID without a color. A theme or the
customizations can set IDs outside the registry. They get no variable, and
`theme_color()` reports nothing for them. It also reports nothing for an ID
the theme leaves undefined where the sheet shows a fallback from the table
below. A host that draws with another toolkit applies the same fallbacks:
it tries each candidate in order and takes the first with a color, and a
candidate that is itself in the table may take its own fallback.

| Undefined ID | Shows the first candidate with a color |
|---|---|
| `sideBar.foreground` | `foreground` |
| `sideBarTitle.foreground` | `sideBar.foreground` |
| `sideBarSectionHeader.foreground` | `sideBar.foreground` |
| `list.activeSelectionForeground` | `foreground` |
| `list.inactiveSelectionForeground` | `foreground` |
| `list.focusAndSelectionOutline` | `contrastActiveBorder`, `list.focusOutline` |
| `activityBar.activeFocusBorder` | `focusBorder`; high contrast tries `contrastActiveBorder` first |
| `list.hoverForeground` (which menus read) | `menu.foreground` |
| `quickInputList.focusForeground` | `quickInput.foreground` |
| `menu.border` | `editorWidget.border` |
| `menu.selectionBorder` | `list.hoverBackground`, the selected item's fill |
| `activityBar.border` | `contrastBorder`, `activityBar.background` |
| `sideBar.border` | `contrastBorder` |
| `statusBar.border` | `contrastBorder` |
| `activityWarningBadge.background` | `activityBarBadge.background` |
| `statusBar.background` | `editor.background` |
| `editorGroupHeader.tabsBackground` | `editor.background` |
| `editorGroupHeader.tabsBorder` | none; high contrast tries `tab.border`, `contrastBorder` |
| `tab.hoverBackground` | `tab.inactiveBackground` |
| `tab.hoverForeground` | `tab.inactiveForeground` |
| `tab.activeBorder` | `editorGroupHeader.tabsBorder`, `tab.activeBackground` |

Each registered color reaches RCSS as a `--vscode-<id>` variable on `body`,
named after its ID with `.` replaced by `-`, as in
`--vscode-sideBar-background`. An ID without a color is `#00000000`, so a
missing border draws nothing. An ID in the table above instead names the
color VS Code shows in its place, as in
`--vscode-sideBar-foreground: var(--vscode-foreground)`. The workbench's own sheets read colors only
from these variables. The same sheet holds the metric tokens and the popup
shadows, `--vscode-shadow-lg` and `--vscode-shadow-xl`. The shadows are
`filter` values, `drop-shadow(…)` or `none` without layers, so a host sheet
that reuses them must use them in `filter`, not `box-shadow`. The sheet comes
first in the workbench and Quick Pick documents, so a host stylesheet
redefines any variable in its own `body { … }` rule. A change of theme,
customizations, `Frame::light` or `Frame::contrast` replaces the sheet in the
live documents without a reload. `theme_stylesheet()` returns the active
sheet. Put it first in the host's own documents and replace it there after
such a change.

The body classes follow the theme type: `vs` for light, `vs-dark` for dark,
`hc-black` for high-contrast dark and `hc-light` for high-contrast light. The
light type also sets `light`, and both high-contrast types set `contrast`.
Without a system palette, a high-contrast theme defines the
`--workbench-contrast-*` colors from its editor background, foreground, focus
border and disabled foreground. They remain for host stylesheets. Under a
high-contrast theme the workbench outlines the hovered, selected and checked
item in `contrastActiveBorder`, as VS Code does. Keyboard focus, which high
contrast gives the same color, draws at twice that width.

### Icons

The workbench draws Material Symbols Outlined icons from an embedded subset,
at 16 dp in controls, rows and menus and at 24 dp in the activity bar. Write `$(name)` wherever the workbench takes a glyph:
`Control::glyph`, activity items, view header items, editor actions and
`TitleBarContent::app_icon`. A glyph is exactly one token or a short text
glyph. A glyph shaped as one token whose name is not a known icon, such as
`$(chevron-right)` or `$(Search)`, throws `std::invalid_argument`.
Status item labels and Quick Pick rows may mix tokens with text, and an
unknown name there stays literal. Write `\$(name)`, in a glyph or a label, to
show the literal text `$(name)`.

`third_party/material-symbols/icons.txt` lists the available names, and
`codepoints.txt` beside it gives their codepoints. `icon_codepoint()` in
`<rmlui_visual/icon_names.hpp>` looks a name up without linking the
workbench. For native controls or another toolkit, `icon_font()` returns the
embedded font as a `FontFace` whose family is `icon_font_family`. The
workbench loads that font into RmlUi, so a host's own RmlUi document can draw
an icon with `font-family` set to `icon_font_family` and the codepoint as its
text. In a `DocumentFiles` workspace, leave each control element empty and the
workbench renders its `$(name)` glyph into it. A version 7 extension manifest
names its activity bar icon with `container.activityIcon`; see
[Local UI extensions](#local-ui-extensions).

### Title bar and menu bar

Set `Options::title_bar` to `TitleBar::Custom` to draw VS Code's title bar in
place of the native caption on Windows, and call `place_title_bar()` each
frame. It places the app icon, the menu bar, the command center, the layout
controls and the window controls, and returns the height to reserve at the
top. A host that places the title bar does not call `place_command_center()`.
Layout controls are registered controls named in
`TitleBarContent::layout_controls`. Set their `ControlState::visible` to
false to keep them out of the toolbar; the title bar shows them regardless.
Their activations arrive from `take_commands()`.

The custom frame moves the caption into the client area, so the client area
is one caption taller than the size the window was created or resized with.
Read the window and framebuffer sizes from GLFW each frame. Over the caption,
only the parts the bar places take input, and the rest of the bar drags the
window. The close button only sets `glfwWindowShouldClose()`; the host's loop
decides what happens next. Alt+F4 closes the window and Alt+Space opens the
window menu. The control IDs `title_bar_id`, `window_minimize_id`,
`window_maximize_id`, `window_close_id` and `application_menu_id` are
reserved, and registering a control with one of them throws
`std::invalid_argument`.

Fill `TitleBarContent::menus` with `MenuBarMenu` entries to show a menu bar.
Each frame, drain `take_menu_bar_request()` and the open menu's
`take_quick_pick_result()`, in either order, then open the requested menu with
`open_menu_bar_menu()` and place it with `place_view_menu()` below the
request's anchor. The studio and Notes drain the request first. List the actions on the request's surface, such as
`menubar.edit`, with their placement group as the row category so groups
draw separators. A narrow bar collapses the titles into one `$(menu)` title
whose request lists the menus. `GlfwInput` focuses the bar on Alt and
restores focus when the bar is left. A host without `GlfwInput` calls
`focus_menu_bar()` itself and, when `take_menu_bar_return()` is true, restores
its own focus. The bullets under
[Embed in an application](#embed-in-an-application) give each call's
contract, and the studio and Notes show the whole flow.

### Migrating from the previous look

The look changed for every host. The public API gained additions and lost
two things: the `--color-*` role tokens (see **Colors**) and the no-argument
`design_tokens_stylesheet()` (see **Content documents**). Saved layouts of
versions 1 to 4 and manifests of versions 1 to 6 load unchanged, and
`Options::title_bar` defaults to `TitleBar::Native`.

**Colors.** The `--color-*` role tokens are gone, and `body.light` no longer
switches token values. Read the `--vscode-<id>` variable of the matching VS
Code color instead, or change a color for every part that uses it with
`set_color_customizations()`.

| Removed token | Read instead |
|---|---|
| `--color-bg` | `--vscode-editor-background` |
| `--color-surface` | `--vscode-sideBar-background` |
| `--color-surface-rail` | `--vscode-activityBar-background` |
| `--color-hover` | `--vscode-list-hoverBackground` |
| `--color-border` | `--vscode-sideBar-border` |
| `--color-border-strong` | `--vscode-input-border` |
| `--color-fg` | `--vscode-foreground` |
| `--color-fg-muted` | `--vscode-descriptionForeground` |
| `--color-accent` | `--vscode-focusBorder` |
| `--color-accent-wash` | `--vscode-list-activeSelectionBackground` |
| `--color-accent-fill` | `--vscode-button-background` |
| `--color-on-accent-fill` | `--vscode-button-foreground` |
| `--color-on-badge` | `--vscode-badge-foreground` |
| `--color-warning` | `--vscode-editorWarning-foreground` |
| `--color-danger` | `--vscode-errorForeground` |
| `--color-scrollbar` | `--vscode-scrollbarSlider-background` |
| `--color-scrollbar-active` | `--vscode-scrollbarSlider-activeBackground` |

The body keeps its `light` and `contrast` classes, and `--workbench-contrast-*`
stays defined under high contrast.

**Sizes.** Metric tokens keep their names and take VS Code's values. These
changed: `--size-control` 28 to 22 dp, `--line-control` 26 to 20 dp,
`--line-tab` 25 to 32 dp, `--size-scrollbar` 8 to 10 dp, `--size-popup-max`
320 to 450 dp, `--size-menu-min` 120 to 160 dp and `--font-micro` 10 to 9 dp.
New tokens cover part titles (`--size-header`, `--line-header`), inputs
(`--size-input`), the Quick Pick (`--size-quick-pick`,
`--size-quick-pick-separator`, `--line-quick-pick-separator`, `--line-detail`),
menus (`--size-menu-item`, `--line-menu-item`, `--size-menu-separator`,
`--space-menu-separator`), editor tabs (`--line-editor-tab`,
`--size-editor-tab`, `--size-tab-close`, `--space-tab`, `--space-tab-inset`),
the title bar (`--size-window-control`, `--size-menubar-more`,
`--space-menubar`, `--space-title`, `--size-icon-search`), lists
(`--space-indent`, `--space-description`, `--font-description`,
`--opacity-description`, `--radius-row`), status items (`--space-status`,
`--space-status-margin`), and the remaining details (`--space-chip-x`,
`--space-chip-y`, `--space-icon`, `--size-icon-toast`,
`--size-toolbar-separator`, `--radius-xl`, `--radius-xxl`, `--radius-hover`).
Tokens the library stopped using stay defined.

**Content documents.** The no-argument `design_tokens_stylesheet()` is gone.
It returned a fixed dark sheet that did not follow the theme. Put
`Workbench::theme_stylesheet()` first in each content document instead. To
detect a theme change, compare that string after each `update()` with the
one the document holds, and when it differs, replace the document's style
sheet, for example with `Rml::Factory::InstanceStyleSheetString()` and
`ElementDocument::SetStyleSheetContainer()`. It changes with
`set_color_theme()`, `set_color_customizations()`, `Frame::light` and
`Frame::contrast`. The studio does this in `apps/studio/src/studio.cpp`.

**Behavior hosts will notice.**

- Each region has one 35 dp title row, and its view options open as a menu in
  the Quick Pick. A host that places view headers must route Quick Pick input
  and render the Quick Pick (see
  [View and command contributions](#view-and-command-contributions)).
- `ActivityBarPosition::Top` reserves no strip; the primary side bar's title
  row shows the containers as icon tabs.
- A container with a single view has no view tab, and dragging its container
  tab moves that view.
- Tabs that do not fit in a title row are listed in its view menu.
- Editor actions sit at the end of the editor tab strip. When its overflow
  command arrives, call `open_view_header_overflow()`, which lists the tabs
  and actions that do not fit. A host that shows its own overflow picker must
  list the omitted actions too: an omitted control has zero-width bounds.
- Menus draw a category change as a separator without the category text and
  keep a check slot on every row; set `CommandContribution::checked` to fill
  it.
- Lists draw no border and paint the background of their part: pass the
  view's `ViewArea` to `place_collection()`. A list without an area, or in
  `ViewArea::Floating`, now paints `sideBar.background` instead of
  `editor.background`.
- Progress rows have no track: a row at 0 % draws no bar.
- A pinned tab shows its pin in the close button's slot.
- The Quick Pick takes at most `--size-quick-pick` or 62 % of the window
  width and centers in its limits.
- Popup shadows are `filter` values in `--vscode-shadow-lg` and
  `--vscode-shadow-xl`. They are `none` on a backend whose
  `RenderBackend::supports_layers()` returns false. Popups draw no shadow
  under high contrast; the tokens keep their values there, so a host sheet
  that reuses them still casts one.
  A custom backend that supports layers but not filters logs
  "Could not compile filter" through `Options::log`; return false from
  `supports_layers()` there.
- Control glyphs are icons. Replace single-letter glyphs with `$(name)`.
- `icon` and `has-icon` are reserved class names. The workbench styles them
  in every document, a host's own `DocumentFiles` and content documents
  included: `.icon` sets the icon font in a 16 dp box, and a `button` with
  `has-icon` centers its content with flex layout. Rename host classes that
  use either name.
- `OperatorRegistry` places Undo and Redo on the `menubar.edit` surface as
  well as on `palette`. A host that builds its Edit menu from that surface and
  also lists them by hand shows them twice.

## Documents, operators and project files

The `operators` target holds the data that modules edit, and the `jobs` target
runs work off the UI thread. Both are headless and build in every
configuration. The `project` target reads and writes documents as files and
builds with `RMLUI_VISUAL_BUILD_MODULES`. The modules in
[Dawn renderer and modules](#dawn-renderer-and-modules) edit documents
through these targets.

### Documents and operators

A `Document` from `rmlui_visual/document.hpp` holds objects. Each has an ID, a
type, typed properties, an optional parent and ordered children. `objects()`
lists every ID in pre-order, roots first in their order, and `parent()`,
`children()`, `roots()` and `is_ancestor()` read the hierarchy. A property
value is a `DocumentValue`: `bool`, `std::int64_t`, `double`, `std::string`,
`Vec3`, `Transform` or `DocumentColor`. `DocumentColor` is straight-alpha RGBA
with channels nominally from 0 to 1, and a value outside that range is kept as
it is. `parse_color()` reads `#RRGGBB` or `#RRGGBBAA`, and `format_color()`
writes upper-case `#RRGGBBAA`, clamping each channel.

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
`String`, `Vec3`, `Transform` or `Color`, one per `DocumentValue`
alternative), whether it is required, an optional initial value for an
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
lifetime one undo step, and ends the group even when a run throws.
`begin_group()` and `end_group()` forward to the `UndoStack` for a module that
holds only the registry.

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
[Embed in an application](#embed-in-an-application)).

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
(`[x, y, z]`), `transform` (`translation`, `rotation_degrees` and `scale`) or
`color`. A color is four exact doubles, `[r, g, b, a]`, so it reads back
unchanged, a channel outside 0 to 1 included. A document with one named and
colored object writes these bytes:

```json
{
  "format": "rmlui-visual-project",
  "version": 1,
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
whole read, and nothing is built. Every failure throws `std::runtime_error`
with a short message:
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
  `Duplicate object ID: <id>`;
- `Project hierarchy too deep: <id>`, beyond `project_max_depth`, which equals
  `document_max_depth`;
- `Cannot save a non-finite number: <id>.<name>` and
  `Cannot save text that is not UTF-8: <where>`, from a save, because JSON
  cannot hold them;
- `Cannot write the project file: <path> (<reason>)` and
  `Cannot read the project file: <path>`, for I/O failures.

`project_version` is the version this build writes, now 1. Each later format
change raises it and adds a step that rewrites the previous version's JSON
before it is read, so every older file still loads. Version 1 is the first, so
there is no step yet.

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
  `module` contract, a static library that also holds the parameter prompt,
  and the `scene` and `inspector` modules, and the `viewport` module when
  Dawn is on.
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
- the shared `Selection`, which is view state and never enters the document.
  It holds `objects`, each ID once in the order chosen, and the `primary`,
  the last one chosen. `select()` chooses one object, `toggle()` adds or
  removes one, `add()` adds one or moves it to the end, and each makes the
  added ID the primary. `prune()` drops IDs the document no longer holds and
  passes a removed primary to the last remaining ID;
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
  when it is null.

Call `Module::tick()` on every attached module once per frame, after
dispatching that frame's input, and never on a detached one. Inside it a
module may change the selection, run operators and publish context keys. A
module returns true to ask for another frame.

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
  removes its targets with their descendants in one undo step, and Set Color
  colors them in one undo step. Transforms are relative to the parent, and a
  move keeps the transform, so the object moves with its new parent.
  `transform_matrix()`, `matrix_product()`, `object_world_matrix()` and
  `parent_world_matrix()` compose them into column-major `Matrix4` world
  matrices. An object whose ancestor is acted on too is carried by that
  ancestor and left alone by Delete, Set Parent, Clear Parent and the
  viewport's Ctrl+drag. Set Color colors it anyway, because a child does not
  inherit its parent's color. A run that names a missing object or parent is
  refused with "The object does not exist." or "The parent does not exist.".
  Set Parent is disabled with a reason when it would make a cycle, change
  nothing, or place an object or one of its descendants deeper than
  `document_max_depth`: "The hierarchy cannot be deeper than 256 levels." A
  transform or color that holds NaN or an infinity is refused with "A
  transform must hold finite numbers." or "A color must hold finite
  numbers.", because a project file cannot hold it. Transform commits that
  share a "gesture" parameter merge into one undo step. A transform, name or
  color equal to the stored one adds no undo step. The selection drops the
  objects that stop existing. Rename Object and Set Color are on the palette,
  where a host's prompt asks for the name or the color. With the action
  registry the module adds Select All (`selection.all`) and Clear Selection
  (`selection.clear`) to the palette, and with the context keys its tick
  publishes the selection's size as `scene.selectionCount`, which then
  enables Clear Selection, and its `detach()` removes that key. Its titles,
  categories and disabled reasons go through the `Translate` callback.
  `rmlui_visual/scene.hpp` names every ID: the operators
  `add_object_operator`, `delete_object_operator`, `set_transform_operator`,
  `rename_object_operator`, `set_parent_operator`, `clear_parent_operator`
  and `set_color_operator`, the actions `select_all_action` and
  `clear_selection_action`, the key `selection_count_key`, the properties
  `object_name_property`, `object_transform_property` and
  `object_color_property`, and the type `cube_object_type`.
- `InspectorModule` adds the Outliner to the primary side bar and Properties to
  the secondary side bar. The Outliner is a tree of the document's hierarchy,
  projected by a `CollectionTree`, whose rows start expanded. A disclosure or
  the Left and Right keys collapse and expand a row, and a row that disappears
  or loses its last child forgets that it was collapsed. The rows are rebuilt
  only when an object is created, removed, moved or renamed, or the document is
  replaced, so a drag that changes transforms leaves
  `InspectorModule::outliner()`, the snapshot the view shows, as it was. A
  `Document::replace()` also forgets every collapsed row and the anchor, because
  the new document can reuse the IDs. A click selects a row and Ctrl+click
  toggles it, and both make the row the anchor. Shift+click selects the rows
  that show, from the anchor to the clicked one, which becomes the primary. Rows
  inside a collapsed row are not selected. `select_outliner_row()` applies one
  such click to a `Selection` and an anchor, for a host that shows the
  Outliner's rows itself. Pass the selection to
  `Workbench::select_collection_rows()` after dispatching each frame's input and
  ticking the modules, so the rows show it in the same frame. The inspector's
  tick asks for another frame after a row collapses or expands, and after
  Properties commits a draft while it is placed. Properties needs the content
  element. A field commits on Enter or when it loses focus, and only after the
  user edits it. A focused field without an edit follows undo and redo.
  `property_fields()` builds the form for the selection: the name, then
  location, rotation and scale as vector fields with X, Y and Z, then the color.
  It shows the primary's values, relative to its parent. A value that differs
  across the selected objects shows an empty field with the placeholder "Mixed",
  where colors compare as their `#RRGGBBAA` text. With several objects selected,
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
  moves the anchor to the selection's primary. `commit_property()` returns an
  `OperatorResult` whose reason says in a full sentence why a commit was
  refused, such as "Enter a finite number." or the operator's reason.
  `InspectorModule::take_refusal()` gives the refusals of Properties commits and
  of the Outliner's Add Cube one per call, in the order they happened. Show each
  reason and log each error. A commit that applies drops the earlier refusals
  without an error. `ViewportModule::take_refusal()` gives the refusals of
  Ctrl+drag commits and failed copies the same way.
- `ViewportModule` shows the document's cubes in `ViewportView`s, drawn on
  the shared device by one `TestSceneRenderer` at their world matrices, in
  each object's color or `default_object_color`, and in the selection tint
  when selected. It needs the device, the backend and the content element.
  `attach()` registers `viewport_view` (`"viewport"`, titled "Viewport") as
  an editor-area view (see [Editor-area views](#editor-area-views)), so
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
  shows the last texture. The module invalidates the views when the
  document's revision, the selection or the clear color changes, and its
  tick returns whether a view that shows needs a render, which the
  `place()` that follows answers. A view that does not show asks for
  nothing, and renders what it missed when it shows again.
  A click selects the cube that the frame shows under the pointer,
  Ctrl+click toggles it and Shift+click adds it, and a click on empty space
  without a modifier clears the selection. `TestSceneRenderer::pick()` casts
  a ray against each cube as an oriented box, so a cube whose world matrix
  is singular cannot be picked. A pointer that moves less than 3 dp between
  press and release still clicks, and a drag starts from the press once the
  pointer moves farther. `B` arms a box for the next drag, which shows a
  `div.viewport-marquee` child and selects the cubes whose origins it covers
  (`pick_rect()`), or adds them with Shift. Escape disarms it or cancels the
  box being dragged, and an armed box disarms when the view loses focus.
  While a box is armed or dragged, the view element has the class
  `box-select` and the cursor `cross`. Style the marquee in the content
  document's sheet. Dragging
  orbits the camera, Shift+drag pans and the wheel zooms. Once a click has
  given the view keyboard focus, the arrow keys orbit and the keys `+` and
  `-` zoom. Ctrl+drag moves the selected objects with the pointer as one
  undo step, on the view plane through the primary, whatever their depth
  and their parents' rotation and scale. It skips an object whose ancestor
  is also selected, which moves with it, and one whose parent is scaled to
  nothing. A `Document::replace()` during the drag ends it. Camera input is
  view state and is never undoable. A host that drives a `ViewportView`
  without `ViewportModule` mounts it with `mount()`, places it each frame and
  handles its input itself: `on_pointer()` receives a `ViewportPointer` for a
  click (`Kind::Click`, the pressed pixel) or a box (`Kind::Box`, its `box`),
  in framebuffer pixels of the view's texture, with the Ctrl and Shift state,
  and `on_object_drag()` receives a Ctrl+drag's world offset and gesture.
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

### Studio

`apps/studio` assembles all of this into one window: the viewport as an
editor tab, the Outliner and Properties in the side bars, Add Cube, Undo and
Redo in the toolbar, and the last operator in the status bar. Selecting that
status item undoes it. The window uses `TitleBar::Custom`. Its title bar holds
the File, Edit and View menus, which list the actions on `menubar.file`,
`menubar.edit` and `menubar.view`, the command center, and layout controls
that toggle the side bars. The command center, the View menu and
Ctrl+Shift+P open the Command Palette. Ctrl+Z undoes and Ctrl+Shift+Z redoes.
`OperatorRegistry` places Undo and Redo on `menubar.edit` as well as on
`palette`. The viewport's tab splits from its context menu or when it is
dragged to its group's edge. The Viewport action in the View menu and the
palette opens the viewport's tab again after it was closed, or selects and
focuses it. Rename Object and Set Color from the palette ask for the name or
the color in the Quick Pick. A refused palette or menu run, prompt or
Properties commit shows its reason as an alert in the status bar, a
`StatusItem` with `alert` set, until a click dismisses it, a run applies or
the undo state changes.

The File menu and the palette hold New (Ctrl+N), Open (Ctrl+O), Save (Ctrl+S)
and Save As (Ctrl+Shift+S), and the File menu holds Exit. They are plain
actions, not operators, so they never appear in `OperatorRegistry::list()`,
and their questions go through `ParameterPrompt::ask()`. Open and Save As ask
for a path in the Quick Pick. A relative path resolves against the working
directory when it is answered. Save As adds `.rvis-project` to a path without
it and asks Replace or Cancel before it replaces another existing file. Save
of an untitled document asks for a path as Save As does. Save commits a
focused Properties field's draft first. New, Open, Exit and closing the window
commit it too, then ask Save, Don't Save or Cancel while the document has
unsaved changes, and Save continues with the command once the save succeeded.
A refused draft stops the command and shows its reason. New and Open clear the
selection, because the opened document can reuse the IDs. Saves and loads run on
the `JobSystem`, one at a time. While one runs, the file commands are disabled
with "A file operation is in progress.", the status bar shows "Saving…" or
"Opening…", and a close request waits for it. A save writes a copy of the
document taken when it starts and marks only that state saved. A load whose
document changed while it loaded is refused with "Could not open <file>
because the document changed while it was loading." A failed save or load
shows its reason as the alert and changes nothing. The command center and the
window title show the file's name without its extension, or "Untitled", after
"● " while the document has unsaved changes.

The studio draws frames only when something changed. After each frame,
`next_step()` tells the loop to close, poll, wait for events or wait with a
timeout. `frame_needed()` says whether to draw the next frame at once: a
module's tick asked for one, a job completion is ready, a window event
arrived, or the document, undo state, selection, alert, layout, context keys,
toolbar states, open Quick Pick, theme, document title, file job or a pending
focus request changed since the frame placed its side bars and status bar.
Otherwise the loop waits for events for `idle_timeout()` seconds, the time
until the workbench's or the content's RmlUi context needs an update, which is
infinite when nothing animates. A text caret keeps blinking and transitions
finish. `loop_wait()` turns a NaN or negative delay into one immediate frame
and then a wait for input, so it never spins. Input wakes the loop by itself.
The `JobSystem` wake callback and the window's refresh, size, framebuffer
size, content scale, focus and close callbacks post an empty event. A frame
places the editor groups after dispatching its input and ticking the modules,
so a viewport renders what that frame changed. While the editor tab's menu
holds the Quick Pick, the studio neither places the Quick Pick nor takes its
result.

```sh
build-dawn/Release/rmlui_visual_studio examples/notes/resources/IBMPlexSans-Regular.ttf
```

Add `--check` after the font to run its scenario in a hidden window with
offscreen frames. CTest runs it as `studio`. It first checks that frames without
input leave nothing to draw, and that an edit, a job completion, a window event,
a module's request, an alert and a theme change each ask for a frame. It adds,
selects, drags, renames and deletes a cube through the studio's controls, reads
back viewport and frame pixels, and checks each undo step. It edits several
cubes at once in Properties, colors them, selects cubes with clicks and a box in
the viewport, and checks that frames without input do not render the viewport
again. It then opens the menus, collapses the menu bar in a narrow frame and
switches to the light theme, and reads its expected colors from `theme_color()`.
It splits the viewport's tab and closes the copy, parents a cube and collapses
it in the Outliner, and replaces the document with a draft pending. It renames
and colors a cube through the palette's prompts, cancels a prompt with Escape,
and checks the alerts of a refused run, a throwing operator, a throwing poll and
a rejected draft, and the commit of a draft left in a field when another
Outliner row is clicked. Last, it runs New, Open, Save, Save As and Exit with
their questions on files in a temporary directory, including a newer and a
damaged file, a failed save, a draft committed before the command, and loads
that land while the user works.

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

Each region's header is one 35 dp title row, as VS Code's parts are. Place it compact and pass the region's `ViewArea`
to `place_view_header()`, so a panel header draws `panel.background`. While the activity bar is on the side, a primary
side bar's row starts with a `ViewHeaderAction::Title` item that names its selected container. The Title item is
text, never a control. With `ActivityBarPosition::Top` or `Hidden`, the row shows each primary container as an icon
tab instead. Supply the icons with `ViewHeader::use_container_glyphs()`; `WorkbenchController` supplies its activity
glyphs. `ActivityBarPosition::Top` reserves no strip: `WorkbenchLayout::activity_bar` is empty, as for `Hidden`, and
the host places no rail. A panel or secondary side bar shows its containers as uppercase text tabs, with a
`panelTitle.activeBorder` underline under the selected one. Under high contrast a hovered or selected tab draws a
`contrastActiveBorder` border. A tabbed container's view tabs follow in the same row. A container's only view gets no
tab of its own: the title or the container's tab stands for it, and `ViewHeaderItem::single_view()` names it.
Dragging that container tab moves its view, and `focus_view_tab()` focuses it. Region actions and the view menu sit at
the right of the row.

The view menu's entries carry `ViewHeaderItem::menu_entry`. `place_view_header()` shows them in the Quick Pick's menu
presentation under the selected Menu item, so route Quick Pick input and rendering while `quick_pick_open()`, as for
other pickers. A choice reaches `take_view_commands()` as its entry's ID and a dismissal as the Menu item's ID, so
`invoke()` handles both. `take_quick_pick_result()` returns nothing for this menu, and `place_quick_pick()` leaves it
in place. Choosing an entry closes the menu. One menu is open at a time: when another picker holds the Quick Pick, the
header queues its Menu ID once, which closes its menu.

A title row always fits on one line, whatever the `compact` argument. When its tabs do not fit, it omits them, and the
view menu lists the omitted container tabs and then the omitted view tabs, with a check on the selected one, above a
separator and its own entries. Choosing one reaches `take_view_commands()` as that tab's ID. The Menu button always
stays in the row.

Compatibility: the view menu is a modal Quick Pick. A host that places view headers must route Quick Pick input and
render the Quick Pick, as a host that calls `place_view_menu()` already does. While `quick_pick_open()` is true, pass
the frame's pointer and keys to `input_quick_pick()` (`GlfwInput` does this), call `render_quick_pick()` after
`render()`, and drain `take_view_commands()` each frame. Without that routing the menu cannot be seen or closed.

A glyph or label written as `$(name)` draws that Material Symbols icon: a glyph must be exactly one token, and a label may
mix tokens with text (unknown names in a label stay literal; an unknown glyph name throws `std::invalid_argument`).
In a host `DocumentFiles` document, write each control element empty: the workbench renders its `Control::glyph` into
it when the document loads, so the markup needs `$(name)` and no codepoints. An element that has children keeps the
host's markup. A view menu draws a 16 dp check in the leading slot of each row whose `CommandContribution::checked` is
true. Unchecked rows keep the slot empty, so labels align.
`ViewHeaderItem` can display a short glyph while retaining its full label
for hover and keyboard focus. A host can use the returned control bounds
to expose overflowed tabs in its action picker.

Use `ViewLayout::set_stacked()` and `ViewStack` when a container presents
several bodies at once. Mount each view in its returned `StackSection::body`
and leave the heading and sash to the workbench. Each section has a 22 dp header with a chevron twisty and an uppercase
bold title. Its order actions show while the pointer is over the header or one of its buttons has focus. The first
section draws no line above it (`ViewHeaderItem::first_section`). Forward pointer events to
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
A selected row draws `list.inactiveSelectionBackground` and
`list.inactiveSelectionForeground`. While focus is inside the collection and
the workbench has keyboard focus, the collection's element has the `focused`
class and the row draws `list.activeSelectionBackground` and
`list.activeSelectionForeground` instead. An open Quick Pick or a blocked
frame takes that state away. The focused row has a 1 dp `list.focusOutline`
outline, or `list.focusAndSelectionOutline` when it is selected, and fills
with `list.focusBackground` when it is not. Rows have no edge marker.

A collection draws no border. It paints the background of the part it sits
in, as VS Code's parts do beneath their lists. Pass the view's `ViewArea` to
`place_collection()`: `Panel` paints `panel.background`, `Editor` paints
`editor.background`, and the side bars or no area paint `sideBar.background`.
`WorkbenchController` passes each view's area. Translucent row states blend
over that background. Every row is one 22 px line. A row's detail follows its title on the same line as a description,
0.5 em after it at 0.9 em and 70 % opacity. A tree row indents 8 px per
level, up to 32 levels, and shows a 16 px `$(chevron_right)` or
`$(expand_more)` twisty. A tree row's `color` swatch sits in a 16 px icon slot
6 px before its title.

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

Pass the room the picker may use as the `limits` of `place_quick_pick()`, such
as the window width and the height below the title bar. The picker takes
`min(limits.width, --size-quick-pick, 62 % of the window width)` and centers
in `limits`. `--size-quick-pick` is 600dp, and a host stylesheet overrides it.
A host with a command center passes a `limits.y` 6dp below the top of the
window, so the picker opens over the command center. Rows are 22dp tall, or
44dp with a detail line. A category change starts a 30dp separator row that
shows the category. `quick_pick_bounds()` reports it with
`QuickPickPart::Separator` for the first row of the new category. In a menu a
category change starts an 11dp separator without a label.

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
command and supplies the omitted choices with their original action IDs, or
calls `open_view_header_overflow()` to show the omitted tabs and actions in a
menu whose choice returns through `take_view_commands()`.

Open Quick Pick with `QuickPickPresentation::Menu` and use `place_view_menu()`
with the triggering control's rectangle and the available viewport. It
returns the positioned hit area and presents the supplied order. Arrow keys
skip disabled rows. Hosts can route the result through the same action as a
direct tab or header button.

### Editor-area views

`WorkbenchController` can present views as editor tabs. Register a
`ViewPaneDescriptor` whose `default_area` is `ViewArea::Editor`. Such a view
stays out of `ViewLayout`: it has no container and no activity bar entry, and
it ignores `when`, `collection`, `container` and `move_targets`. Its tab lives
in an `EditorGroups<std::string>` that the controller owns, which `editors()`
returns, and a view with `open_by_default` opens in the focused group. The
tabs are not persisted and are not part of `ViewLayout::serialize()`.

Call `place_editors(workbench, area)` each frame after `present()`, with the
editor area in logical coordinates: the `editor` rectangle of the
`WorkbenchLayout` that `present()` returns, less what the host draws in it,
such as the studio's toolbar. It draws a tab strip per group and sashes
between groups, and places each selected view's body through `on_layout`. It
uses the scale, blocked state and translate that `present()` received, and
that translate must stay valid through `dispatch()`. Call it before or after
`dispatch()`. Called after, `dispatch()` acts on the groups that the previous
frame placed, which are the ones the user saw, and each view's `on_layout`
sees the frame's gestures in the same frame. A host that draws its own editors
never calls it, and `dispatch()` then leaves the editor tab gestures to the
host. On a frame that calls it, or that follows one that did, `dispatch()`
drains every editor tab gesture, so a host that calls it draws no editor tab
strips of its own.

`open_editor()` opens a view's tab in the focused group or selects it where it
is open, `close_editor()` closes it and runs `on_close`, and `split_editor()`
splits its group. A tab click or a split focuses the view through `on_focus`.
When `on_focus` returns true, the view took keyboard focus in the host's
content, and the controller clears the workbench's focus. A tab's context menu
offers the actions of `editor_tab_menu()` in the Quick Pick. A view whose tab
is alone in its group splits through its `duplicate` callback, which registers
a copy of the view and returns its ID, or nothing when it cannot. The menu then
offers Split Right and Split Down, and dragging the lone tab to its own group's
edge splits it too. `on_close` runs after a tab closed, and a copy unregisters
itself there. `unregister_view()` closes a view's tab without running
`on_close`.

While `editor_menu_open()` is true, the tab menu holds the Quick Pick, so
neither place the Quick Pick nor take its result. The controller keeps a
pointer to the workbench while the menu is open, so destroy the controller, or
stop calling `editor_menu_open()`, before the workbench goes.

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
using one capital letter (or an `activityIcon` in version 7). Without a container declaration the package opens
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

Version 7 adds `container.activityIcon`, a Material Symbols name such as `description`, for a primary sidebar.
`activity_destinations()` returns it as the glyph `$(description)`. The library validates the name when it loads the
manifest. An unknown name, or an icon on a container outside the primary sidebar, appears as a manifest error in
`installed()`. `icon_codepoint()` in
`<rmlui_visual/icon_names.hpp>` looks names up without linking the workbench. Status items and Quick Pick rows render tokens as icons, so their accessible
names drop them: `$(check) Ready` reads as "Ready", and an icon-only status item takes its description. `\$(name)`
displays the literal `$(name)`.
Versions 1-6 load unchanged.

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

## Migrating from earlier releases

These changes can affect a host that worked with the previous release:
- `WorkbenchController::register_view()` with `ViewArea::Editor` no longer
  creates an editor-area container in `ViewLayout`. Such a view shows only
  through `place_editors()` (see [Editor-area views](#editor-area-views)).
- `Workbench::render()` and `render_quick_pick()` update their contexts before
  drawing, so a restyle made after the placements shows in the same frame.
- `UndoStack::clear()` no longer marks the document saved. Only
  `Document::replace()` does; after a save, call `mark_saved()`.
- An exception from an operator's poll no longer reaches the caller. The
  operator is disabled with "The operator is not available." (see
  [Running operators](#running-operators)).

## Source and licenses

The workbench is AGPL-3.0-only and includes presentation code extracted from an earlier desktop application. CMake pins the RmlUi (MIT), GLFW (zlib/libpng) and FreeType (FTL)
sources and the JSON parser (MIT). The color registry and the built-in themes
are generated from VS Code 1.148.0 (MIT) by `tools/vscode_themes/generate.py`,
and the icon font is a subset of Material Symbols Outlined (Apache-2.0) made
by `tools/material_symbols/subset.py`. Their notices are
`third_party/vscode/LICENSE.txt` and `third_party/material-symbols/LICENSE`,
and both install with the others. The generators run with `uv run`, their
outputs are committed, and the build never runs them. Set `RMLUI_VISUAL_NOTICE_DIRECTORY` before adding the subdirectory to
install their notices and the workbench license with your application. Include
the matching companion source when distributing a build that uses this workbench.
The Notes Draft Index module is AGPL-3.0-only. The SDK includes its matching
[C source](examples/notes/draft_index.c) and the workbench license. The module
uses the provider ABI and the platform C runtime.
For an installed host dependency, supply `RMLUI_VISUAL_GLFW_SOURCE_DIR` or
`RMLUI_VISUAL_FREETYPE_SOURCE_DIR` if CMake cannot locate its matching notices.
