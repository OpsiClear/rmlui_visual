export type TimelineSequenceRangeKind = "preview" | "work";
export type TimelineSequenceRangeEdge = "start" | "end";

export interface TimelineSequenceRange {
  startTime: number;
  endTime: number;
}

export interface TimelineRangeAssetOption {
  assetId: string;
  label: string;
  duration: number;
  previewRange: TimelineSequenceRange | null;
  workRange: TimelineSequenceRange | null;
}

export interface ResolveTimelineSequenceRangeHandleEditArgs {
  edge: TimelineSequenceRangeEdge;
  duration: number;
  fps: number;
  initialStartTime: number;
  initialEndTime: number;
  pointerOriginX: number;
  pointerCurrentX: number;
  rulerWidth: number;
}

function clampNumber(value: number, min: number, max: number) {
  return Math.min(max, Math.max(min, value));
}

function snapTimeToFrame(time: number, fps: number) {
  const safeFps = Math.max(fps, 1);
  return Math.round(time * safeFps) / safeFps;
}

export function timelineRangePointerDeltaTime(
  pointerOriginX: number,
  pointerCurrentX: number,
  rulerWidth: number,
  duration: number,
) {
  if (
    duration <= 0 ||
    rulerWidth <= 0 ||
    !Number.isFinite(pointerOriginX) ||
    !Number.isFinite(pointerCurrentX)
  ) {
    return 0;
  }

  return ((pointerCurrentX - pointerOriginX) / rulerWidth) * duration;
}

export function clampTimelineSequenceRange(
  range: TimelineSequenceRange,
  duration: number,
) {
  const boundedStartTime = clampNumber(
    range.startTime,
    0,
    Math.max(duration, 0),
  );
  const boundedEndTime = clampNumber(
    range.endTime,
    boundedStartTime,
    Math.max(duration, 0),
  );
  return {
    startTime: boundedStartTime,
    endTime: boundedEndTime,
  };
}

export function createDefaultTimelineSequenceRange(
  kind: TimelineSequenceRangeKind,
  duration: number,
  fps: number,
  currentTime: number,
): TimelineSequenceRange | null {
  const maxDuration = Math.max(duration, 0);
  if (maxDuration <= 0) {
    return null;
  }

  if (kind === "work") {
    return { startTime: 0, endTime: maxDuration };
  }

  const span = Math.min(
    maxDuration,
    Math.max(1 / Math.max(fps, 1), Math.min(maxDuration, 1.0)),
  );
  const halfSpan = span / 2;
  const centeredStart = clampNumber(
    currentTime - halfSpan,
    0,
    Math.max(0, maxDuration - span),
  );
  return {
    startTime: centeredStart,
    endTime: centeredStart + span,
  };
}

export function resolveTimelineSequenceRangeHandleEdit(
  args: ResolveTimelineSequenceRangeHandleEditArgs,
): TimelineSequenceRange | null {
  const { edge, duration, fps, initialStartTime, initialEndTime } = args;
  if (duration <= 0 || args.rulerWidth <= 0) {
    return null;
  }

  const deltaTime = timelineRangePointerDeltaTime(
    args.pointerOriginX,
    args.pointerCurrentX,
    args.rulerWidth,
    duration,
  );

  if (edge === "start") {
    const startTime = clampNumber(
      snapTimeToFrame(initialStartTime + deltaTime, fps),
      0,
      initialEndTime,
    );
    return {
      startTime,
      endTime: initialEndTime,
    };
  }

  const endTime = clampNumber(
    snapTimeToFrame(initialEndTime + deltaTime, fps),
    initialStartTime,
    duration,
  );
  return {
    startTime: initialStartTime,
    endTime,
  };
}

export function timelineRangePercent(time: number, duration: number) {
  if (duration <= 0) {
    return 0;
  }
  return (clampNumber(time, 0, duration) / duration) * 100;
}
