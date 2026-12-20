import { FLICKS_PER_SECOND } from "./layer1TimelineController.ts";
import { clampNumber } from "./timelineEditingMath.ts";

export interface FrameGrid {
  start: number;
  end: number;
  fps: number;
  flicks: number;
  exact: boolean;
}

export function frameGrid(start: number, duration: number, numerator: number, denominator: number): FrameGrid {
  const flicks = FLICKS_PER_SECOND * denominator / numerator;
  return {
    start,
    end: start + duration,
    fps: numerator / denominator,
    flicks,
    exact: Number.isInteger(flicks),
  };
}

// Frame and flick ties go away from zero, including on the negative side of the ruler.
export function roundFrame(value: number) {
  return value < 0 ? -Math.round(-value) : Math.round(value);
}

export function seekTime(grid: FrameGrid, frame: number, alt: boolean) {
  const { start, end, flicks } = grid;
  frame = clampNumber(frame, start / flicks, end / flicks);
  if (alt || !grid.exact) return clampNumber(roundFrame(frame * flicks), start, end - 1);
  const last = Math.floor((end - 1) / flicks) * flicks;
  return Math.max(start, Math.min(roundFrame(frame) * flicks, last));
}

export interface FrameView {
  first: number;
  scale: number; // dp per frame
}

export function fitFrames(grid: FrameGrid, width: number): FrameView {
  const first = grid.start / grid.flicks;
  const length = grid.end / grid.flicks - first;
  const safeFirst = Number.isFinite(first) ? first : 0;
  const rawScale = Number.isFinite(width) && width > 0 && Number.isFinite(length) && length > 0
    ? width / length
    : 1;
  return { first: safeFirst, scale: clampNumber(rawScale, 1e-6, 1e6) };
}

export function zoomFrames(view: FrameView, x: number, factor: number): FrameView {
  const baseFirst = Number.isFinite(view.first) ? view.first : 0;
  const baseScale = Number.isFinite(view.scale) && view.scale > 0 ? view.scale : 1;
  if (!Number.isFinite(x) || !Number.isFinite(factor) || !(factor > 0)) {
    return { first: baseFirst, scale: clampNumber(baseScale, 1e-6, 1e6) };
  }
  const scale = clampNumber(baseScale * factor, 1e-6, 1e6);
  return { first: baseFirst + x / baseScale - x / scale, scale };
}

export function frameAxis(view: FrameView, left: number, zoom: number, density: number) {
  // Snap the canvas translation and frame column independently. The inverse
  // for pointer gestures stays continuous, including subframe edits.
  const scale = view.scale * zoom;
  const sx = scale * density;
  const origin = roundFrame(left * density - view.first * sx) - Math.round(left * density);
  return {
    scale,
    pixel: (frame: number) => (origin + Math.round(frame * sx)) / density,
    frame: (x: number) => view.first + x / scale,
  };
}

const clockSteps = [[1, 5], [2, 5], [5, 6], [10, 6], [15, 4], [30, 2]];
const limit = 2 ** 50;
const maxTicks = 4096;
const labelWidth = 80;
const gap = 3;

function tickStep(framesPerDp: number, spacing: number, fps: number) {
  function decades(unit: number, max: number, start = 1, base = 1) {
    for (; base <= max; base *= 10) {
      for (const digit of [1, 2, 5]) {
        const count = base * digit;
        if (count > max) return;
        if (count >= start && count * unit / framesPerDp >= spacing) {
          return { count, unit, major: digit === 5 ? 2 : 5 };
        }
      }
    }
  }
  const frames = decades(1, Math.min(limit, Math.max(10, fps / 2)));
  if (frames) return frames;
  for (const minutes of [1, 60]) {
    for (const [seconds, major] of clockSteps) {
      const count = seconds * minutes;
      if (count * fps / framesPerDp >= spacing) return { count, major, unit: fps };
    }
  }
  return decades(fps, limit, 1, 3600) ?? decades(1, limit, 20);
}

export interface RulerTick {
  frame: number;
  label?: string;
  labelStart: number;
  labelEnd: number;
}

export function rulerTicks(view: FrameView, width: number, fps: number): RulerTick[] {
  const ticks: RulerTick[] = [];
  if (
    !Number.isFinite(view.first) ||
    !Number.isFinite(view.scale) || !(view.scale > 0) ||
    !Number.isFinite(width) || !(width >= 0) ||
    !Number.isFinite(fps) || !(fps > 0)
  ) return ticks;
  const framesPerDp = 1 / view.scale;
  const span = width + 2 * labelWidth;
  const step = tickStep(framesPerDp, Math.max(16, span / (maxTicks - 1)), fps);
  if (!step) return ticks;
  const { count, major, unit } = step;
  const start = view.first - labelWidth * framesPerDp;
  const end = start + span * framesPerDp;
  const size = count * unit;
  const extent = Math.max(Math.abs(start), Math.abs(end));
  if (!Number.isFinite(size) || !(size > 0) || !Number.isFinite(extent) || extent / size > limit) return ticks;
  // Multiply whole seconds by the rate once, not by an accumulated NTSC step.
  const whole = extent / unit <= limit;
  const at = (index: number) => whole ? index * count * unit : index * size;
  let first = Math.ceil(start / size);
  while (at(first) < start) first++;
  while (at(first - 1) >= start) first--;
  const inset = gap * framesPerDp, reach = labelWidth * framesPerDp;
  let previous: RulerTick | undefined;
  for (let index = first; ticks.length < maxTicks; index++) {
    const frame = at(index);
    if (frame > end) break;
    const tick: RulerTick = { frame, labelStart: frame, labelEnd: frame };
    if (index % major === 0) {
      if (previous) previous.labelEnd = Math.min(previous.labelEnd, frame - inset);
      tick.label = String(roundFrame(frame));
      tick.labelStart = frame + inset;
      tick.labelEnd = frame + reach;
      previous = tick;
    }
    ticks.push(tick);
  }
  return ticks;
}
