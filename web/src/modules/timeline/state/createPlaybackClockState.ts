/**
 * Playback transport, clock extrapolation, display formatting, FPS/speed
 * optimism, and timeline marker state for {@link createTimelineBarSharedState}.
 */

import { type Accessor, createEffect, createMemo, createSignal, onCleanup } from "solid-js";

import type { TimelineController } from "../../../session/timelineTypes.ts";
import {
  CONTROL_OPTIMISM_TIMEOUT_MS,
  CONTROL_VALUE_EPSILON,
  parseFpsInput,
  parseSpeedInput,
  SEEK_FENCE_TIMEOUT_MS,
} from "../timelineBarHelpers.ts";
import {
  clampTimelineTime,
  createTimelineSeekFence,
  shouldHoldTimelineSeekFence,
  startTimelineClockLoop,
  type TimelineSeekFence,
} from "../timelineClock.ts";
import {
  createTimelineRulerLabels,
  formatTimelineDisplayTotal,
  formatTimelineDisplayValue,
  normalizeTimelineDisplayRate,
  parseTimelineDisplayValue,
} from "../timelineDisplay.ts";

export function createPlaybackClockState(
  props: TimelineController,
  ownerDocument: Accessor<Document>,
) {
  const [displayTime, setDisplayTime] = createSignal(0.0);
  const [optimisticFps, setOptimisticFps] = createSignal<number | null>(null);
  const [optimisticSpeed, setOptimisticSpeed] = createSignal<number | null>(null);
  const [playheadInputDraft, setPlayheadInputDraft] = createSignal<string | null>(null);
  const [fpsInputDraft, setFpsInputDraft] = createSignal<string | null>(null);
  const [speedInputDraft, setSpeedInputDraft] = createSignal<string | null>(null);
  const [playheadInputInvalid, setPlayheadInputInvalid] = createSignal(false);
  const [fpsInputInvalid, setFpsInputInvalid] = createSignal(false);
  const [speedInputInvalid, setSpeedInputInvalid] = createSignal(false);
  const [selectedTimelineMarkerTime, setSelectedTimelineMarkerTime] = createSignal<number | null>(
    null,
  );

  let seekThrottleTimeout: ReturnType<typeof setTimeout> | null = null;
  let pendingSliderSeek: number | null = null;
  let pendingSeekFence: TimelineSeekFence | null = null;
  let fpsOptimismTimeout: ReturnType<typeof setTimeout> | null = null;
  let speedOptimismTimeout: ReturnType<typeof setTimeout> | null = null;
  let isDragging = false;

  // Sending a command does not mean it was accepted. The controller owns the icon and the clock.
  const displayPlaying = () => props.playing();
  const displayFps = () => optimisticFps() ?? props.fps();
  const displaySpeed = () => optimisticSpeed() ?? props.speed();
  const timeDisplayMode = () => props.timeDisplayMode?.() ?? "frames";
  const displayRate = () => normalizeTimelineDisplayRate(props.displayRate?.() ?? displayFps());
  const playbackFps = () => Math.max(displayRate(), 1);
  const seekAckToleranceSeconds = () => Math.max(1 / playbackFps() / 2, 0.001);
  const clampedDisplayTime = () => clampTimelineTime(displayTime(), props.duration(), props.loop());
  const currentDisplayLabel = () =>
    formatTimelineDisplayValue(
      clampedDisplayTime(),
      timeDisplayMode(),
      displayRate(),
      props.duration(),
    );
  const totalDisplayLabel = () =>
    formatTimelineDisplayTotal(props.duration(), timeDisplayMode(), displayRate());
  const playheadInputMode = () =>
    timeDisplayMode() === "frames"
      ? "numeric"
      : timeDisplayMode() === "seconds"
      ? "decimal"
      : "text";
  const playheadInputWidth = () =>
    `calc(${Math.max(3, totalDisplayLabel().length)}ch + var(--space-4))`;
  const rulerLabels = createMemo(() =>
    createTimelineRulerLabels(
      props.duration(),
      timeDisplayMode(),
      displayRate(),
      timeDisplayMode() === "timecode" ? 10 : timeDisplayMode() === "seconds" ? 12 : 18,
    )
  );

  const totalPlaybackFrameCount = () => Math.max(1, Math.ceil(props.duration() * playbackFps()));
  const maxPlaybackFrameIndex = () => Math.max(0, totalPlaybackFrameCount() - 1);
  const currentPlaybackFrameIndex = () =>
    Math.min(
      maxPlaybackFrameIndex(),
      Math.max(0, Math.floor(clampedDisplayTime() * playbackFps())),
    );

  const clearFpsOptimismTimeout = () => {
    if (fpsOptimismTimeout !== null) {
      globalThis.clearTimeout(fpsOptimismTimeout);
      fpsOptimismTimeout = null;
    }
  };
  const clearSpeedOptimismTimeout = () => {
    if (speedOptimismTimeout !== null) {
      globalThis.clearTimeout(speedOptimismTimeout);
      speedOptimismTimeout = null;
    }
  };
  const markPendingSeek = (time: number) => {
    pendingSeekFence = createTimelineSeekFence(
      time,
      props.duration(),
      props.loop(),
      Date.now(),
      SEEK_FENCE_TIMEOUT_MS,
    );
  };
  const seekImmediately = (time: number) => {
    const nextTime = clampTimelineTime(time, props.duration(), props.loop());
    markPendingSeek(nextTime);
    setDisplayTime(nextTime);
    props.seek(nextTime);
  };
  const seekToDisplayTime = (time: number) => {
    seekImmediately(Math.min(props.duration(), Math.max(0, time)));
  };
  const requestPlayback = (playing: boolean) => {
    if (playing) {
      if (props.canPlay?.() !== false) props.play();
    } else {
      props.pause();
    }
  };
  const requestFps = (fps: number) => {
    if (!props.setFps) return;
    setOptimisticFps(fps);
    clearFpsOptimismTimeout();
    fpsOptimismTimeout = globalThis.setTimeout(() => {
      fpsOptimismTimeout = null;
      setOptimisticFps(null);
    }, CONTROL_OPTIMISM_TIMEOUT_MS);
    props.setFps(fps);
  };
  const requestSpeed = (speed: number) => {
    if (!props.setSpeed) return;
    setOptimisticSpeed(speed);
    clearSpeedOptimismTimeout();
    speedOptimismTimeout = globalThis.setTimeout(() => {
      speedOptimismTimeout = null;
      setOptimisticSpeed(null);
    }, CONTROL_OPTIMISM_TIMEOUT_MS);
    props.setSpeed(speed);
  };
  const flushSliderSeek = () => {
    if (seekThrottleTimeout !== null) {
      globalThis.clearTimeout(seekThrottleTimeout);
      seekThrottleTimeout = null;
    }
    if (pendingSliderSeek === null) return;
    const nextTime = pendingSliderSeek;
    pendingSliderSeek = null;
    markPendingSeek(nextTime);
    props.seek(nextTime);
  };
  const scheduleSliderSeek = (time: number) => {
    const nextTime = clampTimelineTime(time, props.duration(), props.loop());
    setDisplayTime(nextTime);
    pendingSliderSeek = nextTime;
    if (seekThrottleTimeout !== null) return;

    seekThrottleTimeout = globalThis.setTimeout(() => {
      seekThrottleTimeout = null;
      flushSliderSeek();
    }, 67);
  };
  const stepByFrames = (direction: -1 | 1, frameCount: number) => {
    const totalFrames = totalPlaybackFrameCount();
    if (totalFrames <= 0) return;
    let nextFrameIndex = currentPlaybackFrameIndex() + direction * frameCount;
    if (props.loop()) {
      nextFrameIndex = ((nextFrameIndex % totalFrames) + totalFrames) % totalFrames;
    } else {
      nextFrameIndex = Math.min(maxPlaybackFrameIndex(), Math.max(0, nextFrameIndex));
    }
    seekImmediately(nextFrameIndex / playbackFps());
  };

  const markerPositions = createMemo(() => {
    const duration = props.duration();
    if (duration <= 0) return [] as Array<{ time: number; percent: number }>;

    const markerTimes = props.markers?.() ?? [];
    const unique = new Set<number>();
    for (const marker of markerTimes) {
      if (!Number.isFinite(marker)) continue;
      unique.add(clampTimelineTime(marker, duration, false));
    }
    return [...unique].sort((a, b) => a - b).map((time) => ({
      time,
      percent: (time / duration) * 100,
    }));
  });
  const timelineTimeMatches = (firstTime: number, secondTime: number) =>
    Math.abs(
      clampTimelineTime(firstTime, props.duration(), props.loop()) -
        clampTimelineTime(secondTime, props.duration(), props.loop()),
    ) <= seekAckToleranceSeconds();
  const markerDisplayLabel = (time: number) =>
    formatTimelineDisplayValue(time, timeDisplayMode(), displayRate(), props.duration());
  const isTimelineMarkerSelected = (time: number) => {
    const selectedTime = selectedTimelineMarkerTime();
    return selectedTime !== null && timelineTimeMatches(selectedTime, time);
  };
  const seekToTimelineMarker = (time: number) => {
    setSelectedTimelineMarkerTime(time);
    seekImmediately(time);
  };
  const progressPercent = () => {
    const duration = props.duration();
    if (duration <= 0) return 0;
    return Math.min(100, Math.max(0, (clampedDisplayTime() / duration) * 100));
  };

  const commitPlayheadInput = () => {
    const draft = playheadInputDraft();
    if (draft === null) return;
    const parsedTime = parseTimelineDisplayValue(draft, timeDisplayMode(), displayRate());
    if (parsedTime === null) {
      setPlayheadInputInvalid(true);
      return;
    }
    setPlayheadInputInvalid(false);
    setPlayheadInputDraft(null);
    seekToDisplayTime(parsedTime);
  };
  const cancelPlayheadInput = () => {
    setPlayheadInputInvalid(false);
    setPlayheadInputDraft(null);
  };
  const commitFpsInput = () => {
    const draft = fpsInputDraft();
    if (draft === null) return;
    const parsedFps = parseFpsInput(draft);
    if (parsedFps === null) {
      setFpsInputInvalid(true);
      return;
    }
    setFpsInputInvalid(false);
    setFpsInputDraft(null);
    requestFps(parsedFps);
  };
  const cancelFpsInput = () => {
    setFpsInputInvalid(false);
    setFpsInputDraft(null);
  };
  const commitSpeedInput = () => {
    const draft = speedInputDraft();
    if (draft === null) return;
    const parsedSpeed = parseSpeedInput(draft);
    if (parsedSpeed === null) {
      setSpeedInputInvalid(true);
      return;
    }
    setSpeedInputInvalid(false);
    setSpeedInputDraft(null);
    requestSpeed(parsedSpeed);
  };
  const cancelSpeedInput = () => {
    setSpeedInputInvalid(false);
    setSpeedInputDraft(null);
  };

  createEffect(() => {
    timeDisplayMode();
    displayRate();
    props.duration();
    setPlayheadInputInvalid(false);
    setPlayheadInputDraft(null);
  });
  createEffect(() => {
    const optimistic = optimisticFps();
    if (optimistic !== null && Math.abs(props.fps() - optimistic) <= CONTROL_VALUE_EPSILON) {
      setOptimisticFps(null);
      clearFpsOptimismTimeout();
    }
  });
  createEffect(() => {
    const optimistic = optimisticSpeed();
    if (optimistic !== null && Math.abs(props.speed() - optimistic) <= CONTROL_VALUE_EPSILON) {
      setOptimisticSpeed(null);
      clearSpeedOptimismTimeout();
    }
  });
  createEffect(() => {
    const selectedTime = selectedTimelineMarkerTime();
    if (
      selectedTime !== null &&
      !markerPositions().some((marker) => timelineTimeMatches(marker.time, selectedTime))
    ) {
      setSelectedTimelineMarkerTime(null);
    }
  });
  createEffect(() => {
    const serverTime = clampTimelineTime(props.time(), props.duration(), props.loop());
    const nowMs = Date.now();
    const shouldHoldSeekFence = pendingSeekFence !== null &&
      shouldHoldTimelineSeekFence(
        pendingSeekFence,
        serverTime,
        props.duration(),
        props.loop(),
        seekAckToleranceSeconds(),
        nowMs,
      );
    const nextTime = shouldHoldSeekFence ? pendingSeekFence!.targetTime : serverTime;
    const anchorTimestampSeconds = shouldHoldSeekFence
      ? nowMs / 1000
      : props.timeReceiptTimestamp?.();

    if (!shouldHoldSeekFence) pendingSeekFence = null;
    if (!isDragging) setDisplayTime(nextTime);
    if (props.extrapolateTime?.() === false) return;

    const view = ownerDocument().defaultView!;
    const stopClock = startTimelineClockLoop({
      time: nextTime,
      playing: displayPlaying(),
      speed: displaySpeed(),
      duration: props.duration(),
      loop: props.loop(),
      anchorTimestampSeconds,
      onTick: (tickTime) => {
        if (!isDragging) setDisplayTime(tickTime);
      },
      scheduleFrame: (callback) => view.requestAnimationFrame(callback),
      cancelFrame: (handle) => view.cancelAnimationFrame(handle),
    });
    onCleanup(stopClock);
  });

  onCleanup(() => {
    if (seekThrottleTimeout !== null) {
      globalThis.clearTimeout(seekThrottleTimeout);
      seekThrottleTimeout = null;
    }
    clearFpsOptimismTimeout();
    clearSpeedOptimismTimeout();
  });

  return {
    displayTime,
    playheadInputDraft,
    setPlayheadInputDraft,
    fpsInputDraft,
    setFpsInputDraft,
    speedInputDraft,
    setSpeedInputDraft,
    playheadInputInvalid,
    setPlayheadInputInvalid,
    fpsInputInvalid,
    setFpsInputInvalid,
    speedInputInvalid,
    setSpeedInputInvalid,
    selectedTimelineMarkerTime,
    setSelectedTimelineMarkerTime,
    displayPlaying,
    displayFps,
    displaySpeed,
    playbackFps,
    timeDisplayMode,
    displayRate,
    clampedDisplayTime,
    currentDisplayLabel,
    totalDisplayLabel,
    playheadInputMode,
    playheadInputWidth,
    rulerLabels,
    markerPositions,
    progressPercent,
    stepByFrames,
    requestPlayback,
    requestFps,
    requestSpeed,
    seekImmediately,
    seekToDisplayTime,
    scheduleSliderSeek,
    flushSliderSeek,
    setIsDragging: (dragging: boolean) => {
      isDragging = dragging;
    },
    markerDisplayLabel,
    isTimelineMarkerSelected,
    seekToTimelineMarker,
    commitPlayheadInput,
    cancelPlayheadInput,
    commitFpsInput,
    cancelFpsInput,
    commitSpeedInput,
    cancelSpeedInput,
  };
}
