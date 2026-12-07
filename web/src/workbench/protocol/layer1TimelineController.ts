import type { Accessor } from "solid-js";
import type { TimelineController } from "../../solid-3d/timeline/TimelineBar.tsx";
import type { DocumentStore } from "./documentStore.ts";
import type { Layer1BridgeState, Layer1Sender } from "./layer1Handler.ts";

export const FLICKS_PER_SECOND = 705_600_000;

export function createLayer1TimelineController(deps: {
  documentStore: DocumentStore;
  layer1State: Layer1BridgeState;
  layer1Sender: Layer1Sender;
  websocketConnected: Accessor<boolean>;
}): Accessor<TimelineController | null> {
  const activeState = () => {
    if (!deps.websocketConnected() || !deps.layer1State.hasLayer1Session()) {
      return null;
    }
    const tl = deps.documentStore.timelineState();
    if (
      !tl ||
      tl.sequenceId === "" ||
      tl.durationFlicks <= 0 ||
      tl.rateNumerator <= 0 ||
      tl.rateDenominator <= 0
    ) {
      return null;
    }
    return tl;
  };

  const controller: TimelineController = {
    duration: () => {
      const tl = activeState();
      return tl ? tl.durationFlicks / FLICKS_PER_SECOND : 0;
    },
    fps: () => {
      const tl = activeState();
      return tl ? tl.rateNumerator / tl.rateDenominator : 24;
    },
    loop: () => activeState()?.loop ?? true,
    speed: () => 1,
    visible: () => activeState() !== null,
    time: () => {
      const tl = activeState();
      return tl ? (tl.timeFlicks - tl.startFlicks) / FLICKS_PER_SECOND : 0;
    },
    playing: () => activeState()?.playing ?? false,
    extrapolateTime: () => false,
    markers: () => {
      const tl = activeState();
      return tl
        ? tl.keyTimesFlicks.map((f) => (f - tl.startFlicks) / FLICKS_PER_SECOND)
        : [];
    },
    canAddKey: () => deps.documentStore.selectedObjectIds().length > 0,
    play: () => deps.layer1Sender.timelineCommand("play"),
    pause: () => deps.layer1Sender.timelineCommand("pause"),
    seek: (seconds: number) => {
      const tl = activeState();
      if (!tl || !Number.isFinite(seconds)) return;
      const clamped = Math.max(
        0,
        Math.min(tl.durationFlicks, Math.round(seconds * FLICKS_PER_SECOND)),
      );
      deps.layer1Sender.timelineCommand("seek", {
        timeFlicks: tl.startFlicks + clamped,
      });
    },
    stepForward: () =>
      deps.layer1Sender.timelineCommand("step", { frames: 1 }),
    stepBackward: () =>
      deps.layer1Sender.timelineCommand("step", { frames: -1 }),
    jumpToPreviousMarker: () =>
      deps.layer1Sender.timelineCommand("previousKey"),
    jumpToNextMarker: () => deps.layer1Sender.timelineCommand("nextKey"),
    addKey: () => deps.layer1Sender.timelineCommand("keyTransform"),
    setFps: () => {},
    setSpeed: () => {},
  };

  return () => (activeState() !== null ? controller : null);
}
