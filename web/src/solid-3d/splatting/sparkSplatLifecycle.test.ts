/**
 * Coverage for the `createSparkSplatLifecycle` helper that mediates the
 * async-mount race between SparkJS loading and Solid's cleanup hooks
 * (R2-W7.7). The Spark renderer and per-message splat mesh both pay the
 * same `await import()` cost, and both need to abort cleanly if cleanup
 * fires before the module resolves.
 */
import {
  assertEquals,
  assertStrictEquals,
} from "https://deno.land/std@0.224.0/assert/mod.ts";

import { createSparkSplatLifecycle } from "./sparkSplatLifecycle.ts";

Deno.test("lifecycle starts active", () => {
  const lifecycle = createSparkSplatLifecycle();
  assertEquals(lifecycle.isDisposed(), false);
  assertEquals(lifecycle.shouldAbort(), false);
});

Deno.test("dispose flips state to inactive", () => {
  const lifecycle = createSparkSplatLifecycle();
  lifecycle.dispose();
  assertEquals(lifecycle.isDisposed(), true);
  assertEquals(lifecycle.shouldAbort(), true);
});

Deno.test("dispose runs every registered callback once", () => {
  const lifecycle = createSparkSplatLifecycle();
  const calls: string[] = [];
  lifecycle.onDispose(() => calls.push("a"));
  lifecycle.onDispose(() => calls.push("b"));

  lifecycle.dispose();
  lifecycle.dispose(); // Idempotent — must not re-run callbacks.

  assertEquals(calls, ["a", "b"]);
});

Deno.test(
  "onDispose registered after dispose runs synchronously",
  () => {
    // This is the load-finishes-after-cleanup case: the async loader
    // resolves with a renderer/mesh that must still be torn down even
    // though `dispose()` was already called from `onCleanup`.
    const lifecycle = createSparkSplatLifecycle();
    lifecycle.dispose();

    let ran = false;
    lifecycle.onDispose(() => {
      ran = true;
    });

    assertEquals(ran, true);
  },
);

Deno.test("runIfActive skips side effects after dispose", () => {
  const lifecycle = createSparkSplatLifecycle();
  let count = 0;

  // Active: side effect runs.
  const firstResult = lifecycle.runIfActive(() => {
    count += 1;
  });
  assertEquals(firstResult, true);
  assertEquals(count, 1);

  // Disposed: side effect is skipped, return value reports skip.
  lifecycle.dispose();
  const secondResult = lifecycle.runIfActive(() => {
    count += 1;
  });
  assertStrictEquals(secondResult, false);
  assertEquals(count, 1);
});

Deno.test("unregister handle drops a callback before dispose", () => {
  const lifecycle = createSparkSplatLifecycle();
  let aCalls = 0;
  let bCalls = 0;
  const unsubscribeA = lifecycle.onDispose(() => {
    aCalls += 1;
  });
  lifecycle.onDispose(() => {
    bCalls += 1;
  });
  unsubscribeA();

  lifecycle.dispose();
  assertEquals(aCalls, 0);
  assertEquals(bCalls, 1);
});

Deno.test(
  "callbacks registered during dispose run on the next dispose-or-now",
  () => {
    // Edge case: a dispose callback registers another dispose callback.
    // The contract is "snapshot before iterating" — the inner
    // registration runs immediately because the lifecycle is already
    // marked disposed by the time the outer callback is invoked.
    const lifecycle = createSparkSplatLifecycle();
    const order: string[] = [];
    lifecycle.onDispose(() => {
      order.push("outer");
      lifecycle.onDispose(() => {
        order.push("inner");
      });
    });
    lifecycle.dispose();

    assertEquals(order, ["outer", "inner"]);
  },
);
