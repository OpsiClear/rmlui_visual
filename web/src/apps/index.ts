/**
 * App system for the viser client.
 *
 * Apps are high-level features that combine modules and UI components.
 */

// =============================================================================
// Legacy Types (backward compatible)
// =============================================================================

export type {
  AppContext,
  AppInfo,
  AppInstance,
  AppLoadEntry,
  ExecutionContext,
  UIDriver,
  ViserApp,
} from "./types.ts";

// =============================================================================
// Composition-Based Types
// =============================================================================

export type {
  AppComposition,
  ComposedApp,
  ComposedAppInput,
  ComposedAppInstance,
  ComposedAppOutput,
  InferExecutionContext,
} from "./types.ts";

// Builder function and type guards
export { defineApp, isComposedApp, isComposedAppInstance } from "./types.ts";

// =============================================================================
// State Types
// =============================================================================

export type {
  ClientState,
  ClientStateStore,
  ConflictStrategy,
  ServerState,
  ServerStateStore,
  SyncedStateStore,
  SyncState,
} from "./state-types.ts";

// =============================================================================
// Store Creators (for custom apps)
// =============================================================================

export {
  createClientStateStore,
  createServerStateStore,
  createSyncedStateStore,
} from "./stores/index.ts";

// =============================================================================
// Registry
// =============================================================================

export {
  type AnyAppDefinition,
  type AnyAppInstance,
  type AppRegistry,
  createAppRegistry,
} from "./registry.ts";

// =============================================================================
// Utilities
// =============================================================================

export { getEffectiveUIDriver, shouldRenderApp } from "./utils.ts";

// =============================================================================
// Core Apps
// =============================================================================

export {
  ControlPanelApp,
  type ControlPanelConfig,
  StatusBarApp,
  type StatusBarConfig,
  Viewer3DApp,
  type Viewer3DConfig,
} from "./core/index.ts";

// =============================================================================
// Feature Apps
// =============================================================================

export { ImageViewerApp } from "./imageViewer/index.ts";
export type {
  ComparisonMode,
  FitMode,
  HistogramData,
  ImageInfo,
  ImageViewerClientState,
  ImageViewerPanelState,
  ImageViewerServerState,
  ImageViewerSessionState,
} from "./imageViewer/index.ts";

// =============================================================================
// State Access Hooks
// =============================================================================

export {
  type ControlPanelClientActions,
  type GuiConfigAccessors,
  useAppClientState,
  useAppServerState,
  useAppState,
  useControlPanelClientActions,
  useControlPanelClientState,
  useControlPanelServerState,
  useControlPanelState,
  useGuiConfig,
  useStatusBarState,
} from "./hooks/index.ts";

// Core app state types (for typing hook returns)
export type {
  ControlPanelClientState,
  ControlPanelServerState,
  GuiComponentMessage,
} from "./core/controlPanel.ts";
export type {
  StatusBarClientState,
  StatusBarServerState,
  StatusItem,
} from "./core/statusBar.ts";
