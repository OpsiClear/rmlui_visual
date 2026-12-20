import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import {
  createTimelineRulerLabels,
  formatTimelineDisplayTotal,
  formatTimelineDisplayValue,
  formatTimelineSeconds,
  formatTimelineTimecode,
  parseTimelineDisplayValue,
  timelineDisplayFrameCount,
  timelineDisplayFrameNumber,
} from "./timelineDisplay.ts";

Deno.test("formatTimelineSeconds renders compact viewer time strings", () => {
  assertEquals(formatTimelineSeconds(0), "0:00.000");
  assertEquals(formatTimelineSeconds(65.25), "1:05.250");
  assertEquals(formatTimelineSeconds(3661.5), "1:01:01.500");
});

Deno.test("frame display uses editorial display rate instead of playback fps", () => {
  assertEquals(timelineDisplayFrameCount(2, 24), 48);
  assertEquals(timelineDisplayFrameNumber(0, 2, 24), 1);
  assertEquals(timelineDisplayFrameNumber(0.5, 2, 24), 13);
  assertEquals(formatTimelineDisplayValue(0.5, "frames", 24, 2), "13");
  assertEquals(formatTimelineDisplayTotal(2, "frames", 24), "48");
});

Deno.test("timecode display formats from display rate", () => {
  assertEquals(formatTimelineTimecode(0, 24), "00:00:00:00");
  assertEquals(formatTimelineTimecode(1.5, 24), "00:00:01:12");
  assertEquals(
    formatTimelineDisplayValue(1.5, "timecode", 24, 3),
    "00:00:01:12",
  );
  assertEquals(formatTimelineDisplayTotal(2, "timecode", 24), "00:00:02:00");
});

Deno.test("parseTimelineDisplayValue accepts seconds, frames, and timecode", () => {
  assertEquals(parseTimelineDisplayValue("2.5", "seconds", 24), 2.5);
  assertEquals(parseTimelineDisplayValue("1:05.250", "seconds", 24), 65.25);
  assertEquals(parseTimelineDisplayValue("13", "frames", 24), 0.5);
  assertEquals(
    parseTimelineDisplayValue("00:00:01:12", "timecode", 24),
    1.5,
  );
});

Deno.test("parseTimelineDisplayValue rejects invalid timecode components", () => {
  assertEquals(parseTimelineDisplayValue("00:00:00:24", "timecode", 24), null);
  assertEquals(parseTimelineDisplayValue("00:00:60:00", "timecode", 24), null);
  assertEquals(parseTimelineDisplayValue("00:61:00:00", "timecode", 24), null);
});

Deno.test("interior frame ticks align with keys at the same time", () => {
  const labels = createTimelineRulerLabels(1, "frames", 10, 5);
  assertEquals(labels.find((tick) => tick.time === 0.4)?.percent, 40);
});

Deno.test("createTimelineRulerLabels follows the chosen display mode", () => {
  assertEquals(
    createTimelineRulerLabels(2, "frames", 24, 4).map((label) => label.label),
    ["1", "21", "41", "48"],
  );
  assertEquals(
    createTimelineRulerLabels(5, "seconds", 24, 5).map((label) => label.label),
    ["0:00", "0:01", "0:02", "0:03", "0:04", "0:05"],
  );
  assertEquals(
    createTimelineRulerLabels(2, "timecode", 24, 4).map((label) => label.label),
    [
      "00:00:00:00",
      "00:00:00:20",
      "00:00:01:16",
      "00:00:02:00",
    ],
  );
});
