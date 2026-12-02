export type TimelineLaneEditMode = "move" | "trim_start" | "trim_end";

export type TimelineLaneSnapSource =
  | "frame"
  | "marker"
  | "section_boundary"
  | "range_boundary"
  | "timeline_boundary";

export interface TimelineLaneSegmentBounds {
  startTime: number;
  endTime: number;
}

export interface TimelineLaneSnapTarget {
  time: number;
  source: TimelineLaneSnapSource;
}

export interface TimelineLaneEditValues {
  sequenceStartTime: number;
  sequenceEndTime: number;
  sourceStartTime: number;
  sourceEndTime: number;
}

export interface TimelineLaneEditResult<
  TSibling extends TimelineLaneSegmentBounds,
> extends TimelineLaneEditValues {
  blocked: boolean;
  blockingSegments: readonly TSibling[];
  snapped: boolean;
  snapTarget: TimelineLaneSnapTarget | null;
  snapEdge: "start" | "end" | null;
}

export interface CollectTimelineLaneSnapTargetsArgs<
  TSibling extends TimelineLaneSegmentBounds = TimelineLaneSegmentBounds,
> {
  duration: number;
  markers?: readonly number[];
  siblingSegments?: readonly TSibling[];
  rangeBoundaries?: readonly number[];
}

export interface ResolveTimelineLaneSegmentEditArgs<
  TSibling extends TimelineLaneSegmentBounds = TimelineLaneSegmentBounds,
> {
  mode: TimelineLaneEditMode;
  duration: number;
  fps: number;
  deltaTime: number;
  initialSequenceStartTime: number;
  initialSequenceEndTime: number;
  initialSourceStartTime: number;
  initialSourceEndTime: number;
  siblings?: readonly TSibling[];
  snapTargets?: readonly TimelineLaneSnapTarget[];
  snapThresholdTime?: number;
}

interface TimelineLaneSnapCandidate {
  delta: number;
  edge: "start" | "end";
  priority: 0 | 1;
  target: TimelineLaneSnapTarget;
}

const EPSILON = 1e-9;
const DEFAULT_SNAP_THRESHOLD_PX = 8;
const SNAP_SOURCE_PRIORITY: Record<TimelineLaneSnapSource, number> = {
  range_boundary: 0,
  section_boundary: 1,
  marker: 2,
  timeline_boundary: 3,
  frame: 4,
};

function clampNumber(value: number, min: number, max: number) {
  return Math.min(max, Math.max(min, value));
}

function snapTimeToFrame(time: number, fps: number) {
  const safeFps = Math.max(fps, 1);
  return Math.round(time * safeFps) / safeFps;
}

function minimumLaneDuration(fps: number) {
  return Math.max(1 / Math.max(fps, 1), 1e-6);
}

function compareSnapCandidate(
  left: TimelineLaneSnapCandidate,
  right: TimelineLaneSnapCandidate,
) {
  const deltaDifference = Math.abs(left.delta) - Math.abs(right.delta);
  if (Math.abs(deltaDifference) > EPSILON) {
    return deltaDifference;
  }
  if (left.edge !== right.edge) {
    return left.edge === "start" ? -1 : 1;
  }
  return SNAP_SOURCE_PRIORITY[left.target.source] -
    SNAP_SOURCE_PRIORITY[right.target.source];
}

function boundaryTimeForEdge(
  values: TimelineLaneEditValues,
  edge: "start" | "end",
) {
  return edge === "start" ? values.sequenceStartTime : values.sequenceEndTime;
}

function applyMoveDelta(
  values: TimelineLaneEditValues,
  duration: number,
  delta: number,
) {
  const segmentDuration = values.sequenceEndTime - values.sequenceStartTime;
  const nextSequenceStartTime = clampNumber(
    values.sequenceStartTime + delta,
    0,
    Math.max(0, duration - segmentDuration),
  );
  const appliedDelta = nextSequenceStartTime - values.sequenceStartTime;
  return {
    sequenceStartTime: nextSequenceStartTime,
    sequenceEndTime: nextSequenceStartTime + segmentDuration,
    sourceStartTime: values.sourceStartTime + appliedDelta,
    sourceEndTime: values.sourceEndTime + appliedDelta,
  };
}

function applyTrimBoundary(
  values: TimelineLaneEditValues,
  edge: "start" | "end",
  boundaryTime: number,
  minDuration: number,
  duration: number,
) {
  if (edge === "start") {
    const nextSequenceStartTime = clampNumber(
      boundaryTime,
      0,
      values.sequenceEndTime - minDuration,
    );
    return {
      sequenceStartTime: nextSequenceStartTime,
      sequenceEndTime: values.sequenceEndTime,
      sourceStartTime: values.sourceStartTime +
        (nextSequenceStartTime - values.sequenceStartTime),
      sourceEndTime: values.sourceEndTime,
    };
  }

  const nextSequenceEndTime = clampNumber(
    boundaryTime,
    values.sequenceStartTime + minDuration,
    duration,
  );
  return {
    sequenceStartTime: values.sequenceStartTime,
    sequenceEndTime: nextSequenceEndTime,
    sourceStartTime: values.sourceStartTime,
    sourceEndTime: values.sourceEndTime +
      (nextSequenceEndTime - values.sequenceEndTime),
  };
}

function createRawLaneEditValues(
  args: ResolveTimelineLaneSegmentEditArgs,
): TimelineLaneEditValues {
  const {
    mode,
    duration,
    fps,
    deltaTime,
    initialSequenceStartTime,
    initialSequenceEndTime,
    initialSourceStartTime,
    initialSourceEndTime,
  } = args;

  const minDuration = minimumLaneDuration(fps);
  const initialDuration = initialSequenceEndTime - initialSequenceStartTime;

  if (mode === "move") {
    const sequenceStartTime = clampNumber(
      initialSequenceStartTime + deltaTime,
      0,
      Math.max(0, duration - initialDuration),
    );
    const appliedDelta = sequenceStartTime - initialSequenceStartTime;
    return {
      sequenceStartTime,
      sequenceEndTime: sequenceStartTime + initialDuration,
      sourceStartTime: initialSourceStartTime + appliedDelta,
      sourceEndTime: initialSourceEndTime + appliedDelta,
    };
  }

  if (mode === "trim_start") {
    const trimDelta = Math.max(0, deltaTime);
    const sequenceStartTime = Math.min(
      initialSequenceStartTime + trimDelta,
      initialSequenceEndTime - minDuration,
    );
    return {
      sequenceStartTime,
      sequenceEndTime: initialSequenceEndTime,
      sourceStartTime: initialSourceStartTime +
        (sequenceStartTime - initialSequenceStartTime),
      sourceEndTime: initialSourceEndTime,
    };
  }

  const trimDelta = Math.min(0, deltaTime);
  const sequenceEndTime = Math.max(
    initialSequenceEndTime + trimDelta,
    initialSequenceStartTime + minDuration,
  );
  return {
    sequenceStartTime: initialSequenceStartTime,
    sequenceEndTime,
    sourceStartTime: initialSourceStartTime,
    sourceEndTime: initialSourceEndTime +
      (sequenceEndTime - initialSequenceEndTime),
  };
}

function findBlockingSegments<TSibling extends TimelineLaneSegmentBounds>(
  values: TimelineLaneEditValues,
  siblings: readonly TSibling[],
) {
  return siblings.filter((sibling) =>
    Math.min(values.sequenceEndTime, sibling.endTime) -
        Math.max(values.sequenceStartTime, sibling.startTime) > EPSILON
  );
}

function resolveSnapCandidate(
  mode: TimelineLaneEditMode,
  rawValues: TimelineLaneEditValues,
  fps: number,
  snapTargets: readonly TimelineLaneSnapTarget[],
  snapThresholdTime: number,
) {
  const candidates: TimelineLaneSnapCandidate[] = [];
  const explicitThreshold = Math.max(0, snapThresholdTime);
  const relevantEdges = mode === "move"
    ? (["start", "end"] as const)
    : mode === "trim_start"
    ? (["start"] as const)
    : (["end"] as const);

  for (const edge of relevantEdges) {
    const boundaryTime = boundaryTimeForEdge(rawValues, edge);
    for (const target of snapTargets) {
      const delta = target.time - boundaryTime;
      if (Math.abs(delta) <= explicitThreshold + EPSILON) {
        candidates.push({
          delta,
          edge,
          priority: 0,
          target,
        });
      }
    }
    candidates.push({
      delta: snapTimeToFrame(boundaryTime, fps) - boundaryTime,
      edge,
      priority: 1,
      target: {
        time: snapTimeToFrame(boundaryTime, fps),
        source: "frame",
      },
    });
  }

  const explicitCandidates = candidates
    .filter((candidate) => candidate.priority === 0)
    .sort(compareSnapCandidate);
  if (explicitCandidates.length > 0) {
    return explicitCandidates[0];
  }

  const frameCandidates = candidates
    .filter((candidate) => candidate.priority === 1)
    .sort(compareSnapCandidate);
  return frameCandidates[0] ?? null;
}

export function timelineLanePointerDeltaTime(
  pointerOriginX: number,
  pointerCurrentX: number,
  laneWidth: number,
  duration: number,
) {
  if (
    duration <= 0 ||
    laneWidth <= 0 ||
    !Number.isFinite(pointerOriginX) ||
    !Number.isFinite(pointerCurrentX)
  ) {
    return 0;
  }

  return ((pointerCurrentX - pointerOriginX) / laneWidth) * duration;
}

export function timelineLaneSnapThresholdTime(
  duration: number,
  laneWidth: number,
  thresholdPx = DEFAULT_SNAP_THRESHOLD_PX,
) {
  if (duration <= 0 || laneWidth <= 0 || thresholdPx <= 0) {
    return 0;
  }
  return (duration / laneWidth) * thresholdPx;
}

export function collectTimelineLaneSnapTargets<
  TSibling extends TimelineLaneSegmentBounds,
>(
  args: CollectTimelineLaneSnapTargetsArgs<TSibling>,
) {
  const { duration, markers = [], siblingSegments = [], rangeBoundaries = [] } =
    args;
  const targetByKey = new Map<string, TimelineLaneSnapTarget>();
  const pushTarget = (time: number, source: TimelineLaneSnapSource) => {
    if (!Number.isFinite(time)) {
      return;
    }
    const clampedTime = clampNumber(time, 0, Math.max(duration, 0));
    const key = clampedTime.toFixed(9);
    const existing = targetByKey.get(key);
    if (
      existing === undefined ||
      SNAP_SOURCE_PRIORITY[source] < SNAP_SOURCE_PRIORITY[existing.source]
    ) {
      targetByKey.set(key, { time: clampedTime, source });
    }
  };

  for (const boundary of rangeBoundaries) {
    pushTarget(boundary, "range_boundary");
  }
  for (const sibling of siblingSegments) {
    pushTarget(sibling.startTime, "section_boundary");
    pushTarget(sibling.endTime, "section_boundary");
  }
  for (const marker of markers) {
    pushTarget(marker, "marker");
  }
  if (duration > 0) {
    pushTarget(0, "timeline_boundary");
    pushTarget(duration, "timeline_boundary");
  }

  return [...targetByKey.values()].sort((left, right) =>
    left.time - right.time ||
    SNAP_SOURCE_PRIORITY[left.source] - SNAP_SOURCE_PRIORITY[right.source]
  );
}

export function resolveTimelineLaneSegmentEdit<
  TSibling extends TimelineLaneSegmentBounds,
>(
  args: ResolveTimelineLaneSegmentEditArgs<TSibling>,
): TimelineLaneEditResult<TSibling> | null {
  const { duration, fps, mode, siblings = [], snapTargets = [] } = args;
  if (duration <= 0 || !Number.isFinite(duration)) {
    return null;
  }

  const rawValues = createRawLaneEditValues(args);
  const snapCandidate = resolveSnapCandidate(
    mode,
    rawValues,
    fps,
    snapTargets,
    args.snapThresholdTime ?? 0,
  );
  const minDuration = minimumLaneDuration(fps);

  let values = rawValues;
  if (snapCandidate !== null) {
    values = mode === "move"
      ? applyMoveDelta(rawValues, duration, snapCandidate.delta)
      : applyTrimBoundary(
        rawValues,
        snapCandidate.edge,
        snapCandidate.target.time,
        minDuration,
        duration,
      );
  }

  const boundaryAfterSnap = snapCandidate === null
    ? null
    : boundaryTimeForEdge(values, snapCandidate.edge);
  const snapTarget = snapCandidate !== null &&
      boundaryAfterSnap !== null &&
      Math.abs(boundaryAfterSnap - snapCandidate.target.time) <= EPSILON
    ? snapCandidate.target
    : null;
  const snapped = snapCandidate !== null &&
    snapTarget !== null &&
    (
      snapCandidate.priority === 0 ||
      Math.abs(snapCandidate.delta) > EPSILON
    );
  const blockingSegments = findBlockingSegments(values, siblings);

  return {
    ...values,
    blocked: blockingSegments.length > 0,
    blockingSegments,
    snapped,
    snapTarget,
    snapEdge: snapTarget === null ? null : snapCandidate!.edge,
  };
}
