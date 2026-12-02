# Unified UI configuration, version 1

The native workbench and the web frontend share this JSON format for declaring a workspace. The [Studio Workbench example](../examples/ui_config/studio_workbench.json) exercises the theme, chrome, contributions, and initial view data. The C++ loader lives in `core/extensions` and can parse the document and build its layout without a renderer.

## Root object

| Key | Type | Meaning |
| --- | --- | --- |
| `schemaVersion` | integer, required | Must be `1`. |
| `title` | string | Window or workspace title. |
| `mode` | `"native"`, `"web"`, `"headless"`, or `"hybrid"` | Intended deployment mode. Defaults to `"hybrid"`. |
| `theme` | object | Theme source and color overrides. |
| `workbench` | object | Workbench chrome and saved layout. |
| `contributions` | object | Container, view, action, and status bar declarations. |
| `views` | object | View bindings keyed by view ID. |

Keys are optional unless marked required. Names and enum values are case-sensitive. Omitted strings and arrays default to empty except where noted. The C++ loader ignores unknown keys and the serializer emits the supported fields.

## Theme

| Key | Type | Meaning |
| --- | --- | --- |
| `builtin` | `"Dark2026"`, `"Light2026"`, `"HighContrastDark"`, or `"HighContrastLight"` | Built-in palette. |
| `path` | string | VS Code color-theme file. The file loader resolves relative paths against the config file's directory. The string loader uses its supplied base directory when present. |
| `type` | `"dark"`, `"light"`, `"hc"`, or `"hcLight"` | Color registry variant for external themes. Defaults to `"dark"`. A named built-in carries its own type. |
| `themeJson` | object | Inline VS Code color-theme object. Version 1 reads the `colors` map of color IDs to hex strings. |
| `colorCustomizations` | object | Map from color ID to a hex string or `null`. A null value uses the registry default and removes an ID from the result if it has no default. |

A readable theme at `path` supplies the base colors. If the path is omitted or the file fails to load, resolution uses the named built-in or the built-in for `type`. Inline colors override the base, and color customizations apply last. The C++ resolver reports file errors through its optional diagnostics argument. Colors accept `#RGB`, `#RGBA`, `#RRGGBB`, and `#RRGGBBAA`. Invalid hex strings in inline colors or customizations are skipped with a load diagnostic.

## Workbench

| Key | Type | Default |
| --- | --- | --- |
| `titleBar` | object | Visible, with command center and layout controls enabled. |
| `activityBarPosition` | `"Side"`, `"Top"`, or `"Hidden"` | `"Side"` |
| `sideBarPosition` | `"Left"` or `"Right"` | `"Left"` |
| `panelPosition` | `"Bottom"`, `"Left"`, or `"Right"` | `"Bottom"` |
| `panelAlignment` | `"FullWidth"`, `"EditorWidth"`, `"Left"`, or `"Right"` | `"FullWidth"` |
| `layoutSnapshot` | string | Empty. |

`titleBar` accepts booleans `visible`, `commandCenter`, and `layoutControls` (all default to true), strings `appIcon` and `title`, and a `menus` array. Each menu requires string keys `id`, `title`, and `surface`, for example a surface of `menubar.file`. Icons can use workbench icon markup such as `$(view_in_ar)`.

A nonempty `layoutSnapshot` is a portable `ViewLayout::serialize()` string beginning with `rmlui-visual-layout/`. The loader registers contributions and applies configured positions before restoring it. A valid snapshot takes precedence for the positions and state it restores. An invalid snapshot produces a diagnostic and leaves the configured layout in effect.

## Contributions

`ViewArea` is one of `"PrimarySideBar"`, `"SecondarySideBar"`, `"Panel"`, `"Editor"`, or `"Floating"`. Each contribution key holds an array.

| Key | Required item keys | Optional item keys |
| --- | --- | --- |
| `containers` | `id` (string), `defaultArea` (ViewArea) | `views` (ordered string IDs), `title` and `activityIcon` (strings), `stacked` (boolean, defaults to false), `policy` (object). |
| `views` | `id` (string), `defaultArea` (ViewArea) | `openByDefault` (boolean, defaults to true), `title` and `container` (strings), `moveTargets` (string IDs), `fixedContainer` (boolean, defaults to false). |
| `actions` | `id` and `title` (strings) | `category`, `shortcut`, `keywords`, `when`, and `enablement` (strings), `placements` (array). |
| `statusBar` | `id` and `text` (strings) | `tooltip` and `command` (strings), `priority` (integer, defaults to 0), `alignment` (`"left"` or `"right"`, defaults to `"left"`), `warning` (boolean, defaults to false). |

A container policy accepts booleans `fixedArea`, `privateViews`, and `explicitMembers` (all default to false). These lock a container to its area, restrict it to home views, and require incoming views to explicitly list the container in their move targets, respectively.

A view can join a container via the container's `views` list, the view's `container` field, or both when they agree. Members listed on a container appear first in list order. Views that name only their container follow in contribution order. A view with no membership gets its own container in its `defaultArea`. Container and view IDs must be nonempty and unique within their respective lists, and a loose view ID cannot share a container ID.

An action placement requires a string `surface` and accepts integers `group` and `order` (both default to 0). Use `palette` for the command palette and match a title bar menu's `surface` to place an action on that menu. The host supplies action handlers and evaluates the `when` and `enablement` expressions against its context keys. A status item's `command` can refer to an action to invoke.

## View bindings

Each entry in the root `views` map requires a `kind` and accepts an optional string `title`.

| Kind | Initial data |
| --- | --- |
| `"collection"` | `collection` holds a CollectionSnapshot. |
| `"propertyPanel"` | `fields` holds an ordered array of PropertyFieldConfig objects. |
| `"log"` | `lines` holds an ordered array of strings. |
| `"viewport3d"` | The host supplies the viewport. |
| `"custom"` | The host supplies the view. |

### CollectionSnapshot

| Key | Type |
| --- | --- |
| `id`, `label` | Required strings. |
| `state` | `"Ready"`, `"Loading"`, `"Empty"` (default), or `"Error"`. |
| `rows` | Ordered array of row objects. |
| `message`, `scope` | Strings. |
| `tree`, `filtering`, `multiple`, `rowActions` | Booleans, defaulting to false. |
| `emptyAction` | Object with required string `id` and `label`, and optional boolean `enabled` (defaults to true). |

A row requires strings `id` and `title`. Optional strings are `detail`, `parent` (parent row ID), and `badge`. `depth` is a nonnegative integer, defaulting to zero. `expanded` is a boolean for rows with a disclosure control. `progress` holds nonnegative integer `completed` and `total` counts, each defaulting to zero.

A row color uses the hex formats listed under Theme. The native collection model stores its RGB channels as `0x00RRGGBB`. Serialization writes lowercase `#rrggbb`, discarding any alpha from the original string. An invalid hex string leaves the row color unset and adds a diagnostic.

### PropertyFieldConfig

| Key | Type |
| --- | --- |
| `id`, `label`, `draft` | Required strings. The draft is the editable text, including for numbers and booleans. |
| `kind` | Required. One of `"Text"`, `"Integer"`, `"Real"`, `"Boolean"`, `"Choice"`, `"Vector"`, `"Color"`, or `"Time"`. |
| `placeholder` | String. |
| `value` | Any JSON value. Omission is distinct from an explicit `null`. |
| `min`, `max` | Numeric bounds. |
| `choices` | Array of objects with required string `value` and `label`. |
| `components` | Array of objects with required string `suffix`, `label`, and `draft`, plus optional string `placeholder` and `key`. |
| `key` | One of `"None"` (default), `"Unkeyed"`, `"Animated"`, or `"Keyed"`. The same values apply to components. |
| `enabled` | Boolean, defaults to true. |
