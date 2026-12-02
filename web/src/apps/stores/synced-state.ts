/**
 * Synced state store implementation.
 *
 * Creates a SolidJS store for bidirectional state synchronization
 * between client and server. Supports throttling and conflict resolution.
 */

import { createStore, produce, reconcile, unwrap } from "solid-js/store";
import type { Message } from "../../WebsocketMessages.ts";
import type {
  ConflictStrategy,
  SyncedStateStore,
  SyncState,
} from "../state-types.ts";
import { LogCategory, logger } from "../../utils/logger.ts";

/**
 * Create a synced state store from a SyncState definition.
 *
 * Features:
 * - Bidirectional sync (client <-> server)
 * - Optional throttling for client -> server updates
 * - Conflict resolution strategies
 * - Colocated message handlers for server -> client
 *
 * @param def Synced state definition
 * @param sendMessage Function to send messages to server
 * @returns SyncedStateStore instance
 *
 * @example
 * ```typescript
 * const store = createSyncedStateStore(
 *   {
 *     initial: { value: 0 },
 *     toServer: (state, prev) => ({
 *       type: 'UpdateValueMessage',
 *       value: state.value,
 *     }),
 *     handlers: {
 *       SetValueMessage: (state, msg) => { state.value = msg.value; },
 *     },
 *     throttleMs: 50,
 *     conflictStrategy: 'server-wins',
 *   },
 *   (msg) => websocket.send(msg)
 * );
 *
 * // Client-side update (triggers server sync)
 * store.setFromClient({ value: 42 });
 *
 * // Apply server message
 * store.applyFromServer({ type: 'SetValueMessage', value: 100 });
 * ```
 */
export function createSyncedStateStore<T extends Record<string, unknown>, TOut>(
  def: SyncState<T, TOut>,
  sendMessage: (msg: unknown) => void,
): SyncedStateStore<T> {
  // Validate that initial is cloneable (catches functions, symbols, etc.)
  let initialState: T;
  try {
    initialState = structuredClone(def.initial);
  } catch (error) {
    throw new Error(
      `SyncState initial contains non-cloneable values (functions, symbols, DOM nodes, etc.): ${error}`,
    );
  }

  const [state, setState] = createStore<T>(initialState);

  // Throttle state
  let lastSentAt = 0;
  let pendingTimeout: ReturnType<typeof setTimeout> | null = null;
  let pendingPrevState: T | null = null;

  // Server update tracking for conflict resolution
  let lastServerUpdateAt = 0;
  let pendingClientUpdate = false;

  // Extract handled message types from the handlers object
  const handles = Object.keys(def.handlers) as readonly string[];

  const conflictStrategy: ConflictStrategy = def.conflictStrategy ??
    "server-wins";
  const throttleMs = def.throttleMs ?? 0;

  /**
   * Send update to server, respecting throttle settings.
   */
  function sendThrottled(newState: T, prevState: T): void {
    const now = Date.now();

    if (throttleMs === 0 || now - lastSentAt >= throttleMs) {
      // Send immediately
      sendMessage(def.toServer(newState, prevState));
      lastSentAt = now;
      pendingTimeout = null;
      pendingPrevState = null;
    } else if (!pendingTimeout) {
      // Schedule throttled send
      pendingPrevState = prevState;
      const delay = throttleMs - (now - lastSentAt);
      pendingTimeout = setTimeout(() => {
        if (pendingPrevState !== null) {
          sendMessage(def.toServer(state, pendingPrevState));
          lastSentAt = Date.now();
        }
        pendingTimeout = null;
        pendingPrevState = null;
      }, delay);
    }
    // If pending timeout exists, the latest state will be sent when it fires
  }

  return {
    get state() {
      return state;
    },

    get handles() {
      return handles;
    },

    setFromClient(updates: Partial<T>): void {
      let prev: T;
      try {
        prev = structuredClone(unwrap(state)) as T;
      } catch (error) {
        logger.error(
          LogCategory.APP,
          "Failed to clone state in setFromClient:",
          error,
        );
        return;
      }

      // Apply optimistic update
      setState(produce((s) => {
        Object.assign(s, updates);
      }));

      pendingClientUpdate = true;

      // Send to server (throttled)
      try {
        sendThrottled(unwrap(state) as T, prev);
      } catch (error) {
        logger.error(
          LogCategory.APP,
          "Failed to send update to server:",
          error,
        );
        // Optimistic update remains, but server won't know
      }
    },

    applyFromServer(msg: Message): boolean {
      // Runtime validation: ensure msg has expected shape
      if (!msg || typeof msg !== "object" || typeof msg.type !== "string") {
        logger.warn(
          LogCategory.APP,
          "Invalid message structure received:",
          msg,
        );
        return false;
      }

      const handler = def.handlers[msg.type as keyof typeof def.handlers];

      // Always reset pending flag when server responds, even if no handler.
      // This prevents the flag from getting stuck if the message type has no handler.
      const hadPendingUpdate = pendingClientUpdate;
      pendingClientUpdate = false;

      if (!handler) return false;

      // Validate handler is a function (guards against prototype pollution)
      if (typeof handler !== "function") {
        logger.error(
          LogCategory.APP,
          `Handler for ${msg.type} is not a function`,
        );
        return false;
      }

      const now = Date.now();

      // Handle conflict resolution
      // Note: "last-write-wins" is unreliable without server timestamps.
      // We only skip server updates if there's a pending throttled client
      // update that hasn't been sent yet.
      if (hadPendingUpdate && conflictStrategy === "last-write-wins") {
        // Only skip if we have a pending timeout (client update not yet sent)
        if (pendingTimeout !== null) {
          // Client update is pending transmission, keep optimistic update
          pendingClientUpdate = true; // Restore flag since we're not applying
          lastServerUpdateAt = now;
          return false; // Skipped due to conflict resolution
        }
        // Otherwise, server update takes precedence (already sent, this is response)
      }

      // Apply server update
      try {
        setState(produce((s) => {
          handler(s as T, msg);
        }));
        lastServerUpdateAt = now;
        return true;
      } catch (error) {
        logger.error(
          LogCategory.APP,
          `Error in synced state handler for ${msg.type}:`,
          error,
        );
        // Don't rethrow - continue processing
        lastServerUpdateAt = now;
        return false;
      }
    },

    clearPending(): void {
      if (pendingTimeout) {
        clearTimeout(pendingTimeout);
        pendingTimeout = null;
      }
      pendingPrevState = null;
      pendingClientUpdate = false;
    },

    reset(): void {
      // Clear any pending updates
      if (pendingTimeout) {
        clearTimeout(pendingTimeout);
        pendingTimeout = null;
      }
      pendingPrevState = null;
      pendingClientUpdate = false;
      lastSentAt = 0;
      lastServerUpdateAt = 0;

      // Reset to initial state
      setState(reconcile(structuredClone(def.initial)));
    },
  };
}
