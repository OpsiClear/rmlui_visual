/**
 * Module registry for the viser client.
 *
 * Manages registration, lookup, and lifecycle of client-side modules.
 */

import { createStore, produce, reconcile } from "solid-js/store";
import type {
  ModuleActions,
  ModuleDefinition,
  ModuleInfo,
  ModuleInstance,
  PanelEntry,
  PanelSlot,
} from "./types.ts";

/**
 * Internal state for the module registry.
 */
interface RegistryState {
  modules: Record<string, ModuleInstance>;
  moduleOrder: string[];
}

/**
 * Creates a module registry for managing client-side modules.
 *
 * @param sendMessage Function to send messages to the server
 * @returns Module registry instance
 */
export function createModuleRegistry(
  sendMessage: (message: unknown) => void,
) {
  const [state, setState] = createStore<RegistryState>({
    modules: {},
    moduleOrder: [],
  });

  // Queue for state updates received before module registration
  const pendingStateUpdates: Record<string, Record<string, unknown>> = {};

  /**
   * Create actions for a module instance.
   */
  function createActions(moduleId: string): ModuleActions {
    return {
      dispatch: (action: string, payload: Record<string, unknown> = {}) => {
        sendMessage({
          type: "ModuleActionMessage",
          module_id: moduleId,
          action,
          payload,
        });
      },
      updateLocal: (updates: Record<string, unknown>) => {
        setState(
          produce((s) => {
            const instance = s.modules[moduleId];
            if (instance?.state && typeof instance.state === "object") {
              // Use Object.assign to preserve SolidJS reactivity
              Object.assign(instance.state as Record<string, unknown>, updates);
            }
          }),
        );
      },
    };
  }

  /**
   * Register a module definition.
   */
  function register<TState>(definition: ModuleDefinition<TState>): void {
    if (state.modules[definition.id]) {
      console.warn(`Module '${definition.id}' is already registered`);
      return;
    }

    const actions = createActions(definition.id);

    const instance: ModuleInstance<TState> = {
      definition,
      state: definition.initialState,
      setState: (newState: TState) => {
        setState(
          produce((s) => {
            const inst = s.modules[definition.id];
            if (inst) {
              const prevState = inst.state as TState;
              // Use reconcile for efficient state replacement while preserving reactivity
              inst.state = reconcile(newState as object)(inst.state as object);
              definition.onStateUpdate?.(inst.state as TState, prevState);
            }
          }),
        );
      },
      updateState: (updates: Partial<TState>) => {
        setState(
          produce((s) => {
            const inst = s.modules[definition.id];
            if (inst?.state && typeof inst.state === "object") {
              const prevState = inst.state as TState;
              // Use Object.assign to preserve SolidJS reactivity
              Object.assign(inst.state as Record<string, unknown>, updates);
              definition.onStateUpdate?.(inst.state as TState, prevState);
            }
          }),
        );
      },
      enabled: true,
      setEnabled: (enabled: boolean) => {
        setState(
          produce((s) => {
            const inst = s.modules[definition.id];
            if (inst) {
              inst.enabled = enabled;
            }
          }),
        );
      },
      actions,
    };

    setState(
      produce((s) => {
        // deno-lint-ignore no-explicit-any
        s.modules[definition.id] = instance as any;
        if (!s.moduleOrder.includes(definition.id)) {
          s.moduleOrder.push(definition.id);
        }
      }),
    );

    // Apply any pending state updates that arrived before registration
    if (pendingStateUpdates[definition.id]) {
      const pendingState = pendingStateUpdates[definition.id];
      delete pendingStateUpdates[definition.id];
      // Apply the pending state
      instance.setState(pendingState as TState);
    }

    // Call onMount after registration
    definition.onMount?.({
      sendMessage,
    });
  }

  /**
   * Unregister a module by ID.
   */
  function unregister(moduleId: string): void {
    const instance = state.modules[moduleId];
    if (instance) {
      instance.definition.onUnmount?.();
      setState(
        produce((s) => {
          delete s.modules[moduleId];
          s.moduleOrder = s.moduleOrder.filter((id) => id !== moduleId);
        }),
      );
    }
  }

  /**
   * Get a module instance by ID.
   */
  function getModule<TState>(
    moduleId: string,
  ): ModuleInstance<TState> | undefined {
    return state.modules[moduleId] as ModuleInstance<TState> | undefined;
  }

  /**
   * Get all registered module instances.
   */
  function getAllModules(): ModuleInstance[] {
    return state.moduleOrder.map((id) => state.modules[id]).filter(Boolean);
  }

  /**
   * Get all enabled modules.
   */
  function getEnabledModules(): ModuleInstance[] {
    return getAllModules().filter((m) => m.enabled);
  }

  /**
   * Get panels for a specific slot.
   */
  function getPanelsForSlot(slot: PanelSlot): PanelEntry[] {
    const panels: PanelEntry[] = [];

    for (const instance of getEnabledModules()) {
      const modulePanels = instance.definition.panels ?? [];
      for (const panel of modulePanels) {
        if (panel.slot === slot) {
          panels.push({
            moduleId: instance.definition.id,
            slot: panel.slot,
            component: panel.component,
            priority: panel.priority ?? 100,
            displayName: panel.displayName,
          });
        }
      }
    }

    // Sort by priority (lower = higher priority)
    return panels.sort((a, b) => a.priority - b.priority);
  }

  /**
   * Handle module state update from server.
   */
  function handleStateUpdate(
    moduleId: string,
    newState: Record<string, unknown>,
  ): void {
    // Check if module is registered
    if (!state.modules[moduleId]) {
      // Queue state update for later application when module registers
      pendingStateUpdates[moduleId] = newState;
      return;
    }

    // Use atomic update to avoid race conditions
    setState(
      produce((s) => {
        const inst = s.modules[moduleId];
        if (inst) {
          const prevState = inst.state;
          const definition = inst.definition;
          // Use reconcile for efficient diffing
          inst.state = reconcile(newState)(inst.state as object);
          definition.onStateUpdate?.(inst.state, prevState);
        }
      }),
    );
  }

  /**
   * Handle module registration from server.
   */
  function handleModuleRegister(modules: ModuleInfo[]): void {
    for (const moduleInfo of modules) {
      const instance = state.modules[moduleInfo.module_id];
      if (instance) {
        instance.setEnabled(moduleInfo.enabled);
      }
    }
  }

  /**
   * Handle module enable/disable from server.
   */
  function handleModuleEnable(moduleId: string, enabled: boolean): void {
    const instance = state.modules[moduleId];
    if (instance) {
      instance.setEnabled(enabled);
    }
  }

  /**
   * Check if a module is registered.
   */
  function hasModule(moduleId: string): boolean {
    return moduleId in state.modules;
  }

  return {
    // State accessors
    get modules() {
      return state.modules;
    },
    get moduleOrder() {
      return state.moduleOrder;
    },

    // Registration
    register,
    unregister,
    hasModule,

    // Lookups
    getModule,
    getAllModules,
    getEnabledModules,
    getPanelsForSlot,

    // Message handlers
    handleStateUpdate,
    handleModuleRegister,
    handleModuleEnable,
  };
}

/**
 * Type for the module registry instance.
 */
export type ModuleRegistry = ReturnType<typeof createModuleRegistry>;
