# Web frontend (`web/src/`)

The SolidJS frontend integrates the Viser client into `rmlui_visual`. It uses
Three.js for 3D scenes and SparkJS for Gaussian splats. The browser boots in
[`index.tsx`](index.tsx), which mounts `Root` from the application entry point,
[`SolidApp.tsx`](SolidApp.tsx). The app can run from a standalone UI
configuration or connect to a backend over WebSocket.

## Directory map

| Directory | Responsibility |
| --- | --- |
| `app/` | Viewer boot state, runtime fallback, and global image and code editor surfaces. |
| `config/` | Shared UI configuration types, parsing, and standalone loading. |
| `workbench/` | Workbench layout, editor groups, commands, and context state. `components/` renders the chrome, `views/` renders configured views, and `protocol/` handles Layer 1 workbench and document messages. |
| `transport/` | WebSocket worker, connection lifecycle, and inbound message processing. |
| `theme/` | Appearance preferences, VS Code color resolution, and generated design tokens. |
| `icons/` | Workbench icon rendering and generated Material Symbols codepoints. |
| `layout/` | Application shell and responsive panel layout. |
| `apps/` | App definitions, lifecycle, scoped state, and app-owned messages. |
| `modules/` | Registry for cross-cutting state and optional panel contributions. |
| `mini-apps/` | Transient UI definitions, registry, and hosts. |
| `message-handlers/` | Message ownership, dispatch, runtime handlers, and batching. |
| `solid-3d/` | 3D viewport, camera and scene interactions, playback, timeline, and Spark splats. |
| `solid-components/` | Reusable controls, dialogs, lists, trees, and other UI components. |
| `solid-control-panel/` | Server-defined GUI rendering and viewer panels. |
| `stores/` | Scene, editor, timeline, shared state, and other client stores. |
| `context/` | Viewer context and mutable runtime state. |
| `three/` | SolidJS bindings for the Three.js canvas, frame loop, and resource cleanup. |
| `utils/` | Shared helpers for transforms, keyboard input, icons, logging, and playback. |

## Choosing an extension

- Use `apps/` when a surface owns state, lifecycle, and server-message routing.
  Define it with `defineApp` and register it with `appRegistry.register`.
  Examples include `Viewer3DApp`, `ControlPanelApp`, and `ImageViewerApp`.
- Use `modules/` for cross-cutting state and an optional panel contribution
  that shares the existing message routing. Register it with
  `moduleRegistry.register`.
- Use `mini-apps/` for transient UI such as a dialog or popover. Register it
  with `miniAppRegistry.register`. Each render target can have one active mini-app.

See the [unified UI configuration schema](../../docs/ui-config-schema.md),
[frontend integration design](../../docs/superpowers/specs/2026-12-02-web-frontend-viser-design.md),
and [message handler architecture](message-handlers/README.md).
