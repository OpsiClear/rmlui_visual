import { createStore, produce } from "solid-js/store";

export type TimelineEditorMode = "advanced" | "camera";

export interface TimelineConfig {
  duration: number;
  fps: number;
  loop: boolean;
  speed: number;
  visible: boolean;
  editorMode: TimelineEditorMode;
}

type TimelineConfigUpdate = Omit<TimelineConfig, "editorMode"> & {
  editorMode?: TimelineEditorMode;
};

export interface TimelinePlayback {
  playing: boolean;
  serverTime: number;
  serverSpeed: number;
  receiptTimestamp: number;
}

export interface TimelineState {
  configured: boolean;
  config: TimelineConfig;
  playback: TimelinePlayback;
}

export interface TimelineActions {
  configure: (config: TimelineConfigUpdate) => void;
  updatePlayback: (playing: boolean, time: number, speed: number) => void;
  remove: () => void;
  reset: () => void;
}

export interface TimelineStore {
  state: TimelineState;
  actions: TimelineActions;
}

const DEFAULT_TIMELINE_CONFIG: TimelineConfig = {
  duration: 0,
  fps: 30,
  loop: false,
  speed: 1,
  visible: true,
  editorMode: "advanced",
};

const DEFAULT_TIMELINE_PLAYBACK: TimelinePlayback = {
  playing: false,
  serverTime: 0,
  serverSpeed: 1,
  receiptTimestamp: 0,
};

const DEFAULT_TIMELINE_STATE: TimelineState = {
  configured: false,
  config: DEFAULT_TIMELINE_CONFIG,
  playback: DEFAULT_TIMELINE_PLAYBACK,
};

function clampTime(time: number, config: TimelineConfig): number {
  if (config.duration <= 0) {
    return Math.max(0, time);
  }
  if (config.loop) {
    const wrapped = time % config.duration;
    return wrapped < 0 ? wrapped + config.duration : wrapped;
  }
  return Math.min(Math.max(0, time), config.duration);
}

function createDefaultTimelineState(): TimelineState {
  return {
    configured: DEFAULT_TIMELINE_STATE.configured,
    config: { ...DEFAULT_TIMELINE_STATE.config },
    playback: { ...DEFAULT_TIMELINE_STATE.playback },
  };
}

export function createTimelineStore(): TimelineStore {
  const [state, setState] = createStore<TimelineState>(
    createDefaultTimelineState(),
  );

  const actions: TimelineActions = {
    configure: (config) =>
      setState(
        produce((s) => {
          s.configured = true;
          s.config.duration = config.duration;
          s.config.fps = config.fps;
          s.config.loop = config.loop;
          s.config.speed = config.speed;
          s.config.visible = config.visible;
          s.config.editorMode = config.editorMode ?? "advanced";
          s.playback.serverTime = clampTime(s.playback.serverTime, s.config);
        }),
      ),

    updatePlayback: (playing, time, speed) =>
      setState(
        produce((s) => {
          s.playback.playing = playing;
          s.playback.serverTime = clampTime(time, s.config);
          s.playback.serverSpeed = speed;
          s.playback.receiptTimestamp = Date.now() / 1000;
        }),
      ),

    remove: () =>
      setState(
        produce((s) => {
          s.configured = false;
          s.config.duration = DEFAULT_TIMELINE_CONFIG.duration;
          s.config.fps = DEFAULT_TIMELINE_CONFIG.fps;
          s.config.loop = DEFAULT_TIMELINE_CONFIG.loop;
          s.config.speed = DEFAULT_TIMELINE_CONFIG.speed;
          s.config.visible = DEFAULT_TIMELINE_CONFIG.visible;
          s.config.editorMode = DEFAULT_TIMELINE_CONFIG.editorMode;
          s.playback.playing = DEFAULT_TIMELINE_PLAYBACK.playing;
          s.playback.serverTime = DEFAULT_TIMELINE_PLAYBACK.serverTime;
          s.playback.serverSpeed = DEFAULT_TIMELINE_PLAYBACK.serverSpeed;
          s.playback.receiptTimestamp =
            DEFAULT_TIMELINE_PLAYBACK.receiptTimestamp;
        }),
      ),

    reset: () => setState(createDefaultTimelineState()),
  };

  return { state, actions };
}

export default createTimelineStore;
