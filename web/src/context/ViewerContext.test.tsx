import {
  assertEquals,
  assertStrictEquals,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
import {
  createComponent,
  createRoot,
  createSignal,
} from "npm:solid-js@^1.9.10/dist/solid.js";

import type { ViewerContextValue } from "./ViewerContext.tsx";
import { useViewer, ViewerProvider } from "./ViewerContext.tsx";
import type { TimelineController } from "../solid-3d/timeline/index.ts";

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

function makeController(label: string, time: number): TimelineController {
  return {
    duration: () => 10,
    fps: () => 30,
    loop: () => false,
    speed: () => 1,
    visible: () => true,
    time: () => time,
    playing: () => false,
    activeBindingLabel: () => label,
    play: () => {},
    pause: () => {},
    seek: () => {},
    stepForward: () => {},
    stepBackward: () => {},
    setFps: () => {},
    setSpeed: () => {},
  };
}

Deno.test("ViewerProvider bridges a registered timeline overlay source through a stable controller object", async () => {
  await withMockBrowserGlobals(async () => {
    const viewerRef: { current: ViewerContextValue | null } = { current: null };
    const CaptureViewer = () => {
      viewerRef.current = useViewer();
      return null;
    };

    const dispose = createRoot((rootDispose: () => void) => {
      createComponent(ViewerProvider, {
        get children() {
          return createComponent(CaptureViewer, {});
        },
      });

      return rootDispose;
    });

    try {
      await flushEffects();
      const viewerContext = viewerRef.current;
      if (viewerContext === null) {
        throw new Error("Expected ViewerProvider to expose a viewer context");
      }

      assertStrictEquals(
        viewerContext.sceneRuntime.sceneManager,
        viewerContext.sceneManager,
      );
      assertStrictEquals(
        viewerContext.sceneRuntime.sceneTreeStore,
        viewerContext.sceneTreeStore,
      );

      const [controller, setController] = createSignal<
        TimelineController | null
      >(null);
      viewerContext.setTimelineOverlayControllerSource(controller);
      await flushEffects();

      assertEquals(viewerContext.timelineOverlayController(), null);

      setController(makeController("first", 1.25));
      await flushEffects();

      const first = viewerContext.timelineOverlayController();
      if (first === null) {
        throw new Error("Expected first timeline controller");
      }
      assertEquals(first.activeBindingLabel?.(), "first");
      assertEquals(first.time(), 1.25);

      setController(makeController("second", 3.5));
      await flushEffects();

      const second = viewerContext.timelineOverlayController();
      if (second === null) {
        throw new Error("Expected second timeline controller");
      }
      assertStrictEquals(second, first);
      assertEquals(second.activeBindingLabel?.(), "second");
      assertEquals(second.time(), 3.5);

      viewerContext.setTimelineOverlayControllerSource(null);
      await flushEffects();
      assertEquals(viewerContext.timelineOverlayController(), null);
    } finally {
      dispose();
    }
  });
});

Deno.test("ViewerProvider wires transport.sharedStates to the reactive shared-state store as a compatibility alias", async () => {
  await withMockBrowserGlobals(async () => {
    const viewerRef: { current: ViewerContextValue | null } = { current: null };
    const CaptureViewer = () => {
      viewerRef.current = useViewer();
      return null;
    };

    const dispose = createRoot((rootDispose: () => void) => {
      createComponent(ViewerProvider, {
        get children() {
          return createComponent(CaptureViewer, {});
        },
      });

      return rootDispose;
    });

    try {
      await flushEffects();
      const viewerContext = viewerRef.current;
      if (viewerContext === null) {
        throw new Error("Expected ViewerProvider to expose a viewer context");
      }

      assertStrictEquals(
        viewerContext.mutable.transport.sharedStates,
        viewerContext.sharedStateStore.state,
      );

      viewerContext.sharedStateStore.actions.setSnapshot("selection", {
        active: true,
      });
      await flushEffects();

      assertEquals(viewerContext.mutable.transport.sharedStates, {
        selection: { active: true },
      });
    } finally {
      dispose();
    }
  });
});
