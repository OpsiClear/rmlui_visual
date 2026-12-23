# rmlui_visual

`rmlui_visual` is a cross-platform UI framework for desktop (C++17 / RmlUi) and
browser (`@rmlui/visual`) applications. Any application using `rmlui_visual`
must build its UI on the framework's public shell, controls, collections,
settings, localization, theming, user-story guide, and viewport components
rather than implementing custom chrome or duplicate widgets.

Its VS Code-inspired layout provides a title bar, menu bar, left activity rail
with bottom utilities, primary/secondary sidebars, grouped toolbars, editor
tabs/splits, panel, and status bar. Hosts supply domain data, projections,
commands, and view content around these framework-owned regions.

## Build apps on the UI framework

The framework owns shell layout, chrome, control states, focus and keyboard
navigation, accessibility semantics, design tokens/themes/icons, settings and
portable profiles, display-language switching, user-story recording/guidance,
collections, dialogs, and standard viewports. The host owns its domain data,
commands, availability rules, layout defaults, and business logic.

- **Desktop (C++17 / RmlUi):** load a shared manifest with
  `load_workbench_manifest_file()` / `load_workbench_manifest_json()`
  (`<rmlui_visual/workbench_manifest.hpp>`), bind with
  `WorkbenchRegistration`, `Workbench`, and `WorkbenchController`
  (`<rmlui_visual/workbench.hpp>`), mount content panes with `RmlPanes`, and
  place `Workbench::theme_stylesheet()` first in every host RML document.
- **Browser (`@rmlui/visual`):** write a thin adapter importing only from
  `@rmlui/visual` and relative `.json` files, mount with `mountWorkbench()` /
  `createWorkbenchController()`, and bundle with `buildWorkbench()` from
  `web/sdk.mjs`.

Host applications must not include private headers, import `web/src/`, fork
framework types or chrome, override framework-owned tab/navigation/tool-state
styles or theme roles, redefine reserved settings, or hand-edit generated
`workbench.js` / `workbench.css` bundles.

See [Using the UI framework](docs/USING_THE_UI_FRAMEWORK.md) for the complete
primitive table and checklist, and
[feature ownership contract](specs/feature_ownership.json) for the canonical
boundary specification. Enforce it against any consuming app with:

```sh
python tools/contracts/check_ui_ownership.py --host /path/to/app \
  --host-source <cpp_dir> --web-adapter <entry.tsx> --web-bundle <out_dir>
```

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

[The standalone agent host](tests/installed_agent) also builds against the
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

The desktop workbench and web client use SheenBidi for bidirectional layout,
HarfBuzz for shaping and FreeType for glyph coverage. Register matching font files, weights and fallback order
in both clients. The browser keeps semantic labels and native editing and
selection; the workbench paints static labels from WebAssembly.
For italic text such as a preview tab, the native workbench prefers an
italic face and otherwise slants the regular face without changing its
advance. A preview title stays readable with a regular-only host font.

The browser bundle includes the compiled engine. After changing the engine
or its pinned dependencies, run `uv run tools/typography/build_wasm.py`.
Build `text_engine_test` and run `ctest -R text_engine_parity` with Deno on
`PATH` to compare native and WebAssembly text metrics and pixels. This checks
the text engine independently of window layout and GPU compositing.

### Control states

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

### User stories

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

### Panel geometry and input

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

### Embedding the browser workbench

Use `buildWorkbench` from `web/sdk.mjs` to bundle a host entry for the browser.
In that entry, import `mountWorkbench` and `createNodeGraphViewport` from
`@rmlui/visual`. This is the UI entry; the headless client does not load Solid
or install a renderer. Supply the UI configuration, layout preferences and
command bindings to the workbench. Map view IDs to content elements instead
of addressing the shell's internal DOM or CSS. Supply graph geometry, labels,
styles and selection callbacks to the viewport; it handles fitting, panning,
zooming, picking and drawing. Dispose mounted views when the host closes.

`confirm({ title, message, action, destructive })` asks a question in the
workbench's own dialog and resolves to `true` for the action, or `false` for
Cancel and Escape. `announce(text)` has screen readers say a text without
moving the focus.

If your app has a companion view instead of a document picker, set
`layout.splitEditorActions` to `{ "right": "compare.right", "down": "compare.down" }`
and contribute those commands. Have each command call
`openEditor("comparison", { beside: "document", direction })` with your view
IDs and `"right"` or `"down"`. This reuses the companion instead of opening
an empty group. Omit the mapping for standard document splits.

For an authored timeline edge, set `route: "timeline"` on that edge
(`GraphEdgeStyle::TimelineStep` on desktop). A scene can contain both
timeline and ordinary routes. Moving a group preserves internal bends and
moves only the attached endpoint of a crossing timeline edge. An unrelated
orthogonal route is recalculated if blocked at the drop position, not just
because the pointer passed over it.

### Settings panel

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

### Display language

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

### Framework preferences and host layout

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

[Feature ownership](specs/feature_ownership.json) separates reusable behavior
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

Desktop and web support VS Code **workbench color themes**. All 19 built-in
color themes from VS Code 1.148.0 are available offline. Choose **Color Theme**
in Settings or set `theme.builtin` in the UI configuration, for example
`{"schemaVersion": 1, "theme": {"builtin": "SolarizedDark"}}`. Portable
profiles use the preset ID, not the display label.

| Color Theme | Preset ID | `theme.builtin` / C++ `BuiltinTheme` |
| --- | --- | --- |
| Dark 2026 | `dark-2026` | `Dark2026` |
| Light 2026 | `light-2026` | `Light2026` |
| Dark High Contrast | `high-contrast-dark` | `HighContrastDark` |
| Light High Contrast | `high-contrast-light` | `HighContrastLight` |
| Dark+ | `dark-plus` | `DarkPlus` |
| Light+ | `light-plus` | `LightPlus` |
| Dark Modern | `dark-modern` | `DarkModern` |
| Light Modern | `light-modern` | `LightModern` |
| Dark (Visual Studio) | `visual-studio-dark` | `VisualStudioDark` |
| Light (Visual Studio) | `visual-studio-light` | `VisualStudioLight` |
| Abyss | `abyss` | `Abyss` |
| Kimbie Dark | `kimbie-dark` | `KimbieDark` |
| Monokai | `monokai` | `Monokai` |
| Monokai Dimmed | `monokai-dimmed` | `MonokaiDimmed` |
| Quiet Light | `quiet-light` | `QuietLight` |
| Red | `red` | `Red` |
| Solarized Dark | `solarized-dark` | `SolarizedDark` |
| Solarized Light | `solarized-light` | `SolarizedLight` |
| Tomorrow Night Blue | `tomorrow-night-blue` | `TomorrowNightBlue` |

In C++, include `<rmlui_visual/color_theme.hpp>`. Enumerate
`builtin_color_themes()` for each preset's `id`, `label` and `theme`, or
look up a preset with `find_builtin_color_theme("solarized-dark")`. It returns
`std::nullopt` for an unknown ID. `builtin_color_theme()` takes the enum and
returns the corresponding `ColorTheme`. Pass a shared pointer to a theme to
`set_color_theme()`. Passing null restores Dark 2026, or Light 2026 when
`Frame::light` is set.

In an embedded browser workbench, import `VSCODE_BUILTIN_THEMES` from
`@rmlui/visual`. Use `Object.values(VSCODE_BUILTIN_THEMES)` for records with
`preset`, `builtin`, `label`, `type` and `colors`. On the result of
`mountWorkbench`, call `showColorThemePicker()` to let the user choose or
`setBuiltinColorTheme("solarized-dark")` to select by preset ID. Use
`onThemeChange(mode, name)` to refresh host drawings even when switching
between two dark themes.

The `colors` object controls workbench surfaces such as the activity bar,
tabs, lists, buttons and editor background. See the [supported color IDs](tools/vscode_themes/color_ids.txt).
`vscode_color_registry()` includes their defaults and dependencies. Each ID
resolves to the customization first, then the theme color, then the registry
default for the theme's type. The workbench does not apply syntax or semantic
token rules (`tokenColors`, `semanticTokenColors`), file or product icon
themes, or extension code.

#### Loading a custom color theme

Use a VS Code JSON or JSONC theme file. Comments and trailing commas are
allowed. Use `#RGB`, `#RGBA`, `#RRGGBB` or `#RRGGBBAA` for colors. Each
`include` is relative to the file that names it. The parent loads first;
a child color overrides it and `"default"` removes an inherited value.
For example:

```jsonc
{
  "include": "./base.json",
  "colors": {
    "activityBar.background": "#172840",
    "sideBar.background": "default"
  }
}
```

In a native or standalone web UI configuration, set `theme.path` relative to
the configuration file and `theme.type` to `dark`, `light`, `hc` or `hcLight`.
Use `theme.inlineColors` to override file colors and `theme.colorCustomizations`
for user overrides. On the web, `fetchVSCodeThemeWithIncludes(url)` from
`@rmlui/visual` loads a theme and its parents. Use `parseThemeJson(text)` or
`loadVSCodeThemeFromFile(file)` for a self-contained theme; a single browser
file selection does not grant access to adjacent files.

In C++, `load_color_theme()` from `<rmlui_visual/color_theme_loader.hpp>`
takes the type and label from the caller. Missing files and include cycles
produce an `error` instead of a partial theme. Invalid color strings appear
in `diagnostics` and draw red.

```cpp
auto loaded = load_color_theme(path, ColorThemeType::Dark, "My Theme");
if (loaded.theme)
    workbench.set_color_theme(std::make_shared<const ColorTheme>(std::move(*loaded.theme)));
```

For a trusted, unpacked extension, pass the folder containing `package.json`
to `read_theme_extension()`. Choose an entry from `contributes.themes` and
pass its `file`, `type` and `label` to `load_color_theme()`. The reader maps
`uiTheme` to `ColorThemeType`: `vs` is light, `vs-dark` dark, `hc-black`
high-contrast dark and `hc-light` high-contrast light. It does not download
extensions or unpack `.vsix` archives. File and include paths are not confined
to the extension directory.

#### Color overrides and host drawing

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
| `list.hoverForeground` | `menu.foreground` |
| `quickInputList.focusForeground` | `quickInput.foreground` |
| `menu.border` | `editorWidget.border` |
| `menu.selectionForeground` | `menu.foreground` |
| `menu.selectionBorder` (keyboard focus) | `focusBorder` |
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
sheet followed by the icon rule, which draws `$(name)` glyphs in `.icon`
elements and centers the glyph of a `button.has-icon`. Put it first in the
host's own documents and replace it there after such a change, so their
glyphs and colors follow the theme.

The body classes follow the theme type: `vs` for light, `vs-dark` for dark,
`hc-black` for high-contrast dark and `hc-light` for high-contrast light. The
light type also sets `light`, and both high-contrast types set `contrast`.
`theme_type()` returns the active theme's `ColorThemeType`. Put the same class
on the body of each host document, so its sheets can scope rules by the theme
type as the workbench's do; the studio sets it on its content document after
each theme change.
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

A collection row can start with an icon instead of a color swatch. Set
`CollectionRow::icon`, and say in `icon_label` what the icon means if the
row's text does not. Screen readers and the tooltip use that label. The fields
are `icon` and `iconLabel` in the browser. Set `separated` on a row that
starts a new part of the list, to put a line and a little space above it.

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

With a workbench manifest, a menu on the surface `menubar.help` also lists the
Command Palette, and in the browser Accessibility Help, below the host's items.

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
New tokens cover window headers (`--size-header`, `--line-header`), view titles
(`--size-view-header`, `--line-view-header`), inputs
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

- Each region has one 32 dp title row, and its view options open as a menu in
  the Quick Pick. A host that places view headers must route Quick Pick input
  and render the Quick Pick (see
  [View and command contributions](#view-and-command-contributions)).
- `ActivityBarPosition::Top` and `Bottom` reserve a horizontal strip. With
  `HorizontalActivityBarMode::InlineHeader`, both use icon tabs in the primary
  side bar's title row instead. `PanelPosition::Top` supports the same
  horizontal alignments as `Bottom`.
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
  use either name. A content document gets these rules from
  `theme_stylesheet()` (see
  [Migrating from earlier releases](#migrating-from-earlier-releases)).
- `OperatorRegistry` places Undo and Redo on the `menubar.edit` surface as
  well as on `palette`. A host that builds its Edit menu from that surface and
  also lists them by hand shows them twice.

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
or the Command Palette (see [Using the workbench in Studio and Web](#using-the-workbench-in-studio-and-web)).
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

## Accessibility

For keyboard navigation, help, readable messages and optional audio cues,
see [Using the workbench in Studio and Web](#using-the-workbench-in-studio-and-web).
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
(see [Canvas](#canvas)).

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

## Migrating from earlier releases

These changes can affect a host that worked with an earlier release. See
[Embed in an application](#embed-in-an-application) for the installed components.

**Installed targets.**
- `WorkbenchController::register_view()` with `ViewArea::Editor` no longer
  creates an editor-area container in `ViewLayout`. Such a view shows only
  through `place_editors()` (see [Editor-area views](#editor-area-views)).
- `Workbench::render()` and `render_quick_pick()` update their contexts before
  drawing, so a restyle made after the placements shows in the same frame.
- `PropertyKind` in `rmlui_visual/property_panel.hpp` gains `Vector`, `Color`
  and `Time`. A `switch` over `PropertyKind` without a `default` no longer
  covers every value: compilers warn under `/W4` or `-Wswitch`, and such a
  field falls to the host's fallback. Add the cases (see
  [Modules](#modules) for each kind's draft and value).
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
  it is false (see [Running operators](#running-operators)).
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
  [Modules](#modules) gives, and draw another frame while any returns true.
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
  [Settings panel](#settings-panel) now belong to the framework. `Settings`
  throws `std::invalid_argument` for a definition of one of them with another
  default or other choices. Take the rows from `framework_settings()` instead.
- `SettingScope` gains `Session`. Add the case to an exhaustive `switch`.
- `Settings::restore()` keeps the saved values of settings that the host does
  not define, where it dropped them. `restore_valid()` also takes a payload with
  invalid values, keeps the others and returns the IDs of the invalid ones.
- Portable profiles can hold `language` and `previousTheme`. An earlier release
  refuses such a file.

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
[`TablePane`](core/workbench/include/rmlui_visual/table_pane.hpp) with the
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

## Web frontend and bridge

The [SolidJS frontend](web/) supports four deployment modes.

1. **Default Native.** `RMLUI_VISUAL_BUILD_WEB_BRIDGE=OFF` is the CMake
   default. The native workbench has no dependency on the web frontend, Deno,
   Python, or bridge networking.
2. **Standalone Web.** Serve the static `web/build/` directory over HTTP and
   open it with `?standalone=1` or `?mode=standalone` for the bundled default
   configuration, or `?config=<url>` for a custom configuration.
3. **Headless Backend + Web.** Configure with
   `-DRMLUI_VISUAL_BUILD_WORKBENCH=OFF -DRMLUI_VISUAL_BUILD_WEB_BRIDGE=ON` and
   build the `rmlui_visual_web_bridge_headless` target with examples enabled
   (`-DRMLUI_VISUAL_BUILD_EXAMPLE=ON`). Run the executable from the repository
   root, then open `http://127.0.0.1:8080/`.

   ```sh
   rmlui_visual_web_bridge_headless --host 127.0.0.1 --port 8080 --static-dir web/build --config examples/ui_config/studio_workbench.json
   ```

   The headless executable also accepts `--print-port` to report the bound port
   and `--max-seconds <seconds>` to limit the run time.
4. **Hybrid Native + Browser Mirror.** Configure with
   `-DRMLUI_VISUAL_BUILD_WORKBENCH=ON -DRMLUI_VISUAL_BUILD_WEB_BRIDGE=ON` and
   build `rmlui_visual_example` or `rmlui_visual_studio` (when
   `-DRMLUI_VISUAL_BUILD_STUDIO=ON`) with examples enabled. Run
   `rmlui_visual_example <font> --web-bridge <port> --web-static web/build` or
   `rmlui_visual_studio <font> --web-bridge <port> --web-static web/build` and
   open the bridge URL in a browser to mirror and drive the live workbench,
   3D scene, selection, inspector properties, and timeline transport.
   Both toolbars offer Add Cube, Undo and Redo. The viewport starts in
   Select mode. With it focused, use `W` to translate, `E` to rotate,
   `R` to scale and Escape to return to Select. Press `B` and drag to
   select a region. **More Actions → Viewport Tools** groups the transform
   modes, grid and axes, orbit origin, camera reset, PNG export and rendering
   statistics. Changing the camera or guides affects only that view, not the
   document or the other client. PNG export saves the current viewport,
   without the surrounding workbench.
   Choose **View → Timeline** to reopen the dockable timeline panel.
   The Timeline groups clips by track and keys by object and property.
   Drag a clip to move it, drag either edge to trim it, or select a key to
   edit its value and interpolation. The playhead offers quick edit and
   delete actions only when the key is unambiguous. Timeline selection is
   separate from the objects selected in the viewport.
   **File → New** asks about unsaved changes in the client that requested it.
   The browser cannot open paths on the host, overwrite its project files or
   exit the desktop application.
   `rmlui_visual_studio` also accepts `--web-host <address>`, `--print-port`,
   `--offscreen`, and `--max-seconds <seconds>`.

A named `viewport3d` view contributed as an open **Editor** gives the
browser canvas its own tab and group controls. A scene supplied without
an editor contribution still opens as a single canvas without a tab strip.
Neither case requires mounting a second canvas.

### Using the workbench in Studio and Web

**Find a command or document.** Use the command center, `Ctrl+P` for
**Quick Open** or `Ctrl+Shift+P` for the **Command Palette**. If the browser
reserves a shortcut, use the buttons or **View** menu. In Quick Open, type
`?` and press Enter on a provider, or start the query with its prefix:

| Prefix | Search |
| --- | --- |
| None | Recent and open editors, plus the host's document gallery when provided |
| `>` | Commands, including their shortcuts and reasons they are unavailable |
| `@` | Objects in the active document (`Ctrl+Shift+O`) |
| `#` | Workspace views and searchable items (`Ctrl+T`) |
| `:` | A location such as `:120, 80` (`Ctrl+Alt+G`) |

Studio targets the viewport's X and Y coordinates. On Web, the connected
host determines which searches are available. Where offered, `Ctrl+Space`
marks documents across searches, Enter opens the selection and `Ctrl+Enter`
opens a result to the side. Up/Down moves through results; Escape cancels.

**Find a view.** Choose **View → Open View...** and search by name. Enter
reveals the view in its current location, even if its sidebar or panel was
closed. This works without a host search provider. The Command Palette
shows recently used commands first until you start typing. Use **Clear
Command History** to forget those choices.

**Navigate and arrange the workbench.** `F6` and `Shift+F6` cycle through
visible regions. Tab between controls, use arrows along the Activity Bar or
Status Bar, and press Enter to activate. Opening a view from the Activity Bar
moves the focus to where you left that view. `Ctrl+B` toggles the primary
sidebar, `Ctrl+Alt+B` the secondary sidebar, and `Ctrl+J` the panel.
When one of them closes while it has the keyboard focus, the active editor
takes it over.
**Maximize Panel** and **Restore Panel** keep the panel's previous size.
**Customize Layout** moves panels and hides bars. **Toggle Zen Mode**
(`Ctrl+Alt+Z`) hides surrounding controls until you leave with Escape. **Reset
Layout** restores the arrangement.
Hide individual actions with **Customize Toolbar** in Studio or **More
Actions** / **More tools** on Web. Use **Customize Status Bar** for status items.

**Move a view or a group.** On Web, drag a view tab or stack heading to move
that view. Drag an Activity Bar icon or multi-view container title to move
the group. If the title stands in for a single movable view, it moves that view.
A line marks an insertion point; a shaded region marks a dock. Escape
cancels the drag. For keyboard access, use **Move View** or **Move Focused
View** in the Command Palette. Hosts determine which destinations can display
each view. **Reset View Location** returns the view without resetting the
whole workspace. Editor tabs have their own split and window commands.

**Work with tabs.** Hold Ctrl and press Tab to cycle through recent editors;
add Shift to cycle backwards. `Alt+Left/Right` moves through editor history.
Ctrl-click to toggle individual tabs or Shift-click to select a range in
one group. On a focused tab, `Shift+F10`
opens actions for pinning, moving or closing tabs. `Alt+Shift+Left/Right`
reorders them; `Alt+Shift+Up/Down` moves them between groups. Choose pinned
tab sizing or a separate pinned row in Settings.

**Close to the Right**, **Close Saved** and **Close All** affect just the
target group and preserve pinned tabs. **Close Saved** also leaves modified
editors open. **Reopen Closed Editor** (`Ctrl+Shift+T`) brings back an
eligible closed tab, not discarded edits. If your browser reserves that
shortcut, use the Command Palette. A host that manages its own documents
controls whether they can be reopened.

A new preview can replace the group's previous clean preview. Try **Preview
a Copy of the Active Editor** in Studio. **Keep Open** (`Ctrl+Enter` on a
preview), pinning or editing keeps it from being replaced. Turn off **Enable
preview tabs** to open permanent tabs instead.

- Drag a tab to an edge or choose **Split Right** or **Split Down** from
  its menu. `Ctrl+1` through `Ctrl+9` focus groups; `Ctrl+Alt` plus an arrow
  focuses a neighbor. Lock a group to direct new tabs elsewhere or maximize
  it to hide the other groups temporarily.
- For a second view **inside** a tab, choose **Split in Group** in Studio or
  **Split Editor in Group** on Web. Use the corresponding **Join** command
  to return to one view. On Web, **Toggle Split Editor Layout** changes the
  split direction.
- Move or copy an editor or group into a **Floating Window**. Copy and
  in-tab split require editors that support multiple views. Close the window
  to return moved editors. On Web, allow pop-ups and choose **Try Again** if
  blocked. **Reopen Last Editor Window** restores an available layout.
  **Always on Top** requires Document Picture-in-Picture on Web and is
  unavailable in Studio on Wayland.

**Keyboard and accessibility.** `Alt+F1` opens **Accessibility Help** for
the focused region. `Alt+F2` opens **Accessible View** for hover text,
notifications and progress. To lock a hover and focus its actions, press
`Ctrl+Alt+H` in Studio or `Ctrl+F1` on Web. **Accessibility signals** opts
into progress and error sounds. **Show Notifications** in Studio and **Show
Notification Center** on Web reopen history. **Do Not Disturb** hides routine
pop-ups, not errors.

**Settings and shortcuts.** Open Settings with `Ctrl+,`. Changes apply at once,
including **Display language**. Search in everyday words such as “bigger” or
“dark mode”, in English or the display language, or with `@id:`. A changed
setting has a marker and a **Reset** button. The filter button beside the search
shows only those, like `@modified`. **Reset All** then resets every setting
shown, and **Undo** takes that back.
**Workspace** overrides **User** even after **Switch Profile**. Studio uses the
document folder or, for an untitled document, the startup folder. Web stores
preferences in the browser for the viewer path and server or standalone
configuration. In **Keyboard Shortcuts**, find a command or key, record the
combination and apply or save it. **Remove**
unbinds a shortcut; **Reset** restores the inherited binding. Web shortcut
edits belong to the active profile; Studio also offers Workspace bindings.

**Transfer profiles.** Mirroring a session does not sync settings. Export a
JSON file from **Profiles and Settings Sync** in Studio or **Settings Sync**
on Web. Import replaces all profiles, not just the active one. Back up both
versions before resolving a conflict. Transfers include the active profile,
portable User settings, built-in theme choices, shortcuts and hidden toolbar
and status items. Workspace overrides, custom theme files, host and extension
settings, installed extensions, projects and credentials stay local.

- In Studio, **Export Settings** needs a new absolute `.json` path. **Choose
  Sync File** connects a local or externally synced file for this session.
  Confirming an existing file loads its profiles. Local edits write
  automatically; **Sync Now** checks for outside changes. **Restore Previous
  Settings** is available after replacement until exit.
- On Web, use **Export User Data** and **Import User Data**. In a top-level
  window with file access, **Open Sync File** requests read/write access to
  an existing JSON file. Where folder access is supported, **Create Sync
  File** opens or creates `workbench-user-data.json` in the folder you choose.
  Review differences before replacing either copy. Closing the tab or
  changing workspace disconnects the file.

### Assistant

In Studio, open **View → Assistant** (`Ctrl+Shift+I`), choose a provider and
model, and sign in if needed. Try **“Use `numeric_statistics` to compute the
mean of 2, 3, 8 and 11.”** The mean is **6**. Enter sends, Shift+Enter
adds a line and Escape stops the run. To try an edit, ask **“Add a cube
named Probe.”** Review the tool and arguments, then **Approve** or **Reject**.
**Undo** reverses the last eligible assistant edit, not intervening work.
For shortcuts, type `/help`, `/new`, `/branch`, `/status`, `/login`, `/logout`
or `/undo` alone, without selection or attachments.

**Inspect a project.** Ask “Use `project_state` to describe the selection
and its parents.” Studio returns document revision and edit status, object
counts, up to 64 visible object IDs with types and hierarchy, up to 64
selected IDs, the active timeline and available camera state, not a project
file or arbitrary properties.

**Move and inspect the camera.** With a vision-capable model, try “Use
`control_viewport` to orbit 30 degrees horizontally, then `render_project`
to describe the selection.” Both tools target **Studio's active native
viewport**, even from a shared browser. Camera changes do not edit the
document or create an Undo step. An unavailable view cannot be used.

Studio sends one PNG, at most 1024 px on the long side. `render_project`
with `{}` includes selection tint; `{"overlays":false}` draws the scene
without it. Neither includes labels, menus or dialogs. The headless bridge
has no automatic renderer.

`project_state`, `control_viewport` and `render_project` ask separately by
default. **Rendering shares pixels with the provider.** Set a tool to **Ask**
to require review even when skipping permissions, or **Block** to prevent
its use. Attachments and renders together may total four PNG/JPEG images
and 8 MiB per turn.

**Find a command.** Ask “List the commands available for this selection.”
`list_commands` searches the live catalog of eligible workbench and extension
actions and declared operators. It accepts `query` and `offset`; use
`nextOffset` for another page. `run_command` takes an `id` from the latest
page **in the same turn** and optional `params` for a declared operator.
Invocations normally require review. Disabled, removed or replaced targets cannot run.
Opening a panel does not mean a job finished. This is not shell access or
a grant of file, network or provider permissions.

**Tool permissions.** While idle, open **Tool permissions** in the Assistant
header. Choose **Tool access** for the whole session:

- **Standard** (`standard`, initially): use each tool's rule. **Default**
  (`default`) follows registration: `numeric_statistics` runs immediately;
  document edits and custom callbacks ask by default.
- **Ask every time** (`ask`): review every call, even previously allowed
  tools. Blocked tools stay blocked.
- **Chat only** (`off`): advertise and run no tools. Changing modes preserves
  your individual rules.

Choose a **Tool** to see its source and effective permission. Set **Permission**
to **Default**, **Ask** (`ask`), **Allow for session** (`allow`) or **Block**
(`deny`). **Approve** and **Reject** decide one request. In **Standard**,
**Allow for session** on a request also permits future calls to that tool
without review. Neither `run_command` nor tools with mandatory host review
accept a session grant. Document and selection checks still apply.

Rules apply across conversations and connected clients, not future sessions.
Removing a tool drops its rule, even if the name is reused. **Reset permissions**
restores **Standard** and all registration defaults.

**Dangerously skip permissions** is disabled by default. When the host
offers it, choose it under **Tool access** and confirm **Enable without prompts**.
This skips ordinary approval for **current and future** eligible tools,
including `run_command` and SDK callbacks. They can edit documents or send
data to the provider without asking, across all conversations and clients.
Explicit **Ask** and **Block** rules, mandatory host review, command filters,
validation and limits still apply. It does not change the provider sandbox.

To opt in, pass **one** of these flags to Studio or the headless bridge:

- `--allow-dangerous-agent-access` starts in **Standard** and permits switching.
- `--dangerously-skip-permissions` starts with **Approvals skipped**, without
  a confirmation prompt.

Neither flag enables sharing or callback registration. The headless bridge
also requires `--agent` and a token. On a shared session, **any authenticated
chat client** can activate this mode if offered. To leave it, stop any active
run and choose **Restore approvals** for **Standard**, or choose another
mode. Existing **Allow for session** rules still apply in **Standard**.
Use **Reset permissions** to clear them too. The mode is not saved; startup
flags apply each time you launch.

**Set up one provider on the host.** Put Node.js 22.19 or later on `PATH`
and start `rmlui_visual_studio <font>` as usual. No agent flag is needed
for desktop use.

- **Codex** (`codex`): install the official `codex` CLI on `PATH` and sign
  in with ChatGPT in the Assistant. An API key is not a ChatGPT login.
- **Antigravity** (`antigravity`): install Google's official `agy` CLI
  1.5.30 or later on `PATH`. Sign in with Google through `agy acp`.
  Antigravity may retain conversations separately from Studio history, and
  signing out may affect other clients that share the OS keyring.
- **Pi** (`pi`): run `npm ci --ignore-scripts` beside the `main.mjs` your
  host uses: `core/session/agent` in a checkout, `share/rmlui_visual/agent`
  in the SDK or `rmlui_visual/agent_runtime` in the Python wheel.
  Set `RMLUI_VISUAL_PI_PROVIDER` to
  `openai` (default; ChatGPT sign-in or `OPENAI_API_KEY`), `google`
  (`GEMINI_API_KEY`) or `anthropic` (`ANTHROPIC_API_KEY`). Pi's ChatGPT
  sign-in is for local open-source hosts only, requires loopback port 1455
  and uses a separate account store from Codex and the Pi CLI. For Google
  account sign-in, use Antigravity instead of Pi.
- **Compatible** (`compatible`): run an OpenAI-compatible server with a
  tool-capable model. `RMLUI_VISUAL_AGENT_URL` defaults to
  `http://127.0.0.1:11434/v1`. Use HTTPS off loopback and set
  `RMLUI_VISUAL_AGENT_API_KEY` only if required.

**Privacy and sharing.** The provider receives conversation text, tool results,
rendered images and any selection or attachments you include. Image bytes
are not saved in Assistant history or replayed in later turns. The provider
may retain them separately. Studio saves **plaintext** history in
`%APPDATA%/rmlui_visual/studio.agent.json` or
`$XDG_CONFIG_HOME/rmlui_visual/studio.agent.json` (default `~/.config`).
Keep provider credentials out of prompts, browser settings and SDK calls.

Share only with a trusted local user: connected clients can read conversations,
send requests, approve changes and change tool permissions. For the browser
mirror, set `WEB_TOKEN` to a fresh random bridge token and run:

```sh
rmlui_visual_studio font.ttf --web-host 127.0.0.1 --web-bridge 8080 \
  --web-static web/build --agent --web-token "$WEB_TOKEN"
```

Open `http://127.0.0.1:8080/?token=<URL-encoded bridge token>` and use
**View → Assistant**. Keep that URL private. For SDK clients, the headless
bridge command above also accepts `--agent --web-token "$WEB_TOKEN"`.

**Embed the assistant.** In C++, enable it once on the host's `Session`.
Call `session.tick()` each turn of the host loop and read `agent.snapshot()`.
To share, set `SessionWebHooks::share_agent` and `WebBridgeOptions::auth_token`.

Pass optional host restrictions on the **first** `enable_agent()` call.
Here the host blocks `add_cube`, requires review for every remote SDK call
and limits command discovery and invocation to the `object.resize` operator
registered above.

```cpp
using namespace rmlui_visual;
AgentOptions options;
options.tool_policy = [](std::string_view name, std::string_view source) -> AgentToolPolicy {
    if (name == "add_cube") return AgentToolPolicy::Deny;
    if (source == "remote") return AgentToolPolicy::RequireApproval;
    return AgentToolPolicy::Inherit;
};
options.command_filter = [](const ActionPresentation& action) {
    return action.definition.id == "object.resize";
};
auto& agent = session.enable_agent(std::move(options));
agent.dispatch({"configure", "", "compatible"});
agent.dispatch({"send", "Use numeric_statistics to average 2, 3, 8 and 11."});
```

`tool_policy` covers built-ins and new registrations. `Inherit` keeps the
usual rules; session permissions cannot override `Deny` or waive
`RequireApproval`. `command_filter` narrows the command catalog, not
separately registered tools.

Set `options.dangerous_access` to `AgentDangerousAccess::Disabled` (default),
`AgentDangerousAccess::Available` (offer the choice) or
`AgentDangerousAccess::Enabled` (start without ordinary review). Embedded
Python uses `rv.Server(agent=rv.AgentOptions(dangerous_access="available"))`;
the corresponding values are `"disabled"`, `"available"` and `"enabled"`.
On an opted-in host, `agent.dispatch({"dangerouslySkipPermissions"})`
activates the mode while idle. Use `agent.dispatch({"resetPermissions"})`
to restore all defaults.

By default the assistant uses the session's document and command catalog.
**For an application-owned registry**, set `options.document_tools = false`
before enabling the assistant. Include `<rmlui_visual/agent_action_router.hpp>`
and construct `rmlui_visual::AgentActionRouter router(agent);` after the
`AgentSession` so the router is destroyed first. Call `router.begin_turn()`
before dispatching a new `send` while idle. In a valid frame of the desktop
or browser view that sent the request, call
`if (router.pending()) router.pump(actions, editor);` with its live registry
and editor context. The host must check the active document, selection and
command availability. The router exposes application commands, not OS automation.

Register individual `AgentTool` callbacks with `agent.register_tool()`; set
`always_ask` when a call must never run without review. To accept remote
registrations, also enable `SessionWebHooks::share_agent_tools`.

**Supply project state.** With document tools enabled, `agent_project_state(session)`
supplies the default summary for `project_state` (`{}`). To replace it or use
your own document, set `options.project_state` to a session-thread callback
returning a JSON object as a string (up to 64 KiB). Include only metadata
suitable for sharing with the model, such as camera state and layer visibility.

**Expose a host viewport.** Camera control and rendering are independent,
off by default and available even with `document_tools = false`. A 2D host
using `rmlui_visual::session` can set these options before `enable_agent()`:

```cpp
options.viewport = AgentViewportKind::Image2D;
options.render_project = true;
options.render_overlays = true;
```

`control_viewport` takes one action per call, for example
`{"action":"zoom","factor":2}`. Supply only the fields for that action:

- **Image2D and Scene3D:** `pan` moves content by `x`, `y` logical pixels
  (positive right, down; up to 1,000,000 per axis). `zoom` multiplies
  magnification about the view center by `factor` (0.01–100). `fit` fits
  the image at its current rotation or resets the scene camera.
- **Image2D:** `center` moves to absolute `x`, `y` without changing zoom.
  `frame` fits a rectangle given its top-left `x`, `y` and positive `width`,
  `height`. Use world coordinates inside the image, not screen pixels.
  The 2D helper preserves rotation and plane, and rejects views off the
  image or zoom outside 1e-6–1e6.
- **Scene3D:** `orbit` changes yaw and pitch by `x`, `y` degrees (±360 each).

In the session thread's frame loop, handle only authorized requests for
the original, still-active view. Here `camera` is the live `Viewport2DCamera`,
`width` and `height` are logical view dimensions, `bounds` is the image
extent and the host's `camera_json` serializes the resulting state:

```cpp
if (const AgentViewportCommand* pending = agent.pending_viewport_command()) {
    const auto command = *pending;
    try {
        camera = agent_viewport_camera(command, camera, width, height, bounds);
        agent.complete_viewport_command(command.call_id, camera_json(camera));
    } catch (const std::invalid_argument&) {
        agent.fail_viewport_command(command.call_id, "Invalid camera or bounds");
    }
}
```

For `AgentViewportKind::Scene3D`, apply the command with your scene camera
instead. Return a provider-safe JSON object (up to 64 KiB). Never retain the
borrowed pointer across session updates. If deferring work, recheck the
pending ID and view before applying it. Fail unavailable requests rather
than redirecting them to another view.

For a browser 2D viewport, publish `Viewport2DState::camera_epoch` from
the first frame. Increment it when the host overrides the camera, not when
echoing a user's `setCamera`. Current clients return `cameraEpoch` so the
host can discard input from before the override. Older clients omit it.

**Render the project surface, not the screen.** `render_project` alone
accepts only `{}`. With `render_overlays` enabled, `{}` and `{"overlays":true}`
include visible annotations and overlays; `{"overlays":false}` requests
the underlying view. Capture only for a nonempty `agent.pending_project_render()`
ID. Copy the ID and check `agent.project_render_overlays()` for that request.

For 2D, include `<rmlui_visual/viewport2d_overlay.hpp>`. When overlays
are requested, `Viewport2DOverlays overlays = snapshot_viewport2d_overlays(state);`
copies visible vectors from `Viewport2DState` with layer opacity applied
and IDs, labels and caption anchors removed. Add visible `Viewport2DRasterOverlay` masks to
`overlays.rasters` (set `above_vectors` to draw a mask on top), then call
`composite_viewport2d_overlays(rgba, w, h, output_camera, overlays, pixel_scale)`.
Use a separate, tightly packed, top-down straight RGBA8 output buffer.
Match the camera to the output crop and resolution; `pixel_scale` scales
stroke widths and point radii. Exclude labels and UI. The workbench's
`<rmlui_visual/viewport_image.hpp>` provides
`encode_viewport_png(rgba, w, h, bottom_up)`.

Recheck the call ID, document, selection, camera and layers before returning
pixels. On the session thread, send PNG or JPEG bytes with
`agent.complete_project_render(id, encode_agent_image(bytes))` or call
`agent.fail_project_render(id, reason)` if the view is stale or unavailable.

**Embedded Python.** Use
`rv.AgentOptions(viewport="image2d", render_project=True, render_overlays=True)`.
`viewport` also accepts `"scene3d"` and `"none"` (default).
`agent.pending_viewport_command()` returns an `rv.AgentViewportCommand` or
`None`. Pass its `call_id` and a state dictionary to `agent.complete_viewport_command()`
or its `call_id` and a reason to `agent.fail_viewport_command()`.
Use `agent.project_render_overlays()` with `agent.pending_project_render()`.
Remote clients can request and review tools, not fulfill host camera or
render requests.

In Python, use `serve=True, share_agent=True, auth_token=token` as additional
`Server` arguments only for sharing. The local example waits for a result or
an approval request:

```python
import rmlui_visual as rv

with rv.Server(agent=True) as server:
    agent = server.agent
    agent.configure("compatible", model="")
    agent.send("Use numeric_statistics to average 2, 3, 8 and 11.", selection=False, images=())
    state = agent.snapshot()
    while state and state["phase"] == "running":
        state = agent.wait_for_update(state["revision"], timeout=5.0)
    print(state if state else "No update within five seconds")
```

To use Pi without modifying the Python installation, copy the entire
`rmlui_visual/agent_runtime` directory to a writable location and run
`npm ci --ignore-scripts` there. Replace `agent=True` above with
`agent=rv.AgentOptions(runtime="/absolute/path/to/agent_runtime/main.mjs")`
and configure `"pi"`.

On a connected [TypeScript client](web/src/sdk/), `snapshot()` returns
`null` until the host shares the assistant. Unsubscribe when the view closes.

```ts
const agent = client.agent;
const unsubscribe = agent.subscribe((state) => console.log(state?.phase, state?.messages));
if (agent.snapshot()?.phase === "idle") {
  agent.configure("compatible", "");
  agent.send("Use numeric_statistics to average 2, 3, 8 and 11.", { selection: false, images: [] });
}
```

Both SDKs accept PNG/JPEG data URLs in `images`. For pending requests, review
the name and arguments in `approval` before passing its `id` to
`agent.approve(id)`, `agent.reject(id)` or the session grant below.

**Control access from an SDK.** Read `agent.snapshot()` for `access` and the
live `tools` list, including each tool's `source`, `rule`, `effective` and
`alwaysAsk`. Older hosts omit both fields and do not support these controls.
Use the tool **name** in either SDK; a raw `permission` command instead
takes the current registration's `id` in `tool`.

| Action | Python | TypeScript |
| --- | --- | --- |
| Ask on every call | `agent.set_access("ask")` | `agent.setAccess("ask")` |
| Skip ordinary review | `agent.dangerously_skip_permissions()` | `agent.dangerouslySkipPermissions()` |
| Restore Standard | `agent.set_access("standard")` | `agent.setAccess("standard")` |
| Block one tool | `agent.set_tool_permission("run_command", "deny")` | `agent.setToolPermission("run_command", "deny")` |
| Allow a reviewed request and future calls | `agent.allow_for_session(id)` | `agent.allowForSession(id)` |
| Restore defaults | `agent.reset_permissions()` | `agent.resetPermissions()` |

Only request skipped review while idle with `dangerousAvailable: true`.
The dedicated methods activate it directly; `"dangerous"` is a snapshot
value, not a valid argument to `set_access` or `setAccess`. Check `effective`
for actual behavior: `alwaysAsk` prevents a session grant but `run_command`
can still run without a prompt in this mode. For remote commands, observe the
host's reply with `agent.wait_for_update(previous_snapshot)` in Python or
`agent.subscribe(...)` in TypeScript before relying on a change.

**Register a callback.** Embedded Python needs only `agent=True`. To let
trusted remote clients register tools, add `--agent-tools` to the authenticated
`--agent` command above, or add `share_agent_tools=True` to the Python
`Server` sharing options. Sharing the assistant alone does not enable this.

Use `agent = server.agent` inside the Python example above, or
`agent = client.agent` on a connected remote Python client. Register before
sending a request:

```python
def count_chars(args):
    text = args.get("text")
    if not isinstance(text, str):
        raise ValueError("Expected text")
    return {"count": len(text)}

unregister = agent.register_tool(
    "count_chars", "Count Unicode code points in text",
    {"type": "object", "properties": {"text": {"type": "string"}}, "required": ["text"]},
    count_chars,
)
```

Equivalently, in TypeScript:

```ts
const unregister = await client.agent.registerTool({
  name: "count_chars",
  description: "Count Unicode code points in text",
  schema: { type: "object", properties: { text: { type: "string" } }, required: ["text"] },
  execute({ text }, signal) {
    signal.throwIfAborted();
    if (typeof text !== "string") throw new TypeError("Expected text");
    return { count: [...text].length };
  },
});
```

Try “Use `count_chars` to count the characters in Studio.” Validate arguments
in the callback; the schema guides the model. Return text or finite JSON data.
Use `approval=False` or `approval: false` only for trusted read-only tools:
this changes the registration default, not the session policy. **Undo** does
not automatically reverse remote or external side effects.

A session supports 64 tools including built-ins and 32 calls per run. Use
a unique name of 1–64 ASCII letters, digits, underscores or hyphens. Keep
descriptions within 4 KiB, schemas and results within 64 KiB each, and
arguments within 64 KiB for calls that may require review.

Call `unregister()` in Python or `await unregister()` in TypeScript when
finished. Embedded callbacks run synchronously on the session thread. Remote
callbacks run on the registering client and have up to 120 seconds to respond.
Disconnecting removes remote tools; register again after reconnecting.

### Bridge configuration and view data

The native [`ui_config.hpp`](core/extensions/include/rmlui_visual/ui_config.hpp)
API and `web/` share a JSON configuration with `"schemaVersion": 1`. See the
[UI configuration schema](web/src/protocol/config/uiConfigSchema.ts) and the
[Studio Workbench fixture](examples/ui_config/studio_workbench.json).

Use `WebBridge::sync_layout()` after native dock changes to share only a
changed layout, or `publish_layout()` to force a snapshot. Clients can tag
`WorkbenchLayoutUpdateMessage` dock edits with a nonempty string `requestId`;
only the sender gets that ID back in `LayoutSnapshotMessage`, not peers or
replays.

On the host thread, call `WebBridge::publish_table`, `publish_jobs`,
`publish_dialog`, and `publish_viewport2d` with the corresponding headless
snapshots or state. Use `remove_table` and `clear_dialog` to clear those views,
and `invalidate_viewport2d(view_id, layer_id, revision, dirty_world_bounds)`
to invalidate a layer, optionally within world-space bounds. The SDKs track
`TableSnapshotMessage`, `JobsSnapshotMessage`, `DialogStateMessage`,
`Viewport2DStateMessage`, and `Viewport2DInvalidateMessage` as view state.

If your C++ host broadcasts pre-encoded MessagePack messages, update calls
to `WebBridge::broadcast_message_msgpack` and rebuild the host against the
updated bridge. The wire format is unchanged.

Set `WebBridgeHost::on_table_interaction`, `on_job_command`,
`on_dialog_response`, and `on_viewport2d_command` to receive input. A session
host can pass the same callbacks in `SessionWebHooks` to
`Session::start_web(options, hooks, error)` and publish through
`Session::web_bridge()`. For tile delivery, assign
`make_tile_http_handler(TileFetchFn)` to `on_http_request` on either hooks
struct. The handler serves `GET` and `HEAD` at `/tiles/<layer>/<level>/<x>/<y>`.
It calls the fetch function on the server I/O thread with a layer ID, a
`TileCoord2D`, and an optional revision. Configure the layer's URL template
with `/tiles/<layer>/{level}/{x}/{y}` to connect the web renderer to that route.
If a new revision can supersede an in-flight request, use
`make_revisioned_tile_http_handler` instead. Its callback returns a
`TileFetchResult`: `TileData2D` for an available tile, `TileUnavailable::Missing`
for a missing tile (404), or `TileUnavailable::Superseded` for an otherwise
valid request for a retired revision (204 with `Cache-Control: no-store`).

To fit an image independently in each window, set `Viewport2DState::fit_layer_id`
to the image layer's ID. Clear it when accepting a manual camera change.
For host-side layout, set `report_size` to receive `resize` through
`on_viewport2d_command`. `width` and `height` are the visible canvas
dimensions in CSS pixels, not framebuffer pixels. Use `read_only` to
allow inspection without edits and `empty_message` to explain how to open
content when there is nothing to show. Hosts still decide which changes to
accept.

All three frontends (native Studio, the `web/` Layer 1 frontend and JS/TS SDK,
and the Python SDK in [`bindings/python/`](bindings/python/)) share a single
42-type canonical schema defined in
[`tools/data_types/schema.json`](tools/data_types/schema.json), including
`gui_range_slider`, `gui_scatter`, `gui_channel_list`, and `gui_file_picker`, and single-source
protocol/config contract specs in
[`specs/protocol.json`](specs/protocol.json) and
[`specs/ui_config.json`](specs/ui_config.json), communicating over
Layer 1 MessagePack WebSocket messages, content-addressed `Blob` uploads/fetches,
and the 60 Hz ephemeral stream channel. The `web/src/` tree mirrors the C++
domains 1:1 (`protocol/`, `workbench/`, `session/`, `modules/{scene,inspector,timeline,viewport,viewport2d}/`,
`app/`, `sdk/`) with layering enforced by `checkWebLayerBoundaries` in
`web/scripts/checkRepoContracts.ts` (web counterpart to `CheckBoundaries.cmake`),
while Studio's web bridge exports `inspector.controls` alongside `inspector.properties`
under `SecondarySideBar`. The RmlUi and web Controls panes render the same
canonical GUI types. Shared golden parity fixtures
in [`tests/parity/`](tests/parity/) verify cross-runtime agreement across C++,
TypeScript, and Python. Single-source
generators also share metrics and shadows, VS Code colors and built-in themes,
and Material Symbols across the native and web frontends. Check the generated
outputs from the repository root.

```sh
uv run tools/design_tokens/generate.py --check
uv run tools/vscode_themes/generate.py --from-cpp core/model/src --web-output web/src/theme/generated --check
uv run tools/material_symbols/subset.py --web-only --check
uv run tools/data_types/generate.py --check
uv run tools/contracts/generate.py --check
uv run python -m unittest discover -s tools/data_types -p "test_*.py"
uv run python -m unittest discover -s tools/contracts -p "test_*.py"
```

The `--from-cpp` check above compares web output with the committed C++ data
without downloading anything. To regenerate **both** from source, use a
[VS Code 1.148.0 checkout](https://github.com/microsoft/vscode/tree/661626d0e72f97806550790a98fb87116c9db825)
at commit `661626d0e72f97806550790a98fb87116c9db825`, including `LICENSE.txt`,
`src/vs` and the `extensions/theme-*` directories. The generator reads the
ten color contributions from `theme-defaults` and nine more from the other
built-in color theme packages. It does not need an installed editor or
Marketplace access.

```sh
uv run tools/vscode_themes/generate.py /path/to/vscode core/model/src --web-output web/src/theme/generated
```

Run the web checks, contract gates, and bundle build from `web/`.
Update build scripts to use `RMLUI_VISUAL_BUILD_ID` for a fixed build ID,
`RMLUI_VISUAL_BUILD_COMPRESS=1` for gzip and Brotli assets, and
`RMLUI_VISUAL_BUILD_ANALYZE=1` for a bundle analysis report.

```sh
deno task check:tokens
deno task check:contracts
deno task check:ui
deno task typecheck
deno task lint
deno task test
deno task build
```

The [workbench UI contract](tests/parity/workbench_ui.json) and its
[companion fixtures](tests/parity/) cover control sizes, theme roles,
contrast, names and states, keyboard and pointer behavior on both frontends.
Both renderers check the [same scene](tests/parity/workbench_visual.json)
against their [reviewed screenshots](tests/parity/screenshots/) and each
other. CI compares both live captures. Each region (title, activity bar,
table and jobs) must match the shared control geometry to the nearest pixel
and match solid border and fill probes exactly. The paired comparison requires
**zero differing RGB pixels** across the entire scene, including glyphs and
antialiased edges. The separate historical screenshot checks allow limited
driver variation; those tolerances never apply between frontends.
`deno task check:ui` checks the browser rendering in Chrome or Edge (set
`BROWSER_BIN` for a nonstandard installation). In a workbench build with
tests enabled, build `workbench_views_test` and run
`ctest -R '^workbench_views$' --output-on-failure` from the build directory
with an OpenGL display. CI covers all four theme types: dark, light,
high-contrast dark and high-contrast light. Change the shared contract and both renderers together
when intentionally changing a shared interaction or metric.

For new panel layouts, extend the [browser form checks](web/scripts/workbenchFormGeometry.tsx)
and run `deno task check:ui` from `web/`. Mount the actual view with its fields
and actions. Measure rendered edges and target sizes at compact and enlarged
settings, then use real pointer and keyboard input to check focus, scrolling
and activation. A screenshot alone cannot tell whether an action is reachable.

Set `RMLUI_VISUAL_SCREENSHOTS=1` to keep `web.actual.png` in
`web/build/workbench-diffs/` and `native.actual.png` in the native build's
`tests/workbench-diffs/` even on success. To compare two fresh renders, run
one check, then set `RMLUI_VISUAL_NATIVE_PNG` for the web check or
`RMLUI_VISUAL_WEB_PNG` for the native check to the absolute path of the
first capture. Without that path, a standalone check uses the other
renderer’s reviewed image. Use `ctest -V` to see native metrics on success.
CI attaches both sets of images. A `*-vs-*.diff.png` heatmap shows every
difference from red to yellow; `web.diff.png` and `native.diff.png`
highlight failures against the respective reviewed image. Update a baseline
only after reviewing the changed surface; rerun both checks.

With the headless or Studio target built, run the cross-language bridge, JS/TS
SDK ([`web/src/sdk/`](web/src/sdk/)), and browser smoke tests from `web/`.

```sh
deno run --allow-net --allow-run --allow-read scripts/verifyWebBridgeE2E.ts <path-to-rmlui_visual_web_bridge_headless>
deno run --allow-net --allow-run --allow-read scripts/verifyJsSdkE2E.ts <path-to-rmlui_visual_web_bridge_headless>
deno run --allow-net --allow-run --allow-read scripts/verifyStudioBridgeE2E.ts <path-to-rmlui_visual_studio>
deno run --allow-net --allow-run --allow-read --allow-write --allow-env scripts/verifyStudioBrowserSmoke.ts <path-to-rmlui_visual_studio>
```

To compare the full Studio workbench, build Studio with tests and the Web
Bridge enabled and run `deno task build` in `web/`, then
`deno task check:studio-live <path-to-rmlui_visual_studio>`.
A single differing RGB pixel anywhere in the client area fails the check.
In dark and light themes it saves native, browser and difference images for
seven states: an empty document, a selected cube with Properties open, the
same selection with Controls open, the cube deselected with empty Properties,
a Location X key on the timeline, that key selected for editing, and a new
clip selected on a second track. Use `--size 920x700` to capture a narrower
layout; interactions still run at 1280×800.

If `web/build/index.html` exists and Deno is available at configure time,
a top-level Studio build with tests and the Web Bridge enabled also registers
live comparisons at 1280×800, 1264×832 and 920×700. Rebuild the web app
with `deno task build` in `web/` before running `ctest -R '^studio_live_'`
in the build directory. PNG reports are in `<build>/tests/studio-live/<size>/`.

To build and test the Python SDK (embedded nanobind `rv.Server()` + remote
WebSocket `rv.connect()`), configure with `-DRMLUI_VISUAL_BUILD_PYTHON=ON` and
run `pytest`:

```sh
cmake -S . -B build-python -DRMLUI_VISUAL_BUILD_WORKBENCH=OFF -DRMLUI_VISUAL_BUILD_WEB_BRIDGE=ON -DRMLUI_VISUAL_BUILD_PYTHON=ON -DPython_EXECUTABLE=.venv-py/Scripts/python.exe
cmake --build build-python --config Release --target _native
pytest bindings/python/tests/test_python_sdk.py -v
```

## Source and licenses

The workbench is AGPL-3.0-only and includes presentation code extracted from an earlier desktop application. CMake pins the RmlUi (MIT), GLFW (zlib/libpng), HarfBuzz, SheenBidi (Apache-2.0) and FreeType (FTL)
sources and the JSON parser (MIT). The icon font is a subset of Material
Symbols Outlined (Apache-2.0) made by `tools/material_symbols/subset.py`.
Its notice is `third_party/material-symbols/LICENSE`.

The VS Code color registry and all ten upstream color theme packages are
[MIT licensed](https://github.com/microsoft/vscode/blob/661626d0e72f97806550790a98fb87116c9db825/LICENSE.txt),
not public domain. You may use, modify and redistribute this data, including
commercially. Include [Microsoft's copyright and permission notice](third_party/vscode/LICENSE.txt)
with copies or substantial portions, including compiled distributions. The
SDK installs it under `share/rmlui_visual/licenses/vscode` by default. The
Python wheel includes it under `rmlui_visual/licenses/vscode`, the standalone
web build links it from its HTML, and `buildWorkbench` embeds it in
`workbench.js`. Preserve the notice if you repackage those assets. Community
presets offered separately on the web and themes you import are not covered
by this grant; check their own licenses before redistributing them.

The generators run with `uv run`, their outputs are committed, and the build
never runs them. Set `RMLUI_VISUAL_NOTICE_DIRECTORY` before adding the subdirectory to
install their notices and the workbench license with your application. Include
the matching companion source when distributing a build that uses this workbench.
The Notes Draft Index module is AGPL-3.0-only. The SDK includes its matching
[C source](examples/notes/draft_index.c) and the workbench license. The module
uses the provider ABI and the platform C runtime.
For an installed host dependency, supply `RMLUI_VISUAL_GLFW_SOURCE_DIR` or
`RMLUI_VISUAL_FREETYPE_SOURCE_DIR` if CMake cannot locate its matching notices.

See the [web client credits](third_party/web-client/README.md) for the
AGPL-3.0-only source attribution and upstream Apache-2.0 notice.
