/**
 * StatusBar state access hook.
 *
 * Provides typed access to the StatusBar app's server and client state.
 */

import { type Accessor } from "solid-js";
import type {
  StatusBarClientState,
  StatusBarServerState,
} from "../core/statusBar.ts";
import { useAppClientState, useAppServerState } from "./useAppState.ts";

/**
 * Access the StatusBar's server state.
 *
 * @returns Accessor to StatusBarServerState, or undefined if not ready
 *
 * @example
 * ```typescript
 * const state = useStatusBarServerState();
 *
 * // Get sorted item IDs
 * const items = () => state()?.sortedIds ?? [];
 *
 * // Get specific item
 * const item = () => state()?.itemsById[itemId];
 * ```
 */
export function useStatusBarServerState(): Accessor<
  StatusBarServerState | undefined
> {
  return useAppServerState<StatusBarServerState>("core.status-bar");
}

/**
 * Access the StatusBar's client state.
 *
 * @returns Accessor to StatusBarClientState, or undefined if not ready
 *
 * @example
 * ```typescript
 * const state = useStatusBarClientState();
 *
 * // Check collapsed state
 * const collapsed = () => state()?.collapsed ?? false;
 * ```
 */
export function useStatusBarClientState(): Accessor<
  StatusBarClientState | undefined
> {
  return useAppClientState<StatusBarClientState>("core.status-bar");
}

/**
 * Access both StatusBar states.
 *
 * Convenience hook that returns both server and client state accessors.
 *
 * @returns Object with server and client state accessors
 */
export function useStatusBarState() {
  return {
    server: useStatusBarServerState(),
    client: useStatusBarClientState(),
  };
}
