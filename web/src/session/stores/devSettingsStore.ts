import { createStore, produce } from "solid-js/store";

const SHOW_UI_DEBUG_LABELS_STORAGE_KEY = "rmlui_visual.dev.showUiDebugLabels";

export interface DevSettingsState {
  showStats: boolean;
  fixedDpr: number | null;
  logCamera: boolean;
  enableOrbitCrosshair: boolean;
  /**
   * When true, hover tooltips and panel labels surface debug suffixes
   * like `  [ui]` (for client-only chrome) or `  #<widget-id>` (for
   * server-authored widgets). Off by default so end users never see
   * developer-oriented annotations. Persists across reloads via
   * localStorage so a developer can flip it once and keep it.
   */
  showUiDebugLabels: boolean;
}

export interface DevSettingsActions {
  setShowStats: (value: boolean) => void;
  setFixedDpr: (value: number | null) => void;
  setLogCamera: (value: boolean) => void;
  setEnableOrbitCrosshair: (value: boolean) => void;
  setShowUiDebugLabels: (value: boolean) => void;
}

export interface DevSettingsStore {
  state: DevSettingsState;
  actions: DevSettingsActions;
}

/** Read the persisted showUiDebugLabels flag from localStorage. */
function loadShowUiDebugLabels(): boolean {
  try {
    const stored = globalThis.localStorage?.getItem(
      SHOW_UI_DEBUG_LABELS_STORAGE_KEY,
    );
    return stored === "true";
  } catch {
    return false;
  }
}

/** Persist the showUiDebugLabels flag to localStorage. */
function saveShowUiDebugLabels(value: boolean): void {
  try {
    globalThis.localStorage?.setItem(
      SHOW_UI_DEBUG_LABELS_STORAGE_KEY,
      value ? "true" : "false",
    );
  } catch {
    // Silently fail if localStorage is unavailable.
  }
}

function normalizeFixedDpr(value: number | null): number | null {
  return value !== null && Number.isFinite(value) && value > 0
    ? Math.min(value, 8)
    : null;
}

export function createDevSettingsStore(): DevSettingsStore {
  const searchParams = new URLSearchParams(globalThis.location.search);

  const showStats = searchParams.get("showStats") !== null;
  const fixedDprParam = searchParams.get("fixedDpr");
  const parsedDpr = fixedDprParam ? Number.parseFloat(fixedDprParam) : null;
  const fixedDpr = normalizeFixedDpr(parsedDpr);
  // Only enable camera logging if explicitly set to "true" (not just present)
  const logCamera = searchParams.get("logCamera") === "true";
  // URL override wins over the persisted setting so debug sessions can be
  // shared by URL without sticking to subsequent visits unless the user
  // chooses to keep the toggle on.
  const showUiDebugLabelsParam = searchParams.get("showUiDebugLabels");
  const showUiDebugLabels = showUiDebugLabelsParam !== null
    ? showUiDebugLabelsParam === "true"
    : loadShowUiDebugLabels();

  const [state, setState] = createStore<DevSettingsState>({
    showStats,
    fixedDpr,
    logCamera,
    enableOrbitCrosshair: true,
    showUiDebugLabels,
  });

  const actions: DevSettingsActions = {
    setShowStats: (value) =>
      setState(
        produce((s) => {
          s.showStats = value;
        }),
      ),

    setFixedDpr: (value) =>
      setState(
        produce((s) => {
          s.fixedDpr = normalizeFixedDpr(value);
        }),
      ),

    setLogCamera: (value) =>
      setState(
        produce((s) => {
          s.logCamera = value;
        }),
      ),

    setEnableOrbitCrosshair: (value) =>
      setState(
        produce((s) => {
          s.enableOrbitCrosshair = value;
        }),
      ),

    setShowUiDebugLabels: (value) => {
      setState(
        produce((s) => {
          s.showUiDebugLabels = value;
        }),
      );
      saveShowUiDebugLabels(value);
    },
  };

  return { state, actions };
}
