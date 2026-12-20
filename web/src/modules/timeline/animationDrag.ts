import type {
  AnimationClip,
  AnimationKey,
  AnimationMarker,
  TimelineAnimation,
} from "../../session/animationTimeline.ts";
import { type FrameGrid, roundFrame } from "./animationAxis.ts";
import { clampNumber } from "./timelineEditingMath.ts";

export type DragItem =
  | { kind: "keys"; marker: AnimationMarker }
  | { kind: "clips" | "start" | "end"; clip: AnimationClip };

export interface AnimationDrag {
  item: DragItem;
  moving: Set<string>;
  anchors: number[];
  edges: number[];
  low: number;
  high: number;
}

function lowerBound(values: number[], time: number) {
  let low = 0, high = values.length;
  while (low < high) {
    const mid = (low + high) >>> 1;
    if (values[mid] < time) low = mid + 1;
    else high = mid;
  }
  return low;
}

export function itemIds(item: DragItem) {
  return item.kind === "keys" ? item.marker.keys.map((key) => key.id) : [item.clip.id];
}

// Snapshot constraints once at drag start. The preview and the eventual single
// operator use the same set of ids and the same bounded delta, in flicks.
export function planDrag(
  item: DragItem,
  selection: readonly string[],
  model: Pick<TimelineAnimation, "tracks" | "key">,
  grid: FrameGrid,
): AnimationDrag {
  const moving = new Set<string>();
  const edges: number[] = [];
  const anchors: number[] = [];
  let low = -Infinity, high = Infinity;
  if (item.kind === "keys") {
    anchors.push(item.marker.time);
    for (const id of selection) {
      const key = model.key(id);
      if (!key) continue;
      moving.add(id);
      const start = key.clip.start, end = start + key.clip.duration;
      if (key.time < start || key.time >= end) continue;
      low = Math.max(low, start - key.time);
      high = Math.min(high, end - 1 - key.time);
    }
  } else {
    const { id, start, duration } = item.clip;
    const shortest = Math.min(duration, Math.ceil(grid.flicks));
    if (item.kind !== "end") anchors.push(start);
    if (item.kind !== "start") anchors.push(start + duration);
    if (item.kind === "start") high = duration - shortest;
    if (item.kind === "end") low = shortest - duration;
    if (item.kind !== "clips") moving.add(id);
  }
  const selected = item.kind === "clips" ? new Set(selection) : moving;
  for (const track of model.tracks()) {
    let dragged: AnimationClip[] | undefined;
    for (const clip of track.clips) {
      if (selected.has(clip.id)) {
        moving.add(clip.id);
        (dragged ??= []).push(clip);
      } else edges.push(clip.start, clip.start + clip.duration);
    }
    if (!dragged || dragged.length === track.clips.length) continue;
    const starts: number[] = [], ends: number[] = [];
    for (const clip of track.clips) {
      if (moving.has(clip.id)) continue;
      starts.push(clip.start);
      ends.push(clip.start + clip.duration);
    }
    starts.sort((a, b) => a - b);
    ends.sort((a, b) => a - b);
    for (const { start, duration } of dragged) {
      const end = start + duration;
      const previous = lowerBound(ends, start + 1) - 1;
      const next = lowerBound(starts, end);
      if (item.kind !== "end" && previous >= 0) low = Math.max(low, ends[previous] - start);
      if (item.kind !== "start" && next < starts.length) high = Math.min(high, starts[next] - end);
    }
  }
  edges.sort((a, b) => a - b);
  return { item, moving, anchors, edges, low, high };
}

export function dragDelta(
  drag: AnimationDrag,
  grid: FrameGrid,
  frames: number,
  scale: number,
  playhead: number,
  alt: boolean,
) {
  const { anchors, edges, low, high } = drag;
  const { flicks } = grid;
  if (alt || !grid.exact) return clampNumber(roundFrame(frames * flicks), low, high);
  let distance = 6;
  let delta: number | undefined;
  for (const anchor of anchors) {
    const frame = anchor / flicks + frames;
    const next = lowerBound(edges, roundFrame(frame * flicks));
    for (const target of [playhead, edges[next], edges[next - 1]]) {
      if (target === undefined) continue;
      const gap = Math.abs(target / flicks - frame) * scale;
      if (gap <= distance) {
        distance = gap;
        delta = target - anchor;
      }
    }
  }
  const anchor = anchors[0];
  delta ??= roundFrame(anchor / flicks + frames) * flicks - anchor;
  if (delta >= low && delta <= high) return delta;
  // Keep a clamped key on a whole frame if one fits before the exclusive end.
  const bound = delta < low ? low : high;
  const round = delta < low ? Math.ceil : Math.floor;
  const whole = round((anchor + bound) / flicks) * flicks - anchor;
  return whole >= low && whole <= high ? whole : bound;
}

export function clipPreview(clip: AnimationClip, kind: "clips" | "start" | "end", delta: number) {
  const { start, duration, offset } = clip;
  if (!delta) return clip;
  return {
    start: kind === "end" ? start : start + delta,
    duration: kind === "start" ? duration - delta : kind === "end" ? duration + delta : duration,
    offset: kind === "start" ? offset + delta : offset,
  };
}

// A summary diamond can straddle several clips or partially selected channels.
export function previewMarkers(
  markers: readonly AnimationMarker[],
  drag: AnimationDrag | undefined,
  trimmed?: readonly AnimationMarker[],
) {
  if (!drag) return { fixed: markers, moving: [] };
  const fixed: AnimationMarker[] = [], moving: AnimationMarker[] = [];
  const keys = drag.item.kind === "keys";
  const moves = (key: AnimationKey) => drag.moving.has(keys ? key.id : key.clip.id);
  for (const marker of markers) {
    if (!marker.keys.some(moves)) fixed.push(marker);
    else if (marker.keys.every(moves)) moving.push(marker);
    else {
      fixed.push({ time: marker.time, keys: marker.keys.filter((key) => !moves(key)) });
      moving.push({ time: marker.time, keys: marker.keys.filter(moves) });
    }
  }
  return { fixed, moving: trimmed ?? moving };
}
