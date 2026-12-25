# Web Frontend and Bridge Reference

> Deep reference extracted from `README.md`. Start with [`README.md`](../../README.md) and [`docs/USING_THE_UI_FRAMEWORK.md`](../USING_THE_UI_FRAMEWORK.md) for the concise ownership contract and integration guide.

## Embedding the browser workbench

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

## Web frontend and bridge

The [SolidJS frontend](../../web/) supports four deployment modes.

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

On a connected [TypeScript client](../../web/src/sdk/), `snapshot()` returns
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

The native [`ui_config.hpp`](../../core/extensions/include/rmlui_visual/ui_config.hpp)
API and `web/` share a JSON configuration with `"schemaVersion": 1`. See the
[UI configuration schema](../../web/src/protocol/config/uiConfigSchema.ts) and the
[Studio Workbench fixture](../../examples/ui_config/studio_workbench.json).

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
and the Python SDK in [`bindings/python/`](../../bindings/python/)) share a single
42-type canonical schema defined in
[`tools/data_types/schema.json`](../../tools/data_types/schema.json), including
`gui_range_slider`, `gui_scatter`, `gui_channel_list`, and `gui_file_picker`, and single-source
protocol/config contract specs in
[`specs/protocol.json`](../../specs/protocol.json) and
[`specs/ui_config.json`](../../specs/ui_config.json), communicating over
Layer 1 MessagePack WebSocket messages, content-addressed `Blob` uploads/fetches,
and the 60 Hz ephemeral stream channel. The `web/src/` tree mirrors the C++
domains 1:1 (`protocol/`, `workbench/`, `session/`, `modules/{scene,inspector,timeline,viewport,viewport2d}/`,
`app/`, `sdk/`) with layering enforced by `checkWebLayerBoundaries` in
`web/scripts/checkRepoContracts.ts` (web counterpart to `CheckBoundaries.cmake`),
while Studio's web bridge exports `inspector.controls` alongside `inspector.properties`
under `SecondarySideBar`. The RmlUi and web Controls panes render the same
canonical GUI types. Shared golden parity fixtures
in [`tests/parity/`](../../tests/parity/) verify cross-runtime agreement across C++,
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

The [workbench UI contract](../../tests/parity/workbench_ui.json) and its
[companion fixtures](../../tests/parity/) cover control sizes, theme roles,
contrast, names and states, keyboard and pointer behavior on both frontends.
Both renderers check the [same scene](../../tests/parity/workbench_visual.json)
against their [reviewed screenshots](../../tests/parity/screenshots/) and each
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

For new panel layouts, extend the [browser form checks](../../web/scripts/workbenchFormGeometry.tsx)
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
SDK ([`web/src/sdk/`](../../web/src/sdk/)), and browser smoke tests from `web/`.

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
