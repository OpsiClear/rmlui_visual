/**
 * R2-W7.8 regression coverage. The pre-fix `NotificationProvider` wrote
 * its imperative store handle to a module-level variable, which meant a
 * second concurrently-mounted provider clobbered the first. Per-viewer
 * isolation now lives in `viewer.mutable.notifications.store`, so each
 * `ViewerProvider` owns its own notification stream regardless of how
 * many sibling viewers are mounted in the same JS instance.
 */
import {
  assertEquals,
  assertExists,
  assertNotStrictEquals,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
import {
  createComponent,
  createRoot,
} from "npm:solid-js@^1.9.10/dist/solid.js";

import { useViewer, ViewerProvider } from "../context/ViewerContext.tsx";
import type { ViewerContextValue } from "../context/ViewerContext.tsx";
import {
  NotificationProvider,
  useNotifications,
} from "./NotificationProvider.tsx";

function flushEffects() {
  return new Promise<void>((resolve) => {
    setTimeout(resolve, 0);
  });
}

async function withMockBrowserGlobals(callback: () => void | Promise<void>) {
  const originalLocationDescriptor = Object.getOwnPropertyDescriptor(
    globalThis,
    "location",
  );
  const originalLocalStorageDescriptor = Object.getOwnPropertyDescriptor(
    globalThis,
    "localStorage",
  );
  const storage = new Map<string, string>();

  Object.defineProperty(globalThis, "location", {
    configurable: true,
    value: new URL("https://example.test/") as unknown as Location,
  });
  Object.defineProperty(globalThis, "localStorage", {
    configurable: true,
    value: {
      getItem(key: string) {
        return storage.get(key) ?? null;
      },
      setItem(key: string, value: string) {
        storage.set(key, value);
      },
      removeItem(key: string) {
        storage.delete(key);
      },
      clear() {
        storage.clear();
      },
    },
  });

  try {
    await callback();
  } finally {
    if (originalLocationDescriptor) {
      Object.defineProperty(globalThis, "location", originalLocationDescriptor);
    } else {
      delete (globalThis as Record<string, unknown>).location;
    }
    if (originalLocalStorageDescriptor) {
      Object.defineProperty(
        globalThis,
        "localStorage",
        originalLocalStorageDescriptor,
      );
    } else {
      delete (globalThis as Record<string, unknown>).localStorage;
    }
  }
}

Deno.test(
  "two concurrently-mounted NotificationProviders maintain independent stores (R2-W7.8)",
  async () => {
    await withMockBrowserGlobals(async () => {
      const viewerA: { current: ViewerContextValue | null } = { current: null };
      const viewerB: { current: ViewerContextValue | null } = { current: null };

      const CaptureA = () => {
        viewerA.current = useViewer();
        return null;
      };
      const CaptureB = () => {
        viewerB.current = useViewer();
        return null;
      };

      // Two independent ViewerProvider trees, each with its own
      // NotificationProvider — this is the exact configuration that
      // used to clobber the module-level singleton.
      const dispose = createRoot((rootDispose: () => void) => {
        createComponent(ViewerProvider, {
          get children() {
            return createComponent(NotificationProvider, {
              get children() {
                return createComponent(CaptureA, {});
              },
            });
          },
        });
        createComponent(ViewerProvider, {
          get children() {
            return createComponent(NotificationProvider, {
              get children() {
                return createComponent(CaptureB, {});
              },
            });
          },
        });
        return rootDispose;
      });

      try {
        await flushEffects();
        const ctxA = viewerA.current;
        const ctxB = viewerB.current;
        assertExists(ctxA);
        assertExists(ctxB);

        const storeA = ctxA!.mutable.notifications.store;
        const storeB = ctxB!.mutable.notifications.store;
        assertExists(storeA);
        assertExists(storeB);

        // The whole point of the fix: each provider gets its own
        // imperative surface.
        assertNotStrictEquals(storeA, storeB);

        // Driving a notification through A must not appear in B's
        // mutable bag.
        storeA!.show({
          id: "n-a",
          title: "From A",
          message: "",
          withCloseButton: true,
          loading: false,
          autoClose: false,
          color: "blue",
        });

        // The per-viewer mutable.notifications slot is unaffected by
        // cross-talk — both viewers still hold *their own* store object
        // and the show() above only mutated A's internal state.
        assertEquals(ctxA!.mutable.notifications.store, storeA);
        assertEquals(ctxB!.mutable.notifications.store, storeB);
      } finally {
        dispose();
      }
    });
  },
);

Deno.test(
  "show() on one viewer's store does not affect the other viewer's notification list (R2-W7.8)",
  async () => {
    // Per-viewer isolation goes deeper than separate function objects:
    // the internal notification arrays must also be independent so
    // that toasts shown in one viewer never appear in the other. This
    // exercises the full path from the imperative `show()` surface
    // through the `useNotifications()` context accessor that the
    // `NotificationContainer` component reads.
    await withMockBrowserGlobals(async () => {
      const viewerA: { current: ViewerContextValue | null } = { current: null };
      const viewerB: { current: ViewerContextValue | null } = { current: null };
      // Capture each viewer's `useNotifications()` context value so we
      // can compare their reactive `notifications` arrays directly.
      const ctxA: { current: { notifications: unknown[] } | null } = {
        current: null,
      };
      const ctxB: { current: { notifications: unknown[] } | null } = {
        current: null,
      };

      const CaptureA = () => {
        viewerA.current = useViewer();
        ctxA.current = useNotifications();
        return null;
      };
      const CaptureB = () => {
        viewerB.current = useViewer();
        ctxB.current = useNotifications();
        return null;
      };

      const dispose = createRoot((rootDispose: () => void) => {
        createComponent(ViewerProvider, {
          get children() {
            return createComponent(NotificationProvider, {
              get children() {
                return createComponent(CaptureA, {});
              },
            });
          },
        });
        createComponent(ViewerProvider, {
          get children() {
            return createComponent(NotificationProvider, {
              get children() {
                return createComponent(CaptureB, {});
              },
            });
          },
        });
        return rootDispose;
      });

      try {
        await flushEffects();
        const storeA = viewerA.current!.mutable.notifications.store;
        const storeB = viewerB.current!.mutable.notifications.store;
        assertExists(storeA);
        assertExists(storeB);
        assertExists(ctxA.current);
        assertExists(ctxB.current);

        storeA!.show({
          id: "only-in-a",
          title: "A",
          message: "",
          withCloseButton: true,
          loading: false,
          autoClose: false,
          color: "blue",
        });

        // A sees its own notification.
        assertEquals(ctxA.current!.notifications.length, 1);
        // B's list is untouched.
        assertEquals(ctxB.current!.notifications.length, 0);

        // And the reverse: B's show() doesn't bleed into A.
        storeB!.show({
          id: "only-in-b",
          title: "B",
          message: "",
          withCloseButton: true,
          loading: false,
          autoClose: false,
          color: "green",
        });
        assertEquals(ctxA.current!.notifications.length, 1);
        assertEquals(ctxB.current!.notifications.length, 1);
      } finally {
        dispose();
      }
    });
  },
);
