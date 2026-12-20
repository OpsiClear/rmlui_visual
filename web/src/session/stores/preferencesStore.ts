/** Browser-persisted folder state exposed through the viewer context. */
import { createStore, produce, reconcile } from "solid-js/store";

const STORAGE_KEY = "rmlui_visual.preferences";
const STORAGE_VERSION = 1;

export interface PreferencesState {
  version: number;
  /** Map of folder UUID to collapsed state (true = collapsed) */
  folderCollapsed: { [uuid: string]: boolean };
}

export interface PreferencesActions {
  /** Set folder collapsed state */
  setFolderCollapsed: (uuid: string, collapsed: boolean) => void;
  /** Toggle folder collapsed state, returns new state */
  toggleFolderCollapsed: (uuid: string) => boolean;
  /** Get folder collapsed state (defaults to false = expanded) */
  isFolderCollapsed: (uuid: string) => boolean;
  /** Clear all stored preferences */
  clearPreferences: () => void;
}

export interface PreferencesStore {
  state: PreferencesState;
  actions: PreferencesActions;
}

function createDefaultState(): PreferencesState {
  return {
    version: STORAGE_VERSION,
    folderCollapsed: {},
  };
}

/** Load preferences from localStorage */
function loadFromStorage(): PreferencesState {
  try {
    const stored = globalThis.localStorage?.getItem(STORAGE_KEY);
    if (!stored) return createDefaultState();

    const parsed: unknown = JSON.parse(stored);
    // Version check - if stored version is old or invalid, use defaults
    if (
      typeof parsed !== "object" ||
      parsed === null ||
      Array.isArray(parsed) ||
      (parsed as { version?: unknown }).version !== STORAGE_VERSION
    ) {
      return createDefaultState();
    }
    const rawFolders = (parsed as { folderCollapsed?: unknown }).folderCollapsed;
    const folderCollapsed: { [uuid: string]: boolean } = {};
    if (typeof rawFolders === "object" && rawFolders !== null && !Array.isArray(rawFolders)) {
      for (const [k, v] of Object.entries(rawFolders)) {
        if (typeof v === "boolean") folderCollapsed[k] = v;
      }
    }
    return {
      version: STORAGE_VERSION,
      folderCollapsed,
    };
  } catch {
    return createDefaultState();
  }
}

/** Save preferences to localStorage */
function saveToStorage(state: PreferencesState): void {
  try {
    globalThis.localStorage?.setItem(STORAGE_KEY, JSON.stringify(state));
  } catch {
    // Silently fail if localStorage is unavailable
  }
}

export function createPreferencesStore(): PreferencesStore {
  const initialState = loadFromStorage();
  const [state, setState] = createStore<PreferencesState>(initialState);

  // Helper to persist after state change
  const persistAfter = <T>(fn: () => T): T => {
    const result = fn();
    // Use queueMicrotask to batch rapid updates
    queueMicrotask(() => saveToStorage(state));
    return result;
  };

  const actions: PreferencesActions = {
    setFolderCollapsed: (uuid, collapsed) => {
      persistAfter(() => {
        setState(
          produce((s) => {
            s.folderCollapsed[uuid] = collapsed;
          }),
        );
      });
    },

    toggleFolderCollapsed: (uuid) => {
      return persistAfter(() => {
        const currentState = state.folderCollapsed[uuid] ?? false;
        const newState = !currentState;
        setState(
          produce((s) => {
            s.folderCollapsed[uuid] = newState;
          }),
        );
        return newState;
      });
    },

    isFolderCollapsed: (uuid) => {
      return state.folderCollapsed[uuid] ?? false;
    },

    clearPreferences: () => {
      setState(reconcile(createDefaultState()));
      try {
        globalThis.localStorage?.removeItem(STORAGE_KEY);
      } catch {
        // Silently fail
      }
    },
  };

  return { state, actions };
}
