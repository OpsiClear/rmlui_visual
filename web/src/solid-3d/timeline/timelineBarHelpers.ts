/**
 * Pure helpers shared across the {@link TimelineBar} subcomponents.
 *
 * These were inlined inside the original 5k-LOC composition root; pulling them
 * out keeps the JSX surface area readable and lets unit tests exercise them
 * without spinning up Solid roots.
 */

import { formatTimelineFrameCount } from "./timelineDisplay.ts";
import type { TimelineLaneEditMode } from "./timelineLaneEditing.ts";
import type { TimelineLaneSnapTarget } from "./timelineLaneEditing.ts";
import type {
  TimelineSequenceRangeEdge,
  TimelineSequenceRangeKind,
} from "./timelineRangeEditing.ts";
import type {
  TimelineBindingRow,
  TimelineLaneSegment,
} from "./TimelineBar.tsx";

export const SEEK_FENCE_TIMEOUT_MS = 800;
export const PLAYBACK_OPTIMISM_TIMEOUT_MS = 1200;
export const CONTROL_OPTIMISM_TIMEOUT_MS = 1200;
export const CONTROL_VALUE_EPSILON = 1e-6;

export function formatBindingRowStatus(row: TimelineBindingRow): string {
  if (row.statusText !== null) {
    return row.statusText;
  }
  if (!row.selectable) {
    return "Read-only";
  }
  if (row.hasKeyAtCurrentTime) {
    return "Key at playhead";
  }
  if (row.markerCount <= 0) {
    return "No keys";
  }
  return `${formatTimelineFrameCount(row.markerCount)} ${
    row.markerCount === 1 ? "key" : "keys"
  }`;
}

export function markerPercentsForLane(
  markers: readonly number[],
  duration: number,
): number[] {
  if (duration <= 0) {
    return [];
  }

  const unique = new Set<number>();
  for (const marker of markers) {
    if (!Number.isFinite(marker)) {
      continue;
    }
    unique.add(Math.min(duration, Math.max(0, marker)));
  }

  return [...unique].sort((a, b) => a - b).map((time) =>
    (time / duration) * 100
  );
}

export interface LaneSegmentWithLayout extends TimelineLaneSegment {
  leftPercent: number;
  widthPercent: number;
}

export function laneSegmentsForLane(
  segments: readonly TimelineLaneSegment[],
  duration: number,
): LaneSegmentWithLayout[] {
  if (duration <= 0) {
    return [];
  }

  return segments
    .filter((segment) => segment.endTime >= segment.startTime)
    .map((segment) => {
      const startTime = Math.min(duration, Math.max(0, segment.startTime));
      const endTime = Math.min(duration, Math.max(startTime, segment.endTime));
      return {
        ...segment,
        leftPercent: (startTime / duration) * 100,
        widthPercent: Math.max(
          ((endTime - startTime) / duration) * 100,
          0.6,
        ),
      };
    });
}

export function laneSegmentKey(segment: TimelineLaneSegment): string {
  return [
    segment.kind,
    segment.assetId,
    segment.trackId,
    segment.sectionId,
  ].join("|");
}

export interface ActiveTimelineLaneEdit {
  pointerId: number;
  mode: TimelineLaneEditMode;
  segment: TimelineLaneSegment;
  laneWidth: number;
  pointerOriginX: number;
  pointerCurrentX: number;
  siblings: readonly TimelineLaneSegment[];
  snapTargets: readonly TimelineLaneSnapTarget[];
  initialSequenceStartTime: number;
  initialSequenceEndTime: number;
  initialSourceStartTime: number;
  initialSourceEndTime: number;
}

export interface ActiveTimelineRangeEdit {
  pointerId: number;
  assetId: string;
  kind: TimelineSequenceRangeKind;
  edge: TimelineSequenceRangeEdge;
  rulerWidth: number;
  pointerOriginX: number;
  pointerCurrentX: number;
  initialStartTime: number;
  initialEndTime: number;
}

export function parseFpsInput(fpsText: string): number | null {
  const fps = Number.parseFloat(fpsText);
  return Number.isNaN(fps) || fps <= 0 ? null : fps;
}

export function parseSpeedInput(speedText: string): number | null {
  const speed = Number.parseFloat(speedText);
  return Number.isNaN(speed) || speed < 0 ? null : speed;
}

export function formatFpsValue(fps: number): string {
  if (Number.isInteger(fps)) {
    return fps.toString();
  }
  return fps.toFixed(3).replace(/\.?0+$/, "");
}

export function formatSpeedValue(speed: number): string {
  if (Number.isInteger(speed)) {
    return speed.toString();
  }
  return speed.toFixed(3).replace(/\.?0+$/, "");
}

export function handleDraftKeyDown(
  event: KeyboardEvent,
  commit: () => void,
  cancel: () => void,
): void {
  if (event.key === "Enter") {
    event.preventDefault();
    commit();
    (event.currentTarget as HTMLInputElement).blur();
  } else if (event.key === "Escape") {
    event.preventDefault();
    cancel();
    (event.currentTarget as HTMLInputElement).blur();
  }
}
