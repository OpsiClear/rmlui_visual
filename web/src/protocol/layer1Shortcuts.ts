import {
  isEditableKeyboardContext,
  type KeyboardEditableElementLike,
} from "../utils/keyboardEventUtils.ts";
import type { WorkbenchStore } from "../workbench/workbenchStore.ts";
import type { DocumentStore } from "./documentStore.ts";
import type { Layer1BridgeState, Layer1Sender } from "./layer1Handler.ts";

export interface Layer1ShortcutDeps {
  workbenchStore: WorkbenchStore;
  documentStore: DocumentStore;
  layer1State: Layer1BridgeState;
  layer1Sender: Layer1Sender;
  connected: () => boolean;
  setGizmoMode?: (mode: "translate" | "rotate" | "scale") => void;
}

export interface Layer1ShortcutEventLike {
  key: string;
  ctrlKey: boolean;
  metaKey: boolean;
  shiftKey: boolean;
  altKey: boolean;
  target: EventTarget | null;
  preventDefault: () => void;
}

function isInsideTimelineRoot(target: EventTarget | null): boolean {
  if (!target || typeof target !== "object") return false;
  const candidate = target as { closest?: (selector: string) => unknown };
  return typeof candidate.closest === "function" &&
    candidate.closest(".viser-timeline-root") !== null;
}

export function handleLayer1KeyDown(
  event: Layer1ShortcutEventLike,
  deps: Layer1ShortcutDeps,
  activeElement?: KeyboardEditableElementLike | null,
): boolean {
  if (!deps.connected() || !deps.layer1State.hasLayer1Session()) return false;
  if (deps.workbenchStore.quickPick() !== null) return false;
  if (
    isEditableKeyboardContext({
      target: event.target as KeyboardEditableElementLike | null,
      activeElement: activeElement ?? null,
    })
  ) {
    return false;
  }

  const key = event.key.toLowerCase();
  const hasPrimaryModifier = event.ctrlKey || event.metaKey;

  if (hasPrimaryModifier && !event.altKey && key === "z") {
    event.preventDefault();
    deps.layer1Sender.undoRedo(event.shiftKey ? "redo" : "undo");
    return true;
  }

  if (event.ctrlKey && !event.metaKey && !event.altKey && !event.shiftKey && key === "y") {
    event.preventDefault();
    deps.layer1Sender.undoRedo("redo");
    return true;
  }

  if (hasPrimaryModifier || event.altKey) return false;

  if (key === "i" && deps.documentStore.selectedObjectIds().length > 0) {
    event.preventDefault();
    deps.layer1Sender.timelineCommand("keyTransform");
    return true;
  }

  if (
    (event.key === "Delete" || event.key === "Backspace") &&
    deps.documentStore.selectedObjectIds().length > 0 &&
    !isInsideTimelineRoot(event.target)
  ) {
    event.preventDefault();
    deps.layer1Sender.invokeAction("object.delete");
    return true;
  }

  if (key === "w" && deps.setGizmoMode) {
    deps.setGizmoMode("translate");
    return true;
  }
  if (key === "e" && deps.setGizmoMode) {
    deps.setGizmoMode("rotate");
    return true;
  }
  if (key === "r" && deps.setGizmoMode) {
    deps.setGizmoMode("scale");
    return true;
  }

  return false;
}

export function bindLayer1Shortcuts(deps: Layer1ShortcutDeps): () => void {
  const listener = (event: KeyboardEvent) => {
    const active = typeof document !== "undefined"
      ? (document.activeElement as KeyboardEditableElementLike | null)
      : null;
    handleLayer1KeyDown(event, deps, active);
  };
  globalThis.addEventListener("keydown", listener);
  return () => globalThis.removeEventListener("keydown", listener);
}
