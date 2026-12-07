/**
 * App registry for the viser client.
 *
 * Manages registration, lookup, and lifecycle of client-side apps.
 * Supports both legacy ViserApp and new ComposedApp definitions.
 */

import { createStore, produce } from "solid-js/store";
import type {
  AppComposition,
  AppConnectionInfo,
  AppContext,
  AppDisconnectInfo,
  AppInfo,
  AppInstance,
  ComposedApp,
  ComposedAppInstance,
  ExecutionContext,
  ViserApp,
} from "./types.ts";
import { isComposedApp, isComposedAppInstance } from "./types.ts";
import type { ModuleRegistry } from "../modules/registry.ts";
import type { ViewerSceneRuntime } from "../context/viewerMutable.ts";
import type { Message } from "../WebsocketMessages.ts";
import { LogCategory, logger } from "../utils/logger.ts";
import {
  createClientStateStore,
  createServerStateStore,
  createSyncedStateStore,
} from "./stores/index.ts";

// =============================================================================
// Types
// =============================================================================

interface AppRegistryLifecycleBridge {
  getSceneRuntime?: () => ViewerSceneRuntime | undefined;
}

/**
 * Base composition constraint for type inference.
 * Used to constrain generic parameters while allowing type inference.
 */
// deno-lint-ignore no-explicit-any
export type BaseComposition = AppComposition<any, any, any>;

/**
 * Union type for app definitions (legacy or composed).
 *
 * Note: Uses `unknown` for config types since we handle multiple app types
 * with different configs. Type narrowing via isComposedApp() provides safety.
 */
export type AnyAppDefinition =
  | ViserApp<unknown>
  | ComposedApp<BaseComposition, unknown>;

/**
 * Union type for app instances (legacy or composed).
 *
 * Note: Uses `unknown` for config/composition types since we handle multiple
 * app types. Type narrowing via isComposedAppInstance() provides safety.
 */
export type AnyAppInstance =
  | AppInstance<unknown>
  | ComposedAppInstance<BaseComposition, unknown>;

/**
 * Internal state for the app registry.
 */
interface RegistryState {
  apps: Record<string, AnyAppInstance>;
  loadOrder: string[];
  /** Map of message type -> app IDs that handle it */
  messageRouting: Record<string, string[]>;
}

// =============================================================================
// Registry Implementation
// =============================================================================

/**
 * Creates an app registry for managing client-side apps.
 *
 * @param sendMessage Function to send messages to the server
 * @param moduleRegistry Reference to the module registry
 * @returns App registry instance
 */
export function createAppRegistry(
  sendMessage: (message: unknown) => void,
  moduleRegistry: ModuleRegistry,
  lifecycleBridge: AppRegistryLifecycleBridge = {},
) {
  const [state, setState] = createStore<RegistryState>({
    apps: {},
    loadOrder: [],
    messageRouting: {},
  });

  /**
   * Tracks which apps own which modules. Keyed by moduleId, value is the set
   * of appIds that have registered (or re-registered) that module. We use a
   * refcount-style scheme so that when app A and app B share a module
   * (whether listed in `definition.modules` or registered dynamically from
   * `onMount` / `onServerConnect`), tearing down app A does not pull the
   * module out from under app B.
   */
  const moduleOwners = new Map<string, Set<string>>();

  function trackModuleOwnership(appId: string, moduleId: string): void {
    let owners = moduleOwners.get(moduleId);
    if (owners === undefined) {
      owners = new Set();
      moduleOwners.set(moduleId, owners);
    }
    owners.add(appId);
  }

  function releaseModuleOwnership(appId: string, moduleId: string): void {
    const owners = moduleOwners.get(moduleId);
    if (owners === undefined) {
      return;
    }
    owners.delete(appId);
    if (owners.size === 0) {
      moduleOwners.delete(moduleId);
      moduleRegistry.unregister(moduleId);
    }
  }

  /**
   * Create app context for lifecycle events. We capture the owning `appId`
   * so dynamic `registerModule` calls from `onMount` / `onServerConnect`
   * record ownership against the right app.
   */
  function createContext(
    appId: string | undefined,
    connection?: AppConnectionInfo,
  ): AppContext {
    return {
      sendMessage,
      getSceneRuntime: lifecycleBridge.getSceneRuntime ?? (() => undefined),
      registerModule: (definition) => {
        if (appId !== undefined) {
          trackModuleOwnership(appId, definition.id);
        }
        moduleRegistry.register(definition);
      },
      connection,
    };
  }

  /**
   * Validate app dependencies.
   * Returns true if all dependencies are satisfied.
   */
  function validateDependencies(app: AnyAppDefinition): boolean {
    for (const depId of app.dependencies ?? []) {
      if (!state.apps[depId]) {
        logger.warn(
          LogCategory.APP,
          `App '${app.id}' requires '${depId}' which is not registered`,
        );
        return false;
      }
    }
    return true;
  }

  /**
   * Compute topological sort for app load order.
   */
  function computeLoadOrder(apps: Record<string, AnyAppInstance>): string[] {
    const inDegree: Record<string, number> = {};
    const graph: Record<string, string[]> = {};

    // Initialize
    for (const appId in apps) {
      inDegree[appId] = 0;
      graph[appId] = [];
    }

    // Build dependency graph
    for (const appId in apps) {
      const app = apps[appId];
      const deps = isComposedAppInstance(app)
        ? app.definition.dependencies
        : (app as AppInstance).definition.dependencies;

      for (const depId of deps ?? []) {
        if (depId in apps) {
          graph[depId].push(appId);
          inDegree[appId]++;
        }
      }
    }

    // Kahn's algorithm with sorted insert for determinism
    const queue = Object.keys(inDegree)
      .filter((id) => inDegree[id] === 0)
      .sort();
    const result: string[] = [];

    // Helper: insert into sorted array
    const sortedInsert = (arr: string[], item: string) => {
      let i = arr.length;
      while (i > 0 && arr[i - 1] > item) i--;
      arr.splice(i, 0, item);
    };

    while (queue.length > 0) {
      const appId = queue.shift()!;
      result.push(appId);

      for (const dependent of graph[appId]) {
        inDegree[dependent]--;
        if (inDegree[dependent] === 0) {
          sortedInsert(queue, dependent);
        }
      }
    }

    // Check for cycles
    if (result.length !== Object.keys(apps).length) {
      const missing = Object.keys(apps).filter((id) => !result.includes(id));
      logger.error(
        LogCategory.APP,
        "Circular dependency detected among apps:",
        missing,
      );
    }

    return result;
  }

  /**
   * Build message routing table from all apps.
   */
  function buildMessageRouting(
    apps: Record<string, AnyAppInstance>,
  ): Record<string, string[]> {
    const routing: Record<string, string[]> = {};

    for (const appId in apps) {
      const instance = apps[appId];
      if (!isComposedAppInstance(instance)) continue;

      // Collect message types from server state handlers
      if (instance.serverState) {
        for (const msgType of instance.serverState.handles) {
          if (!routing[msgType]) routing[msgType] = [];
          routing[msgType].push(appId);
        }
      }

      // Collect message types from sync state handlers
      if (instance.syncState) {
        for (const msgType of instance.syncState.handles) {
          if (!routing[msgType]) routing[msgType] = [];
          routing[msgType].push(appId);
        }
      }
    }

    return routing;
  }

  /**
   * Derive execution context from composition.
   */
  function deriveExecutionContext(
    composition: BaseComposition,
  ): ExecutionContext {
    const hasClient = composition.client !== undefined;
    const hasServer = composition.server !== undefined;
    const hasSync = composition.sync !== undefined;

    if (hasClient && (hasServer || hasSync)) return "hybrid";
    if (hasServer || hasSync) return "server";
    return "client";
  }

  /**
   * Register a composed app definition.
   */
  function registerComposedApp<TComposition extends BaseComposition, TConfig>(
    definition: ComposedApp<TComposition, TConfig>,
  ): void {
    const { composition } = definition;

    // Create state stores based on composition
    // deno-lint-ignore no-explicit-any
    let clientState: any;
    // deno-lint-ignore no-explicit-any
    let serverState: any;
    // deno-lint-ignore no-explicit-any
    let syncState: any;

    if (composition.client) {
      clientState = createClientStateStore(composition.client);
    }

    if (composition.server) {
      serverState = createServerStateStore(composition.server);
    }

    if (composition.sync) {
      syncState = createSyncedStateStore(composition.sync, sendMessage);
    }

    const execution = deriveExecutionContext(composition);

    const instance: ComposedAppInstance<TComposition, TConfig> = {
      definition,
      execution,
      enabled: true,
      config: undefined,
      clientState,
      serverState,
      syncState,
      setEnabled: (enabled: boolean) => {
        setState(
          produce((s) => {
            const inst = s.apps[definition.id];
            if (inst) {
              inst.enabled = enabled;
            }
          }),
        );
      },
      setConfig: (config: TConfig) => {
        setState(
          produce((s) => {
            const inst = s.apps[definition.id];
            if (inst) {
              inst.config = config as unknown;
              definition.onConfigUpdate?.(config);
            }
          }),
        );
      },
    };

    // Register app's modules
    for (const moduleDef of definition.modules ?? []) {
      trackModuleOwnership(definition.id, moduleDef.id);
      moduleRegistry.register(moduleDef);
    }

    setState(
      produce((s) => {
        // Store typed instance in heterogeneous collection
        s.apps[definition.id] = instance as AnyAppInstance;
        s.loadOrder = computeLoadOrder(s.apps);
        s.messageRouting = buildMessageRouting(s.apps);
      }),
    );

    // Call onMount with a context bound to this app, so any dynamic
    // `registerModule` calls record ownership against `definition.id`.
    const context = createContext(definition.id);
    definition.onMount?.(context);

    logger.debug(
      LogCategory.APP,
      `ComposedApp '${definition.id}' registered (execution: ${execution})`,
    );
  }

  /**
   * Register a legacy app definition.
   */
  function registerLegacyApp<TConfig>(definition: ViserApp<TConfig>): void {
    const instance: AppInstance<TConfig> = {
      definition,
      enabled: true,
      config: undefined,
      setEnabled: (enabled: boolean) => {
        setState(
          produce((s) => {
            const inst = s.apps[definition.id];
            if (inst) {
              inst.enabled = enabled;
            }
          }),
        );
      },
      setConfig: (config: TConfig) => {
        setState(
          produce((s) => {
            const inst = s.apps[definition.id];
            if (inst) {
              inst.config = config as unknown;
              (definition as ViserApp<TConfig>).onConfigUpdate?.(config);
            }
          }),
        );
      },
    };

    // Register app's modules
    for (const moduleDef of definition.modules ?? []) {
      trackModuleOwnership(definition.id, moduleDef.id);
      moduleRegistry.register(moduleDef);
    }

    setState(
      produce((s) => {
        // Store typed instance in heterogeneous collection
        s.apps[definition.id] = instance as AnyAppInstance;
        s.loadOrder = computeLoadOrder(s.apps);
      }),
    );

    // Call onMount with a context bound to this app, so any dynamic
    // `registerModule` calls record ownership against `definition.id`.
    const context = createContext(definition.id);
    definition.onMount?.(context);

    logger.debug(LogCategory.APP, `App '${definition.id}' registered`);
  }

  /**
   * Register an app definition (legacy or composed).
   */
  function register(definition: AnyAppDefinition): void {
    if (state.apps[definition.id]) {
      logger.warn(
        LogCategory.APP,
        `App '${definition.id}' is already registered`,
      );
      return;
    }

    if (!validateDependencies(definition)) {
      return;
    }

    if (isComposedApp(definition)) {
      // Type narrowing via isComposedApp provides safety
      registerComposedApp(definition as ComposedApp<BaseComposition, unknown>);
    } else {
      // Non-composed apps are legacy ViserApp instances
      registerLegacyApp(definition as ViserApp<unknown>);
    }
  }

  /**
   * Unregister an app by ID.
   */
  function unregister(appId: string): void {
    const instance = state.apps[appId];
    if (!instance) {
      return;
    }

    // Check for dependents
    const dependents = Object.values(state.apps)
      .filter((app) => {
        const deps = isComposedAppInstance(app)
          ? app.definition.dependencies
          : (app as AppInstance).definition.dependencies;
        return deps?.includes(appId);
      })
      .map((app) =>
        isComposedAppInstance(app)
          ? app.definition.id
          : (app as AppInstance).definition.id
      );

    if (dependents.length > 0) {
      logger.error(
        LogCategory.APP,
        `Cannot unregister '${appId}': apps ${
          dependents.join(", ")
        } depend on it`,
      );
      return;
    }

    // Get definition for module cleanup
    const definition = isComposedAppInstance(instance)
      ? instance.definition
      : (instance as AppInstance).definition;

    // Clean up state stores (clear pending timeouts, etc.)
    if (isComposedAppInstance(instance)) {
      instance.syncState?.clearPending();
    }

    // Release this app's claim on every module it ever registered (either
    // declared in `definition.modules` or registered dynamically via
    // `registerModule`). Modules with other living owners are kept alive;
    // only the last release triggers `moduleRegistry.unregister`.
    const ownedModuleIds: string[] = [];
    for (const [moduleId, owners] of moduleOwners) {
      if (owners.has(appId)) {
        ownedModuleIds.push(moduleId);
      }
    }
    for (const moduleId of ownedModuleIds) {
      releaseModuleOwnership(appId, moduleId);
    }

    // Remove the app from the store *before* invoking `onUnmount`. The
    // previous order let `onUnmount` look itself up via `getApp(appId)`,
    // which confusingly suggested the app was still alive while it was
    // tearing itself down.
    setState(
      produce((s) => {
        delete s.apps[appId];
        s.loadOrder = computeLoadOrder(s.apps);
        s.messageRouting = buildMessageRouting(s.apps);
      }),
    );

    // Call onUnmount last so the app sees a consistent post-removal view.
    definition.onUnmount?.();
  }

  /**
   * Get an app instance by ID.
   */
  function getApp<TConfig>(appId: string): AnyAppInstance | undefined {
    return state.apps[appId];
  }

  /**
   * Get all registered apps in load order.
   */
  function getAllApps(): AnyAppInstance[] {
    return state.loadOrder.map((id) => state.apps[id]).filter(Boolean);
  }

  /**
   * Get all enabled apps in load order.
   */
  function getEnabledApps(): AnyAppInstance[] {
    return getAllApps().filter((app) => app.enabled);
  }

  /**
   * Handle app info from server.
   */
  function handleAppInfo(apps: AppInfo[]): void {
    for (const appInfo of apps) {
      const instance = state.apps[appInfo.app_id];
      if (instance && appInfo.enabled !== undefined) {
        instance.setEnabled(appInfo.enabled);
      }
    }
  }

  /**
   * Handle app enable/disable from server.
   */
  function handleAppEnable(appId: string, enabled: boolean): void {
    const instance = state.apps[appId];
    if (instance) {
      instance.setEnabled(enabled);
    }
  }

  /**
   * Route a message to apps that handle it.
   * Returns true if at least one handler actually processed the message.
   * When `appId` is provided, only that routed owner is allowed to handle it.
   *
   * Note: A message is considered "handled" only if a handler function
   * was invoked for it. If the message type is in the routing table but
   * no app's store actually has a handler, this returns false.
   */
  function routeMessage(msg: Message, appId?: string): boolean {
    const appIds = appId
      ? state.messageRouting[msg.type]?.filter((candidate) =>
        candidate === appId
      )
      : state.messageRouting[msg.type];
    if (!appIds || appIds.length === 0) {
      return false;
    }

    let handled = false;

    for (const appId of appIds) {
      const instance = state.apps[appId];
      if (!instance || !instance.enabled) continue;

      if (!isComposedAppInstance(instance)) continue;

      try {
        // Try server state handler - returns true if it processed
        const serverHandled = instance.serverState?.applyMessage(msg) ?? false;

        // Try sync state handler - returns true if it processed
        const syncHandled = instance.syncState?.applyFromServer(msg) ?? false;

        if (serverHandled || syncHandled) {
          handled = true;
        }
      } catch (error) {
        logger.error(
          LogCategory.APP,
          `Error in ${appId} handling ${msg.type}:`,
          error,
        );
        // Continue processing other handlers
      }
    }

    // Log warning if message was routed but nothing actually handled it
    if (!handled && appIds.length > 0) {
      logger.warn(
        LogCategory.APP,
        `Message '${msg.type}' was routed to apps [${
          appIds.join(", ")
        }] but no handler processed it`,
      );
    }

    return handled;
  }

  /**
   * Handle connection state change.
   * Calls lifecycle hooks and manages state stores.
   *
   * Note: We snapshot the app list before iteration to prevent issues
   * if lifecycle hooks modify the registry (register/unregister apps).
   */
  function handleConnectionChange(
    connected: boolean,
    details?: AppConnectionInfo | AppDisconnectInfo,
  ): void {
    const connectionInfo = connected
      ? details as AppConnectionInfo | undefined
      : undefined;
    const disconnectInfo = connected
      ? undefined
      : details as AppDisconnectInfo | undefined;
    const replayBroadcast = connectionInfo?.replayBroadcast ?? true;
    const preserveServerState = disconnectInfo?.preserveServerState ?? false;

    // Snapshot to prevent modification during iteration
    const appsToNotify = state.loadOrder
      .map((id) => state.apps[id])
      .filter((app): app is AnyAppInstance => app != null && app.enabled);

    for (const app of appsToNotify) {
      const definition = isComposedAppInstance(app)
        ? app.definition
        : (app as AppInstance).definition;

      try {
        if (connected) {
          // Reset server/sync state only when the server will replay broadcast state.
          if (isComposedAppInstance(app)) {
            if (replayBroadcast) {
              app.serverState?.reset();
              app.syncState?.reset();
            } else {
              app.syncState?.clearPending();
            }
            // Client state is preserved
          }

          // Bind context to this app so any `registerModule` calls during
          // `onServerConnect` record ownership against `definition.id`.
          definition.onServerConnect?.(
            createContext(definition.id, connectionInfo),
          );
        } else {
          // Handle disconnect
          if (isComposedAppInstance(app)) {
            if (!preserveServerState) {
              app.serverState?.handleDisconnect();
            }
            app.syncState?.clearPending();
          }

          definition.onServerDisconnect?.();
        }
      } catch (error) {
        // Log but don't rethrow - continue notifying other apps
        logger.error(
          LogCategory.APP,
          `Error in ${definition.id} handling connection change:`,
          error,
        );
      }
    }

    logger.debug(
      LogCategory.APP,
      `Connection state changed: ${connected ? "connected" : "disconnected"}`,
    );
  }

  /**
   * Check if an app is registered.
   */
  function hasApp(appId: string): boolean {
    return appId in state.apps;
  }

  /**
   * Get apps that can handle a specific message type.
   */
  function getHandlersForMessage(messageType: string): string[] {
    return state.messageRouting[messageType] ?? [];
  }

  return {
    // State accessors
    get apps() {
      return state.apps;
    },
    get loadOrder() {
      return state.loadOrder;
    },
    get messageRouting() {
      return state.messageRouting;
    },

    // Registration
    register,
    unregister,
    hasApp,

    // Lookups
    getApp,
    getAllApps,
    getEnabledApps,
    getHandlersForMessage,

    // Message routing
    routeMessage,

    // Message handlers
    handleAppInfo,
    handleAppEnable,
    handleConnectionChange,
  };
}

/**
 * Type for the app registry instance.
 */
export type AppRegistry = ReturnType<typeof createAppRegistry>;
