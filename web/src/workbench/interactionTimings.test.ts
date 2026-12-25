import {
  assertEquals,
  assertThrows,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
import { createInteractionTimings } from "./interactionTimings.ts";
import { FRAME_BUDGET_MS } from "./waitTier.ts";

Deno.test("command timing runs to the first frame and the ring stays bounded", () => {
  let now = 0;
  const frames: (() => void)[] = [];
  const t = createInteractionTimings({
    now: () => now,
    frame: (done) => frames.push(done),
    capacity: 3,
  });
  assertEquals(
    t.command(() => {
      now = 30;
      return "ok";
    }),
    "ok",
  );
  assertEquals(t.events(), [{ ms: 30, budget_ms: 400 }]);
  now = 48;
  frames.shift()!();
  assertEquals(t.events(), [{ ms: 48, budget_ms: 400 }]);
  assertThrows(() =>
    t.command(() => {
      now = 60;
      throw new Error("x");
    })
  );
  assertEquals(t.events()[1], { ms: 12, budget_ms: 400 });
  t.sample(12.5, FRAME_BUDGET_MS);
  t.sample(20, FRAME_BUDGET_MS);
  assertEquals(t.events().map((e) => e.ms), [12, 12.5, 20]);
  assertEquals(JSON.parse(t.json()), t.events());
  t.clear();
  assertEquals(t.json(), "[]");
});

Deno.test("a frame after eviction or clear writes nothing", () => {
  let now = 0;
  const frames: (() => void)[] = [];
  const t = createInteractionTimings({
    now: () => now,
    frame: (done) => frames.push(done),
    capacity: 3,
  });
  t.command(() => {
    now = 10;
  });
  t.sample(1, 100);
  t.sample(2, 100);
  t.sample(3, 100); // evicts the open command
  now = 500;
  frames.shift()!();
  assertEquals(t.events().map((e) => e.ms), [1, 2, 3]);
  t.command(() => {
    now = 510;
  });
  t.clear();
  now = 900;
  frames.shift()!();
  assertEquals(t.events(), []);
  t.sample(7, 100);
  now = 950;
  assertEquals(t.events(), [{ ms: 7, budget_ms: 100 }]);
});

Deno.test("two commands before one frame are both rewritten to the frame", () => {
  let now = 0;
  const frames: (() => void)[] = [];
  const t = createInteractionTimings({
    now: () => now,
    frame: (done) => frames.push(done),
  });
  t.command(() => {
    now = 5;
  });
  now = 20;
  t.command(() => {
    now = 25;
  });
  now = 40;
  frames.forEach((f) => f());
  assertEquals(t.events().map((e) => e.ms), [40, 20]);
});

Deno.test("non-finite samples are dropped", () => {
  let now = 0;
  const t = createInteractionTimings({ now: () => now, frame: null });
  t.sample(NaN, 100);
  t.sample(5, Infinity);
  t.sample(-Infinity, 100);
  t.command(() => {
    now = NaN;
  });
  assertEquals(t.events(), []);
  assertEquals(t.json(), "[]");
  now = 0;
  t.sample(4, 100);
  assertEquals(t.json(), '[{"ms":4,"budget_ms":100}]');
});
