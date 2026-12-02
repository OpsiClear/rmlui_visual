/**
 * ControlPanel state access hooks.
 *
 * The composed app now owns both server-authored GUI structure/theme state and
 * the client-owned left-panel UI state. These hooks provide the typed access
 * surface components should use instead of any legacy gui-store references.
 */

import { type Accessor, createMemo } from "solid-js";
import type {
  ControlPanelClientState,
  ControlPanelComposition,
  ControlPanelServerState,
  GuiComponentMessage,
} from "../core/controlPanel.ts";
import {
  batchAddGuiComponents,
  ensureGuiContainer,
  updateGuiComponentProps,
} from "../core/controlPanelModel.ts";
import {
  useAppClientState,
  useAppServerState,
  useComposedApp,
} from "./useAppState.ts";

/**
 * Access the ControlPanel's server state.
 *
 * The returned accessor provides fine-grained reactivity. Reading specific
 * properties like `state()?.guiConfigFromUuid[uuid]` creates a dependency
 * only on that specific path.
 *
 * @returns Accessor to ControlPanelServerState (always defined due to fallback)
 *
 * @example
 * ```typescript
 * const state = useControlPanelState();
 *
 * // Read specific config - fine-grained dependency
 * const config = () => state()?.guiConfigFromUuid[props.uuid];
 *
 * // Read container version - only triggers when this container changes
 * const version = () => state()?.containerVersion["left_panel"];
 * ```
 */
export function useControlPanelServerState(): Accessor<
  ControlPanelServerState | undefined
> {
  const appState = useAppServerState<ControlPanelServerState>(
    "core.control-panel",
  );

  return createMemo<ControlPanelServerState | undefined>(() => appState());
}

/**
 * Access the ControlPanel's client-owned panel state.
 *
 * This state is purely local UI state and is owned by the composed app.
 */
export function useControlPanelClientState(): Accessor<
  ControlPanelClientState | undefined
> {
  const appState = useAppClientState<ControlPanelClientState>(
    "core.control-panel",
  );

  return createMemo<ControlPanelClientState | undefined>(() => appState());
}

export interface ControlPanelClientActions {
  setLeftPanelActiveContainerUuid: (uuid: string | null) => void;
  setLeftPanelAutoHide: (value: boolean) => void;
  setLeftPanelVisible: (value: boolean) => void;
}

/**
 * Update client-owned control-panel panel state.
 */
export function useControlPanelClientActions(): ControlPanelClientActions {
  const app = useComposedApp<ControlPanelComposition>("core.control-panel");

  function getClientStore() {
    const instance = app();
    if (!instance?.clientState) {
      return null;
    }
    return instance.clientState;
  }

  return {
    setLeftPanelActiveContainerUuid: (uuid) => {
      const store = getClientStore();
      store?.set("leftPanelActiveContainerUuid", uuid);
    },
    setLeftPanelAutoHide: (value) => {
      const store = getClientStore();
      store?.set("leftPanelAutoHide", value);
    },
    setLeftPanelVisible: (value) => {
      const store = getClientStore();
      store?.set("leftPanelVisible", value);
    },
  };
}

export interface ControlPanelServerActions {
  batchAddGui: (configs: readonly GuiComponentMessage[]) => void;
  batchUpdateGuiProps: (
    updates: Array<{ id: string; updates: Record<string, unknown> }>,
  ) => void;
  ensureGuiContainer: (containerUuid: string) => void;
  updateGuiProps: (uuid: string, updates: Record<string, unknown>) => void;
  removeModal: (uuid: string) => void;
}

export function useControlPanelServerActions(): ControlPanelServerActions {
  const app = useComposedApp<ControlPanelComposition>("core.control-panel");

  function getServerStore() {
    const instance = app();
    if (!instance?.serverState) {
      return null;
    }
    return instance.serverState;
  }

  return {
    batchAddGui: (configs) => {
      if (configs.length === 0) return;
      const store = getServerStore();
      store?.mutateLocal((state) => {
        batchAddGuiComponents(state, configs);
      });
    },
    batchUpdateGuiProps: (updates) => {
      if (updates.length === 0) return;
      const store = getServerStore();
      store?.mutateLocal((state) => {
        for (const { id, updates: propUpdates } of updates) {
          updateGuiComponentProps(state, id, propUpdates);
        }
      });
    },
    ensureGuiContainer: (containerUuid) => {
      const store = getServerStore();
      store?.mutateLocal((state) => {
        ensureGuiContainer(state, containerUuid);
      });
    },
    updateGuiProps: (uuid, updates) => {
      const store = getServerStore();
      store?.mutateLocal((state) => {
        updateGuiComponentProps(state, uuid, updates);
      });
    },
    removeModal: (uuid) => {
      const store = getServerStore();
      store?.mutateLocal((state) => {
        state.modals = state.modals.filter((m) => m.uuid !== uuid);
      });
    },
  };
}

/**
 * Backward-compatible alias for server-owned control-panel state.
 */
export function useControlPanelState(): Accessor<
  ControlPanelServerState | undefined
> {
  return useControlPanelServerState();
}
