/**
 * Server state store implementation.
 *
 * Creates a SolidJS store for server-driven state where the server
 * is the source of truth. State is updated via message handlers
 * and resets to fallback on disconnect.
 */

import { createStore, produce, reconcile, unwrap } from "solid-js/store";
import type { Message } from "../../WebsocketMessages.ts";
import type { ServerState, ServerStateStore } from "../state-types.ts";
import { LogCategory, logger } from "../../utils/logger.ts";

/**
 * Create a server state store from a ServerState definition.
 *
 * Features:
 * - Colocated message handlers
 * - Automatic reset on disconnect (or custom behavior)
 * - Type-safe message routing
 *
 * @param def Server state definition with handlers
 * @returns ServerStateStore instance
 *
 * @example
 * ```typescript
 * const store = createServerStateStore({
 *   fallback: { items: [] as string[] },
 *   handlers: {
 *     AddItemMessage: (state, msg) => { state.items.push(msg.item); },
 *     ClearItemsMessage: (state) => { state.items = []; },
 *   },
 * });
 *
 * // Apply a message from server
 * store.applyMessage({ type: 'AddItemMessage', item: 'test' });
 *
 * // Handle disconnect
 * store.handleDisconnect();
 * ```
 */
export function createServerStateStore<T extends Record<string, unknown>>(
  def: ServerState<T>,
): ServerStateStore<T> {
  // Validate that fallback is cloneable (catches functions, symbols, etc.)
  let initialState: T;
  try {
    initialState = structuredClone(def.fallback);
  } catch (error) {
    throw new Error(
      `ServerState fallback contains non-cloneable values (functions, symbols, DOM nodes, etc.): ${error}`,
    );
  }

  const [state, setState] = createStore<T>(initialState);

  // Extract handled message types from the handlers object
  const handles = Object.keys(def.handlers) as readonly string[];

  return {
    get state() {
      return state;
    },

    get handles() {
      return handles;
    },

    mutateLocal(mutator: (state: T) => void): void {
      setState(produce((s) => {
        mutator(s as T);
      }));
    },

    applyMessage(msg: Message): boolean {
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
      if (!handler) {
        return false;
      }

      // Validate handler is a function (guards against prototype pollution)
      if (typeof handler !== "function") {
        logger.error(
          LogCategory.APP,
          `Handler for ${msg.type} is not a function`,
        );
        return false;
      }

      try {
        setState(produce((s) => {
          handler(s as T, msg);
        }));
        return true;
      } catch (error) {
        logger.error(
          LogCategory.APP,
          `Error in server state handler for ${msg.type}:`,
          error,
        );
        // Don't rethrow - let other handlers continue
        return false;
      }
    },

    handleDisconnect(): void {
      try {
        if (def.onDisconnect) {
          // Disconnect handlers may need access to live resources like blob URLs.
          // Unwrap Solid's proxy first, then clone when the contents support it.
          const unwrappedState = unwrap(state);
          let stateCopy = unwrappedState;
          try {
            stateCopy = structuredClone(unwrappedState);
          } catch {
            // Fall back to the unwrapped value when the state contains resources
            // like Window references or other non-cloneable browser objects.
          }
          const newState = def.onDisconnect(stateCopy);
          setState(reconcile(newState));
        } else {
          // Default: reset to fallback
          setState(reconcile(structuredClone(def.fallback)));
        }
      } catch (error) {
        logger.error(
          LogCategory.APP,
          "Error in handleDisconnect, falling back to default:",
          error,
        );
        // Fallback on error
        try {
          setState(reconcile(structuredClone(def.fallback)));
        } catch (e) {
          logger.error(LogCategory.APP, "Failed to reset to fallback:", e);
        }
      }
    },

    reset(): void {
      setState(reconcile(structuredClone(def.fallback)));
    },
  };
}
