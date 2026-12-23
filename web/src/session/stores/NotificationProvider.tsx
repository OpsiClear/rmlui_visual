/**
 * NotificationProvider - Context-based notification system
 *
 * Provides notification state and actions via SolidJS context.
 * Non-component callers (message handlers) read the imperative surface
 * from the per-viewer `mutable.notifications.store` slot — see
 * `../viewerMutable.ts`. There is intentionally no module-level
 * singleton; multiple `ViewerProvider`s inside the same JS instance must
 * each own their own notification stream (R2-W7.8).
 */

import {
  batch,
  createComponent,
  createContext,
  createEffect,
  createSignal,
  onCleanup,
  type ParentProps,
  untrack,
  useContext,
} from "solid-js";
import { useViewer } from "../ViewerContext.tsx";
import type {
  ViewerNotificationPayload,
  ViewerNotificationStoreLike,
} from "../viewerMutable.ts";

// =============================================================================
// Types
// =============================================================================

export interface NotificationAction {
  label: string;
  onClick: () => void;
  variant?: "filled" | "outline" | "light";
}

export interface Notification {
  id: string;
  title: string;
  message: string;
  withCloseButton: boolean;
  loading: boolean;
  autoClose: number | false; // milliseconds or false
  color:
    | "dark"
    | "gray"
    | "red"
    | "pink"
    | "grape"
    | "violet"
    | "indigo"
    | "blue"
    | "cyan"
    | "green"
    | "yellow"
    | "lime"
    | "orange"
    | "teal";
  createdAt: number;
  action?: NotificationAction;
  onClose?: () => void;
}

export interface NotificationContextValue {
  /** Visible toasts, excluding expired and silenced entries. */
  readonly notifications: Notification[];
  /** Recent uncleared entries in arrival order, including actionable history. */
  readonly history: readonly Notification[];
  show: (notification: Omit<Notification, "createdAt">) => void;
  update: (notification: Omit<Notification, "createdAt">) => void;
  hide: (id: string) => void;
  pause?: (id: string) => void;
  resume?: (id: string) => void;
  clear: () => void;
}

// =============================================================================
// Context
// =============================================================================

const NotificationContext = createContext<NotificationContextValue>();

/**
 * Hook to access notification functions.
 * Use in components to show/hide/update notifications.
 */
export function useNotifications(): NotificationContextValue {
  const ctx = useContext(NotificationContext);
  if (!ctx) {
    throw new Error(
      "useNotifications must be used within a NotificationProvider",
    );
  }
  return ctx;
}

// =============================================================================
// Per-viewer registry handle
// =============================================================================
//
// Non-component callers (message handlers) get their notification handle
// off the `viewer.mutable.notifications.store` slot. The
// `NotificationProvider` populates that slot from inside `ViewerProvider`
// on mount and clears it on unmount. There is no module-level state.
//
// To preserve compatibility with existing callers that were written
// against `getNotificationStore()` we keep a thin shim that reads the
// store off a viewer reference. New code should call
// `viewer.mutable.notifications.store` directly to make the per-viewer
// scope obvious.

export interface ViewerWithNotificationsMutable {
  mutable: { notifications: { store: ViewerNotificationStoreLike | null } };
}

/**
 * Read the notification store off a viewer mutable bag. Returns `null`
 * when the `NotificationProvider` is not currently mounted.
 */
export function readNotificationStore(
  viewer: ViewerWithNotificationsMutable,
): ViewerNotificationStoreLike | null {
  return viewer.mutable.notifications.store;
}

// =============================================================================
// Provider
// =============================================================================

// Match Studio's bounded history, including any retained action closures.
const historyLimit = 100;

function removeEntry(entries: Notification[], id: string) {
  const index = entries.findIndex((entry) => entry.id === id);
  return index < 0 ? entries : entries.toSpliced(index, 1);
}

/**
 * NotificationProvider - Wraps the app to provide notification context.
 *
 * Must be mounted inside a `ViewerProvider` so we can write the
 * imperative notification surface into `viewer.mutable.notifications`.
 * That per-viewer slot is what non-component callers (message handlers)
 * dereference, replacing the previous module-level singleton.
 */
export function NotificationProvider(props: ParentProps) {
  const viewer = useViewer();
  const [history, setHistory] = createSignal<Notification[]>([]);
  const [toasts, setToasts] = createSignal<Notification[]>([]);
  const quiet = () => viewer.workbenchStore.preferences.values().doNotDisturb;
  // A muted entry still has a lifetime, including its host's onClose callback.
  const live = new Map<string, { timer?: ReturnType<typeof setTimeout>; remaining?: number; startedAt: number; paused?: boolean; onClose?: () => void }>();

  function retire(id: string) {
    const slot = live.get(id);
    if (slot?.timer !== undefined) clearTimeout(slot.timer);
    return live.delete(id);
  }

  function disposeTimers() {
    for (const slot of live.values()) {
      if (slot.timer !== undefined) clearTimeout(slot.timer);
    }
    live.clear();
  }

  function scheduleClose(id: string, delay: number, onClose?: () => void) {
    const timer = globalThis.setTimeout(() => {
      live.delete(id);
      setToasts((prev) => removeEntry(prev, id));
      onClose?.();
    }, delay);
    live.set(id, { timer, remaining: delay, startedAt: Date.now(), paused: false, onClose });
  }

  function pause(id: string) {
    const slot = live.get(id);
    if (!slot) return;
    slot.paused = true;
    if (slot.timer === undefined || slot.remaining === undefined) return;
    clearTimeout(slot.timer);
    slot.timer = undefined;
    slot.remaining = Math.max(0, slot.remaining - (Date.now() - slot.startedAt));
  }

  function resume(id: string) {
    const slot = live.get(id);
    if (!slot) return;
    slot.paused = false;
    if (slot.timer !== undefined || slot.remaining === undefined) return;
    scheduleClose(id, slot.remaining, slot.onClose);
  }

  createEffect(() => {
    if (quiet()) {
      setToasts((entries) =>
        entries.some((entry) => entry.color !== "red")
          ? entries.filter((entry) => entry.color === "red")
          : entries
      );
    }
  });

  function publish(payload: Omit<Notification, "createdAt">, show: boolean) {
    const { id, autoClose } = payload;
    const entries = untrack(history);
    const index = entries.findIndex((entry) => entry.id === id);
    if (!show && index < 0) return;

    const entry = { ...payload, createdAt: entries[index]?.createdAt ?? Date.now() };
    const dropped = index < 0 && entries.length === historyLimit ? entries[0] : undefined;
    const retired = dropped && retire(dropped.id) ? dropped : undefined;
    const wasPaused = live.get(id)?.paused === true;
    const active = retire(id) || show;
    if (active) {
      if (autoClose === false || wasPaused) {
        live.set(id, {
          startedAt: Date.now(),
          remaining: typeof autoClose === "number" ? autoClose : undefined,
          paused: wasPaused,
          onClose: entry.onClose,
        });
      } else {
        scheduleClose(id, autoClose, entry.onClose);
      }
    }
    batch(() => {
      if (index < 0) {
        const next = entries.slice(dropped ? 1 : 0);
        next.push(entry);
        setHistory(next);
      } else {
        setHistory(entries.with(index, entry));
      }
      if (retired) setToasts((prev) => removeEntry(prev, retired.id));
      if (!active) return;
      const error = entry.color === "red";
      if (!error && untrack(quiet)) {
        setToasts((prev) => removeEntry(prev, id));
        return;
      }
      setToasts((prev) => {
        const toast = prev.findIndex((item) => item.id === id);
        if (toast >= 0) return prev.with(toast, entry);
        // Progress updates must not replay muted toasts when DND ends.
        return show || error ? [...prev, entry] : prev;
      });
    });
    retired?.onClose?.();
  }

  function show(payload: Omit<Notification, "createdAt">) {
    publish(payload, true);
  }

  function update(payload: Omit<Notification, "createdAt">) {
    publish(payload, false);
  }

  function hide(id: string) {
    const entries = untrack(history);
    const index = entries.findIndex((entry) => entry.id === id);
    if (index < 0) return;
    const active = retire(id);
    batch(() => {
      setToasts((prev) => removeEntry(prev, id));
      setHistory(entries.toSpliced(index, 1));
    });
    if (active) entries[index].onClose?.();
  }

  function clear() {
    const callbacks = untrack(history).filter((entry) => entry.onClose && live.has(entry.id));
    disposeTimers();
    batch(() => {
      setToasts([]);
      setHistory([]);
    });
    for (const entry of callbacks) entry.onClose!();
  }

  const value: NotificationContextValue = {
    get notifications() {
      return toasts();
    },
    get history() {
      return history();
    },
    show,
    update,
    hide,
    pause,
    resume,
    clear,
  };

  // Per-viewer non-component bridge. The store-like surface intentionally
  // narrows down to the imperative methods that handlers actually need;
  // the reactive `notifications` accessor stays on the context object.
  const imperativeStore: ViewerNotificationStoreLike = {
    show: (payload: ViewerNotificationPayload) =>
      show(payload as Omit<Notification, "createdAt">),
    update: (payload: ViewerNotificationPayload) =>
      update(payload as Omit<Notification, "createdAt">),
    hide,
    clear,
  };

  // Publish to the viewer-scoped slot so non-component callers can
  // reach the store without going through a singleton. The slot is
  // released in `onCleanup`.
  const notificationsSlot = viewer.mutable.notifications;
  notificationsSlot.store = imperativeStore;

  onCleanup(() => {
    disposeTimers();
    // Avoid clobbering a fresh instance that may have replaced us in
    // hot-reload scenarios; only clear if we still own the slot.
    if (notificationsSlot.store === imperativeStore) {
      notificationsSlot.store = null;
    }
  });

  // Use `createComponent` instead of JSX so the file can be loaded by
  // Deno's vanilla TS test runner (Vite handles JSX in production
  // builds; the test runner does not). The behaviour is identical to
  // `<NotificationContext.Provider>`.
  return createComponent(NotificationContext.Provider, {
    value,
    get children() {
      return props.children;
    },
  });
}
