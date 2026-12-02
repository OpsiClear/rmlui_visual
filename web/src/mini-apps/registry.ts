/**
 * Mini-App Registry.
 *
 * Manages registration, activation, and lookup of mini-apps.
 * Does NOT replace the toolbar store — coexists with it.
 */

import { createMemo } from "solid-js";
import { createStore, produce } from "solid-js/store";
import type { MiniAppDefinition, MiniAppRenderTarget } from "./types.ts";

export interface MiniAppRegistryState {
  /** All registered mini-apps keyed by id. */
  apps: Record<string, MiniAppDefinition>;
  /** Currently active mini-app per render target (one at a time per slot). */
  activeByTarget: Record<string, string | null>;
}

export interface MiniAppRegistry {
  /** Reactive state. */
  readonly state: MiniAppRegistryState;

  /** Register a mini-app.  Returns an unregister function. */
  register(def: MiniAppDefinition): () => void;

  /** Unregister by id. */
  unregister(id: string): void;

  /** Get sorted mini-apps for a render target. */
  getAppsForTarget(target: MiniAppRenderTarget): MiniAppDefinition[];

  /** Activate a mini-app (open its panel / modal / floating view). */
  activate(id: string): void;

  /** Deactivate a mini-app. */
  deactivate(id: string): void;

  /** Toggle activation. */
  toggle(id: string): void;

  /** Get the active mini-app id for a target, or null. */
  getActiveForTarget(target: MiniAppRenderTarget): string | null;

  /** Check if a specific mini-app is active. */
  isActive(id: string): boolean;

  /** Get a mini-app definition by id, or undefined. */
  get(id: string): MiniAppDefinition | undefined;
}

export function createMiniAppRegistry(): MiniAppRegistry {
  const [state, setState] = createStore<MiniAppRegistryState>({
    apps: {},
    activeByTarget: {},
  });

  const register = (def: MiniAppDefinition): () => void => {
    setState(
      produce((s) => {
        s.apps[def.id] = def;
      }),
    );
    return () => unregister(def.id);
  };

  const unregister = (id: string): void => {
    const app = state.apps[id];
    if (!app) return;

    // Deactivate if active
    if (state.activeByTarget[app.renderTarget] === id) {
      app.onDeactivate?.();
      setState(
        produce((s) => {
          s.activeByTarget[app.renderTarget] = null;
        }),
      );
    }

    setState(
      produce((s) => {
        delete s.apps[id];
      }),
    );
  };

  const getAppsForTarget = (
    target: MiniAppRenderTarget,
  ): MiniAppDefinition[] => {
    return Object.values(state.apps)
      .filter((a) => a.renderTarget === target)
      .sort((a, b) => (a.priority ?? 100) - (b.priority ?? 100));
  };

  const activate = (id: string): void => {
    const app = state.apps[id];
    if (!app) return;

    // Deactivate current active in same target
    const currentId = state.activeByTarget[app.renderTarget];
    if (currentId && currentId !== id) {
      state.apps[currentId]?.onDeactivate?.();
    }

    setState(
      produce((s) => {
        s.activeByTarget[app.renderTarget] = id;
      }),
    );
    app.onActivate?.();
  };

  const deactivate = (id: string): void => {
    const app = state.apps[id];
    if (!app) return;
    if (state.activeByTarget[app.renderTarget] !== id) return;

    app.onDeactivate?.();
    setState(
      produce((s) => {
        s.activeByTarget[app.renderTarget] = null;
      }),
    );
  };

  const toggle = (id: string): void => {
    if (isActive(id)) {
      deactivate(id);
    } else {
      activate(id);
    }
  };

  const getActiveForTarget = (
    target: MiniAppRenderTarget,
  ): string | null => {
    return state.activeByTarget[target] ?? null;
  };

  const isActive = (id: string): boolean => {
    const app = state.apps[id];
    if (!app) return false;
    return state.activeByTarget[app.renderTarget] === id;
  };

  const get = (id: string): MiniAppDefinition | undefined => {
    return state.apps[id];
  };

  return {
    state,
    register,
    unregister,
    getAppsForTarget,
    activate,
    deactivate,
    toggle,
    getActiveForTarget,
    isActive,
    get,
  };
}
