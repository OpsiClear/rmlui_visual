/**
 * NotificationProvider - Context-based notification system
 *
 * Provides notification state and actions via SolidJS context.
 * Non-component callers (message handlers) read the imperative surface
 * from the per-viewer `mutable.notifications.store` slot — see
 * `context/viewerMutable.ts`. There is intentionally no module-level
 * singleton; multiple `ViewerProvider`s inside the same JS instance must
 * each own their own notification stream (R2-W7.8).
 */

import {
  createComponent,
  createContext,
  onCleanup,
  type ParentProps,
  useContext,
} from "solid-js";
import { createStore } from "solid-js/store";
import { useViewer } from "../context/ViewerContext.tsx";
import type {
  ViewerNotificationPayload,
  ViewerNotificationStoreLike,
} from "../context/viewerMutable.ts";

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
  notifications: Notification[];
  show: (notification: Omit<Notification, "createdAt">) => void;
  update: (notification: Omit<Notification, "createdAt">) => void;
  hide: (id: string) => void;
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

interface NotificationState {
  notifications: Notification[];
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
  const [state, setState] = createStore<NotificationState>({
    notifications: [],
  });

  // Track auto-close timer IDs to prevent memory leaks
  const timerIds = new Map<string, number>();

  function clearTimer(id: string) {
    const timerId = timerIds.get(id);
    if (timerId !== undefined) {
      clearTimeout(timerId);
      timerIds.delete(id);
    }
  }

  function setTimer(id: string, autoClose: number) {
    clearTimer(id);
    const timerId = globalThis.setTimeout(() => {
      timerIds.delete(id);
      hide(id);
    }, autoClose);
    timerIds.set(id, timerId);
  }

  function show(notification: Omit<Notification, "createdAt">) {
    // Dedupe by id: if a notification with this id already exists, treat
    // the call as an update so callers can safely re-invoke `show()` with
    // the same id (e.g. a "Disconnected" toast re-raised on a transient
    // reconnect retry) without piling up duplicates in the toast tray.
    const existing = state.notifications.find((n) => n.id === notification.id);
    if (existing) {
      update(notification);
      return;
    }

    setState("notifications", (prev) => [
      ...prev,
      { ...notification, createdAt: Date.now() },
    ]);

    if (notification.autoClose !== false) {
      setTimer(notification.id, notification.autoClose);
    }
  }

  function update(notification: Omit<Notification, "createdAt">) {
    setState(
      "notifications",
      (prev) =>
        prev.map((n) =>
          n.id === notification.id
            ? { ...notification, createdAt: n.createdAt }
            : n
        ),
    );

    if (notification.autoClose !== false) {
      setTimer(notification.id, notification.autoClose);
    } else {
      clearTimer(notification.id);
    }
  }

  function hide(id: string) {
    clearTimer(id);
    const notification = state.notifications.find((n) => n.id === id);
    if (notification?.onClose) {
      notification.onClose();
    }
    setState("notifications", (prev) => prev.filter((n) => n.id !== id));
  }

  function clear() {
    for (const id of timerIds.keys()) {
      clearTimer(id);
    }
    setState("notifications", []);
  }

  const value: NotificationContextValue = {
    get notifications() {
      return state.notifications;
    },
    show,
    update,
    hide,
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

  // Clean up timers and the per-viewer slot on unmount
  onCleanup(() => {
    for (const id of timerIds.keys()) {
      clearTimer(id);
    }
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
