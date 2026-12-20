import {
  hasOpenKeyboardDialog,
  isEditableKeyboardContext,
  shouldIgnoreKeyboardTargets,
} from "../utils/keyboardEventUtils.ts";
import { sceneShortcuts, shortcutFromEvent } from "./shortcutKeys.ts";
import type { ActionDefinition } from "./types.ts";
import { whenClausesOverlap } from "./whenClause.ts";
import type { WorkbenchStore } from "./workbenchStore.ts";

export interface ShortcutCommand extends Omit<ActionDefinition, "placements"> {
  scene?: boolean;
}

interface ShortcutIndex {
  version: number;
  overrides: Readonly<Record<string, string | null>>;
  live: boolean;
  viewport: boolean;
  commands: ShortcutCommand[];
  byKey: Map<string, ShortcutCommand[]>;
}

const indexes = new WeakMap<WorkbenchStore, ShortcutIndex>();

const transport: Record<string, string> = {
  "timeline.play_pause": "Space",
  "timeline.previous_frame": "ArrowLeft",
  "timeline.next_frame": "ArrowRight",
};

const orbitDefaults: Record<string, string> = {
  "timeline.next_key": "ArrowUp",
  "timeline.previous_key": "ArrowDown",
};

export function commandShortcutKeys(
  store: WorkbenchStore,
  command: ShortcutCommand,
  live: boolean,
  recording?: string,
) {
  const { id, shortcut } = command;
  const keys = recording ? [recording] : store.preferences.keys(id, shortcut);
  // Shift steps ten frames only while the base frame key is still assigned.
  if (live && keys.length && keys[0] !== "Space" && keys[0] === transport[id]) {
    keys.push(`Shift+${keys[0]}`);
  }
  return keys;
}

/** Share the candidates between the recorder, the workbench and the scene listener. */
export function shortcutIndex(store: WorkbenchStore, live: boolean): ShortcutIndex {
  const prior = indexes.get(store);
  const version = store.actionsVersion();
  const overrides = store.preferences.bindings();
  const viewport = live && store.primaryViewportEnabled();
  const cached = prior?.version === version && prior.live === live && prior.viewport === viewport ? prior : undefined;
  if (cached && cached.overrides === overrides) return cached;
  let commands = cached?.commands;
  if (!commands) {
    commands = store.actionDefinitions();
    if (live) {
      for (const binding of sceneShortcuts) {
        const host = commands.findIndex(({ id }) => id === binding.id);
        if (!viewport && "requiresViewport" in binding) {
          if (host >= 0) commands.splice(host, 1);
        } else if (host >= 0) commands[host].scene = true;
        else commands.push({ ...binding, category: "Scene", scene: true });
      }
    }
    // Status snapshots bump actionsVersion, but must not unmount an open recorder.
    if (prior?.live === live) {
      const previous = new Map(prior.commands.map((item) => [item.id, item]));
      for (const [i, item] of commands.entries()) {
        const old = previous.get(item.id);
        if (
          old && old.title === item.title && old.category === item.category &&
          old.shortcut === item.shortcut && old.when === item.when &&
          old.enablement === item.enablement
        ) commands[i] = old;
      }
    }
  }
  const byKey = new Map<string, ShortcutCommand[]>();
  for (const command of commands) {
    for (const key of commandShortcutKeys(store, command, live)) {
      const candidates = byKey.get(key);
      if (candidates) candidates.push(command);
      else byKey.set(key, [command]);
    }
  }
  const index = { version, overrides, live, viewport, commands, byKey };
  indexes.set(store, index);
  return index;
}

export function shortcutConflicts(
  index: ShortcutIndex,
  command: ShortcutCommand,
  keys: readonly string[],
): ShortcutCommand[] {
  const conflicts: ShortcutCommand[] = [];
  for (const key of keys) {
    const candidates = index.byKey.get(key);
    if (!candidates) continue;
    for (const other of candidates) {
      if (other.id === command.id || conflicts.includes(other)) continue;
      if (whenClausesOverlap(command.when, command.enablement, other.when, other.enablement)) {
        conflicts.push(other);
      }
    }
  }
  return conflicts;
}

function paletteAccelerator(event: KeyboardEvent) {
  if (/^F\d+$/.test(event.key)) return true;
  // Leave text entry, navigation, selection, clipboard and undo/redo to the field.
  if (event.key.length !== 1 || event.key === " " || event.getModifierState("AltGraph")) return false;
  if (event.ctrlKey || event.metaKey) return !/^[acvxyz]$/i.test(event.key);
  return event.altKey;
}

function overlayOwnsShortcut(doc: Document) {
  return hasOpenKeyboardDialog(doc) || !!doc?.querySelector('[role="menu"]:not([hidden])');
}

// Only keyboard dispatch is focus-scoped. Menus and the palette can explicitly switch editors.
export function shortcutTargetMatches(id: string, target: EventTarget | null, activeElement?: object | null) {
  if (id !== "local.viewport.boxSelect" && !id.startsWith("local.gizmo.")) return true;
  return target === activeElement && !!(target as Element | null)?.classList?.contains("rvis-viewport3d");
}

export type ButtonShortcut = (id: string, button: Element) => boolean;

export function bindWorkbenchShortcuts(
  store: WorkbenchStore,
  doc: Document,
  live: () => boolean,
  buttonShortcut?: ButtonShortcut,
): () => void {
  function fromButton(event: KeyboardEvent, id: string) {
    if (!buttonShortcut || (event.key !== "Escape" && (event.key.length !== 1 || event.key === " "))) return false;
    // A toolbar press should not eat the next command, but leave activation
    // and navigation keys to the focused control, and text to the field.
    const focused = doc.activeElement;
    const button = focused?.closest?.('button, [role="button"]');
    return !!button && buttonShortcut(id, button);
  }
  function dispatch(event: KeyboardEvent, capture: boolean) {
    if (event.defaultPrevented || event.isComposing) return;
    const key = shortcutFromEvent(event);
    if (!key) return;
    const index = shortcutIndex(store, live());
    const candidates = index.byKey.get(key);
    if (!candidates) return;
    const target = event.target as HTMLElement | null;
    if (target?.hasAttribute?.("data-shortcut-recorder")) return;
    for (const command of candidates) {
      const { id, scene } = command;
      // Only the timeline listener can decide if its transport is visible.
      const base = transport[id];
      if (scene || (index.live && base && index.byKey.get(base)?.includes(command))) continue;
      if (!shortcutTargetMatches(id, target, doc.activeElement)) continue;
      // The camera gets vertical orbit at window bubble, after workbench commands.
      if (
        index.live && orbitDefaults[id] === key && !Object.hasOwn(index.overrides, id) &&
        target === doc.activeElement && target?.classList.contains("rvis-viewport3d")
      ) continue;
      const zoom = (event.ctrlKey || event.metaKey || event.altKey) &&
        (id === "local.zoomIn" || id === "local.zoomOut" || id === "local.resetZoom");
      const access = id === "local.accessibleView" || id === "local.accessibilityHelp" ||
        id === "local.lockHover";
      const cycle = (id === "local.editor.switchRecent" || id === "local.editor.switchRecentReverse") &&
        (event.ctrlKey || event.metaKey || event.altKey);
      if ((access || zoom) !== capture || (event.repeat && !zoom && !cycle)) continue;
      const focused = { target, activeElement: doc.activeElement };
      const plain = !event.ctrlKey && !event.metaKey && !event.altKey && !/^F\d+$/.test(event.key);
      const palette = id === "workbench.action.showCommands";
      if (capture) {
        // Modified zoom resizes the focused workbench dialog itself. Menus,
        // host modals and overlays in the parent window still own their keys.
        if (
          (zoom && (
            (overlayOwnsShortcut(doc) && !target?.closest?.(".rvis-dialog-overlay")) ||
            (doc !== globalThis.document && overlayOwnsShortcut(globalThis.document))
          )) ||
          (plain && isEditableKeyboardContext(focused))
        ) continue;
      } else if (
        store.quickPick() || store.dialog()?.open ||
        (isEditableKeyboardContext(focused) && !(palette && paletteAccelerator(event))) ||
        overlayOwnsShortcut(doc) ||
        (doc !== globalThis.document && overlayOwnsShortcut(globalThis.document)) ||
        (plain && id !== "local.chrome.help" && shouldIgnoreKeyboardTargets(focused) && !fromButton(event, id))
      ) continue;
      if (store.invokeAction(id, cycle ? { scope: "local.editor.cycle" } : undefined)) {
        event.preventDefault();
        event.stopPropagation();
        return;
      }
    }
  }
  const capture = (event: KeyboardEvent) => dispatch(event, true);
  const bubble = (event: KeyboardEvent) => dispatch(event, false);
  const release = (event: KeyboardEvent) => {
    if (event.key === "Control" || event.key === "Meta" || event.key === "Alt") store.finishEditorCycle();
  };
  doc.addEventListener("keydown", capture, true);
  doc.addEventListener("keydown", bubble);
  doc.addEventListener("keyup", release, true);
  doc.defaultView?.addEventListener("blur", store.finishEditorCycle);
  return () => {
    doc.removeEventListener("keydown", capture, true);
    doc.removeEventListener("keydown", bubble);
    doc.removeEventListener("keyup", release, true);
    doc.defaultView?.removeEventListener("blur", store.finishEditorCycle);
    store.finishEditorCycle();
  };
}
