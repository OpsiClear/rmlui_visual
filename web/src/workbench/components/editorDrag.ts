import { createSignal, type JSX, onCleanup } from "solid-js";
import { canDropEditorTab, type EditorDirection, type EditorDrop } from "../editorGroups.ts";
import type { WorkbenchStore } from "../workbenchStore.ts";

export interface EditorDropCue {
  target: EditorDrop;
  position: EditorDirection | "center" | "before" | "after";
  style: JSX.CSSProperties;
}

function hit(rect: DOMRect, x: number, y: number) {
  return x >= rect.left && x < rect.right && y >= rect.top && y < rect.bottom;
}

function locateDrop(
  area: HTMLElement,
  x: number,
  y: number,
): EditorDropCue | undefined {
  for (const group of area.querySelectorAll<HTMLElement>(".workbench-editor-group")) {
    const bounds = group.getBoundingClientRect();
    if (!hit(bounds, x, y)) continue;
    const groupId = group.dataset.groupId!;
    // Relative coordinates also work when CSS zoom changes during a drag.
    const horizontal = (value: number) => `${(value - bounds.left) / bounds.width * 100}%`;
    const vertical = (value: number) => `${(value - bounds.top) / bounds.height * 100}%`;
    for (const row of group.querySelectorAll<HTMLElement>(".workbench-editor-tab-list")) {
      const strip = row.getBoundingClientRect();
      if (!hit(strip, x, y)) continue;
      const tabs = row.querySelectorAll<HTMLElement>(".workbench-editor-tab");
      for (const tab of tabs) {
        const rect = tab.getBoundingClientRect();
        if (rect.right <= x && tab !== tabs[tabs.length - 1]) continue;
        const after = x >= rect.left + rect.width / 2;
        const line = Math.max(strip.left, Math.min(strip.right, after ? rect.right : rect.left));
        return {
          target: { groupId, anchorId: tab.dataset.tabId, after },
          position: after ? "after" : "before",
          style: {
            left: horizontal(line),
            top: vertical(rect.top),
            height: `${rect.height / bounds.height * 100}%`,
          },
        };
      }
    }
    const body = group.querySelector<HTMLElement>(".workbench-editor-body:not([hidden])")!.getBoundingClientRect();
    if (!hit(body, x, y)) return;
    const u = (x - body.left) / body.width;
    const v = (y - body.top) / body.height;
    const distance = Math.min(u, 1 - u, v, 1 - v);
    const edge = distance >= 0.25 ? undefined : distance === u ? "left"
      : distance === 1 - u ? "right" : distance === v ? "up" : "down";
    const column = edge === "left" || edge === "right";
    return {
      target: { groupId, edge },
      position: edge ?? "center",
      style: {
        left: horizontal(body.left + (edge === "right" ? body.width / 2 : 0)),
        top: vertical(body.top + (edge === "down" ? body.height / 2 : 0)),
        width: `${body.width / bounds.width * (column ? 50 : 100)}%`,
        height: `${body.height / bounds.height * (edge && !column ? 50 : 100)}%`,
      },
    };
  }
}

export function createEditorDrag(
  store: Pick<WorkbenchStore, "editorLeaves"> & {
    moveEditorTab: (sourceId: string, tabId: string, target: EditorDrop) => void;
  },
  area: () => HTMLElement,
  detach: (sourceId: string, tabId: string, pointer: PointerEvent) => void,
) {
  const [cue, setCue] = createSignal<EditorDropCue>();
  const [detaching, setDetaching] = createSignal(false);
  let cancel: (() => void) | undefined;
  let suppressClick = false;
  onCleanup(() => cancel?.());

  function begin(event: PointerEvent, sourceId: string, tabId: string) {
    if (event.button === 0 && !cancel) suppressClick = false;
    if (
      event.button !== 0 || cancel || event.ctrlKey || event.metaKey || event.altKey ||
      (event.isTrusted && !event.isPrimary)
    ) return;
    // Do not select or focus the source on pointerdown: Escape is a true cancel.
    event.preventDefault();
    event.stopPropagation();
    const source = event.currentTarget as HTMLElement;
    const view = source.ownerDocument.defaultView!;
    const { clientX, clientY, pointerId } = event;
    if (event.isTrusted) source.setPointerCapture(pointerId);
    let dragging = false;

    // A sidebar or a non-droppable tab is still inside the application.
    function outside(pointer: PointerEvent) {
      return pointer.clientX < 0 || pointer.clientX >= view.innerWidth ||
        pointer.clientY < 0 || pointer.clientY >= view.innerHeight;
    }

    function at(pointer: PointerEvent) {
      const next = locateDrop(area(), pointer.clientX, pointer.clientY);
      if (!next) return;
      const groups = store.editorLeaves();
      const from = groups.find((group) => group.id === sourceId);
      const tab = from?.tabs.find((tab) => tab.id === tabId);
      const to = groups.find((group) => group.id === next.target.groupId);
      if (from && tab && to && canDropEditorTab(from, tab, to, next.target)) return next;
    }

    function move(pointer: PointerEvent) {
      if (pointer.pointerId !== pointerId) return;
      if (!dragging && Math.hypot(pointer.clientX - clientX, pointer.clientY - clientY) < 4) return;
      dragging = true;
      pointer.preventDefault();
      const leaving = outside(pointer);
      setDetaching(leaving);
      setCue(leaving ? undefined : at(pointer));
    }
    function end() {
      cancel = undefined;
      view.removeEventListener("pointermove", move, true);
      view.removeEventListener("pointerup", commit, true);
      view.removeEventListener("pointercancel", interrupted, true);
      source.removeEventListener("lostpointercapture", interrupted);
      view.removeEventListener("keydown", key, true);
      view.removeEventListener("blur", abort);
      if (source.hasPointerCapture?.(pointerId)) source.releasePointerCapture(pointerId);
      setCue(undefined);
      setDetaching(false);
    }
    function abort() {
      suppressClick = true;
      end();
    }
    function interrupted(pointer: PointerEvent) {
      if (pointer.pointerId === pointerId) abort();
    }
    function key(keyboard: KeyboardEvent) {
      if (keyboard.key !== "Escape") return;
      keyboard.preventDefault();
      keyboard.stopImmediatePropagation();
      abort();
    }
    function commit(pointer: PointerEvent) {
      if (pointer.pointerId !== pointerId) return;
      suppressClick = dragging;
      const leaving = dragging && outside(pointer);
      const drop = dragging && !leaving ? at(pointer) : undefined;
      end();
      // Open during this gesture, before the browser consumes user activation.
      if (leaving) detach(sourceId, tabId, pointer);
      else if (drop) store.moveEditorTab(sourceId, tabId, drop.target);
    }
    cancel = abort;
    view.addEventListener("pointermove", move, true);
    view.addEventListener("pointerup", commit, true);
    view.addEventListener("pointercancel", interrupted, true);
    source.addEventListener("lostpointercapture", interrupted);
    view.addEventListener("keydown", key, true);
    view.addEventListener("blur", abort);
  }

  return {
    begin,
    cue,
    detaching,
    allowsClick: (event: MouseEvent) => {
      if (event.detail === 0) return true;
      if (!suppressClick) return true;
      suppressClick = false;
      return false;
    },
  };
}
