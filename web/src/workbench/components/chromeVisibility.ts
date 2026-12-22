import { createSignal } from "solid-js";
import { message, t } from "../locale.ts";
import type { ContextMenuItem } from "../views/ContextMenu.tsx";
import type { WorkbenchStore } from "../workbenchStore.ts";

export const commandCenterId = "workbench.commandCenter";
/** Labels are English keys. Call `t` where they are shown. */
export const layoutButtons = [
  {
    id: "workbench.action.toggleSidebarVisibility", area: "PrimarySideBar",
    label: message("Primary Side Bar"), toggle: message("Toggle Primary Side Bar"),
  },
  {
    id: "workbench.action.togglePanel", area: "Panel",
    label: message("Panel"), toggle: message("Toggle Panel"),
  },
  {
    id: "workbench.action.toggleAuxiliaryBar", area: "SecondarySideBar",
    label: message("Secondary Side Bar"), toggle: message("Toggle Secondary Side Bar"),
  },
] as const;

export interface LayoutButton {
  id: string;
  area: (typeof layoutButtons)[number]["area"];
  label: string;
  toggle: string;
}

const togglePrefix = "local.toolbar.toggle.";
const editorPrefix = "editor.toolbar:";

export function editorToolScope(view?: string) {
  return `${editorPrefix}${encodeURIComponent(view ?? "")}:`;
}

export interface ChromeMenu {
  anchor(): HTMLElement | undefined;
  open(target?: Element): void;
  close(): void;
  restore(): void;
  contextMenu(event: MouseEvent): void;
  keyDown(event: KeyboardEvent): void;
  region(element: HTMLElement): void;
  trigger(element: HTMLButtonElement): void;
}

export function createChromeMenu(keepOpen = false): ChromeMenu {
  let region!: HTMLElement;
  let trigger: HTMLButtonElement | undefined;
  const [anchor, setAnchor] = createSignal<HTMLElement>();
  const fallback = () => trigger?.isConnected && !trigger.hidden ? trigger : region;
  function restore() {
    const target = fallback();
    target.focus({ preventScroll: true });
    // A visibility change can mount More only after the invoking menu has closed.
    if (target === region) {
      queueMicrotask(() => {
        const doc = target.ownerDocument;
        if (target.isConnected && (doc.activeElement === target || doc.activeElement === doc.body)) {
          fallback().focus({ preventScroll: true });
        }
      });
    }
  }
  function open(target?: Element) {
    const button = target?.closest("button");
    const origin = button ?? fallback();
    (button?.disabled ? fallback() : origin).focus({ preventScroll: true });
    // A checkbox can remove its own launcher without dismissing the menu.
    setAnchor(keepOpen ? fallback() : origin);
  }
  function close() {
    setAnchor(undefined);
    const doc = region.ownerDocument;
    if (doc.activeElement === doc.body || doc.activeElement === trigger && trigger?.hidden) restore();
  }
  function contextMenu(event: MouseEvent) {
    if (event.defaultPrevented) return;
    event.preventDefault();
    event.stopPropagation();
    open(event.target as Element);
  }
  function keyDown(event: KeyboardEvent) {
    if (event.defaultPrevented || event.ctrlKey || event.altKey || event.metaKey) return;
    if (event.key === "ContextMenu" || event.shiftKey && event.key === "F10" ||
      event.target === trigger && (event.key === "ArrowDown" || event.key === "ArrowUp")) {
      event.preventDefault();
      event.stopPropagation();
      open(event.target as Element);
    }
  }
  return {
    anchor, open, close, restore, contextMenu, keyDown,
    region: (element: HTMLElement) => { region = element; },
    trigger: (element: HTMLButtonElement) => { trigger = element; },
  };
}

export function toggleVisibility(
  preferences: WorkbenchStore["preferences"],
  key: "hiddenTools" | "hiddenStatus",
  id: string,
) {
  const hidden = preferences.values()[key];
  const index = hidden.indexOf(id);
  preferences.setEffective(key, index < 0 ? [...hidden, id] : hidden.toSpliced(index, 1));
}

/** Tool labels are shown as given. */
export function appendToolbarChoices(
  items: ContextMenuItem[],
  tools: readonly { id: string; label: string }[],
  hidden: readonly string[],
  anchor: HTMLElement | undefined,
  scope = "",
) {
  if (!tools.length) return;
  const start = items.length;
  let first = true;
  for (const { id, label } of tools) {
    const key = scope + id;
    const shown = !hidden.includes(key);
    const item: ContextMenuItem = {
      id: togglePrefix + key,
      label: shown ? t("Hide {tool}", { tool: label }) : t("Show {tool}", { tool: label }),
      icon: shown ? "visibility_off" : "visibility",
    };
    // A context gesture offers the targeted button first, before overflow commands.
    if (anchor?.dataset.chromeTool === id) {
      if (start) items[0] = { ...items[0], separatorBefore: true };
      items.unshift(item);
    } else {
      item.separatorBefore = first && start > 0;
      items.push(item);
      first = false;
    }
  }
  items.push({
    id: "local.toolbar.reset",
    label: scope ? t("Reset Editor Toolbar") : t("Reset Toolbar"),
    icon: "restart_alt",
    enabled: hidden.some((key) => belongsToToolbar(key, scope)),
  });
}

function belongsToToolbar(key: string, scope: string) {
  return scope ? key.startsWith(scope) : !key.startsWith(editorPrefix);
}

export function customizeToolbar(
  preferences: WorkbenchStore["preferences"],
  id: string,
  menu: ChromeMenu,
  scope = "",
) {
  if (id.startsWith(togglePrefix)) toggleVisibility(preferences, "hiddenTools", id.slice(togglePrefix.length));
  else if (id === "local.toolbar.reset") {
    preferences.setEffective("hiddenTools", preferences.values().hiddenTools.filter((key) => !belongsToToolbar(key, scope)));
  } else return false;
  menu.restore();
  return true;
}
