import { createContext, useContext } from "solid-js";
import { notifyWindowChange } from "../utils/elementWindow.ts";
import { isEditableKeyboardElement } from "../utils/keyboardEventUtils.ts";
import type { WorkbenchStore } from "./workbenchStore.ts";

type Dispose = () => void;
type DocumentBinding = (doc: Document) => Dispose;
type Bindings = Map<DocumentBinding, Dispose>;
const documents = new WeakMap<WorkbenchStore, Map<Document, Bindings>>();

export const EditorViewContext = createContext<{
  id?: string;
  active: () => boolean;
  secondary: boolean;
}>({ active: () => true, secondary: false });

export function useEditorView() {
  return useContext(EditorViewContext);
}

// Host-backed editors share their model via renderTab. Plain custom form editors
// also need their uncommitted native values shared without replaying input events.
export function shareEditorDraft(views: Set<HTMLElement>, pane: HTMLElement) {
  const selector = 'textarea, input:not([type="file"], [type="password"]), select';
  type Field = HTMLInputElement | HTMLTextAreaElement | HTMLSelectElement;
  function synchronize(source: HTMLElement, target: HTMLElement, changed?: EventTarget | null) {
    const fields = source.querySelectorAll<Field>(selector);
    const targets = target.querySelectorAll<Field>(selector);
    for (let index = 0; index < fields.length; index++) {
      const from = fields[index];
      if (changed && from !== changed) continue;
      const to = targets[index];
      if (to?.type !== from.type || to.name !== from.name) continue;
      if (from.type === "radio" || from.type === "checkbox") {
        (to as HTMLInputElement).checked = (from as HTMLInputElement).checked;
      } else if (from.type === "select-multiple") {
        for (const option of (to as HTMLSelectElement).options) {
          option.selected = !!(from as HTMLSelectElement).options[option.index]?.selected;
        }
      } else if (to.value !== from.value) {
        if ("selectionStart" in to && to.selectionStart !== null) {
          const { selectionStart, selectionEnd, selectionDirection } = to;
          to.value = from.value;
          to.setSelectionRange(selectionStart, selectionEnd ?? selectionStart, selectionDirection ?? undefined);
        } else to.value = from.value;
      }
    }
  }
  const first = views.values().next().value;
  if (first) synchronize(first, pane);
  function edit(event: Event) {
    if (views.size < 2) return;
    for (const other of views) {
      if (other !== pane) synchronize(pane, other, event.target);
    }
  }
  views.add(pane);
  pane.addEventListener("input", edit);
  pane.addEventListener("change", edit);
  return () => {
    pane.removeEventListener("input", edit);
    pane.removeEventListener("change", edit);
    views.delete(pane);
  };
}

function editorDocuments(store: WorkbenchStore) {
  let entries = documents.get(store);
  if (!entries) {
    entries = new Map([[document, new Map()]]);
    documents.set(store, entries);
  }
  return entries;
}

export function activeEditorDocument(store: WorkbenchStore) {
  for (const doc of editorDocuments(store).keys()) {
    if (doc !== document && doc.hasFocus()) return doc;
  }
  return document;
}

export function suspendEditorWindows(store: WorkbenchStore) {
  const entries = documents.get(store);
  if (!entries || entries.size < 2) return;
  // Capture before moving focus or setting inert: either can blur the editor.
  const origin = activeEditorDocument(store);
  const previous = origin.activeElement;
  if (origin !== document) document.defaultView!.focus();
  for (const doc of entries.keys()) {
    if (doc !== document) doc.body.inert = true;
  }
  return (restore: boolean) => {
    for (const doc of entries.keys()) {
      if (doc !== document) doc.body.inert = false;
    }
    if (
      !restore || origin === document || !entries.has(origin) ||
      !previous?.isConnected || previous.ownerDocument !== origin || previous.closest("[hidden], [inert]") ||
      !("focus" in previous) || typeof previous.focus !== "function" ||
      !origin.defaultView || origin.defaultView.closed
    ) return false;
    origin.defaultView.focus();
    previous.focus({ preventScroll: true });
    return true;
  };
}

// Workbench shortcuts belong to the session, not to whichever window opened it.
export function onEditorDocument(store: WorkbenchStore, bind: DocumentBinding) {
  const entries = editorDocuments(store);
  for (const [doc, bindings] of entries) bindings.set(bind, bind(doc));
  return () => {
    for (const bindings of entries.values()) {
      bindings.get(bind)?.();
      bindings.delete(bind);
    }
  };
}

export function attachEditorDocument(store: WorkbenchStore, doc: Document) {
  const entries = editorDocuments(store);
  const bindings: Bindings = new Map();
  for (const bind of entries.get(document)!.keys()) bindings.set(bind, bind(doc));
  entries.set(doc, bindings);
  return () => {
    entries.delete(doc);
    for (const dispose of bindings.values()) dispose();
  };
}

export { onElementWindow as onEditorWindow } from "../utils/elementWindow.ts";

export function moveEditorRoot(element: HTMLElement, parent: HTMLElement) {
  if (element.parentElement === parent) return;
  const source = element.ownerDocument;
  const wasConnected = element.isConnected;
  const active = source.activeElement as HTMLElement | null;
  const focused = active && element.contains(active) ? active : null;
  // Reparenting can fire blur synchronously. It is not an edit commit or cancel.
  const editing = isEditableKeyboardElement(focused);
  const preserveDraft = (event: FocusEvent) => event.stopPropagation();
  if (editing) {
    element.addEventListener("blur", preserveDraft, true);
    element.addEventListener("focusout", preserveDraft, true);
  }
  try {
    parent.appendChild(element);
  } finally {
    if (editing) {
      element.removeEventListener("blur", preserveDraft, true);
      element.removeEventListener("focusout", preserveDraft, true);
    }
  }
  if (source !== element.ownerDocument || wasConnected !== element.isConnected) {
    notifyWindowChange(element);
  } else if (focused && !focused.closest("[hidden], [inert]")) {
    focused.focus({ preventScroll: true });
  }
}
