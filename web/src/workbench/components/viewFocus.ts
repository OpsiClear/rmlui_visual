import type { WorkbenchStore } from "../workbenchStore.ts";

const list = '[role="tree"], [role="listbox"], [role="grid"], [role="treegrid"]';
const tabStop = ':is(button, input, select, textarea, a[href], summary, [tabindex]):not([tabindex="-1"])';

// By view, the one used last at the end. A host's own elements outlive the time that their container is on screen,
// and other views are rendered anew.
const lastControls = new WeakMap<WorkbenchStore, Map<string, WeakRef<HTMLElement>>>();

/** Note the control of a view that has the focus. */
export function rememberControl(store: WorkbenchStore, view: string, control: Element) {
  let controls = lastControls.get(store);
  if (!controls) lastControls.set(store, controls = new Map());
  controls.delete(view);
  // A list can have another current row by the time the user returns.
  controls.set(view, new WeakRef(control.closest<HTMLElement>(list) ?? control as HTMLElement));
}

function enter(control: HTMLElement) {
  if (control.tabIndex < 0 || control.closest('[hidden], [inert], [aria-hidden="true"]')) return false;
  control.focus();
  return control.ownerDocument.activeElement === control;
}

function enterFirst(root: HTMLElement) {
  return [...root.querySelectorAll<HTMLElement>(tabStop)].some(enter);
}

/** Go on in a container that is on screen, where the user left it. */
export function focusContainer(store: WorkbenchStore, container: string) {
  let view = store.preferredView(container);
  if (store.containerStacked(container)) {
    const views = store.viewsInContainer(container, true);
    for (const id of lastControls.get(store)?.keys() ?? []) if (views.includes(id)) view = id;
  }
  store.focusView(view, true);
}

/** Focus the control last used in the view, or else its first one. In a list that is the current row. */
export function focusInside(store: WorkbenchStore, view: string, content: HTMLElement): boolean {
  const last = lastControls.get(store)?.get(view)?.deref();
  return !!last && content.contains(last) && (enter(last) || enterFirst(last)) || enterFirst(content);
}
