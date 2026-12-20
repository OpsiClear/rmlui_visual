import { onEditorDocument } from "./editorDocuments.ts";
import type { WorkbenchStore } from "./workbenchStore.ts";

// Commands, toggles and opt-in drag surfaces track the last gesture even when
// focus doesn't move. Text fields retain the browser's editable heuristic.
const controls = `[data-workbench-focus-target], input[type="checkbox"],
button.workbench-activity-item, button.workbench-icon-button, button.workbench-section-header,
button.workbench-panel-tab, button.workbench-editor-tab-label, button.workbench-editor-tab-close,
button.workbench-status-item, button.workbench-toast-action, button.workbench-menu-item,
button.workbench-view-action, button.workbench-collection-chooser, button.wb-view-action,
button.wb-job-action, button.wb-table-sort, button.rvis-toolbar-button, button.rvis-button-base,
.workbench-titlebar button, .app-toolbar-panel-area button, .workbench-header-actions button,
.workbench-activity-utilities button, .workbench-breadcrumbs button,
.workbench-editor-start button, .workbench-quick-pick-footer button, .workbench-quick-pick-results[role="menu"],
.workbench-titlebar, .workbench-editor-tool-row, .workbench-status-bar, .wb-context-menu`;
const attribute = "data-workbench-focus";
type Origin = "pointer" | "keyboard";

export function watchChromeFocus(store: WorkbenchStore) {
  // Drag handles cancel native pointer focus. Their click handlers and menu
  // returns use focus(), which can inherit :focus-visible from the last target.
  let origin: Origin | undefined;
  return onEditorDocument(store, (doc) => {
    const view = doc.defaultView!;
    const listeners = new view.AbortController();
    const capture = { capture: true, signal: listeners.signal };
    let marked: Element | null = null;
    function clear() {
      marked?.removeAttribute(attribute);
      marked = null;
    }
    function update() {
      const target = doc.activeElement;
      if (!origin) return;
      if (target !== marked) {
        clear();
        if (target?.matches(controls)) marked = target;
      }
      marked?.setAttribute(attribute, origin);
    }
    function change(next: Origin) {
      if (origin === next && (!marked || marked.getAttribute(attribute) === next)) return;
      origin = next;
      // Re-pressing the focused control doesn't generate another focus event.
      update();
    }
    view.addEventListener("pointerdown", () => change("pointer"), capture);
    view.addEventListener("click", (event) => {
      if (event.detail > 0 || ("pointerType" in event && event.pointerType)) change("pointer");
      // Assistive activation may have no keydown. Scripted clicks keep the initiating gesture.
      else if (event.isTrusted) change("keyboard");
    }, capture);
    view.addEventListener("keydown", (event) => {
      if (event.isComposing || /^(Alt|AltGraph|Control|Meta|Shift)$/.test(event.key)) return;
      // A global accelerator such as Zoom In may leave focus on a clicked
      // control. Only show a keyboard cue if the shortcut moves focus.
      if ((event.ctrlKey || event.metaKey || event.altKey) && event.key.length === 1) origin = "keyboard";
      else change("keyboard");
    }, capture);
    doc.addEventListener("focusin", update, capture);
    doc.addEventListener("focusout", clear, capture);
    return () => {
      listeners.abort();
      clear();
    };
  });
}
