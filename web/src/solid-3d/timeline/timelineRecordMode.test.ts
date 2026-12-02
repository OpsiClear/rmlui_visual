import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import {
  canSetTimelineKeyframeValue,
  timelineRecordModeHint,
} from "./timelineRecordMode.ts";

Deno.test("canSetTimelineKeyframeValue requires exact key or armed record mode", () => {
  assertEquals(
    canSetTimelineKeyframeValue({
      implemented: true,
      hasExactKeyframe: true,
      recordArmed: false,
    }),
    true,
  );
  assertEquals(
    canSetTimelineKeyframeValue({
      implemented: true,
      hasExactKeyframe: false,
      recordArmed: true,
    }),
    true,
  );
  assertEquals(
    canSetTimelineKeyframeValue({
      implemented: true,
      hasExactKeyframe: false,
      recordArmed: false,
    }),
    false,
  );
  assertEquals(
    canSetTimelineKeyframeValue({
      implemented: false,
      hasExactKeyframe: true,
      recordArmed: true,
    }),
    false,
  );
});

Deno.test("timelineRecordModeHint explains when REC is required", () => {
  assertEquals(
    timelineRecordModeHint({
      implemented: true,
      hasExactKeyframe: false,
      recordArmed: false,
    }),
    "Arm REC to add key",
  );
  assertEquals(
    timelineRecordModeHint({
      implemented: true,
      hasExactKeyframe: true,
      recordArmed: false,
    }),
    null,
  );
  assertEquals(
    timelineRecordModeHint({
      implemented: false,
      hasExactKeyframe: false,
      recordArmed: true,
    }),
    "Binding is not editable",
  );
});
