import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import {
  attachDelayedDismissListeners,
  type DelayedDismissDocumentApi,
  type DelayedDismissTimerApi,
} from "./delayedDismiss.ts";

function createHarness() {
  const listeners = new Map<string, ((event: Event) => void)[]>();
  const timeouts = new Map<number, () => void>();
  const clearedTimeouts: number[] = [];
  let nextTimeoutId = 1;
  let closeCount = 0;

  const documentApi: DelayedDismissDocumentApi = {
    addEventListener(type, listener) {
      listeners.set(type, [...(listeners.get(type) ?? []), listener]);
    },
    removeEventListener(type, listener) {
      listeners.set(
        type,
        (listeners.get(type) ?? []).filter((candidate) =>
          candidate !== listener
        ),
      );
    },
  };

  const timerApi: DelayedDismissTimerApi = {
    clearTimeout(timeoutId) {
      clearedTimeouts.push(timeoutId);
      timeouts.delete(timeoutId);
    },
    setTimeout(callback) {
      const timeoutId = nextTimeoutId++;
      timeouts.set(timeoutId, callback);
      return timeoutId;
    },
  };

  return {
    clearedTimeouts,
    closeCount: () => closeCount,
    documentApi,
    fire(type: "keydown" | "mousedown", event: Event) {
      for (const listener of listeners.get(type) ?? []) {
        listener(event);
      }
    },
    listenerCount(type: "keydown" | "mousedown") {
      return (listeners.get(type) ?? []).length;
    },
    runTimeout(timeoutId: number) {
      timeouts.get(timeoutId)?.();
      timeouts.delete(timeoutId);
    },
    setClosed() {
      closeCount += 1;
    },
    timerApi,
  };
}

Deno.test("attachDelayedDismissListeners attaches escape immediately and outside click after delay", () => {
  const harness = createHarness();
  const insideTarget = {} as EventTarget;
  const outsideTarget = {} as EventTarget;
  const cleanup = attachDelayedDismissListeners({
    documentApi: harness.documentApi,
    timerApi: harness.timerApi,
    onClose: () => harness.setClosed(),
    isTargetInside: (target) => target === insideTarget,
    delayMs: 100,
  });

  assertEquals(harness.listenerCount("keydown"), 1);
  assertEquals(harness.listenerCount("mousedown"), 0);

  harness.fire("keydown", { key: "Escape" } as KeyboardEvent);
  assertEquals(harness.closeCount(), 1);

  harness.runTimeout(1);
  assertEquals(harness.listenerCount("mousedown"), 1);

  harness.fire(
    "mousedown",
    { target: insideTarget } as unknown as MouseEvent,
  );
  assertEquals(harness.closeCount(), 1);

  harness.fire(
    "mousedown",
    { target: outsideTarget } as unknown as MouseEvent,
  );
  assertEquals(harness.closeCount(), 2);

  cleanup();
  assertEquals(harness.listenerCount("keydown"), 0);
  assertEquals(harness.listenerCount("mousedown"), 0);
});

Deno.test("attachDelayedDismissListeners clears the delayed outside listener when cleaned up early", () => {
  const harness = createHarness();
  const cleanup = attachDelayedDismissListeners({
    documentApi: harness.documentApi,
    timerApi: harness.timerApi,
    onClose: () => harness.setClosed(),
    isTargetInside: () => false,
    delayMs: 100,
  });

  cleanup();

  assertEquals(harness.clearedTimeouts, [1]);
  assertEquals(harness.listenerCount("keydown"), 0);
  assertEquals(harness.listenerCount("mousedown"), 0);

  harness.fire("keydown", { key: "Escape" } as KeyboardEvent);
  harness.runTimeout(1);
  assertEquals(harness.closeCount(), 0);
});
