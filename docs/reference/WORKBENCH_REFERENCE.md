# Workbench Reference

> Deep reference extracted from `README.md`. Start with [`README.md`](../../README.md) and [`docs/NATIVE_UI_INTEGRATION.md`](../NATIVE_UI_INTEGRATION.md) for the concise native integration guide and starter example.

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

### HumanXX imaging workstation

With the example targets enabled, build `rmlui_visual_humanxx` explicitly. It connects to a local **HumanXX Studio** server; it does not load the simulation engine into the workbench. Start the server from a HumanXX checkout and keep it running. In a separate terminal in this checkout:

```sh
cmake -S . -B build
cmake --build build --config Release --target rmlui_visual_humanxx
build/apps/humanxx/Release/rmlui_visual_humanxx --port 8765
```

Omit `Release/` for single-configuration generators. The port selects a **shared, live subject**. Opening the workstation doesn't replace it. Confirming a region or case change replaces it for every client. Use a separate Studio port for experiments.

| Goal | Action |
|---|---|
| Locate a structure | **1 Explore** — select a layer, drag to orbit and scroll to zoom. Click a structure, then **Scan here** to centre an axial scan on it. |
| Acquire a section | **2 Scan** — select a modality and plane. Step through slices with the arrows; `R` fits the view. |
| Check contrast or protocol differences | **3 Compare** — keep the reference fixed and change the live acquisition. **Match reference** restores its position after navigation. |
| Identify a signal | **4 Inspect** — click the live image for a tissue and measurement readout. |

The window is a regular workbench layout. **Subject** (case, region, and contrast or layers) is the primary side bar and **Details** (protocol and reading) the secondary one. The images are editors: Compare opens **Reference** to the left of **Live**, and closing its tab returns to Scan. Choose a mode on the toolbar or with its number. The status bar shows the connection, the last acquisition and a suggested next step.

- Drag the borders to resize the side bars and images. `Ctrl+B` and `Ctrl+Alt+B`, or the buttons in the title bar, hide and show the side bars. **View > Reset Layout** restores the arrangement.
- `Ctrl+Shift+P` lists every command and `Ctrl+,` opens the settings, such as the color theme and the interface scale. `Alt` moves the keyboard to the menus and `F6` to the next region.
- `Esc` clears the point or withdraws a replacement that waits for confirmation. `F5` acquires the image again.

Two modes work a hidden window and then exit. `--screenshot` alone saves the window with its first image. `--check` drives the toolbar, menus, side bars, editors and images against the server without replacing the subject, and with `--screenshot` also saves Compare. Neither reads or changes your settings. `--width` and `--height` set the size, 980×650 or larger.

```sh
build/apps/humanxx/Release/rmlui_visual_humanxx --port 8765 --screenshot scan.png
build/apps/humanxx/Release/rmlui_visual_humanxx --port 8765 --check --screenshot compare.png
build/apps/humanxx/Release/rmlui_visual_humanxx --port 8765 --check --width 980 --height 650
```

The data are simulations, not diagnostic images.

## Embed in an application

Build and install the library from its own checkout. Use the same
architecture, compiler ABI and build configuration in the consuming project.

```sh
cmake -S . -B build/sdk -DCMAKE_BUILD_TYPE=Release -DRMLUI_VISUAL_BUILD_EXAMPLE=OFF
cmake --build build/sdk --config Release
cmake --install build/sdk --config Release --prefix /path/to/sdk
```

The installed package includes the static libraries, public headers,
matching bundled GLFW, RmlUi, HarfBuzz, SheenBidi and FreeType, and their notices. Its default
workbench document and styles are embedded. The resource directory supplies
`README.md`, `USING_THE_UI_FRAMEWORK.md`, `feature_ownership.json`,
the Notes source, its extension manifests, and IBM Plex Sans Regular and Semibold with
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

Request any headless component (`model`, `jobs`, `operators`, `animation`,
`scene_model`, `inspector_model`, `timeline_model`, plus `extensions`,
`project`, and `session` when building with workbench or web bridge, and
`web_bridge` when `RMLUI_VISUAL_BUILD_WEB_BRIDGE=ON`), for example
`find_package(rmlui_visual 0.1 CONFIG REQUIRED COMPONENTS session)` or
`find_package(rmlui_visual 0.1 CONFIG REQUIRED COMPONENTS model jobs)`.
Headless components load without finding OpenGL. The SDK exports `canvas`
with the workbench, `module`, `scene`, `inspector`, and `timeline` with
`RMLUI_VISUAL_BUILD_MODULES=ON`, and `gpu_dawn` with `RMLUI_VISUAL_BUILD_DAWN=ON`.
`viewport` and `viewport2d` require both modules and Dawn. The package loads
transitive components automatically. For Dawn builds, make `VispyNativeSDK`
discoverable by CMake. A host using the inspector and 2D viewport can request
both directly.

```cmake
find_package(rmlui_visual 0.1 CONFIG REQUIRED COMPONENTS inspector viewport2d)
target_link_libraries(my_app PRIVATE rmlui_visual::inspector rmlui_visual::viewport2d)
```

Use `RMLUI_VISUAL_BUILD_WORKBENCH=OFF` to build an installation containing only
headless components (when `RMLUI_VISUAL_BUILD_WEB_BRIDGE=OFF`, configuring does
not fetch anything).

Build the installed Notes example as a separate project and run its
desktop check. The check uses the installed font and manifests, including
Document Tools. The runtime needs a desktop OpenGL context.

```sh
cmake -S /path/to/sdk/share/rmlui_visual/examples/notes -B build/installed-notes \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=/path/to/sdk
cmake --build build/installed-notes --config Release
ctest --test-dir build/installed-notes -C Release --output-on-failure
```

[The standalone agent host](../../tests/installed_agent) also builds against the
installed SDK. Configure it with `-DINSTALLED_AGENT_WORKBENCH=ON` to exercise
approved camera movement and delivery of annotated and clean PNGs without
opening a window. The default session-only build checks the same pixels and
reports an unavailable encoder. Both checks need Node.js, not a provider account.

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

### Shared text rendering

The native desktop workbench uses SheenBidi for bidirectional layout, HarfBuzz
for shaping and FreeType for glyph coverage. Register matching font files,
weights and fallback order in both clients. For italic text such as a preview
tab, the native workbench prefers an italic face and otherwise slants the
regular face without changing its advance, so a preview title stays readable
with a regular-only host font. Run `text_engine_test` (`ctest -R '^text_engine$'`)
to verify native text shaping and metrics.

The browser workbench keeps semantic DOM labels and uses native browser text
rendering.

## Control states

Give each control a role and a scope. A selected item answers **which one**,
a toggle answers **on or off**, and disclosure answers **what is open**.
The workbench owns their appearance. Don't use a selection style just to
make an action more noticeable.

| Role | Scope | Persistent cue |
| --- | --- | --- |
| Navigation | One current destination on the activity bar, none when the primary side bar is closed | Window-edge stripe |
| Tab | One selection per visible tab list, including each split editor | Inset underline only when there is a choice |
| Tool choice | At most one selected mode per choice group | Selected tool surface |
| Toggle | Independent of the current tool | On/off icon or checked state |
| Disclosure | Each pane or section may open independently | Expanded state of its own content |
| Command | No persistent selection | None |

Keyboard focus shows where the next key goes. A focus ring can move without
changing selection. Hover is temporary; it never selects a destination.
Badges communicate counts or alerts, not which pane is current.

Declare the role in the action's `toolbar` presentation. For example, give
a set of drawing tools `{"role":"choice","group":"drawing"}` and an
independent visibility control `{"role":"toggle","uncheckedIcon":"visibility_off"}`.
In an overflow menu, choices remain radio items and toggles remain checkboxes,
including when off. Use `{"role":"command"}` for one-shot actions.

The activity bar switches containers in the **primary side bar** only.
Moving a container out removes its button; moving it back or restoring a
layout puts the button in the saved order. A closed primary view can be
reopened from the bar. Activating the current destination hides the primary
side bar. Use the secondary side bar and Panel controls or a View command
to reveal other panes without changing the primary selection.

The default vertical activity bar uses 48 dp targets with centered icons.
Choose one icon per destination and give each a descriptive label. Only the
visible primary destination gets a 2 dp `activityBar.activeBorder` stripe.
Keep utility actions such as Settings at the bottom.

Set `layout.activityBarLabels` to `true` in a workbench manifest to show
each destination's title below its icon on either side of the window. The
rail is then 80 dp wide. Long titles use an ellipsis; the tooltip and
accessible name keep the full title. Compact rails, horizontal strips,
inline headers and utility actions retain their icon-only presentation.

To separate destinations on the vertical bar, set `activityGroup` alongside
`activityIcon` on each grouped container in `contributions.containers`.
A divider appears between adjacent visible buttons with different nonempty
group names. Omitting the group or using `""` leaves a button ungrouped.
Groups never reorder buttons or add navigation stops.

Keep icon descriptions out of the visible label. `layout.toolHelp` maps
activity container and command IDs to plain-text descriptions. The tooltip
uses the live label and the action shortcut above this text. Keyboard focus
shows the same help; Escape dismisses it. The native `WorkbenchRegistration`
fills `Options::tool_help` for the rail, toolbar, header and action bars.
A disabled reason or an explicit control help string takes precedence.
`layout.compactRailAction` names the host command that toggles a narrower
icon-only rail with `Workbench::set_activity_compact(bool)`.

Keep keyboard shortcuts in the trailing column of menus and pickers, on
the same line as the command when space allows. Use plain text there;
reserve keycaps for teaching or editing a binding.

## User stories

A host can describe what its commands are for, check that they do it, and
guide its users to each goal step by step. Write the stories in a separate
JSON document:

```json
{
  "interactions": [{ "id": "row.pick", "title": "Pick a row" }],
  "stories": [{
    "id": "review-report",
    "group": "Reports",
    "role": "analyst",
    "want": "review the report for one row",
    "benefit": "I can explain its total",
    "given": "Open a table that has rows",
    "when": "rows > 0",
    "keywords": "sum total",
    "steps": [
      { "title": "Pick the row in the table", "actions": ["row.pick"],
        "result": "The row is marked", "changes": ["row"] },
      { "actions": ["report.open"], "triggers": ["click", "menu"],
        "result": "The report opens", "expect": "page == 'report'" }
    ]
  }]
}
```

`given` tells the user what to do before the story can start, so write it as
an instruction. `when` is a clause that holds while the story can start, and
needs `given`. `group` is the story's heading in a list, and `keywords` are
more words to find it by.

An interaction is a user action without a registered command. Its ID may not
repeat a command ID. Any one of a step's `actions` performs the step. Give the
step a `title` where the first action's own title does not say what to do.
`triggers` narrows it to `click`, `shortcut`, `menu`, `palette`, `gesture`,
`agent` or `program`; without it, every trigger except `program` counts. Give
a story or an interaction `hosts` (`desktop`, `web`) if it exists on one host
only. Steps can be `optional`, but not all of them.

Each step needs `expect`, a clause that holds afterwards, or `changes`,
context keys of which at least one must differ from before the action. A step
with only `expect` is done as soon as the clause holds, whatever caused it. A
story that opens on the right page therefore starts with that step done. Add
`changes` where the user has to act, such as for a toggle.

On desktop, `parse_action_stories()` reads the document and
`action_story_problems()` compares it with the host's command IDs. Both report
every problem, including commands without a story. An `ActionRecorder` follows
the user through the one story that they opened:

```cpp
ActionRecorder recorder{catalog, "desktop", controller.context_keys()};
actions.observe(&recorder);
recorder.follow("review-report");
recorder.perform("row.pick", ActionTrigger::Click, [&] { pick(row); });
recorder.refresh();  // Each frame, after controller.present()
```

The workbench passes the trigger for its own buttons, menus, palette and
shortcuts. Pass one to `ActionRegistry::invoke()` for the host's own controls.
The steps can be done in any order. A finished step stays finished until
`restart()`, also while another story is followed, and the story is completed
once every step that is not optional is. A step whose action ran without its
result yet is `Pending` until a later `refresh()` finds the result or the user
takes another step. Records stay in memory, in a ring of 256 by default, and
hold only IDs and states.

`StoryGuide` presents the stories, so a host only places them. `items()` lists
them for a quick pick with `grouped` headings. `rows()` shows the open story
as a tree: what to do first, a check mark for each finished step, the details
of the next one and a row that runs its command.

```cpp
StoryGuide guide{recorder, actions, controller.context_keys()};
guide.open("review-report");
// Each frame, show guide.rows(colors) in a collection. For a row that the user chose:
const auto command = guide.select(row);
if (!command.empty()) actions.invoke(command, {}, ActionTrigger::Click);
workbench.announce(guide.take_announcement());
```

In the browser, `mountWorkbench` takes the document as `stories` and keeps the
recorder in `controller.stories`:

```ts
const { controller } = workbench;
const list = mountCollection(pane, {
  onInteract({ row }) {
    const command = guide.select(row.id);
    if (command) controller.dispatch(command, "click");
  },
});
const guide = createStoryGuide({
  stories: controller.stories!, store: controller.store, announce: workbench.announce,
  colors: () => ({ done: "var(--vscode-testing-iconPassed)", action: "var(--vscode-textLink-foreground)" }),
  onChange: () => list.update({
    id: "story", label: "User story", state: "Ready", tree: true, rows: guide.rows(), selectedIds: [],
  }),
});

workbench.showQuickPick({
  placeholder: "Choose a user story…", empty: "No matching stories",
  grouped: true, presentation: "Picker", items: guide.items(),
  onAccept: (id) => guide.open(id.slice("story:".length)),
});
```

After opening a story, move the focus to the row that `focusRow()`
(`focus_row()`) names.

`layout.activityActions` maps activity container IDs to command IDs, such as
`{"project.reports": "report.show"}`. A click on that icon is then reported as
that command. The click still does what it did before.

Stories can check these workbench context keys on both hosts:

| Keys | Values |
|---|---|
| `sideBarVisible`, `auxiliaryBarVisible`, `panelVisible`, `panelMaximized`, `inZenMode`, `multipleEditorGroups` | `true` or `false` |
| `editorGroupCount` | A number |
| `activeViewlet`, `activeAuxiliary`, `activePanel` | The container shown in the primary side bar, secondary side bar or Panel, or `''` |
| `viewContainer.<id>.location` | `PrimarySideBar`, `SecondarySideBar`, `Panel`, or `''` when closed |
| `activityBarPosition` | `side`, `top`, `bottom` or `hidden` |
| `sideBarPosition` | `left` or `right` |
| `panelPosition` | `bottom`, `left`, `right` or `top` |
| `panelAlignment` | `full`, `editor`, `left` or `right` |

In the browser, the `when` and `enablement` clauses of actions still see the
last four keys in the manifest's spelling, such as `Side` or `FullWidth`.

## Panel geometry and input

A panel owns its left and right gutters once. Embedded forms use the space
between those edges; they don't add another panel's padding. In a stacked
form, align the heading, labels, controls and first action on the same edge.
Stretch controls to the opposite edge, allowing for the scrollbar. In a
two-column inspector, align the labels and value columns across rows. Stack
them when the columns no longer fit. Indent nested control folders for two
levels, then keep the same usable width.

Use the shared input height for single-line form fields and adjacent commands.
Center icons inside that target. Give multiline fields at least two rows.
Long values must stay intact: wrap or scroll inside the field, not across the
pane. Allow actions to wrap as a group and remain reachable by Tab and pointer
when the pane scrolls, including at larger text sizes and zoom.

Clicking a command must not leave a keyboard focus ring. Tabbing to the same
command must show where the next key goes, even in forced colors. Keep the
text caret, selection, disclosure and checked state independent of that ring.

## Settings panel

Every host gets the same Settings panel. It begins with settings that the
workbench defines and applies itself: display language, color theme, interface
scale, UI text size, density and reduced motion. The application's own settings
follow under its title. Declare them in the manifest's UI configuration:

```json
{
  "ui": {
    "schemaVersion": 1,
    "title": "Garden",
    "workbench": { "settings": ["workbench.compactRail", "workbench.quickInput"] },
    "contributions": {
      "actions": [{ "id": "garden.settings", "title": "Settings", "shortcut": "Ctrl+," }],
      "settings": [
        {
          "id": "garden.grid", "title": "Map grid", "description": "Pattern behind every map.",
          "section": "Maps", "default": "dots",
          "choices": [{ "value": "dots", "label": "Dots" }, { "value": "lines", "label": "Lines" }]
        },
        {
          "id": "garden.depth", "title": "Bed depth", "section": "Beds", "default": 3,
          "minimum": 1, "maximum": 12, "step": 0.5, "unit": "m"
        }
      ]
    }
  },
  "layout": { "settingsAction": "garden.settings" }
}
```

The default decides the control. A Boolean is a checkbox, a number is a number
field, text with `choices` is a list and other text is a text field of up to
1,024 bytes. `description`, `keywords`, `minimum`, `maximum`, `step` and `unit`
are optional, and values between two steps are valid. IDs must not start with
`appearance.`, `accessibility.`, `workbench.`, `editor.`, `notifications.`,
`extension.` or `local.`. An invalid setting stops the manifest from loading,
and the error names the setting.

`workbench.settings` lists the optional framework settings to show. List the
ones that the host acts on, from `accessibility.signals`,
`workbench.compactRail`, `workbench.quickInput`, `workbench.statusBarVisible`,
`workbench.centeredLayout`, `workbench.hiddenTools`, `workbench.hiddenStatus`,
`editor.enablePreview`, `editor.pinnedSizing`, `editor.pinnedRow`,
`editor.dimInactive` and `notifications.doNotDisturb`. Without the list, a
browser host shows all of them and a desktop host none.

`layout.settingsAction` names the command that opens the panel. The workbench
binds it and puts its button at the bottom of the Activity Bar. With
`layout.workspaceSettings`, users can also give a setting another value in one
workspace.

On desktop, a `SettingsStore` holds the values and saves them as JSON:

```cpp
SettingsStore settings(user_settings_file("garden"));
registration.use_settings(settings, [&](std::string_view id, const SettingValue& value) {
    if (id == "garden.depth") beds.set_depth(std::get<double>(value));
});
registration.register_workbench(controller, actions);
// Each frame, before registration.update():
registration.apply_settings(workbench, frame, controller);
```

In the browser, `mountWorkbench` does the rest. Without `workspace`, changes
last until the page closes.

```ts
const workbench = mountWorkbench(manifest, {
  root, views, workspace: "garden",
  onSettingsChange: (values) => beds.setDepth(values["garden.depth"] as number),
});
```

In a browser the panel also has pages for keyboard shortcuts, profiles and
Settings Sync. `settingsPages: ["shortcuts"]` keeps only the named ones, and
`settingsPages: []` none.

The callback gets every value once at the start, and again after each change by
the panel, a command or the application. The application changes a value with
`settings.set(id, value)` or `workbench.setSetting(id, value)`. Give a value
from a command line or a link `SettingScope::Session`, or `{ session: true }`
in the browser: it wins over the saved one and is never saved.

An invalid value in the file falls back to its default without touching the
others, and `settings.problem()` names it. Entries that this version does not
know stay in the file, and two open windows keep each other's changes. A host
with its own file format passes a save function to `SettingsStore` instead of a
path.

`when` and `enablement` clauses can read every setting as `config.<id>`, for
example `config.garden.grid == 'dots'`, and `settingsOpen` while the panel is
open.

## Display language

The workbench's own text comes in English and 15 other languages. **Display
language** is **Automatic (system)** by default: the first of the user's system
languages that the workbench has, or English. A new choice takes effect at once,
in open menus and dialogs too.

Write the application's text in English, in the code and in the manifest, and
supply one table with its translations. Each row holds one text per language:

```json
{
  "languages": ["de", "ja"],
  "messages": {
    "Map grid": ["Kartenraster", "地図のグリッド"],
    "{count} beds": ["{count} Beete", "花壇 {count} 面"],
    "Plant": ["Pflanze", "植物"],
    "verb|Plant": ["Pflanzen", "植える"]
  }
}
```

A language without a column, or a text without a row, stays English. When one
English text needs two translations, start one key with a lowercase word and
`|`. The prefix is never shown.

| | Desktop | Browser |
|---|---|---|
| Add the table | `add_messages(json)` | `messages` option of `mountWorkbench` |
| Show a text | `localize("Save")` | `t("Save")` |
| Fill in values | `localize("{count} beds", {{"count", "3"}})` | `t("{count} beds", { count: 3 })` |
| Mark a text that is stored first | `message("Save")` | `message("Save")` |
| Read the language in use | `current_language()` | `language()` |

The workbench translates the titles of commands, menus, views and settings when
it shows them, so register those in English. Translate whole sentences instead
of joining parts, and never compare a translated text or use it as a key. Markup
that the host keeps goes stale with the language: compare `language_revision()`
on desktop, or watch `appearance.language` in the settings callback.

On desktop, a language that the interface font cannot draw uses a font of the
operating system.

`python tools/contracts/check_locales.py --host PATH` checks the application's
table for missing and unused rows and for lost `{name}` fields. The table can
leave out a text that the workbench itself shows on the same side, desktop or
browser. Each side has only the rows it shows. The workbench's own table is
`specs/messages.json`. After changing interface text or moving it between
desktop and browser code, update the table, run
`python tools/contracts/generate.py` and then `check_locales.py` without `--host`.

## Framework preferences and host layout

The framework owns theme, text size, scale, keyboard navigation and overflow. A
native host without the [Settings panel](#settings-panel) can use
`appearance_settings()` and assign `ui_text_scale(settings)` to
`frame.appearance.text_size`. **UI text size** changes typography independently
of interface scale. Keep tool choices out of user appearance preferences.

The application owns its commands and their placement. For a web `viewport2d`
view, set `toolbarTools` on the view binding, for example `["measure", "select"]`.
The strip follows that order; other local tools remain in **More tools**. Omit
the list for the standard strip or use `[]` for overflow only. Contribute host
actions through `editor.title` placements. In `workbench`, opt into `menuControls`
and `insetSidebars` independently and use `quickOpenCollection` to name the
gallery searched by the command center. Bar heights and the availability of
individual actions do not select a layout.
Set `workbench.editorToolbar` to place the `toolbar` commands above the
editor instead of in the title bar. Studio uses this layout so changing
tools never covers the scene.

A fixed editor stays mounted when its document closes. To offer a host-owned
close button, contribute an action at `editor.<viewId>.close`. The first
visible action controls availability. A click, middle-click or Delete sends
the view and the current toolbar scope (the viewport revision for a 2D view).
Validate the request against the current document before closing it. Without
a close action, a fixed editor has no close button.

[Feature ownership](../../specs/feature_ownership.json) separates reusable behavior
from host policy. For example, the framework frames a rectangle and composites
visible layers; the application chooses which objects to expose and supplies
their geometry. When adding a shared feature, register its public SDK and web
entry points and the SDK calls or types a full integration must use. Keep
product-specific choices in the host. Change the framework's settings in
`specs/appearance.json` or `specs/settings.json`, then run
`python tools/contracts/generate.py`.

Run `python tools/contracts/check_ui_ownership.py` to check the registry and
native/web boundaries. Add `--host PATH` to check an application for forks
and private dependencies. A host that implements every feature can also pass
`--host-features FILE`: a version 1 JSON object with `features` mapping each
registry ID to the host-relative C++ files that use its required APIs. This
checks source references, not runtime behavior. Keep a behavioral test for
each integration; listing a file never exempts it from the boundary rules.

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
  then takes those gestures. The underline identifies the active tab, even
  when several tabs are selected for an action. Marking a preview modified
  or pinning it keeps it open.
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
- Mount `PreferencesEditor` when opening Keyboard Shortcuts or profiles. It can
  also list settings, for a host without the [Settings panel](#settings-panel).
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
  [utf8proc](../../third_party/utf8proc/UPSTREAM.md), with its notice in the installed SDK.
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
  draw a `$(name)` icon (see [Icons](THEMING_AND_ICONS.md#icons)), a short text glyph or an
  optional icon provider's mesh. For retained icon meshes
  supply triangle indices and premultiplied RGBA colors and texture data. Advance
  the frame's icon revision when the provider's underlying assets change.

Pass a `std::unique_ptr<RenderBackend>` as a third argument to draw with
another renderer, such as the `DawnBackend` described in
[Dawn renderer and modules](CANVAS_AND_MODULES.md#dawn-renderer-and-modules). The two-argument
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

## View and command contributions

Application modules can assemble descriptors when constructing `ViewLayout`
and register additional containers and views with `add_container()` and
`add_view()`. A descriptor supplies a stable ID, title, default area and
initial open state. The model tracks selection independently in each region
and retains each view's open state through area collapse and reopen.
Declare `move_targets` when the host can mount a view in specific containers
across regions. The default container stays available for moving back and
resetting. `view_destinations()` supplies the same targets for menus and pickers.
Use `ContainerPolicy::sidebars_only` (`sidebarsOnly` in UI configuration)
for a container that can switch sidebars but cannot mount in the Panel.
`fixed_area` instead keeps a container in its home area. Neither declares
which individual views may join it.
Use `host_managed` (`hostManaged`) for provider-controlled forms that stay
out of Open View and docking commands and disappear when closed.

Use `ViewHeader` to render a region's containers, view tabs and view actions.
The host calls `present()` with its label translator and places the items with
`Workbench::place_view_header()`. Reserve the returned height, then mount the
native body identified by `content_view()`. Dispatch `take_view_commands()`
through the header's `invoke()` to select, collapse, reorder, move or reset a
view. A region can display controls from the application's `ActionRegistry`
alongside those built-in actions. `focus_view_header()` enters the selected
tab and `hide_view_header()` releases the header's hit area and focus.

Each region's header is one 32 dp title row (28 dp in compact mode). Pass the region's `ViewArea`
to `place_view_header()`, so a panel header draws `panel.background`. A primary side bar's row starts with a
`ViewHeaderAction::Title` item that names its selected container, since the activity bar switches containers. The Title
item is a label, not a button, so a host that hides the activity bar needs its own command to switch them. It can opt
the item into group dragging with `ViewHeaderItem::drag_container`.

An activity bar on top or at the bottom is a strip of its own by default. In
`HorizontalActivityBarMode::InlineHeader`, which a host sets with
`WorkbenchController::set_horizontal_activity_bar_mode()` or `layout.horizontalActivityBar` in its manifest, the title
row shows each primary container as an icon tab in place of the title. No strip is reserved then:
`WorkbenchLayout::activity_bar` is empty, as for `Hidden`. `WorkbenchController` supplies its activity glyphs as the
icons. A host that presents its own `ViewHeader` gets icon tabs in both positions, supplies the icons with
`use_container_glyphs()`, and calls `set_activity_strip(true)` when it places a strip instead.

A panel or secondary side bar shows its containers as text tabs, with a
`panelTitle.activeBorder` underline only when there are sibling tabs to choose from. Under high contrast a hovered tab
draws a `contrastActiveBorder` border and a selected one draws none. A tabbed container's view tabs follow in the same
row. A container's only view gets no tab of its own: the title or the container's tab stands for it, and
`ViewHeaderItem::single_view()` names it.
A merged title or tab moves its single view if the view can change containers;
otherwise it moves the group. `focus_view_tab()` sets focus and
`focused_view_tab()` reports the keyboard target, which may differ from the
selected view. In a mixed row, a
short separator distinguishes container tabs from child tabs. Only the active
child has an underline. Region actions and the view menu sit at the right.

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

Arrow keys, Home and End move focus. Click and Space select a row.
Set `CollectionSnapshot::row_activation` (`rowActivation` on the web)
to distinguish Enter and double-click from selection. For example, select
a folder to inspect it and activate it to open it. A disclosure toggles the
branch without opening the folder. Disabled rows cannot activate. Refresh and
reload keep surviving row IDs and the visible scroll anchor. Call
`finish_collections()` after the frame's placements to release input for
omitted mounts, or hide an individual mount explicitly.

For a tree, give the provider rows to `CollectionTree` with a parent ID for
each child. Both `CollectionTree` and web `autoTree` require unique nonempty
row IDs, existing parents and no cycles, even in collapsed branches.
The projection keeps sibling order and includes the ancestors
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

## Workbench data views

The headless `model` component provides polygon geometry in `polygon2d.hpp`,
`TableModel` and `TableSnapshot` in `table.hpp`, `JobsSnapshot` in
`jobs_view.hpp`, `DialogState` and `DialogResponse` in `dialog.hpp`, and the
camera, layer, tile and vector types in `viewport2d_model.hpp`. In a shared UI
configuration, use `UiViewKind::Table`, `UiViewKind::Jobs`, or
`UiViewKind::Viewport2D` from `ui_config.hpp` to describe a view.

The native workbench provides `TableView`, `JobsViewPane`, `DialogOverlay`,
and `ContextMenu` through `table_view.hpp`, `jobs_view_pane.hpp`,
`dialog_overlay.hpp`, and `context_menu.hpp`. The web counterparts are
`TableView`, `JobsView`, `DialogModal`, and `ContextMenu` under
`web/src/workbench/views`. Hosts own the view data and handle user actions.

A submitted dialog waits for the host to close it or publish a new revision.
After five seconds without a response, the user can retry or cancel without
losing the draft. A timeout never submits an action automatically. Keep the
dialog ID and revision together when acknowledging a response so a late
reply cannot dismiss a newer prompt.

To mount a native table without managing an RmlUi element, construct a
[`TablePane`](../../core/workbench/include/rmlui_visual/table_pane.hpp) with the
`Workbench`, a `TableView::Interaction` callback and an action ID callback.
Call `place()` with the pane bounds and framebuffer scale, `set_visible(true)`
to show it, and `update(snapshot, label, empty_message)` for each new page.
Advance the snapshot revision when changing data or sources. Forward input
including outside presses and releases to `input()`; use `caret()` for text
input positioning.

`set_toolbar(sources, actions, summary)` takes two lists of `ActionBarItem`.
Give each item a unique ID, mark the active source `selected` and supply a
reason for disabled commands. On Web, contribute actions at
`table.<viewId>.sources` and `table.<viewId>.actions` using the configured
view ID, not its data binding. Mark the active choice `checked`. Omit both
lists to keep the plain table. A companion collection for the view supplies
the count label, a `Ready` message for the summary or an `Empty` message for
an unfiltered empty table. A filter with no matches still offers Clear.

Hosts choose the source, query and selection. Keep the companion collection's
`primaryId` in sync with the displayed page. Table actions use the view,
collection scope and full primary row ID as their context. Give each source
change a fresh opaque scope and recheck the target on invocation. The browser
also sends that scope with row and query input when available. Reject stale
scopes in `on_table_interaction`; `WebTableInteraction::scope` is empty for
unscoped tables and older clients.

In a table, Left and Right scroll across columns. Ctrl+Left and Ctrl+Right
jump to the first and last columns. On a column header, Left and Right
instead resize the column; hold Shift for finer steps or press Home to
restore its width. The row count stays visible while you resize.

The 2D viewport displays tiled image pyramids and vector overlays. The native
module in `modules/viewport2d` uses Dawn, and `web/src/modules/viewport2d`
uses WebGL2. Both use the shared viewport state and tile coordinates.

For a caption, set `Viewport2DVectorItem::label` and give `label_anchor`
(`labelAnchor` on the wire) a point in world coordinates. Without the anchor,
the label remains metadata. Native and web `Viewport2DView` display literal
text without intercepting input. They give selected items priority, skip
offscreen anchors and collisions, and show at most 128 captions. A custom
native surface can use `Viewport2DLabelLayout::place()` with projected
view-local points, selected items first, to reserve the same caption boxes.

A whole-layer preview can fill areas waiting for detail tiles, even when
the inset navigator is hidden. The web client uses `overview_tile_url_template`
for one RGBA8 image at level, x and y zero. Without a URL it can assemble a
bounded preview from the pyramid. Set `overview_source_pixel_limit` to cap
the source read before downsampling (default 4,194,304 pixels). A preview
must match the layer revision and Z/T plane; advance the revision when
replacing image content or changing its display transform.

If no preview fits the limit, a full-image view can present its first
visible tiles together instead. This uses only tiles needed for display.
A failed request or a set too large for the cache must not block the
remaining tiles. When a hidden browser pane reopens, it can show tiles it
already decoded while retrying failed requests.

For Dawn, use `Viewport2DRenderer::set_overview_callback` to return an
already available full-layer RGBA8 tile or null. The lookup runs on the
render thread; do not read an image or wait for a worker there.

## Accessibility

For keyboard navigation, help, readable messages and optional audio cues,
see [Using the workbench in Studio and Web](WEB_AND_BRIDGE.md#using-the-workbench-in-studio-and-web).
Web uses the browser's accessibility tree. The native workbench publishes
controls through Windows UI Automation, AppKit accessibility on macOS or
the ATK bridge to AT-SPI on Linux. For the Linux bridge, install `pkg-config`
and the development files for `atk` and `atk-bridge-2.0` (both 2.36 or later)
before configuring. Without them the workbench builds without AT-SPI;
`-DRMLUI_VISUAL_REQUIRE_ATK=ON` makes these dependencies mandatory.

Drain `take_accessibility_requests()` after `update()`, before dispatching
retained commands, and call `publish_accessibility()` after placing and
updating the frame's controls. The framework handles its own buttons, tabs,
collections and Quick Pick. The returned requests target application-owned
controls supplied in an `AccessibilityFrame`. Use stable `host/` IDs, with
the current document or view identity when a control can change targets.
Submit parents before their children and route requests through the existing
application actions. The open Quick Pick exposes its own dialog, field and
choices while it owns input. A canvas publishes its items as host controls
(see [Canvas](CANVAS_AND_MODULES.md#canvas)).

The Notes example includes a Windows `workbench_notes_accessibility_check`
target. With the example's Command Palette open, pass its process ID to the
check. It uses the Windows client API to read and edit the search field,
invoke a command and verify that an old result cannot invoke it again.

## Local UI extensions

An `Extensions` session loads `*.rvis.json` packages from the absolute
directory supplied by the host. Each package owns a named container, one or
more views, and commands. The
[Session Checklist](../../examples/notes/extensions/org.rmlui-visual.session-checklist.rvis.json)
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
default shortcuts. [Document Tools](../../examples/notes/extensions/org.rmlui-visual.document-tools.rvis.json)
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
its saved layers. Attach that model with `use_settings()`. With a
`SettingsStore`, pass the definitions to `define()` and `store.settings()` to
`use_settings()`, and call `define()` again after a package change. The setting
IDs are `extension.<package-id>.<local-id>`. The default shortcut accepts F1–F24
or a letter or digit with Ctrl, Alt or Super. Write modifiers in
Ctrl, Alt, Shift, Super order. Use `reserve_shortcuts()` for host bindings and
`invoke_shortcut()` with the active view when keyboard input is available.
Host bindings take priority. Conflicting active package defaults are suppressed
until the conflict clears. The menu and palette use the same effective label
and action availability as keyboard dispatch.

Version 8 accepts the setting rows of an [application](#settings-panel), with a
local ID and with the package title as the default section. A condition compares
a checkbox with `true` or `false`.

Version 7 adds `container.activityIcon`, a Material Symbols name such as `description`, for a primary sidebar.
Set `container.activityGroup` to place its button in a named activity group.
`activity_destinations()` returns the icon as the glyph `$(description)`. The library validates the name when it loads the
manifest. An unknown name, or an icon on a container outside the primary sidebar, appears as a manifest error in
`installed()`. `icon_codepoint()` in
`<rmlui_visual/icon_names.hpp>` looks names up without linking the workbench. Status items and Quick Pick rows render tokens as icons, so their accessible
names drop them: `$(check) Ready` reads as "Ready", and an icon-only status item takes its description. `\$(name)`
displays the literal `$(name)`.
Versions 1-6 load unchanged.

Version 6 allows a package to implement a live collection in a native module.
The [Draft Index](../../examples/notes/extensions/org.rmlui-visual.draft-index.rvis.json)
declares its source and local context under `nativeProvider`. It binds its
view and editor command to a module action through `providerAction`. The
module also supplies the draft row menu. Conditions on that view and its
commands can use `provider.<key>` with a Boolean or a declared choice. The
workbench reads the current values when presenting and invoking an action.

Use [provider_plugin.h](../../core/extensions/include/rmlui_visual/provider_plugin.h) to build a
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

Use `ExtensionManager` for a retained package browser. To offer local
catalogs, call `set_catalogs({{absolute_folder, public_label}})`. **Discover**
lists the folder's top-level `.rvis.json` manifests without activating their
providers. **Updates** shows applicable updates. Search by package or
contribution, then select a result to review its source, version, views,
commands, settings and compatibility before choosing **Install** or **Update**.
Use **Refresh** after changing a catalog; a changed manifest needs a fresh
preview. A catalog can be maintained in an externally synchronized folder.
Browsing does not install packages or download code.

**Installed** shows the installed version, rollback target and diagnostics. Call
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

Run Notes with `--extensions <writable-directory>` after the font filename.
The Notes catalog includes its examples. Repeat `--extension-catalog <folder>`
to add other sources. In **Manage UI Extensions → Discover**, install
**Session Checklist** or **Draft Index**, then run **Open Session Checklist**
or **Open Draft Index** from the Command Palette. Right-click a draft and
choose **Open draft**. To install from outside the catalogs, choose
**Install or update UI extension** and enter the full manifest path.
