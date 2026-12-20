import { createEffect, createSignal, type JSX, onCleanup, Show } from "solid-js";
import { hasOpenKeyboardDialog, isPlainKeyboardShortcut } from "../../utils/keyboardEventUtils.ts";
import { actionMenuItem, ContextMenu, type ContextMenuItem } from "../views/ContextMenu.tsx";
import type { WorkbenchStore } from "../workbenchStore.ts";
import { layoutButtons } from "./chromeVisibility.ts";

export interface ViewMenuItem extends ContextMenuItem {
  run: () => void;
}

interface ViewMenuTarget {
  container: string;
  view?: string;
  label?: string;
  groupTitle?: string;
  choices?: ViewMenuItem[];
  panelId?: string;
  onReset?: () => void;
}

export function menuGesture(event: MouseEvent | KeyboardEvent) {
  if (event.defaultPrevented) return false;
  if ("key" in event && (!isPlainKeyboardShortcut(event, true) ||
    !(event.key === "ContextMenu" || event.key === "F10" && event.shiftKey))) return false;
  event.preventDefault();
  event.stopPropagation();
  return !("repeat" in event && event.repeat);
}

export interface ViewMenu {
  open: (anchor: HTMLElement, target: ViewMenuTarget) => void;
  anchor: () => HTMLElement | undefined;
  Popup: () => JSX.Element;
}

export function createViewMenu(store: WorkbenchStore): ViewMenu {
  const [menu, setMenu] = createSignal<{
    anchor: HTMLElement;
    label: string;
    items: ViewMenuItem[];
    version: number;
  }>();
  createEffect(() => {
    const current = menu();
    if (current && (current.version !== store.layoutVersion() || store.dialog()?.open || store.quickPick() || store.zenMode())) {
      setMenu(undefined);
    }
  });

  // A context gesture names its own target; it must not reveal or select a pane just to list actions.
  function open(anchor: HTMLElement, target: ViewMenuTarget) {
    const { container, view, groupTitle, choices: items = [], panelId } = target;
    const area = store.containerArea(container);
    if (!area || area === "Editor" || area === "Floating" || !anchor.isConnected ||
      store.dialog()?.open || store.quickPick() || hasOpenKeyboardDialog(anchor.ownerDocument)) return;
    const active = store.selectedContainer(area) === container;
    const preferred = store.preferredView(container);
    const members = store.viewsInContainer(container, true);
    const stacked = members.length > 1 && store.containerStacked(container);
    const visible = active && (!view || stacked || view === preferred);
    if (!visible) {
      items.push({
        id: "show", label: `Show ${groupTitle || store.viewTitle(view!)}`,
        run: () => groupTitle ? store.revealContainer(area, container) : store.revealView(view!),
      });
    }
    if (view) {
      const context = { view };
      const commands = store.actionsAt("view.title", context);
      for (const command of commands) {
        const id = command.definition.id;
        items.push({
          ...actionMenuItem(command, command === commands[0] && items.length > 0),
          id: `action:${id}`,
          run: () => store.invokeAction(id, context),
        });
      }
      if (visible && !store.hostManaged(view)) {
        const collapsed = store.viewCollapsed(view);
        items.push({
          id: "collapse", label: collapsed ? "Expand View" : "Collapse View", separatorBefore: items.length > 0,
          run: () => store.setViewCollapsed(view, !collapsed),
        });
      }
      if (store.canShowMoveView(view) && (!groupTitle || members.length > 1 || store.viewDestinations(view).length)) {
        items.push({ id: "moveView", label: "Move View…", run: () => store.showMoveView(view) });
      }
      if (store.canResetViewLocation(view)) {
        items.push({ id: "resetView", label: "Reset View Location", run: () => store.resetViewLocation(view) });
      }
    }
    if (panelId && visible && preferred && !stacked && !store.viewCollapsed(preferred)) {
      items.push({
        id: "focus", label: "Focus panel content",
        run: () => anchor.ownerDocument.getElementById(panelId)?.focus(),
      });
    }
    if (active && members.length > 1 && store.canMoveContainer(container, area)) {
      items.push({
        id: "stack", label: stacked ? "Unstack Views" : "Stack Views", separatorBefore: items.length > 0,
        run: () => store.setContainerStacked(container, !stacked, view),
      });
    }
    if (groupTitle) {
      const start = items.length;
      const order = store.containersInArea(area, true);
      const position = order.indexOf(container);
      for (const after of [false, true]) {
        const sibling = order[position + (after ? 1 : -1)];
        if (!sibling || !store.canMoveContainer(container, area, sibling, after)) continue;
        items.push({
          id: after ? "later" : "earlier", label: `Move ${groupTitle} ${after ? "Later" : "Earlier"}`,
          run: () => {
            if (store.moveContainer(container, area, sibling, after) && preferred) store.focusView(preferred);
          },
        });
      }
      for (const { area: destination, label } of layoutButtons) {
        if (destination === area || !store.canMoveContainer(container, destination)) continue;
        items.push({
          id: `move:${destination}`, label: `Move ${groupTitle} to ${label}`,
          run: () => {
            if (store.moveContainer(container, destination) && preferred) store.focusView(preferred);
          },
        });
      }
      if (store.canResetContainerLocation(container) && !(view === container && store.canResetViewLocation(view))) {
        items.push({
          id: "resetContainer", label: "Reset View Container Location",
          run: () => {
            if (store.resetContainerLocation(container) && preferred) store.focusView(preferred);
          },
        });
      }
      if (items.length > start) items[start].separatorBefore = start > 0;
      if (area !== "Panel") {
        const opposite = store.sideBarPosition() === "Left" ? "Right" : "Left";
        const primary = area === "PrimarySideBar";
        const label = primary ? "Primary Side Bar" : "Secondary Side Bar";
        items.push({
          id: "position", label: `Move ${label} ${primary ? opposite : store.sideBarPosition()}`,
          separatorBefore: items.length > 0,
          run: () => store.setSideBarPosition(opposite),
        });
        if (target.onReset) items.push({ id: "resetWidth", label: "Reset Side Bar Width", run: target.onReset });
        items.push({ id: "close", label: `Close ${label}`, run: () => store.toggleArea(area) });
      }
    }
    if (items.length) setMenu({ anchor, label: target.label ?? "View actions", items, version: store.layoutVersion() });
  }

  function Popup() {
    onCleanup(() => setMenu(undefined));
    return (
      <Show when={menu()} keyed>
        {(current) => (
          <ContextMenu
            anchor={current.anchor}
            label={current.label}
            items={current.items}
            close={() => setMenu(undefined)}
            invokeAction={(id) => current.items.find((item) => item.id === id)?.run()}
          />
        )}
      </Show>
    );
  }
  return { open, anchor: () => menu()?.anchor, Popup };
}
