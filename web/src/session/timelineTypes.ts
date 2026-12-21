/**
 * Controlled timeline contract shared between session context and modules/timeline.
 *
 * Keeping the interfaces and value types in `session/` prevents a cycle between
 * `ViewerContext` / `timelineControllerBridge` and `modules/timeline/` components.
 */

import type { Accessor } from "solid-js";
import type { TimelineAnimation } from "./animationTimeline.ts";

export type { TimelineAnimation } from "./animationTimeline.ts";

export type TimelineEditorMode = "advanced" | "camera";
export type TimelineDisplayMode = "seconds" | "frames" | "timecode";
export type TimelineSequenceRangeKind = "preview" | "work";
export type TimelineSequenceRangeEdge = "start" | "end";

export type TimelineBindingValueType =
  | "float"
  | "bool"
  | "string"
  | "vec3"
  | "color"
  | "quat";
export type TimelineBindingEditorKind =
  | "number"
  | "boolean"
  | "enum"
  | "string"
  | "vec3"
  | "color"
  | "quat";
export type TimelineKeyframeValue =
  | number
  | boolean
  | string
  | [number, number, number]
  | [number, number, number, number];
export type TimelineInterpolation = "step" | "linear" | "slerp" | "cubic";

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

export interface TimelineBindingOption {
  id: string;
  label: string;
}

export interface TimelineBindingSectionItem {
  id: string;
  label: string;
  selectable: boolean;
}

export interface TimelineBindingSection {
  id: string;
  label: string;
  items: readonly TimelineBindingSectionItem[];
}

export interface TimelineBindingRow {
  id: string;
  label: string;
  selectable: boolean;
  rowKind: "binding" | "camera_bundle" | "camera_output_track";
  selected: boolean;
  markers: readonly number[];
  markerCount: number;
  rangeBoundaries?: readonly number[];
  hasKeyAtCurrentTime: boolean;
  canJumpToPreviousKey: boolean;
  canJumpToNextKey: boolean;
  canAddKey: boolean;
  canOverwriteKey: boolean;
  canDeleteKey: boolean;
  statusText: string | null;
  createTargets: readonly TimelineLaneCreateTarget[];
  cameraBundleOptions?: readonly TimelineCameraBundleOption[];
  laneSegments: readonly TimelineLaneSegment[];
}

export interface TimelineBindingRowSection {
  id: string;
  label: string;
  items: readonly TimelineBindingRow[];
}

export interface TimelineLaneSegment {
  kind: "sequence_section" | "camera_output_section";
  assetId: string;
  trackId: string;
  sectionId: string;
  startTime: number;
  endTime: number;
  sourceStartTime: number;
  sourceEndTime: number;
  label: string;
  active: boolean;
  enabled: boolean;
  loopMode: "none" | "loop" | null;
  cameraBundleId?: string;
}

interface TimelineLaneCreateTargetBase {
  assetId: string;
  trackId: string;
  label: string;
  availableAtCurrentTime: boolean;
}

export interface TimelineSequenceTrackCreateTarget
  extends TimelineLaneCreateTargetBase {
  kind: "sequence_track";
}

export interface TimelineCameraOutputTrackCreateTarget
  extends TimelineLaneCreateTargetBase {
  kind: "camera_output_track";
  cameraBundleId: string;
  sequenceDuration: number;
  sourceStartTime: number;
  sourceEndTime: number;
}

export type TimelineLaneCreateTarget =
  | TimelineSequenceTrackCreateTarget
  | TimelineCameraOutputTrackCreateTarget;

export interface TimelineCameraBundleOption {
  id: string;
  label: string;
}

export interface TimelineLaneSegmentUpdate {
  cameraBundleId?: string;
  sequenceStartTime?: number;
  sequenceEndTime?: number;
  sourceStartTime?: number;
  sourceEndTime?: number;
  enabled?: boolean;
}

export interface TimelineController {
  animation?: TimelineAnimation;
  duration: Accessor<number>;
  fps: Accessor<number>;
  displayRate?: Accessor<number>;
  timeDisplayMode?: Accessor<TimelineDisplayMode>;
  loop: Accessor<boolean>;
  toggleLoop?: () => void;
  speed: Accessor<number>;
  visible: Accessor<boolean>;
  editorMode?: Accessor<TimelineEditorMode>;
  time: Accessor<number>;
  timeReceiptTimestamp?: Accessor<number>;
  playing: Accessor<boolean>;
  // Starting may be unavailable even when the timeline is seekable. Pause remains available.
  canPlay?: Accessor<boolean>;
  extrapolateTime?: Accessor<boolean>;
  markers?: Accessor<readonly number[]>;
  activeBindingLabel?: Accessor<string | null>;
  activeBindingValueType?: Accessor<TimelineBindingValueType | null>;
  activeBindingEditorKind?: Accessor<TimelineBindingEditorKind | null>;
  activeBindingComponentLabels?: Accessor<readonly string[] | null>;
  activeBindingValue?: Accessor<TimelineKeyframeValue | null>;
  activeKeyframeInterpolation?: Accessor<TimelineInterpolation | null>;
  activeKeyframeInterpolationOptions?: Accessor<
    readonly TimelineInterpolation[]
  >;
  activeBindingEnumValues?: Accessor<readonly string[] | null>;
  activeBindingEnumValue?: Accessor<string | null>;
  recordArmed?: Accessor<boolean>;
  recordHint?: Accessor<string | null>;
  canSetKeyframeValue?: Accessor<boolean>;
  bindingOptions?: Accessor<readonly TimelineBindingOption[]>;
  bindingSections?: Accessor<readonly TimelineBindingSection[]>;
  bindingRowSections?: Accessor<readonly TimelineBindingRowSection[]>;
  rangeAssets?: Accessor<readonly TimelineRangeAssetOption[]>;
  selectedBindingOptionId?: Accessor<string | null>;
  canAddKey?: Accessor<boolean>;
  canDeleteKey?: Accessor<boolean>;
  canOverwriteKey?: Accessor<boolean>;
  jumpToPreviousMarker?: () => void;
  jumpToNextMarker?: () => void;
  jumpToPreviousBindingMarker?: (id: string) => void;
  jumpToNextBindingMarker?: (id: string) => void;
  selectSceneTimeTarget?: () => void;
  selectBindingOption?: (id: string) => void;
  toggleRecordArmed?: () => void;
  addBindingKey?: (id: string) => void;
  addKey?: () => void;
  deleteBindingKey?: (id: string) => void;
  deleteKey?: () => void;
  setKeyframeValue?: (value: TimelineKeyframeValue) => void;
  setKeyframeInterpolation?: (interpolation: TimelineInterpolation) => void;
  deleteLaneSegment?: (segment: TimelineLaneSegment) => void;
  createLaneSection?: (target: TimelineLaneCreateTarget) => void;
  duplicateLaneSegment?: (segment: TimelineLaneSegment) => void;
  splitLaneSegment?: (segment: TimelineLaneSegment) => void;
  updateLaneSegment?: (
    segment: TimelineLaneSegment,
    update: TimelineLaneSegmentUpdate,
  ) => void;
  setSequenceRange?: (
    assetId: string,
    kind: TimelineSequenceRangeKind,
    startTime: number,
    endTime: number,
  ) => void;
  clearSequenceRange?: (
    assetId: string,
    kind: TimelineSequenceRangeKind,
  ) => void;
  overwriteBindingKey?: (id: string) => void;
  overwriteKey?: () => void;
  play: () => void;
  pause: () => void;
  seek: (time: number) => void;
  stepForward: () => void;
  stepBackward: () => void;
  setFps?: (fps: number) => void;
  setSpeed?: (speed: number) => void;
}
