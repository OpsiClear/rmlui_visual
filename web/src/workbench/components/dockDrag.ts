import { createEffect, on, onCleanup } from "solid-js";
import { panel_drop_strip, sash_hit, sidebar_drop_strip } from "../../theme/generated/designScale.ts";
import { hasOpenKeyboardDialog } from "../../utils/keyboardEventUtils.ts";
import { isHorizontalPanel } from "../layout/shellLayoutState.ts";
import type { ViewArea } from "../types.ts";
import { dismissHover } from "../ui/HoverTooltip.tsx";
import type { WorkbenchStore } from "../workbenchStore.ts";

type DockArea = Exclude<ViewArea, "Editor" | "Floating">;
type DockKind = "container" | "view";
type Box = Pick<DOMRect, "left" | "top" | "right" | "bottom">;
interface Target {
  area: DockArea;
  box: Box;
  item?: HTMLElement;
  railEnd?: boolean;
  vertical?: boolean;
  after?: boolean;
}

interface Drop {
  area: DockArea;
  container: string;
  view?: string;
  anchorId: string;
  after: boolean;
}

const unavailable = '[hidden], [inert], [aria-hidden="true"], [aria-disabled="true"], :disabled';
const active = new WeakSet<Document>();

function bounds(element: Element | null) {
  if (!element || element.closest(unavailable)) return;
  const box = element.getBoundingClientRect();
  return box.width && box.height ? box : undefined;
}

function targetAt(
  store: WorkbenchStore, scope: HTMLElement, origin: DockArea, { clientX: x, clientY: y }: PointerEvent,
): Target | undefined {
  const hit = (box: Box) => x >= box.left && x < box.right && y >= box.top && y < box.bottom;
  const frame = scope.getBoundingClientRect();
  if (!hit(frame)) return;

  function anchorAt(root: Element, area: DockArea, clip: Box, rail = false): Target | undefined {
    const selector = rail ? "[data-container-id]" : "[data-dock-container], [data-dock-view]";
    const verticalStrip = root.getAttribute("aria-orientation") === "vertical";
    for (const item of root.querySelectorAll<HTMLElement>(selector)) {
      const header = item.getBoundingClientRect();
      // A gap between groups is not the empty drop area after the last destination.
      if (rail && verticalStrip && y < header.top) return;
      const stack = item.hasAttribute("data-dock-stack");
      const box = stack ? bounds(item.closest(".workbench-view-section")) ?? header : header;
      const split = hit(header) ? header : box;
      if (!hit(split)) continue;
      const strip = rail ? clip : bounds(item.closest(stack ? ".workbench-view-container" : '[role="tablist"]')) ?? clip;
      if (!hit(strip)) continue;
      const vertical = stack || verticalStrip;
      return {
        area, item, vertical,
        after: vertical ? y >= split.top + split.height / 2 : x >= split.left + split.width / 2,
        box: {
          left: Math.max(clip.left, strip.left, box.left), top: Math.max(clip.top, strip.top, box.top),
          right: Math.min(clip.right, strip.right, box.right), bottom: Math.min(clip.bottom, strip.bottom, box.bottom),
        },
      };
    }
    if (rail) return { area, box: clip, railEnd: true };
  }

  const list = scope.querySelector(".workbench-activity-views");
  const rail = bounds(list?.parentElement ?? null);
  if (list && rail && hit(rail)) {
    const strip = list.getBoundingClientRect();
    if (!hit(strip)) return;
    return anchorAt(list, "PrimarySideBar", strip, true);
  }
  if (!scope.matches(".app-workspace-area")) return anchorAt(scope, origin, frame);

  function surface(selector: string, area: DockArea) {
    const root = scope.querySelector(selector);
    const box = bounds(root);
    if (root && box) return { area, root, box };
  }
  const primary = surface(".app-left-panel-area", "PrimarySideBar");
  const secondary = surface(".app-right-panel-area", "SecondarySideBar");
  const panel = surface(".app-workbench-panel-area", "Panel");
  const visible = primary && hit(primary.box) ? primary : secondary && hit(secondary.box) ? secondary : undefined;
  if (visible) {
    const anchor = anchorAt(visible.root, visible.area, visible.box);
    if (anchor) return anchor;
    if (visible.root.classList.contains("app-side-drawer")) return visible;
  }
  if (panel && hit(panel.box)) return anchorAt(panel.root, panel.area, panel.box) ?? panel;

  // Empty tracks have no DOM box. Reserve the native edge strips inside the
  // actual rail, not the saved rail preference (a host can omit it entirely).
  const position = store.activityBarPosition();
  const swapped = store.sideBarPosition() === "Right";
  const top = rail && position === "Top" ? rail.bottom : frame.top;
  const bottom = rail && position === "Bottom" ? rail.top : frame.bottom;
  const left = rail && position === "Side" && !swapped ? rail.right : frame.left;
  const right = rail && position === "Side" && swapped ? rail.left : frame.right;
  const zoom = store.preferences.values().zoom;
  const edge = store.panelPosition();
  const alignment = store.panelAlignment();
  const width = Math.min((right - left) / 4, panel_drop_strip * zoom);
  const height = Math.min((bottom - top) * 0.3, panel_drop_strip * zoom);
  const panelBox = panel?.box ?? (isHorizontalPanel(edge) ? {
    left: alignment === "EditorWidth" || alignment === "Right" ? (swapped ? secondary : primary)?.box.right ?? left : left,
    right: alignment === "EditorWidth" || alignment === "Left" ? (swapped ? primary : secondary)?.box.left ?? right : right,
    top: edge === "Top" ? top : bottom - height,
    bottom: edge === "Top" ? top + height : bottom,
  } : {
    left: edge === "Left" ? left : right - width, right: edge === "Left" ? left + width : right, top, bottom,
  });
  if (hit(panelBox)) return { area: "Panel", box: panelBox };
  if (visible) return visible;

  const dockLeft = edge === "Left" ? panelBox.right : left;
  const dockRight = edge === "Right" ? panelBox.left : right;
  const side = Math.min((dockRight - dockLeft) / 4, sidebar_drop_strip * zoom);
  for (const area of ["PrimarySideBar", "SecondarySideBar"] as const) {
    if (area === "PrimarySideBar" ? primary : secondary) continue;
    const onRight = (area === "PrimarySideBar") === swapped;
    const spans = alignment === "FullWidth" || alignment === (onRight ? "Right" : "Left");
    const box = {
      left: onRight ? dockRight - side : dockLeft, right: onRight ? dockRight : dockLeft + side,
      top: spans && edge === "Top" ? panelBox.bottom : top,
      bottom: spans && edge === "Bottom" ? panelBox.top : bottom,
    };
    if (hit(box)) return { area, box };
  }
}

function areaContainer(store: WorkbenchStore, view: string, area: DockArea) {
  const selected = store.selectedContainer(area);
  if (selected === store.viewContainer(view)) return;
  const allowed = store.viewDestinations(view);
  if (allowed.includes(selected)) return selected;
  const home = store.viewHomeIn(view, area);
  return allowed.includes(home) ? home : allowed.find((id) => store.containerArea(id) === area);
}

function dropAt(store: WorkbenchStore, kind: DockKind, id: string, target: Target): Drop | undefined {
  const { area, item } = target;
  if (item?.closest(unavailable)) return;
  const group = item?.dataset.dockContainer ?? item?.dataset.containerId;
  const anchor = item?.dataset.dockView;
  const owner = anchor ? store.viewContainer(anchor) : group;
  if (item && (!owner || (group && group !== owner) || store.containerArea(owner) !== area)) return;

  if (kind === "container") {
    if (!item && !target.railEnd && store.containerArea(id) === area) return;
    const anchorId = owner ?? "";
    const after = !!target.after;
    if (store.canMoveContainer(id, area, anchorId, after)) return { area, container: id, anchorId, after };
    return;
  }
  const destination = owner ?? areaContainer(store, id, area);
  if (!destination || (!anchor && destination === store.viewContainer(id))) return;
  const anchorId = anchor ?? "";
  const after = !!anchor && !!target.after;
  if (store.canMoveView(id, destination, anchorId, after)) {
    return { area, container: destination, view: id, anchorId, after };
  }
}

function showCue(cue: HTMLElement, { box, vertical }: Target, drop: Drop) {
  const line = !!drop.anchorId;
  const end = line && drop.after;
  cue.classList.toggle("insertion", line);
  const style = cue.style;
  style.left = `${end && !vertical ? box.right : box.left}px`;
  style.top = `${end && vertical ? box.bottom : box.top}px`;
  style.width = line && !vertical ? "var(--border-indicator)" : `${box.right - box.left}px`;
  style.height = line && vertical ? "var(--border-indicator)" : `${box.bottom - box.top}px`;
  style.transform = !end ? "none" : vertical ? "translateY(-100%)" : "translateX(-100%)";
  if (!cue.isConnected) cue.ownerDocument.body.append(cue);
}

// Capture can be lost or the source unmounted before the browser dispatches
// click. Reject that pointer's click, never a keyboard click or the next press.
function suppressClick(doc: Document, pointerId: number) {
  const win = doc.defaultView!;
  const guard = new win.AbortController();
  const capture = { capture: true, signal: guard.signal };
  win.addEventListener("pointerdown", () => guard.abort(), capture);
  win.addEventListener("click", (event) => {
    if (!event.detail || (event instanceof win.PointerEvent && event.pointerId !== pointerId)) return;
    event.preventDefault();
    event.stopImmediatePropagation();
    guard.abort();
  }, capture);
}

export function createDockDrag(store: WorkbenchStore) {
  let cancel: (() => void) | undefined;
  createEffect(on([store.layoutVersion, store.dialog, store.quickPick, store.zenMode], () => cancel?.(), { defer: true }));
  onCleanup(() => cancel?.());

  function begin(event: PointerEvent, kind: DockKind, id: string) {
    if (event.button !== 0 || event.defaultPrevented || !id || (event.isTrusted && !event.isPrimary)) return;
    const source = event.currentTarget as HTMLElement;
    const doc = source.ownerDocument;
    const win = doc.defaultView!;
    const scope = source.closest<HTMLElement>(".app-workspace-area") ?? source.closest<HTMLElement>(
      '.workbench-activity-bar, .workbench-panel-area, .workbench-sidebar, .workbench-view-container, [role="tablist"]',
    );
    // A merged title moves its single pane if it has somewhere to go. A
    // fixed child instead travels with its group, just like a rail item.
    const merged = kind === "container" && source.dataset.dockView;
    if (merged && store.viewContainer(merged) !== id) return;
    const pane = merged && store.viewDestinations(merged).length ? merged : undefined;
    const dragKind = pane ? "view" : kind;
    const dragId = pane ?? id;
    const area = dragKind === "view" ? store.viewArea(dragId) : store.containerArea(dragId);
    const version = store.layoutVersion();
    const blocked = () => version !== store.layoutVersion() || !source.isConnected || source.closest(unavailable) ||
      store.dialog()?.open || store.quickPick() || store.zenMode() || hasOpenKeyboardDialog(doc) ||
      doc.querySelector('.workbench-menu, [role="menu"]:not([hidden])');
    if (!scope || !area || area === "Editor" || area === "Floating" || active.has(doc) || blocked()) return;

    const { clientX, clientY, pointerId } = event;
    const threshold = sash_hit * store.preferences.values().zoom;
    const moved = (pointer: PointerEvent) => Math.hypot(pointer.clientX - clientX, pointer.clientY - clientY) >= threshold;
    event.preventDefault();
    if (event.isTrusted) source.setPointerCapture(pointerId);
    const listeners = new win.AbortController();
    const capture = { capture: true, signal: listeners.signal };
    const observer = new win.MutationObserver(() => { if (blocked()) abort(); });
    let dragging = false;
    let cue: HTMLElement | undefined;
    let preview: Drop | undefined;
    const locate = (pointer: PointerEvent, paint: boolean) => {
      const target = targetAt(store, scope, area, pointer);
      const drop = target && dropAt(store, dragKind, dragId, target);
      if (!paint) return drop;
      if (!target || !drop) {
        cue?.remove();
        return;
      }
      if (!cue) {
        cue = doc.createElement("div");
        cue.className = "workbench-dock-drop";
        cue.setAttribute("aria-hidden", "true");
      }
      showCue(cue, target, drop);
      return drop;
    };

    function finish() {
      cancel = undefined;
      active.delete(doc);
      listeners.abort();
      observer.disconnect();
      if (source.hasPointerCapture?.(pointerId)) source.releasePointerCapture(pointerId);
      cue?.remove();
    }
    function abort() {
      suppressClick(doc, pointerId);
      finish();
    }
    function interrupt(pointer: PointerEvent) {
      if (pointer.pointerId === pointerId) abort();
    }
    function move(pointer: PointerEvent) {
      if (pointer.pointerId !== pointerId) return;
      if (blocked()) return abort();
      if (!dragging) {
        if (!moved(pointer)) return;
        dragging = true;
        dismissHover(source);
      }
      pointer.preventDefault();
      preview = locate(pointer, true);
    }
    function commit(pointer: PointerEvent) {
      if (pointer.pointerId !== pointerId) return;
      if (blocked() || (!dragging && moved(pointer))) return abort();
      if (!dragging) {
        finish();
        source.focus({ preventScroll: true });
        return;
      }
      const drop = locate(pointer, false);
      suppressClick(doc, pointerId);
      finish();
      // Never reinterpret a stale cue as a different insertion after reflow.
      if (!drop || !preview || drop.area !== preview.area || drop.container !== preview.container ||
        drop.view !== preview.view || drop.anchorId !== preview.anchorId || drop.after !== preview.after) return;
      if (drop.view) {
        store.moveView(drop.view, drop.container, drop.anchorId, drop.after);
        return;
      }
      const previous = doc.activeElement;
      if (!store.moveContainer(drop.container, drop.area, drop.anchorId, drop.after)) return;
      // A newly opened drawer owns focus.
      if (source.isConnected && (doc.activeElement === previous || doc.activeElement === doc.body)) {
        source.focus({ preventScroll: true });
      }
    }
    active.add(doc);
    cancel = abort;
    observer.observe(doc.body, {
      childList: true, subtree: true, attributes: true,
      attributeFilter: ["aria-modal", "open", "hidden", "data-closed", "inert", "aria-hidden", "aria-disabled", "disabled"],
    });
    win.addEventListener("pointermove", move, capture);
    win.addEventListener("pointerup", commit, capture);
    win.addEventListener("pointercancel", interrupt, capture);
    source.addEventListener("lostpointercapture", interrupt, capture);
    win.addEventListener("blur", abort, { signal: listeners.signal });
    win.addEventListener("keydown", (key) => {
      if (key.key !== "Escape") return;
      if (blocked()) return abort();
      key.preventDefault();
      key.stopImmediatePropagation();
      abort();
    }, capture);
  }
  return { begin };
}
