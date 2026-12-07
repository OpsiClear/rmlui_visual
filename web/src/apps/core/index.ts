/**
 * Core viser apps (client-side).
 *
 * These are the built-in apps that provide core functionality.
 *
 * ## Migration Status
 *
 * The app composition framework is implemented with the following status:
 *
 * - **Viewer3DApp**: Partially active. Has camera sync handlers but the actual
 *   3D viewer uses legacy SceneTree and CameraControls components directly.
 *
 * - **ControlPanelApp**: HANDLERS IMPLEMENTED. Has full message handlers for
 *   all 33+ GUI component types with fine-grained reactivity pattern using
 *   containerVersion. Components need to be migrated to use app.serverState.
 *
 * - **StatusBarApp**: HANDLERS IMPLEMENTED. Has GuiStatusMessage handler with
 *   proper item management. Components need to be migrated.
 *
 * ## Next Steps
 *
 * 1. Create access hooks (useControlPanelState, useGuiConfig, etc.)
 * 2. Migrate Generated.tsx to use app.serverState
 * 3. Migrate individual GUI components to use hooks
 * 4. Integrate message routing with app system
 */

export { Viewer3DApp, type Viewer3DConfig } from "./viewer3d.ts";
export { ControlPanelApp, type ControlPanelConfig } from "./controlPanel.ts";
export { StatusBarApp, type StatusBarConfig } from "./statusBar.ts";
