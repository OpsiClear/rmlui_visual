/**
 * Module system type definitions.
 *
 * Modules are the business logic layer that drives widgets. A module encapsulates
 * state and behavior, separate from widget rendering.
 */

import type { Component } from "solid-js";

/**
 * Panel slot locations in the UI where module panels can be rendered.
 */
export type PanelSlot =
  | "control-panel" // Main control panel (right side)
  | "left-panel" // Left sidebar panel
  | "bottom-panel" // Bottom panel
  | "top-panel-left" // Left section of top panel
  | "top-panel-right" // Right section of top panel
  | "floating" // Floating panel
  | "activity-bar"; // Activity bar (leftmost)

/**
 * Entry for a panel provided by a module.
 */
export interface PanelEntry<TState = unknown> {
  /** The module ID this panel belongs to */
  moduleId: string;
  /** Target slot for rendering */
  slot: PanelSlot;
  /** The SolidJS component to render */
  component: Component<{ state: TState; actions: ModuleActions }>;
  /** Display priority (lower = higher priority) */
  priority: number;
  /** Optional display name for the panel */
  displayName?: string;
}

/**
 * Context provided to modules during lifecycle events.
 */
export interface ModuleContext {
  /** Send a message to the server */
  sendMessage: (message: unknown) => void;
}

/**
 * Actions available to module components.
 */
export interface ModuleActions {
  /** Dispatch an action to the server-side module */
  dispatch: (action: string, payload?: Record<string, unknown>) => void;
  /** Update local state (optimistic update) */
  updateLocal: (updates: Record<string, unknown>) => void;
}

/**
 * Definition for a viser module (client-side).
 *
 * @template TState The state type for this module
 */
export interface ModuleDefinition<TState = unknown> {
  /** Unique identifier for the module */
  id: string;
  /** Human-readable display name */
  displayName: string;
  /** Module version */
  version?: string;

  /** Initial state for the module */
  initialState: TState;

  /** Called when state is updated from the server */
  onStateUpdate?: (state: TState, prevState: TState) => void;

  /** Called when the module is mounted */
  onMount?: (context: ModuleContext) => void;

  /** Called when the module is unmounted */
  onUnmount?: () => void;

  /** Panels provided by this module */
  panels?: {
    /** Target slot for the panel */
    slot: PanelSlot;
    /** Component to render */
    component: Component<{ state: TState; actions: ModuleActions }>;
    /** Priority (lower = higher priority) */
    priority?: number;
    /** Optional display name */
    displayName?: string;
  }[];
}

/**
 * Runtime instance of a module with reactive state.
 *
 * @template TState The state type for this module
 */
export interface ModuleInstance<TState = unknown> {
  /** The module definition */
  definition: ModuleDefinition<TState>;
  /** Current state (reactive) */
  state: TState;
  /** Set the state */
  setState: (state: TState) => void;
  /** Update state partially */
  updateState: (updates: Partial<TState>) => void;
  /** Whether the module is enabled */
  enabled: boolean;
  /** Set enabled state */
  setEnabled: (enabled: boolean) => void;
  /** Module actions */
  actions: ModuleActions;
}

/**
 * Module info received from the server.
 */
export interface ModuleInfo {
  module_id: string;
  display_name: string;
  version: string;
  enabled: boolean;
}
