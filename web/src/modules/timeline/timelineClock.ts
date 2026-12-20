export function clampTimelineTime(
  time: number,
  duration: number,
  loop: boolean,
) {
  if (!Number.isFinite(time)) return 0;
  if (!Number.isFinite(duration) || duration <= 0) {
    return Math.max(0, time);
  }
  if (loop) {
    const wrapped = time % duration;
    return wrapped < 0 ? wrapped + duration : wrapped;
  }
  return Math.min(Math.max(time, 0), duration);
}

export function extrapolateTimelineTime(
  anchorTime: number,
  anchorTimestampSeconds: number,
  nowTimestampSeconds: number,
  speed: number,
  duration: number,
  loop: boolean,
) {
  return clampTimelineTime(
    anchorTime + (nowTimestampSeconds - anchorTimestampSeconds) * speed,
    duration,
    loop,
  );
}

export interface TimelineSeekFence {
  targetTime: number;
  expiresAtMs: number;
}

function timelineTimeDistance(
  firstTime: number,
  secondTime: number,
  duration: number,
  loop: boolean,
) {
  const directDistance = Math.abs(firstTime - secondTime);
  if (!loop || duration <= 0) {
    return directDistance;
  }
  return Math.min(directDistance, duration - directDistance);
}

export function createTimelineSeekFence(
  targetTime: number,
  duration: number,
  loop: boolean,
  nowMs: number,
  timeoutMs: number,
): TimelineSeekFence {
  return {
    targetTime: clampTimelineTime(targetTime, duration, loop),
    expiresAtMs: nowMs + timeoutMs,
  };
}

export function shouldHoldTimelineSeekFence(
  fence: TimelineSeekFence,
  serverTime: number,
  duration: number,
  loop: boolean,
  toleranceSeconds: number,
  nowMs: number,
) {
  const clampedServerTime = clampTimelineTime(serverTime, duration, loop);
  const clampedTargetTime = clampTimelineTime(
    fence.targetTime,
    duration,
    loop,
  );
  if (
    timelineTimeDistance(
      clampedServerTime,
      clampedTargetTime,
      duration,
      loop,
    ) <= toleranceSeconds
  ) {
    return false;
  }
  return nowMs < fence.expiresAtMs;
}

export interface TimelineClockLoopOptions {
  time: number;
  playing: boolean;
  speed: number;
  duration: number;
  loop: boolean;
  anchorTimestampSeconds?: number;
  onTick: (time: number) => void;
  nowSeconds?: () => number;
  scheduleFrame?: (callback: FrameRequestCallback) => number;
  cancelFrame?: (handle: number) => void;
}

export function startTimelineClockLoop(
  options: TimelineClockLoopOptions,
): () => void {
  const nowSeconds = options.nowSeconds ?? (() => Date.now() / 1000);
  const scheduleFrame = options.scheduleFrame ??
    ((callback) => globalThis.requestAnimationFrame(callback));
  const cancelFrame = options.cancelFrame ??
    ((handle) => globalThis.cancelAnimationFrame(handle));

  const anchorTime = clampTimelineTime(
    options.time,
    options.duration,
    options.loop,
  );
  const anchorTimestampSeconds = options.anchorTimestampSeconds ??
    nowSeconds();
  options.onTick(
    options.playing && options.duration > 0
      ? extrapolateTimelineTime(
        anchorTime,
        anchorTimestampSeconds,
        nowSeconds(),
        options.speed,
        options.duration,
        options.loop,
      )
      : anchorTime,
  );

  if (!options.playing || options.duration <= 0) {
    return () => {};
  }

  let frameHandle: number | null = null;
  let stopped = false;

  const tick = () => {
    frameHandle = null;
    if (stopped) return;
    options.onTick(
      extrapolateTimelineTime(
        anchorTime,
        anchorTimestampSeconds,
        nowSeconds(),
        options.speed,
        options.duration,
        options.loop,
      ),
    );
    if (!stopped) frameHandle = scheduleFrame(() => tick());
  };

  if (!stopped) frameHandle = scheduleFrame(() => tick());
  return () => {
    stopped = true;
    if (frameHandle !== null) {
      cancelFrame(frameHandle);
      frameHandle = null;
    }
  };
}
