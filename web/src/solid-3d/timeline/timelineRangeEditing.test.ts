import {
  assertAlmostEquals,
  assertEquals,
} from "https://deno.land/std@0.224.0/assert/mod.ts";

import {
  clampTimelineSequenceRange,
  createDefaultTimelineSequenceRange,
  resolveTimelineSequenceRangeHandleEdit,
  timelineRangePercent,
  timelineRangePointerDeltaTime,
} from "./timelineRangeEditing.ts";

Deno.test("timelineRangePointerDeltaTime converts handle movement into time", () => {
  assertAlmostEquals(timelineRangePointerDeltaTime(25, 75, 200, 8), 2.0);
  assertEquals(timelineRangePointerDeltaTime(0, 0, 0, 8), 0);
});

Deno.test("createDefaultTimelineSequenceRange creates a compact preview range around the playhead", () => {
  assertEquals(createDefaultTimelineSequenceRange("preview", 6, 24, 3), {
    startTime: 2.5,
    endTime: 3.5,
  });
  assertEquals(createDefaultTimelineSequenceRange("preview", 0.5, 24, 0.45), {
    startTime: 0,
    endTime: 0.5,
  });
});

Deno.test("createDefaultTimelineSequenceRange creates a full-duration work range", () => {
  assertEquals(createDefaultTimelineSequenceRange("work", 6, 24, 3), {
    startTime: 0,
    endTime: 6,
  });
});

Deno.test("clampTimelineSequenceRange keeps ranges ordered and inside the visible duration", () => {
  assertEquals(
    clampTimelineSequenceRange({ startTime: -1, endTime: 8 }, 5),
    { startTime: 0, endTime: 5 },
  );
  assertEquals(
    clampTimelineSequenceRange({ startTime: 4, endTime: 2 }, 5),
    { startTime: 4, endTime: 4 },
  );
});

Deno.test("resolveTimelineSequenceRangeHandleEdit snaps preview range start handles to frames", () => {
  const result = resolveTimelineSequenceRangeHandleEdit({
    edge: "start",
    duration: 5,
    fps: 4,
    initialStartTime: 1.0,
    initialEndTime: 3.0,
    pointerOriginX: 0,
    pointerCurrentX: 26,
    rulerWidth: 100,
  });

  assertEquals(result, {
    startTime: 2.25,
    endTime: 3.0,
  });
});

Deno.test("resolveTimelineSequenceRangeHandleEdit clamps end handles to the visible duration", () => {
  const result = resolveTimelineSequenceRangeHandleEdit({
    edge: "end",
    duration: 5,
    fps: 24,
    initialStartTime: 1.0,
    initialEndTime: 4.5,
    pointerOriginX: 0,
    pointerCurrentX: 50,
    rulerWidth: 100,
  });

  assertEquals(result, {
    startTime: 1.0,
    endTime: 5.0,
  });
});

Deno.test("timelineRangePercent maps times into ruler space", () => {
  assertAlmostEquals(timelineRangePercent(1.5, 6), 25);
  assertEquals(timelineRangePercent(2.0, 0), 0);
});
