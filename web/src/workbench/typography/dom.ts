import { loadTextEngine } from "./engine.ts";
import { createRunPainter, type Field, fieldValue, isField, type Paint, RunPainter } from "./runs.ts";
import "./runs.css";

declare global {
  interface Window {
    workbenchTextReady?: () => Promise<{ painted: number; unsupported: number }>;
  }
}

const marker = "data-workbench-text-run";
const properties = ["images", "positions", "sizes", "advance", "height", "block", "bleed"] as const;
const subtreeAttributes: Record<string, true> = {
  class: true, style: true, id: true, role: true, lang: true, dir: true, hidden: true, open: true,
  inert: true, contenteditable: true, disabled: true,
  "aria-disabled": true, "aria-expanded": true, "aria-hidden": true, "aria-pressed": true, "aria-selected": true,
};
const timelinePaint = /--timeline-(?:playhead|interval):[^;]*/g;
const layoutStyle = /(?:^|;)\s*(?:--primary-width|--secondary-width|--panel-height|grid-template-columns|grid-template-rows|width|height|flex-basis)\s*:[^;]*/g;

function normalizeStyleDiff(value: string | null | undefined): string {
  return (value ?? "").replace(layoutStyle, "").replace(/;+/g, ";").replace(/^;|;$/g, "").trim();
}

function apply(node: HTMLElement, paint?: Paint) {
  if (!paint && !node.hasAttribute(marker)) return;
  for (const key of properties) {
    const name = `--wb-text-${key}`;
    const value = paint?.[key] ?? "";
    if (node.style.getPropertyValue(name) !== value) node.style.setProperty(name, value);
  }
  node.toggleAttribute("data-workbench-text-single", !!paint?.single);
  node.toggleAttribute("data-workbench-text-mask", !!paint?.mask);
  node.toggleAttribute("data-workbench-text-bleed", !!paint?.bleed);
  if (!paint) node.removeAttribute(marker);
  else if (node.getAttribute(marker) !== paint.kind) node.setAttribute(marker, paint.kind);
}

/** Bind one document, including Solid portals. Floating editors have their own
 * CSS pixel grid and selection but share the engine and its glyph cache. */
export function installWorkbenchText(doc: Document) {
  const view = doc.defaultView!;
  const status = doc.documentElement.dataset;
  const media = view.matchMedia("screen and (forced-colors: none)");
  const events = new view.AbortController();
  const { signal } = events;
  const owners = new Set<HTMLElement>();
  const fields = new Map<Field, string>();
  const offscreen = new Set<HTMLElement>();
  const selected = new Set<HTMLElement>();
  const dirty = new Set<HTMLElement>();
  const painted = new Set<HTMLElement>();
  const unsupported = new Set<HTMLElement>();
  let paint: RunPainter;
  let invalidate: (() => void) | undefined;
  let frame = 0;
  let timer = 0;
  let failure: Error | undefined;
  status.workbenchText = "loading";

  function schedule() {
    if (frame || !dirty.size || signal.aborted) return;
    frame = view.requestAnimationFrame(() => {
      frame = 0;
      try {
        flush();
      } catch (error) {
        fail(error);
      }
    });
  }

  function refresh() {
    for (const node of owners) dirty.add(node);
    schedule();
  }

  const sizes = new view.ResizeObserver((entries) => {
    for (const { target } of entries) {
      const node = target as HTMLElement;
      if (!owners.has(node)) continue;
      // Inline fragments don't receive resize notifications of their own.
      if (node.childElementCount && !fields.has(node as Field)) visit(node, true);
      else dirty.add(node);
    }
    schedule();
  });
  const visibility = new view.IntersectionObserver((entries) => {
    for (const entry of entries) {
      const node = entry.target as HTMLElement;
      if (!owners.has(node)) continue;
      if (entry.isIntersecting) {
        if (offscreen.delete(node)) dirty.add(node);
      } else {
        offscreen.add(node);
        painted.delete(node);
        unsupported.delete(node);
      }
    }
    schedule();
  });

  // A programmatic value/selectedIndex assignment doesn't mutate the DOM or
  // fire input. Check just the visible controls, not the whole view tree.
  function readFields() {
    if (doc.hidden) return;
    const active = doc.activeElement;
    for (const [node, last] of fields) {
      if (!offscreen.has(node) && node !== active && fieldValue(node) !== last) dirty.add(node);
    }
    schedule();
  }

  function forget(node: HTMLElement) {
    if (!owners.delete(node)) return;
    fields.delete(node as Field);
    dirty.delete(node);
    selected.delete(node);
    offscreen.delete(node);
    painted.delete(node);
    unsupported.delete(node);
    sizes.unobserve(node);
    visibility.unobserve(node);
    if (node.ownerDocument === doc) apply(node);
    if (!fields.size && timer) {
      view.clearInterval(timer);
      timer = 0;
    }
  }

  function visit(node: HTMLElement, subtree: boolean) {
    if (node.namespaceURI !== "http://www.w3.org/1999/xhtml" ||
      node.matches("script, style, template, option, canvas, .workbench-activity-announcement")) return;
    if (node.classList.contains("workbench-icon")) {
      if (subtree && node.firstElementChild) visit(node.firstElementChild as HTMLElement, true);
      return;
    }
    const field = isField(node);
    let text = node.classList.contains("workbench-symbol");
    if (!field && node.localName !== "select") {
      for (let child = node.firstChild; child; child = child.nextSibling) {
        if (child.nodeType === Node.TEXT_NODE) text ||= /\S/.test((child as Text).data);
        else if (subtree && child.nodeType === Node.ELEMENT_NODE) visit(child as HTMLElement, true);
      }
    }
    if (!field && !text) {
      forget(node);
      return;
    }
    if (field && !fields.has(node)) {
      fields.set(node, "");
      if (!timer) timer = view.setInterval(readFields, 100);
    }
    if (!owners.has(node)) {
      owners.add(node);
      sizes.observe(node);
      visibility.observe(node);
    }
    dirty.add(node);
  }

  function changes(records: MutationRecord[]) {
    const changed = new Set<HTMLElement>();
    const trees = new Set<HTMLElement>();
    let playback = false;
    for (const record of records) {
      const target = record.type === "characterData" ? record.target.parentElement : record.target as HTMLElement;
      if (!target) continue;
      if (record.type === "attributes") {
        const name = record.attributeName!;
        if (name.startsWith("data-workbench-text")) continue;
        // The playhead moves a decoration, not the track labels. Still pick up
        // synchronously assigned input values and any unrelated style changes.
        if (name === "style" && record.oldValue?.includes("--timeline-playhead") &&
          record.oldValue.replace(timelinePaint, "") === target.getAttribute(name)?.replace(timelinePaint, "")) {
          playback = true;
          continue;
        }
        if (name === "style" && !owners.has(target) &&
          normalizeStyleDiff(record.oldValue) === normalizeStyleDiff(target.getAttribute(name))) {
          continue;
        }
        if (Object.hasOwn(subtreeAttributes, name) || name.startsWith("data-")) trees.add(target);
        else changed.add(target);
      } else {
        if (owners.has(target) && target.childElementCount && !fields.has(target as Field)) trees.add(target);
        else changed.add(target);
        for (const removed of record.removedNodes) {
          if (removed.nodeType !== Node.ELEMENT_NODE || (removed.isConnected && removed.ownerDocument === doc)) continue;
          const element = removed as HTMLElement;
          forget(element);
          for (const child of element.getElementsByTagName("*")) forget(child as HTMLElement);
        }
        for (const added of record.addedNodes) if (added.nodeType === Node.ELEMENT_NODE) trees.add(added as HTMLElement);
      }
      if (record.type !== "attributes" || record.attributeName === "inert" || record.attributeName === "class") {
        if (target.classList.contains("workbench-status-items")) trees.add(target);
        let next = target.closest(".workbench-status-slot")?.nextElementSibling;
        while (next?.classList.contains("workbench-status-joined")) {
          trees.add(next as HTMLElement);
          next = next.nextElementSibling;
        }
      }
      const control = target.closest("select");
      if (control && fields.has(control)) dirty.add(control);
      for (let parent = target.parentElement; parent; parent = parent.parentElement) {
        if (owners.has(parent)) dirty.add(parent);
      }
    }
    for (const node of changed) {
      if (node.isConnected && node.ownerDocument === doc && !trees.has(node)) visit(node, false);
    }
    for (const node of trees) {
      if (!node.isConnected || node.ownerDocument !== doc) continue;
      let parent = node.parentElement;
      while (parent && !trees.has(parent)) parent = parent.parentElement;
      if (!parent) visit(node, true);
    }
    if (playback) readFields();
    schedule();
  }
  const mutations = new view.MutationObserver(changes);
  const observe = { subtree: true, attributes: true, attributeOldValue: true, characterData: true, childList: true };

  function flush() {
    if (!dirty.size || signal.aborted) return;
    const selection = doc.getSelection();
    const plans = new Map<HTMLElement, Paint | undefined>();
    let sizing: HTMLElement[] | undefined;
    function record(node: HTMLElement, result: Paint | null | undefined) {
      if (result === null) unsupported.add(node);
      else unsupported.delete(node);
      if (result && result.kind !== "symbol") painted.add(node);
      else painted.delete(node);
      plans.set(node, result ?? undefined);
    }
    for (const node of dirty) {
      if (!owners.has(node) || !node.isConnected || node.ownerDocument !== doc) continue;
      if (offscreen.has(node)) {
        if (node.hasAttribute(marker)) plans.set(node, undefined);
        continue;
      }
      const value = isField(node) ? fieldValue(node) : undefined;
      if (value !== undefined) fields.set(node as Field, value);
      const native = selection && !selection.isCollapsed && selection.containsNode(node, true);
      if (native) selected.add(node);
      else selected.delete(node);
      const result = media.matches && !native ? paint(node, value) : undefined;
      if (result?.layoutOnly) {
        (sizing ??= []).push(node);
        plans.set(node, result);
      } else record(node, result);
    }
    dirty.clear();
    if (!plans.size) return;
    // Don't serialize old copies of our own data URLs for the observer.
    mutations.disconnect();
    if (sizing) {
      // Resolve all preferred widths in one layout before drawing into the resulting slots.
      for (const node of sizing) apply(node, plans.get(node));
      for (const node of sizing) record(node, paint(node));
    }
    for (const [node, plan] of plans) {
      if ((selected.has(node) || offscreen.has(node)) && !fields.has(node as Field) &&
        node.hasAttribute(marker) && node.dataset.workbenchTextRun !== "symbol") {
        if (node.getAttribute(marker) !== "selection") node.setAttribute(marker, "selection");
      } else apply(node, plan);
    }
    mutations.observe(doc.documentElement, observe);
  }

  function selectionChanged() {
    for (const node of selected) dirty.add(node);
    const selection = doc.getSelection();
    if (selection && !selection.isCollapsed) {
      for (const node of painted) if (selection.containsNode(node, true)) dirty.add(node);
    }
    schedule();
  }

  function fieldChanged(event: Event) {
    const target = event.target as Field;
    // The slider writes its sibling's value after capture, before our frame.
    const node = target.type === "range"
      ? target.parentElement?.querySelector<HTMLInputElement>('input[type="number"]') : target;
    if (node && fields.has(node)) {
      dirty.add(node);
      schedule();
    }
  }

  // Pseudo-class changes are not DOM mutations. Repaint the branch gaining
  // or losing hover/focus, including labels that inherit a control's color.
  const surfaceBoundary =
    '#root, main, aside, section, nav, dialog, form, table, tbody, ul, ol, ' +
    '[role="application"], [role="main"], [role="region"], [role="tabpanel"], ' +
    '[role="dialog"], [role="toolbar"], [role="menubar"], [role="menu"], ' +
    '[role="listbox"], [role="tree"], [role="tablist"], [role="grid"], [role="table"]';
  function surfaceChanged(event: Event) {
    const target = event.target as HTMLElement;
    let scope = target;
    if (target.nodeType !== Node.ELEMENT_NODE) return;
    if (event.type === "pointerover" || event.type === "pointerout" || event.type.startsWith("focus")) {
      const other = (event as PointerEvent | FocusEvent).relatedTarget as Node | null;
      while (scope.parentElement && (!other?.nodeType || !scope.parentElement.contains(other))) {
        const parent = scope.parentElement;
        if (
          parent === doc.documentElement ||
          parent === doc.body ||
          parent.parentElement === doc.body ||
          parent.matches(surfaceBoundary)
        ) break;
        scope = parent;
      }
    } else {
      if (event.type.startsWith("key") && !["Enter", " "].includes((event as KeyboardEvent).key)) return;
      scope = target.closest<HTMLElement>("button, a, summary, input, select, textarea, [role=button], [tabindex]") ?? target;
    }
    if (scope.matches('input[type="range"]') && scope.parentElement) scope = scope.parentElement;
    if (owners.has(scope)) dirty.add(scope);
    for (const node of scope.querySelectorAll<HTMLElement>(`[${marker}], .workbench-symbol`)) dirty.add(node);
    schedule();
  }

  function densityChanged() {
    view.matchMedia(`(resolution: ${view.devicePixelRatio}dppx)`)
      .addEventListener("change", densityChanged, { once: true, signal });
    refresh();
  }

  function stop() {
    events.abort();
    invalidate?.();
    mutations.disconnect();
    sizes.disconnect();
    visibility.disconnect();
    if (frame) view.cancelAnimationFrame(frame);
    if (timer) view.clearInterval(timer);
    for (const node of owners) if (node.ownerDocument === doc) apply(node);
    owners.clear();
    fields.clear();
    dirty.clear();
    selected.clear();
    offscreen.clear();
    painted.clear();
    unsupported.clear();
  }

  function fail(reason: unknown) {
    if (signal.aborted) return;
    failure = reason instanceof Error ? reason : new Error(String(reason));
    stop();
    status.workbenchTextError = failure.message;
    status.workbenchText = "error";
    console.error("[workbench text]", failure);
  }

  const startup = Promise.all([loadTextEngine(), doc.fonts.ready]).then(([engine]) => {
    if (signal.aborted) return;
    if (!view.CSS.supports("mask-image", "none") || !view.CSS.supports("-webkit-text-fill-color", "transparent")) {
      throw new Error("This browser does not support local workbench text masks");
    }
    paint = createRunPainter(doc, engine);
    invalidate = engine.onInvalidate(refresh);
    mutations.observe(doc.documentElement, observe);
    doc.fonts.addEventListener("loadingdone", refresh, { signal });
    doc.addEventListener("selectionchange", selectionChanged, { signal });
    for (const name of ["focusin", "focusout", "input", "change", "pointercancel"]) {
      doc.addEventListener(name, fieldChanged, { capture: true, signal });
    }
    for (const name of ["pointerover", "pointerout", "pointerdown", "pointerup", "pointercancel",
      "focusin", "focusout", "keydown", "keyup", "toggle"]) {
      doc.addEventListener(name, surfaceChanged, { capture: true, signal });
    }
    media.addEventListener("change", refresh, { signal });
    view.matchMedia("(prefers-contrast: more)").addEventListener("change", refresh, { signal });
    view.addEventListener("resize", refresh, { signal });
    visit(doc.body, true);
    densityChanged();
    flush();
    status.workbenchText = "ready";
    return engine;
  }).catch(fail);

  function nextFrame() {
    const { promise, resolve } = Promise.withResolvers<number>();
    view.requestAnimationFrame(resolve);
    return promise;
  }

  view.workbenchTextReady = async () => {
    const engine = await startup;
    if (!engine || signal.aborted) throw failure ?? new Error("Workbench text renderer detached");
    try {
      await doc.fonts.ready;
      readFields();
      await nextFrame();
      flush();
      await engine.ready();
      await nextFrame();
      flush();
      if (signal.aborted) throw failure ?? new Error("Workbench text renderer detached");
      return { painted: painted.size, unsupported: unsupported.size };
    } catch (error) {
      fail(error);
      throw error;
    }
  };
  return () => {
    if (!signal.aborted) stop();
    delete view.workbenchTextReady;
    delete status.workbenchText;
    delete status.workbenchTextError;
  };
}
