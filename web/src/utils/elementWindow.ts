type Dispose = () => void;
const bindings = new WeakMap<Element, Set<() => void>>();
const docObservers = new WeakMap<
  Document,
  { observer: MutationObserver; listeners: Set<() => void> }
>();

function watchDocumentInsertion(doc: Document, cb: () => void): Dispose {
  const view = doc.defaultView;
  if (!view) return () => {};
  let entry = docObservers.get(doc);
  if (!entry) {
    const listeners = new Set<() => void>();
    const observer = new view.MutationObserver(() => {
      for (const fn of [...listeners]) {
        if (listeners.has(fn)) fn();
      }
    });
    observer.observe(doc, { childList: true, subtree: true });
    entry = { observer, listeners };
    docObservers.set(doc, entry);
  }
  entry.listeners.add(cb);
  return () => {
    const current = docObservers.get(doc);
    if (!current) return;
    current.listeners.delete(cb);
    if (!current.listeners.size) {
      current.observer.disconnect();
      docObservers.delete(doc);
    }
  };
}

// A template fragment has an inert owner document, not the eventual window.
// Only disconnected elements need an insertion observer. Explicit adoption
// handles later transfers without observing mutations throughout the app.
export function onElementWindow(element: HTMLElement, bind: (view: Window & typeof globalThis) => Dispose) {
  let view: (Window & typeof globalThis) | null | undefined;
  let dispose: Dispose | undefined;
  let disposed = false;
  let everConnected = false;
  function adopted() {
    if (disposed) return;
    const next = element.isConnected ? element.ownerDocument.defaultView : null;
    if (next === view) return;
    dispose?.();
    dispose = undefined;
    view = next;
    if (next) {
      everConnected = true;
      dispose = bind(next);
    } else if (!everConnected) {
      const targetDoc = element.ownerDocument.defaultView
        ? element.ownerDocument
        : document;
      dispose = watchDocumentInsertion(targetDoc, adopted);
    }
  }
  adopted();
  let callbacks = bindings.get(element);
  if (!callbacks) bindings.set(element, callbacks = new Set());
  callbacks.add(adopted);
  return () => {
    disposed = true;
    callbacks.delete(adopted);
    if (!callbacks.size) bindings.delete(element);
    dispose?.();
    dispose = undefined;
  };
}

export function notifyWindowChange(root: HTMLElement) {
  const notify = (node: Element) => bindings.get(node)?.forEach((adopted) => adopted());
  notify(root);
  for (const node of root.getElementsByTagName("*")) notify(node);
}
