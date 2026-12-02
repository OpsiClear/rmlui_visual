import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import {
  clearResetTimeout,
  scheduleResetTimeout,
  type TimeoutApi,
} from "./timeoutUtils.ts";

function createTimeoutApi() {
  const cleared: number[] = [];
  const callbacks = new Map<number, () => void>();
  let nextId = 1;

  const timeoutApi: TimeoutApi = {
    clearTimeout(timeoutId) {
      cleared.push(timeoutId);
      callbacks.delete(timeoutId);
    },
    setTimeout(callback) {
      const timeoutId = nextId++;
      callbacks.set(timeoutId, callback);
      return timeoutId;
    },
  };

  return { callbacks, cleared, timeoutApi };
}

Deno.test("scheduleResetTimeout replaces the previous timeout and runs the latest callback", () => {
  const { callbacks, cleared, timeoutApi } = createTimeoutApi();
  let timeoutId: number | undefined;
  let resetCount = 0;

  timeoutId = scheduleResetTimeout(timeoutId, 2000, timeoutApi, () => {
    timeoutId = undefined;
    resetCount += 1;
  });
  assertEquals(timeoutId, 1);

  timeoutId = scheduleResetTimeout(timeoutId, 2000, timeoutApi, () => {
    timeoutId = undefined;
    resetCount += 1;
  });
  assertEquals(timeoutId, 2);
  assertEquals(cleared, [1]);
  assertEquals(callbacks.has(1), false);

  callbacks.get(2)!();
  assertEquals(resetCount, 1);
  assertEquals(timeoutId, undefined);
});

Deno.test("clearResetTimeout clears any outstanding timeout", () => {
  const { callbacks, cleared, timeoutApi } = createTimeoutApi();

  const timeoutId = scheduleResetTimeout(undefined, 2000, timeoutApi, () => {});
  clearResetTimeout(timeoutId, timeoutApi);

  assertEquals(cleared, [1]);
  assertEquals(callbacks.size, 0);
});
