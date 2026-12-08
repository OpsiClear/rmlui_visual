import {
  assertEquals,
  assertInstanceOf,
} from "https://deno.land/std@0.224.0/assert/mod.ts";

import { createFrameLoop } from "./frameLoop.ts";

Deno.test("createFrameLoop runs callbacks in ascending priority order", () => {
  const frameLoop = createFrameLoop<{ name: string }>();
  const calls: string[] = [];

  frameLoop.register((state) => calls.push(`middle:${state.name}`), 0);
  frameLoop.register((state) => calls.push(`first:${state.name}`), -1);
  frameLoop.register((state) => calls.push(`last:${state.name}`), 1);

  frameLoop.execute(0.016, { name: "scene" });

  assertEquals(calls, ["first:scene", "middle:scene", "last:scene"]);
});

Deno.test("createFrameLoop unregisters callbacks without affecting other loops", () => {
  const firstLoop = createFrameLoop<{ id: string }>();
  const secondLoop = createFrameLoop<{ id: string }>();
  const calls: string[] = [];

  const unregister = firstLoop.register((state) =>
    calls.push(`first:${state.id}`)
  );
  secondLoop.register((state) => calls.push(`second:${state.id}`));

  unregister();

  firstLoop.execute(0.016, { id: "a" });
  secondLoop.execute(0.016, { id: "b" });

  assertEquals(calls, ["second:b"]);
});

Deno.test("createFrameLoop clear removes all registered callbacks", () => {
  const frameLoop = createFrameLoop<{ id: string }>();
  const calls: string[] = [];

  frameLoop.register((state) => calls.push(state.id));
  frameLoop.clear();
  frameLoop.execute(0.016, { id: "scene" });

  assertEquals(calls, []);
});

Deno.test("createFrameLoop continues after callback errors and reports them", () => {
  const frameLoop = createFrameLoop<{ id: string }>();
  const calls: string[] = [];
  const errors: { priority: number; index: number; error: unknown }[] = [];

  frameLoop.register(() => {
    calls.push("first");
  }, -1);
  frameLoop.register(() => {
    throw new Error("boom");
  }, 0);
  frameLoop.register((state) => {
    calls.push(`last:${state.id}`);
  }, 1);

  frameLoop.execute(0.016, { id: "scene" }, (error) => {
    errors.push({
      priority: error.priority,
      index: error.index,
      error: error.error,
    });
  });

  assertEquals(calls, ["first", "last:scene"]);
  assertEquals(errors.length, 1);
  assertEquals(errors[0]?.priority, 0);
  assertEquals(errors[0]?.index, 1);
  assertInstanceOf(errors[0]?.error, Error);
  assertEquals((errors[0]?.error as Error).message, "boom");
});
