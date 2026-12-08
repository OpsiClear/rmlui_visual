import {
  assertAlmostEquals,
  assertEquals,
} from "https://deno.land/std@0.224.0/assert/mod.ts";

import {
  clampTimelineTime,
  createTimelineSeekFence,
  extrapolateTimelineTime,
  shouldHoldTimelineSeekFence,
  startTimelineClockLoop,
} from "./timelineClock.ts";

Deno.test("clampTimelineTime clamps non-looping ranges and wraps looping ranges", () => {
  assertEquals(clampTimelineTime(-1, 5, false), 0);
  assertEquals(clampTimelineTime(6, 5, false), 5);
  assertEquals(clampTimelineTime(6.5, 5, true), 1.5);
  assertEquals(clampTimelineTime(-1, 5, true), 4);
});

Deno.test("extrapolateTimelineTime uses wall-clock elapsed time", () => {
  assertAlmostEquals(
    extrapolateTimelineTime(1.5, 10.0, 10.25, 2.0, 5.0, false),
    2.0,
  );
  assertAlmostEquals(
    extrapolateTimelineTime(1.5, 10.0, 12.5, 2.0, 5.0, true),
    1.5,
  );
});

Deno.test("startTimelineClockLoop anchors immediately and schedules frames only when playing", () => {
  let nowSeconds = 10.0;
  let nextHandle = 1;
  const scheduled = new Map<number, FrameRequestCallback>();
  const seenTimes: number[] = [];

  const stop = startTimelineClockLoop({
    time: 1.5,
    playing: true,
    speed: 2.0,
    duration: 5.0,
    loop: true,
    onTick: (time) => seenTimes.push(time),
    nowSeconds: () => nowSeconds,
    scheduleFrame: (callback) => {
      const handle = nextHandle++;
      scheduled.set(handle, callback);
      return handle;
    },
    cancelFrame: (handle) => {
      scheduled.delete(handle);
    },
  });

  assertEquals(seenTimes.length, 1);
  assertAlmostEquals(seenTimes[0], 1.5);
  assertEquals(scheduled.size, 1);

  const firstFrame = scheduled.get(1);
  if (firstFrame === undefined) {
    throw new Error("expected first scheduled frame");
  }
  scheduled.delete(1);
  nowSeconds = 10.25;
  firstFrame(0);

  assertEquals(seenTimes.length, 2);
  assertAlmostEquals(seenTimes[1], 2.0);
  assertEquals(scheduled.size, 1);

  stop();
  assertEquals(scheduled.size, 0);

  const pausedTimes: number[] = [];
  startTimelineClockLoop({
    time: 0.75,
    playing: false,
    speed: 1.0,
    duration: 2.0,
    loop: true,
    onTick: (time) => pausedTimes.push(time),
    scheduleFrame: () => {
      throw new Error("paused timeline should not schedule frames");
    },
  });
  assertEquals(pausedTimes, [0.75]);
});

Deno.test("startTimelineClockLoop uses the supplied receipt timestamp for the immediate tick", () => {
  const seenTimes: number[] = [];
  const scheduled = new Map<number, FrameRequestCallback>();

  const stop = startTimelineClockLoop({
    time: 1.5,
    playing: true,
    speed: 2.0,
    duration: 5.0,
    loop: false,
    anchorTimestampSeconds: 10.0,
    onTick: (time) => seenTimes.push(time),
    nowSeconds: () => 10.25,
    scheduleFrame: (callback) => {
      scheduled.set(1, callback);
      return 1;
    },
    cancelFrame: (handle) => {
      scheduled.delete(handle);
    },
  });

  assertEquals(seenTimes.length, 1);
  assertAlmostEquals(seenTimes[0], 2.0);
  assertEquals(scheduled.size, 1);

  stop();
});

Deno.test("timeline seek fences hold stale server echoes until ack or timeout", () => {
  const fence = createTimelineSeekFence(
    2.0,
    5.0,
    false,
    1_000,
    800,
  );

  assertEquals(
    shouldHoldTimelineSeekFence(fence, 1.0, 5.0, false, 0.01, 1_100),
    true,
  );
  assertEquals(
    shouldHoldTimelineSeekFence(fence, 2.005, 5.0, false, 0.01, 1_100),
    false,
  );
  assertEquals(
    shouldHoldTimelineSeekFence(fence, 1.0, 5.0, false, 0.01, 1_900),
    false,
  );
});

Deno.test("timeline seek fences compare looping times by wrapped distance", () => {
  const fence = createTimelineSeekFence(
    4.95,
    5.0,
    true,
    1_000,
    800,
  );

  assertEquals(
    shouldHoldTimelineSeekFence(fence, 0.02, 5.0, true, 0.1, 1_100),
    false,
  );
});
