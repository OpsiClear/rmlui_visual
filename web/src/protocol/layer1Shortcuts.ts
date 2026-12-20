import {
  type KeyboardEditableElementLike,
  shouldIgnoreKeyboardTargets,
} from "../utils/keyboardEventUtils.ts";
import { shortcutIndex, shortcutTargetMatches } from "../workbench/shortcutDispatcher.ts";
import { shortcutFromEvent } from "../workbench/shortcutKeys.ts";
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
  defaultPrevented?: boolean;
  isComposing?: boolean;
  repeat?: boolean;
  ctrlKey: boolean;
  metaKey: boolean;
  shiftKey: boolean;
  altKey: boolean;
  target: EventTarget | null;
  preventDefault: () => void;
}

function isInsideTimelineRoot(target: object | null | undefined): boolean {
  const element = target as Element | null | undefined;
  return !!element?.closest?.(".rvis-timeline-root");
}

export function handleLayer1KeyDown(
  event: Layer1ShortcutEventLike,
  deps: Layer1ShortcutDeps,
  activeElement?: KeyboardEditableElementLike | null,
): boolean {
  if (event.defaultPrevented || event.isComposing) return false;
  if (!deps.connected() || !deps.layer1State.hasLayer1Session()) return false;
  const store = deps.workbenchStore;
  const key = shortcutFromEvent(event);
  if (!key || store.quickPick() !== null || store.dialog()?.open) return false;
  const candidates = shortcutIndex(store, true).byKey.get(key);
  if (
    !candidates ||
    shouldIgnoreKeyboardTargets({
      target: event.target as KeyboardEditableElementLike | null,
      activeElement,
    })
  ) return false;

  for (const { id, scene } of candidates) {
    if (!scene) continue;
    const action = store.describeAction(id);
    if (action && !action.status.enabled) continue;
    if (!shortcutTargetMatches(id, event.target, activeElement)) {
      // Callback-only hosts can dispatch without a viewport element, but not from another focused view.
      const target = event.target as Element | null;
      if (action || (target && target !== target.ownerDocument?.body) ||
        (activeElement && activeElement !== activeElement.ownerDocument?.body)) continue;
    }
    switch (id) {
      case "edit.undo":
      case "edit.redo":
        deps.layer1Sender.undoRedo(id === "edit.undo" ? "undo" : "redo");
        break;
      case "timeline.key_transform":
        if (
          !deps.documentStore.selectedObjectIds().length ||
          !Object.keys(deps.documentStore.objects()).length
        ) continue;
        deps.layer1Sender.timelineCommand("keyTransform");
        break;
      case "object.delete":
        // Closing a tab can move focus to the scene while Delete is still held.
        if (
          event.repeat || !deps.documentStore.selectedObjectIds().length ||
          isInsideTimelineRoot(event.target) || isInsideTimelineRoot(activeElement)
        ) continue;
        deps.layer1Sender.invokeAction(id);
        break;
      case "local.viewport.boxSelect":
        if (event.repeat || !store.invokeAction(id)) continue;
        break;
      case "local.gizmo.select":
        // Let the shell dismiss its outermost surface before changing tools.
        if (
          event.repeat || action?.status.checked ||
          (key === "Escape" && (store.contextKeys().inZenMode ||
            isInsideTimelineRoot(event.target) || isInsideTimelineRoot(activeElement))) ||
          !store.invokeAction(id)
        ) continue;
        break;
      case "local.gizmo.translate":
      case "local.gizmo.rotate":
      case "local.gizmo.scale":
        if (action) {
          if (!store.invokeAction(id)) continue;
          break;
        }
        if (!deps.setGizmoMode) continue;
        deps.setGizmoMode(id === "local.gizmo.translate"
          ? "translate"
          : id === "local.gizmo.rotate" ? "rotate" : "scale");
        break;
      default: continue;
    }
    event.preventDefault();
    return true;
  }
  return false;
}

export function bindLayer1Shortcuts(
  deps: Layer1ShortcutDeps,
  doc: Document = document,
): () => void {
  const listener = (event: KeyboardEvent) => {
    if (handleLayer1KeyDown(event, deps, doc.activeElement)) {
      event.stopPropagation();
    }
  };
  doc.addEventListener("keydown", listener);
  return () => doc.removeEventListener("keydown", listener);
}
