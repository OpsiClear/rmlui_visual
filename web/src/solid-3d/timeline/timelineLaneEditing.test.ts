import {
  assert,
  assertAlmostEquals,
  assertEquals,
} from "https://deno.land/std@0.224.0/assert/mod.ts";

import {
  collectTimelineLaneSnapTargets,
  resolveTimelineLaneSegmentEdit,
  timelineLanePointerDeltaTime,
  timelineLaneSnapThresholdTime,
} from "./timelineLaneEditing.ts";

interface TestSegment {
  id: string;
  startTime: number;
  endTime: number;
}

Deno.test("timelineLanePointerDeltaTime converts pointer motion into time", () => {
  assertEquals(timelineLanePointerDeltaTime(10, 30, 200, 8), 0.8);
  assertEquals(timelineLanePointerDeltaTime(0, 0, 0, 8), 0);
});

Deno.test("collectTimelineLaneSnapTargets merges markers, section edges, ranges, and bounds", () => {
  assertEquals(
    collectTimelineLaneSnapTargets({
      duration: 4,
      markers: [0.5, 2.5],
      siblingSegments: [{ id: "section-1", startTime: 1, endTime: 2 }],
      rangeBoundaries: [0.25, 3.5],
    }),
    [
      { time: 0, source: "timeline_boundary" },
      { time: 0.25, source: "range_boundary" },
      { time: 0.5, source: "marker" },
      { time: 1, source: "section_boundary" },
      { time: 2, source: "section_boundary" },
      { time: 2.5, source: "marker" },
      { time: 3.5, source: "range_boundary" },
      { time: 4, source: "timeline_boundary" },
    ],
  );
});

Deno.test("resolveTimelineLaneSegmentEdit snaps move edits to the nearest frame", () => {
  const result = resolveTimelineLaneSegmentEdit({
    mode: "move",
    duration: 10,
    fps: 2,
    deltaTime: 0.31,
    initialSequenceStartTime: 1.1,
    initialSequenceEndTime: 2.1,
    initialSourceStartTime: 0.1,
    initialSourceEndTime: 1.1,
    siblings: [],
    snapTargets: [],
    snapThresholdTime: 0,
  });

  assert(result !== null);
  assertEquals(result.sequenceStartTime, 1.5);
  assertEquals(result.sequenceEndTime, 2.5);
  assertAlmostEquals(result.sourceStartTime, 0.5);
  assertAlmostEquals(result.sourceEndTime, 1.5);
  assertEquals(result.blocked, false);
  assertEquals(result.snapped, true);
  assertEquals(result.snapTarget, { time: 1.5, source: "frame" });
  assertEquals(result.snapEdge, "start");
});

Deno.test("resolveTimelineLaneSegmentEdit prefers nearby section boundaries over frame snapping", () => {
  const siblings: TestSegment[] = [{
    id: "other",
    startTime: 3.2,
    endTime: 4.1,
  }];
  const result = resolveTimelineLaneSegmentEdit({
    mode: "move",
    duration: 10,
    fps: 24,
    deltaTime: 0.16,
    initialSequenceStartTime: 2,
    initialSequenceEndTime: 3,
    initialSourceStartTime: 0,
    initialSourceEndTime: 1,
    siblings,
    snapTargets: collectTimelineLaneSnapTargets({
      duration: 10,
      siblingSegments: siblings,
    }),
    snapThresholdTime: 0.08,
  });

  assert(result !== null);
  assertEquals(result.sequenceStartTime, 2.2);
  assertEquals(result.sequenceEndTime, 3.2);
  assertAlmostEquals(result.sourceStartTime, 0.2);
  assertAlmostEquals(result.sourceEndTime, 1.2);
  assertEquals(result.snapped, true);
  assertEquals(result.snapTarget, { time: 3.2, source: "section_boundary" });
  assertEquals(result.snapEdge, "end");
});

Deno.test("resolveTimelineLaneSegmentEdit snaps trim-start edits to range boundaries", () => {
  const result = resolveTimelineLaneSegmentEdit({
    mode: "trim_start",
    duration: 5,
    fps: 24,
    deltaTime: 0.12,
    initialSequenceStartTime: 1,
    initialSequenceEndTime: 3,
    initialSourceStartTime: 0.25,
    initialSourceEndTime: 2.25,
    siblings: [],
    snapTargets: collectTimelineLaneSnapTargets({
      duration: 5,
      rangeBoundaries: [1.2],
    }),
    snapThresholdTime: 0.1,
  });

  assert(result !== null);
  assertEquals(result.sequenceStartTime, 1.2);
  assertEquals(result.sequenceEndTime, 3);
  assertAlmostEquals(result.sourceStartTime, 0.45);
  assertAlmostEquals(result.sourceEndTime, 2.25);
  assertEquals(result.snapped, true);
  assertEquals(result.snapTarget, { time: 1.2, source: "range_boundary" });
  assertEquals(result.snapEdge, "start");
});

Deno.test("resolveTimelineLaneSegmentEdit trims end inward on negative deltas", () => {
  const result = resolveTimelineLaneSegmentEdit({
    mode: "trim_end",
    duration: 5,
    fps: 10,
    deltaTime: -0.2,
    initialSequenceStartTime: 1,
    initialSequenceEndTime: 3,
    initialSourceStartTime: 0.25,
    initialSourceEndTime: 2.25,
    siblings: [],
    snapTargets: [],
    snapThresholdTime: 0,
  });

  assert(result !== null);
  assertEquals(result.sequenceStartTime, 1);
  assertAlmostEquals(result.sequenceEndTime, 2.8);
  assertEquals(result.sourceStartTime, 0.25);
  assertAlmostEquals(result.sourceEndTime, 2.05);
  assertEquals(result.blocked, false);
});

Deno.test("resolveTimelineLaneSegmentEdit flags blocked overlaps without suppressing preview values", () => {
  const siblings: TestSegment[] = [{
    id: "other",
    startTime: 2.5,
    endTime: 3.5,
  }];
  const result = resolveTimelineLaneSegmentEdit({
    mode: "move",
    duration: 10,
    fps: 24,
    deltaTime: 0.6,
    initialSequenceStartTime: 1.5,
    initialSequenceEndTime: 2.5,
    initialSourceStartTime: 0,
    initialSourceEndTime: 1,
    siblings,
    snapTargets: [],
    snapThresholdTime: timelineLaneSnapThresholdTime(10, 600),
  });

  assert(result !== null);
  assertEquals(result.sequenceStartTime, 2.0833333333333335);
  assertEquals(result.sequenceEndTime, 3.0833333333333335);
  assertEquals(result.blocked, true);
  assertEquals(result.blockingSegments, siblings);
});
