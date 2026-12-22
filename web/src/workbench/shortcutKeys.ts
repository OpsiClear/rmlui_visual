import { message } from "./locale.ts";

export interface ShortcutKeyEvent {
  key: string;
  code?: string;
  ctrlKey: boolean;
  metaKey: boolean;
  shiftKey: boolean;
  altKey: boolean;
  isComposing?: boolean;
}

// These bindings are arbitrated by the Layer 1 listener before camera movement.
export const sceneShortcuts = [
  { id: "edit.undo", title: message("Undo"), shortcut: "Ctrl+Z" },
  { id: "edit.redo", title: message("Redo"), shortcut: "Ctrl+Shift+Z" },
  { id: "object.delete", title: message("Delete Object"), shortcut: "Delete" },
  { id: "timeline.key_transform", title: message("Key Transform"), shortcut: "I", requiresViewport: true },
  { id: "local.gizmo.select", title: message("Select"), shortcut: "Escape", requiresViewport: true },
  { id: "local.viewport.boxSelect", title: message("Box Select in Focused Viewport"), shortcut: "B", requiresViewport: true },
  { id: "local.gizmo.translate", title: message("Move Gizmo"), shortcut: "W", requiresViewport: true },
  { id: "local.gizmo.rotate", title: message("Rotate Gizmo"), shortcut: "E", requiresViewport: true },
  { id: "local.gizmo.scale", title: message("Scale Gizmo"), shortcut: "R", requiresViewport: true },
] as const;

const defaults = new Map<string, string>([
  ["workbench.action.showCommands", "Ctrl+Shift+P"],
  ["workbench.action.toggleSidebarVisibility", "Ctrl+B"],
  ["workbench.action.toggleAuxiliaryBar", "Ctrl+Alt+B"],
  ["workbench.action.togglePanel", "Ctrl+J"],
  ...sceneShortcuts.map(({ id, shortcut }) => [id, shortcut] as const),
]);
const aliases: Record<string, string[]> = {
  "workbench.action.showCommands": ["F1"],
  "object.delete": ["Backspace"],
  "edit.redo": ["Ctrl+Y"],
  "local.zoomIn": ["Ctrl+Shift+=", "Meta+Shift+="],
};

// Host labels can include spaces and mixed case. Leave region traversal to
// the shell in both the displayed shortcuts and the dispatch index.
const regionShortcut = /^\s*(?:Shift\s*\+\s*)*F6\s*$/i;

export function defaultShortcut(id: string, label?: string) {
  return label && !regionShortcut.test(label) ? label : defaults.get(id);
}

const keyNames = new Map<string, string>();
for (const name of [
  "Space", "PageUp", "PageDown", "Home", "End", "Delete", "Backspace",
  "Insert", "Enter", "Tab", "Escape", "ArrowLeft", "ArrowRight", "ArrowUp", "ArrowDown",
]) {
  keyNames.set(name.toLowerCase(), name);
  if (name.startsWith("Arrow")) keyNames.set(name.slice(5).toLowerCase(), name);
}
keyNames.set("del", "Delete");
keyNames.set("esc", "Escape");
const shifted = "~!@#$%^&*()_+{}|:\"<>?";
const unshifted = "`1234567890-=[]\\;',./";

function keyName(key: string, shift: boolean): string | undefined {
  if (key === " ") return "Space";
  if (key.length === 1) {
    const index = shift ? shifted.indexOf(key) : -1;
    return index < 0 ? key.toUpperCase() : unshifted[index];
  }
  if (/^F(?:[1-9]|1\d|2[0-4])$/i.test(key)) return key.toUpperCase();
  return keyNames.get(key.toLowerCase());
}

export function shortcutFromEvent(event: ShortcutKeyEvent): string | undefined {
  if (event.isComposing) return;
  const shift = event.shiftKey || event.key === "+";
  const key = keyName(event.key || event.code?.replace(/^(?:Key|Digit)/, "") || "", shift);
  if (!key) return;
  return (event.ctrlKey ? "Ctrl+" : "") + (event.metaKey ? "Meta+" : "") +
    (event.altKey ? "Alt+" : "") + (shift ? "Shift+" : "") + key;
}

export function normalizeShortcut(text: string): string | undefined {
  const parts = text.trim().replace(/\+\+$/, "+Shift+=").split(/\s*\+\s*/);
  const key = parts.pop()!;
  const event = { key, ctrlKey: false, metaKey: false, altKey: false, shiftKey: false };
  for (const part of parts) {
    switch (part.toLowerCase()) {
      case "control":
      case "ctrl": event.ctrlKey = true; break;
      case "cmd":
      case "meta": event.metaKey = true; break;
      case "alt": event.altKey = true; break;
      case "shift": event.shiftKey = true; break;
      default: return;
    }
  }
  return shortcutFromEvent(event);
}

export function canRecordShortcut(key: string): boolean {
  return !regionShortcut.test(key) && !/^(?:Shift\+)?(?:Tab|Escape|Enter)$/.test(key);
}

/** Only defaults get compatibility aliases. Rebinding or removing cancels all of them. */
export function shortcutKeys(id: string, label: string | undefined, overridden: boolean) {
  const key = label && normalizeShortcut(label);
  if (!key) return [];
  const keys = [key];
  if (!overridden) {
    if (key.startsWith("Ctrl+")) keys.push("Meta+" + key.slice(5));
    if (key === (id === "local.zoomIn" ? "Ctrl+=" : defaults.get(id))) {
      if (Object.hasOwn(aliases, id)) keys.push(...aliases[id]);
    }
  }
  return keys;
}
