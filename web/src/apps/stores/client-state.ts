/**
 * Client state store implementation.
 *
 * Creates a SolidJS store for client-only state with optional
 * localStorage persistence.
 */

import { createStore, produce, reconcile } from "solid-js/store";
import type { ClientState, ClientStateStore } from "../state-types.ts";
import { LogCategory, logger } from "../../utils/logger.ts";

function filterStoredStateKeys<T extends Record<string, unknown>>(
  initialTemplate: T,
  parsed: Partial<T>,
): Partial<T> {
  const filtered: Partial<T> = {};
  for (const key of Object.keys(initialTemplate) as (keyof T)[]) {
    if (key in parsed) {
      filtered[key] = parsed[key];
    }
  }
  return filtered;
}

/**
 * Create a client state store from a ClientState definition.
 *
 * Features:
 * - SolidJS reactive store
 * - Optional localStorage persistence
 * - Automatic restore on creation
 *
 * @param def Client state definition
 * @returns ClientStateStore instance
 *
 * @example
 * ```typescript
 * const store = createClientStateStore({
 *   initial: { collapsed: false, fontSize: 14 },
 *   persist: true,
 *   persistKey: 'my-app-prefs',
 * });
 *
 * // Access state
 * console.log(store.state.collapsed);
 *
 * // Update single key
 * store.set('collapsed', true);
 *
 * // Update multiple keys
 * store.update({ collapsed: true, fontSize: 16 });
 * ```
 */
export function createClientStateStore<T extends Record<string, unknown>>(
  def: ClientState<T>,
): ClientStateStore<T> {
  let initialTemplate: T;
  try {
    initialTemplate = structuredClone(def.initial);
  } catch (error) {
    throw new Error(
      `ClientState initial contains non-cloneable values (functions, symbols, DOM nodes, etc.): ${error}`,
    );
  }

  // Try to restore from localStorage if persistence is enabled
  let initial = structuredClone(initialTemplate);
  if (def.persist && def.persistKey) {
    try {
      const stored = localStorage.getItem(def.persistKey);
      if (stored) {
        const parsed = JSON.parse(stored) as Partial<T>;
        // Merge only known keys with initial to handle schema changes without
        // rehydrating stale fields from older snapshots.
        initial = {
          ...initialTemplate,
          ...filterStoredStateKeys(initialTemplate, parsed),
        };
      }
    } catch (e) {
      // Ignore parse errors, use default initial
      logger.warn(
        LogCategory.APP,
        `Failed to restore state from localStorage key '${def.persistKey}':`,
        e,
      );
    }
  }

  const [state, setState] = createStore<T>(structuredClone(initial));

  /**
   * Persist current state to localStorage.
   */
  function persistState(): void {
    if (def.persist && def.persistKey) {
      try {
        localStorage.setItem(def.persistKey, JSON.stringify(state));
      } catch (e) {
        logger.warn(
          LogCategory.APP,
          `Failed to persist state to localStorage key '${def.persistKey}':`,
          e,
        );
      }
    }
  }

  return {
    get state() {
      return state;
    },

    set<K extends keyof T>(key: K, value: T[K]): void {
      setState(produce((s) => {
        (s as T)[key] = value;
      }));
      persistState();
    },

    update(partial: Partial<T>): void {
      setState(produce((s) => {
        Object.assign(s, partial);
      }));
      persistState();
    },

    reset(): void {
      setState(reconcile(structuredClone(initialTemplate)));
      // Clear persisted state on reset
      if (def.persist && def.persistKey) {
        try {
          localStorage.removeItem(def.persistKey);
        } catch (e) {
          // Ignore
        }
      }
    },
  };
}
