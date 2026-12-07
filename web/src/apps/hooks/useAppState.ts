/**
 * Generic app state access hooks.
 *
 * These hooks provide type-safe access to any app's state stores.
 * They return accessor functions for proper SolidJS reactivity.
 */

import { type Accessor, createMemo } from "solid-js";
import { useViewer } from "../../context/ViewerContext.tsx";
import { isComposedAppInstance } from "../types.ts";
import type { AppComposition, ComposedAppInstance } from "../types.ts";

/**
 * Get a composed app instance by ID.
 *
 * @param appId The app ID to look up
 * @returns The app instance or undefined if not found/not composed
 */
export function useComposedApp<
  // deno-lint-ignore no-explicit-any
  TComposition extends AppComposition<any, any, any> = AppComposition<
    unknown,
    unknown,
    unknown
  >,
  TConfig = unknown,
>(
  appId: string,
): Accessor<ComposedAppInstance<TComposition, TConfig> | undefined> {
  const { appRegistry } = useViewer();

  return createMemo(() => {
    const instance = appRegistry.getApp(appId);
    if (!instance || !isComposedAppInstance(instance)) {
      return undefined;
    }
    return instance as ComposedAppInstance<TComposition, TConfig>;
  });
}

/**
 * Generic hook to access any app's server state.
 *
 * SolidJS Pattern: createMemo wraps the lookup to cache the result.
 * The returned accessor provides fine-grained reactivity when reading
 * nested properties.
 *
 * @param appId The app ID
 * @returns Accessor to the server state, or undefined if not found
 *
 * @example
 * ```typescript
 * const state = useAppServerState<ControlPanelServerState>("core.control-panel");
 *
 * // Use in JSX - creates dependency
 * <div>{state()?.label}</div>
 * ```
 */
export function useAppServerState<T>(
  appId: string,
): Accessor<T | undefined> {
  const app = useComposedApp(appId);

  return createMemo(() => {
    const instance = app();
    if (!instance?.serverState) return undefined;
    // The serverState.state is a SolidJS store - reading properties creates dependencies
    return instance.serverState.state as T;
  });
}

/**
 * Generic hook to access any app's client state.
 *
 * @param appId The app ID
 * @returns Accessor to the client state, or undefined if not found
 *
 * @example
 * ```typescript
 * const state = useAppClientState<StatusBarClientState>("core.status-bar");
 *
 * // Use in JSX
 * <div>{state()?.collapsed ? "Collapsed" : "Expanded"}</div>
 * ```
 */
export function useAppClientState<T>(
  appId: string,
): Accessor<T | undefined> {
  const app = useComposedApp(appId);

  return createMemo(() => {
    const instance = app();
    if (!instance?.clientState) return undefined;
    return instance.clientState.state as T;
  });
}

/**
 * Generic hook to access any app's state (client, server, or sync).
 *
 * @param appId The app ID
 * @param stateType Which state type to access
 * @returns Accessor to the state, or undefined if not found
 *
 * @example
 * ```typescript
 * const serverState = useAppState<MyServerState>("my-app", "server");
 * const clientState = useAppState<MyClientState>("my-app", "client");
 * ```
 */
export function useAppState<T>(
  appId: string,
  stateType: "client" | "server" | "sync",
): Accessor<T | undefined> {
  const app = useComposedApp(appId);

  return createMemo(() => {
    const instance = app();
    if (!instance) return undefined;

    if (stateType === "client") {
      return instance.clientState?.state as T | undefined;
    }
    if (stateType === "server") {
      return instance.serverState?.state as T | undefined;
    }
    if (stateType === "sync") {
      return instance.syncState?.state as T | undefined;
    }
    return undefined;
  });
}
