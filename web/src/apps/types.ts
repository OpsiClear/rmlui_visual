/**
 * Type definitions for the viser app system.
 *
 * Apps are high-level features that combine modules and UI components.
 * The composition-based system derives app type from structure (presence
 * of client/server/sync properties).
 */

import type { Component } from "solid-js";
import type { ModuleDefinition } from "../modules/types.ts";
import type { ViewerSceneRuntime } from "../context/viewerMutable.ts";
import type {
  ClientState,
  ClientStateStore,
  ServerState,
  ServerStateStore,
  SyncedStateStore,
  SyncState,
} from "./state-types.ts";

/**
 * Where the app's primary logic executes.
 *
 * - "client": Runs in browser only, no server dependency
 * - "server": Logic runs on Python backend, requires connection
 * - "hybrid": Has both client and server components
 */
export type ExecutionContext = "client" | "server" | "hybrid";

/**
 * How UI state is controlled.
 *
 * - "client": Local state only
 * - "server": State comes from server messages
 * - "sync": Bidirectional synchronization
 */
export type UIDriver = "client" | "server" | "sync";

export interface AppConnectionInfo {
  replayBroadcast: boolean;
  broadcastGeneration: number | null;
}

export interface AppDisconnectInfo {
  preserveServerState?: boolean;
}

/**
 * Context passed to apps during lifecycle events.
 */
export interface AppContext {
  /** Function to send messages to the server. */
  sendMessage: (message: unknown) => void;
  /** Get explicit scene runtime lifecycle helpers. */
  getSceneRuntime: () => ViewerSceneRuntime | undefined;
  /** Register a module with the module registry. */
  registerModule: <TState>(definition: ModuleDefinition<TState>) => void;
  /** Connection metadata for the current lifecycle event, when relevant. */
  connection?: AppConnectionInfo;
}

/**
 * Definition for a viser app (client-side).
 *
 * Apps combine multiple modules and optionally provide custom root components.
 *
 * @template TConfig Optional app configuration type
 */
export interface ViserApp<TConfig = unknown> {
  /** Unique identifier for the app. */
  id: string;
  /** Human-readable display name. */
  displayName: string;
  /** App version string. */
  version: string;

  /**
   * Where the app's logic runs.
   * - "client": Browser only, no server dependency
   * - "server": Requires server connection
   * - "hybrid": Both client and server components
   */
  execution: ExecutionContext;

  /**
   * How UI is controlled. Defaults based on execution:
   * - client execution -> "client" driver
   * - server execution -> "server" driver
   * - hybrid execution -> "sync" driver
   */
  uiDriver?: UIDriver;

  /** List of app IDs this app depends on. */
  dependencies?: string[];

  /** Module definitions this app provides. */
  modules?: ModuleDefinition[];

  /**
   * Root component for apps that need custom layout.
   * If provided, this component will be rendered as part of the app.
   */
  rootComponent?: Component<{ config?: TConfig }>;

  /**
   * Called when the app is mounted.
   * Use this for app-level initialization.
   */
  onMount?: (context: AppContext) => void;

  /**
   * Called when the app is unmounted.
   * Use this for cleanup.
   */
  onUnmount?: () => void;

  /**
   * Called when app configuration is received from server.
   */
  onConfigUpdate?: (config: TConfig) => void;

  /**
   * Called when server connection is established.
   * Only relevant for server and hybrid execution contexts.
   */
  onServerConnect?: (context: AppContext) => void;

  /**
   * Called when server connection is lost.
   * Only relevant for server and hybrid execution contexts.
   */
  onServerDisconnect?: () => void;
}

/**
 * Runtime instance of a registered app.
 */
export interface AppInstance<TConfig = unknown> {
  /** The app definition. */
  definition: ViserApp<TConfig>;
  /** Whether the app is currently enabled. */
  enabled: boolean;
  /** App configuration from server. */
  config?: TConfig;
  /** Set enabled state. */
  setEnabled: (enabled: boolean) => void;
  /** Update app configuration. */
  setConfig: (config: TConfig) => void;
}

/**
 * Information about an app from the server.
 */
export interface AppInfo {
  app_id: string;
  display_name: string;
  version: string;
  dependencies: string[];
  enabled?: boolean;
}

/**
 * App load order entry for dependency resolution.
 */
export interface AppLoadEntry {
  appId: string;
  dependencies: string[];
}

// =============================================================================
// Composition-Based App System
// =============================================================================

/**
 * App composition defining state ownership.
 *
 * The presence of properties determines the app's execution context:
 * - { client } -> "client" (always renders)
 * - { server } -> "server" (renders when connected)
 * - { sync } -> "server" (renders when connected)
 * - { client, server } -> "hybrid" (always renders)
 * - { client, sync } -> "hybrid" (always renders)
 *
 * Note: All state types must be objects (Record<string, unknown>).
 * Primitive types like string or number are not supported.
 *
 * @template TClient Client state type (must be an object)
 * @template TServer Server state type (must be an object)
 * @template TSync Synced state type (must be an object)
 */
export interface AppComposition<
  TClient = never,
  TServer = never,
  TSync = never,
> {
  /** Client-only state (local, optionally persisted). */
  client?: ClientState<TClient>;
  /** Server-driven state (server is source of truth). */
  server?: ServerState<TServer>;
  /** Bidirectional synced state. */
  sync?: SyncState<TSync>;
}

/**
 * Infer execution context from composition shape.
 */
// deno-lint-ignore no-explicit-any
export type InferExecutionContext<T extends AppComposition<any, any, any>> =
  T extends { client: ClientState<unknown>; server: ServerState<unknown> }
    ? "hybrid"
    : T extends { client: ClientState<unknown>; sync: SyncState<unknown> }
      ? "hybrid"
    : T extends { server: ServerState<unknown> } ? "server"
    : T extends { sync: SyncState<unknown> } ? "server"
    : "client";

/**
 * Composed app definition.
 *
 * Uses composition to derive execution context from structure rather than
 * declaring it explicitly. This provides type safety and clear state ownership.
 *
 * @template TComposition The composition defining client/server/sync state
 * @template TConfig Optional configuration type
 */
export interface ComposedApp<
  // deno-lint-ignore no-explicit-any
  TComposition extends AppComposition<any, any, any> = AppComposition<
    unknown,
    unknown,
    unknown
  >,
  TConfig = unknown,
> {
  /** Unique identifier for the app. */
  id: string;
  /** Human-readable display name. */
  displayName: string;
  /** App version string. */
  version: string;

  /** State composition - shape determines execution context. */
  composition: TComposition;

  /** List of app IDs this app depends on. */
  dependencies?: string[];

  /** Module definitions this app provides. */
  modules?: ModuleDefinition[];

  /**
   * Root component for apps that need custom layout.
   * If provided, this component will be rendered as part of the app.
   */
  rootComponent?: Component<{ config?: TConfig }>;

  /** Called when the app is mounted. */
  onMount?: (context: AppContext) => void;

  /** Called when the app is unmounted. */
  onUnmount?: () => void;

  /** Called when app configuration is received from server. */
  onConfigUpdate?: (config: TConfig) => void;

  /** Called when server connection is established. */
  onServerConnect?: (context: AppContext) => void;

  /** Called when server connection is lost. */
  onServerDisconnect?: () => void;
}

/**
 * Runtime instance of a composed app.
 *
 * Includes the state stores created from the composition.
 */
export interface ComposedAppInstance<
  // deno-lint-ignore no-explicit-any
  TComposition extends AppComposition<any, any, any> = AppComposition<
    unknown,
    unknown,
    unknown
  >,
  TConfig = unknown,
> {
  /** The app definition. */
  definition: ComposedApp<TComposition, TConfig>;

  /** Derived execution context. */
  execution: ExecutionContext;

  /** Whether the app is currently enabled. */
  enabled: boolean;

  /** App configuration from server. */
  config?: TConfig;

  /** Client state store (if composition has client). */
  clientState?: ClientStateStore<
    TComposition extends { client: ClientState<infer T> } ? T : never
  >;

  /** Server state store (if composition has server). */
  serverState?: ServerStateStore<
    TComposition extends { server: ServerState<infer T> } ? T : never
  >;

  /** Synced state store (if composition has sync). */
  syncState?: SyncedStateStore<
    TComposition extends { sync: SyncState<infer T> } ? T : never
  >;

  /** Set enabled state. */
  setEnabled: (enabled: boolean) => void;

  /** Update app configuration. */
  setConfig: (config: TConfig) => void;
}

// =============================================================================
// Builder Function
// =============================================================================

/**
 * Input type for defineApp - composition without derived execution.
 */
export type ComposedAppInput<
  // deno-lint-ignore no-explicit-any
  TComposition extends AppComposition<any, any, any>,
  TConfig = unknown,
> = ComposedApp<TComposition, TConfig>;

/**
 * Output type for defineApp - includes derived execution context.
 */
export type ComposedAppOutput<
  // deno-lint-ignore no-explicit-any
  TComposition extends AppComposition<any, any, any>,
  TConfig = unknown,
> = ComposedApp<TComposition, TConfig> & {
  readonly execution: InferExecutionContext<TComposition>;
};

/**
 * Type-safe app builder with automatic execution context inference.
 *
 * The execution context is derived from the composition shape:
 * - Has client + (server or sync) -> "hybrid"
 * - Has server or sync only -> "server"
 * - Has client only -> "client"
 *
 * @example
 * ```typescript
 * const MyApp = defineApp({
 *   id: "my_app",
 *   displayName: "My App",
 *   version: "1.0.0",
 *   composition: {
 *     client: { initial: { collapsed: false } },
 *     server: {
 *       fallback: { items: [] },
 *       handlers: {
 *         AddItemMessage: (state, msg) => { state.items.push(msg.item); },
 *       },
 *     },
 *   },
 * });
 * // TypeScript infers: execution = "hybrid"
 * ```
 */
export function defineApp<
  // deno-lint-ignore no-explicit-any
  TComposition extends AppComposition<any, any, any>,
  TConfig = unknown,
>(
  definition: ComposedAppInput<TComposition, TConfig>,
): ComposedAppOutput<TComposition, TConfig> {
  const { composition } = definition;

  const hasClient = composition.client !== undefined;
  const hasServer = composition.server !== undefined;
  const hasSync = composition.sync !== undefined;

  const execution: ExecutionContext = hasClient && (hasServer || hasSync)
    ? "hybrid"
    : hasServer || hasSync
    ? "server"
    : "client";

  return {
    ...definition,
    execution,
  } as ComposedAppOutput<TComposition, TConfig>;
}

// =============================================================================
// Type Guards
// =============================================================================

/**
 * Check if an app definition is a composed app (has composition property).
 */
export function isComposedApp(
  // deno-lint-ignore no-explicit-any
  app: ViserApp<any> | ComposedApp<any, any>,
): app is ComposedApp {
  return "composition" in app;
}

/**
 * Check if an app instance is a composed app instance.
 * Simplified check: only composed apps have definition.composition.
 */
export function isComposedAppInstance(
  // deno-lint-ignore no-explicit-any
  instance: AppInstance<any> | ComposedAppInstance<any, any>,
): instance is ComposedAppInstance {
  return "composition" in instance.definition;
}
