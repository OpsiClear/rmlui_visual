# Viser client (`src/viser/client/src/`)

Solid.js + Three.js client for the viser server. Entry point is
`SolidApp.tsx`; the architectural overview lives in `CLAUDE.md` at the
repository root, and the message-handling layer is documented in
`message-handlers/README.md`.

## Pluggable extension systems

The client has three pluggable registries for extending the UI:

- `apps/` — major UI surfaces with their own state, lifecycle, and
  server-message routing (e.g. `Viewer3DApp`, `ControlPanelApp`,
  `ImageViewerApp`).
- `modules/` — cross-cutting state plus an optional panel slot, but no
  message routing of its own. Driven by a Python `ModuleHandle`
  counterpart (e.g. `viser.modules.camera.CameraModule`).
- `mini-apps/` — transient UI features (dialogs, modals, popovers,
  top-bar actions). At most one mini-app is active per render target.

When adding a new extension, use this decision tree:

- **Own state + lifecycle + server messages?** → `apps/`
  (`defineApp` + `appRegistry.register`).
- **Cross-cutting state, maybe one panel slot, no message routing?**
  → `modules/` (`moduleRegistry.register`).
- **A dialog / modal / popover that's one-of-a-kind per slot?**
  → `mini-apps/` (`miniAppRegistry.register`).

See [`docs/internal/EXTENSION_SURFACES.md`](../../../../docs/internal/EXTENSION_SURFACES.md)
for the full comparison table, worked examples, and the audit context
explaining why all three exist.
