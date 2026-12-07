import { createStore, produce } from "solid-js/store";

export type SharedStateValue = Record<string, unknown>;

export interface SharedStateActions {
  setSnapshot: (stateId: string, state: SharedStateValue | null) => void;
  mergeOptimistic: (
    stateId: string,
    updates: Record<string, unknown>,
  ) => void;
  clear: () => void;
  reset: () => void;
}

export interface SharedStateStore {
  state: Record<string, SharedStateValue | undefined>;
  actions: SharedStateActions;
}

function createInitialSharedState(): Record<
  string,
  SharedStateValue | undefined
> {
  return {};
}

export function createSharedStateStore(): SharedStateStore {
  const [state, setState] = createStore(createInitialSharedState());

  const actions: SharedStateActions = {
    setSnapshot: (stateId, snapshot) =>
      setState(
        produce((draft) => {
          if (snapshot === null) {
            delete draft[stateId];
            return;
          }
          draft[stateId] = structuredClone(snapshot);
        }),
      ),

    mergeOptimistic: (stateId, updates) =>
      setState(
        produce((draft) => {
          const snapshot = draft[stateId];
          if (snapshot === undefined) {
            return;
          }
          for (const [key, value] of Object.entries(updates)) {
            if (!Object.prototype.hasOwnProperty.call(snapshot, key)) {
              continue;
            }
            snapshot[key] = structuredClone(value);
          }
        }),
      ),

    clear: () =>
      setState(
        produce((draft) => {
          for (const key of Object.keys(draft)) {
            delete draft[key];
          }
        }),
      ),

    reset: () => setState(createInitialSharedState()),
  };

  return { state, actions };
}

export default createSharedStateStore;
