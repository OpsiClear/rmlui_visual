import type { Accessor } from "solid-js";

// Positions use absolute sequence flicks. Clip offsets and handle times are relative.
export interface AnimationClip {
  readonly id: string;
  readonly label: string;
  readonly start: number;
  readonly duration: number;
  readonly offset: number;
}

export interface AnimationKey {
  readonly id: string;
  readonly channel: string;
  readonly label: string;
  readonly caption: string;
  readonly clip: AnimationClip;
  readonly time: number;
  readonly value: number;
  readonly interpolation: string;
  readonly leftTime: number;
  readonly leftValue: number;
  readonly rightTime: number;
  readonly rightValue: number;
}

export interface AnimationMarker {
  readonly time: number;
  readonly keys: readonly AnimationKey[];
}

export interface AnimationProperty {
  readonly property: string;
  readonly label: string;
  readonly markers: readonly AnimationMarker[];
}

export interface AnimationTarget {
  readonly id: string;
  readonly label: string;
  readonly properties: readonly AnimationProperty[];
  readonly markers: readonly AnimationMarker[];
}

export interface AnimationTrack {
  readonly id: string;
  readonly label: string;
  readonly muted: boolean;
  readonly animation: boolean;
  readonly clips: readonly AnimationClip[];
  readonly targets: readonly AnimationTarget[];
}

export interface TimelineAnimation {
  sequenceId: Accessor<string>;
  sequences: Accessor<readonly { id: string; label: string }[]>;
  start: Accessor<number>;
  duration: Accessor<number>;
  time: Accessor<number>;
  rateNumerator: Accessor<number>;
  rateDenominator: Accessor<number>;
  tracks: Accessor<readonly AnimationTrack[]>;
  selected: Accessor<readonly string[]>;
  primary: Accessor<string>;
  key(id: string): AnimationKey | undefined;
  keyGroup(id: string): readonly AnimationKey[];
  keyAtPlayhead(channelId?: string): AnimationKey | undefined;
  // A trim can reveal keys outside the clip's current window.
  trimTargets(clip: string): readonly AnimationTarget[];
  select(ids: readonly string[], primary?: string): void;
  selectObject(id: string): void;
  chooseSequence(id: string): void;
  addSequence(): void;
  addTrack(): void;
  addClip(): void;
  mute(track: string, muted: boolean): void;
  moveKeys(ids: readonly string[], delta: number): void;
  moveClips(ids: readonly string[], delta: number): void;
  setClipRange(clip: string, start: number, duration: number, offset: number): void;
  setKeyValue(key: string, value: number): void;
  setKeyInterpolation(key: string, interpolation: string): void;
  setKeyTime(key: string, time: number): void;
  setKeyHandle(
    key: string,
    field: "leftTime" | "leftValue" | "rightTime" | "rightValue",
    value: number,
  ): void;
  remove(ids: readonly string[]): void;
  first(): void;
  last(): void;
  undo(): void;
  redo(): void;
}
