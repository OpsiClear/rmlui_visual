import {
  assert,
  assertAlmostEquals,
  assertEquals,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
import type { AnimationClip, AnimationKey, AnimationTrack } from "../../session/animationTimeline.ts";
import { fitFrames, frameAxis, frameGrid, rulerTicks, seekTime, zoomFrames } from "./animationAxis.ts";
import { clipPreview, dragDelta, planDrag, previewMarkers } from "./animationDrag.ts";
import { FLICKS_PER_SECOND } from "./layer1TimelineController.ts";

const frame = FLICKS_PER_SECOND / 24;
const grid = frameGrid(frame, 250 * frame, 24, 1);

Deno.test("the ruler fits frames 1 through 250 and retains entering major labels", () => {
  const view = fitFrames(grid, 1084);
  const axis = frameAxis(view, 180, 1, 1);
  assertEquals(axis.frame(0), 1);
  assertAlmostEquals(axis.frame(1084), 251);
  assertEquals(axis.pixel(1), 0);
  assertEquals(axis.pixel(20), 83);
  assertEquals(axis.pixel(251), 1084);
  const ticks = rulerTicks(view, 1084, grid.fps);
  assertEquals(ticks.filter((tick) => tick.label !== undefined).map((tick) => tick.label),
    Array.from({ length: 28 }, (_, i) => String((i - 1) * 10)));
  assertEquals(ticks.find((tick) => tick.frame === 5)?.label, undefined);
  const leading = ticks.find((tick) => tick.frame === 0)!;
  assertEquals(axis.pixel(leading.labelStart), -1);
  assertEquals(axis.pixel(leading.labelEnd), axis.pixel(10) - 3);
  const next = ticks.find((tick) => tick.frame === 10)!;
  assertAlmostEquals((next.labelEnd - next.labelStart) * view.scale, 37.36);
  const zoom = zoomFrames(view, 322, 1.25);
  assertAlmostEquals(frameAxis(zoom, 180, 2, 1).frame(644), axis.frame(322));
});

Deno.test("ticks stay on whole seconds at NTSC rates and extend frame decades at high fps", () => {
  const fps = 24000 / 1001;
  const seconds = rulerTicks({ first: 0, scale: 1 }, 400, fps);
  assertEquals(seconds.find((t) => t.label === "120")?.frame, 5 * fps);
  assertEquals(seconds.find((t) => t.label === "-120"), undefined);
  const fast = rulerTicks({ first: 0, scale: 0.4 }, 480, 120);
  assertEquals(fast[1].frame - fast[0].frame, 50);
  assert(fast.some((t) => t.label === "100"));
  const minutes = rulerTicks({ first: 0, scale: 0.01 }, 480, 24);
  assertEquals(minutes[1].frame - minutes[0].frame, 120 * 24);
  assert(minutes.some((t) => t.label === String(600 * 24)));
  assert(rulerTicks({ first: 0, scale: 10 }, 1e6, 24).length <= 4096);
});

Deno.test("seeking uses absolute frame ties, never wraps at the exclusive end and honors Alt", () => {
  const negative = frameGrid(-3 * frame, 6 * frame, 24, 1);
  assertEquals(seekTime(negative, -1.5, false), -2 * frame);
  assertEquals(seekTime(negative, -1.5, true), -1.5 * frame);
  assertEquals(seekTime(grid, 251, false), 250 * frame);
  assertEquals(seekTime(grid, 251, true), 251 * frame - 1);
  const inexact = frameGrid(0, FLICKS_PER_SECOND, 11, 1);
  assertEquals(seekTime(inexact, 0.5, false), 32_072_727);
});

function clip(id: string, start: number, duration: number): AnimationClip {
  return { id, label: id, start: start * frame, duration: duration * frame, offset: 0 };
}

function key(id: string, clip: AnimationClip, time: number): AnimationKey {
  return {
    id, channel: id, label: id, caption: id, clip, time: time * frame, value: 0,
    interpolation: "linear", leftTime: 0, rightTime: 0, leftValue: 0, rightValue: 0,
  };
}

const first = clip("a", 0, 48), second = clip("b", 60, 24);
const keys = [key("x", first, 24), key("y", first, 24), key("z", second, 80)];
const track: AnimationTrack = {
  id: "track", label: "Track", animation: true, muted: false, clips: [first, second], targets: [],
};
const model = { tracks: () => [track], key: (id: string) => keys.find((key) => key.id === id) };

Deno.test("moving a clip stops at a stationary neighbor but not a second moving clip", () => {
  const item = { kind: "clips" as const, clip: first };
  const one = planDrag(item, [first.id], model, grid);
  const both = planDrag(item, [first.id, second.id], model, grid);
  assertEquals(dragDelta(one, grid, 20, 4, 0, false), 12 * frame);
  assertEquals(dragDelta(one, grid, 10.6, 4, 0, false), 12 * frame);
  assertEquals(dragDelta(both, grid, 20, 4, 0, false), 20 * frame);
});

Deno.test("trimming keeps content fixed, snaps near the playhead and retains one full frame", () => {
  const start = clipPreview(first, "start", 10 * frame);
  assertEquals(start, { start: 10 * frame, duration: 38 * frame, offset: 10 * frame });
  const trim = planDrag({ kind: "end", clip: first }, [first.id], model, grid);
  assertEquals(dragDelta(trim, grid, -17, 4, 30 * frame, false), -18 * frame);
  assertEquals(dragDelta(trim, grid, -17.25, 4, 30 * frame, true), -17.25 * frame);
  const inexact = frameGrid(0, FLICKS_PER_SECOND, 11, 1);
  for (const kind of ["start", "end"] as const) {
    const trim = planDrag({ kind, clip: first }, [first.id], model, inexact);
    const delta = dragDelta(trim, inexact, kind === "start" ? 30 : -30, 4, 0, false);
    assertEquals(clipPreview(first, kind, delta).duration, 64_145_455);
  }
});

Deno.test("key drag clips to the tightest window and splits partially selected diamonds", () => {
  const marker = { time: keys[0].time, keys: keys.slice(0, 2) };
  const property = { time: keys[0].time, keys: [keys[0]] };
  const drag = planDrag({ kind: "keys", marker: property }, ["x", "z"], model, grid);
  assertEquals(dragDelta(drag, grid, 20, 4, 0, false), 3 * frame);
  assertEquals(dragDelta(drag, grid, 20, 4, 0, true), 4 * frame - 1);
  const preview = previewMarkers([marker], drag);
  assertEquals(preview.fixed[0].keys, [keys[1]]);
  assertEquals(preview.moving[0].keys, [keys[0]]);
});
