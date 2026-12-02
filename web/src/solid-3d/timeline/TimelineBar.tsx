/**
 * Shared timeline control surface for playback and server-driven timelines.
 *
 * The component is intentionally controlled: callers own the state, while the
 * bar handles presentation, keyboard shortcuts, and local slider smoothing.
 *
 * Composition root: this module declares the {@link TimelineController}
 * contract and wires the subcomponents inside `solid-3d/timeline/`:
 *
 * - {@link TimelinePlaybackBar} — transport buttons, value editor, fps/speed.
 * - {@link TimelineRulerHeader} — ruler, range bar, scrubber.
 * - {@link TimelineKeyframeOverlays} — keyframe markers (rendered inside the
 *   ruler).
 * - {@link TimelineLaneEditor} — per-binding lane editor with sections.
 * - {@link TimelineSegmentEditor} — inline summary for the selected segment.
 * - {@link useTimelineKeyboard} — global keyboard contract.
 *
 * The reactive state lives in {@link createTimelineBarSharedState} (sibling
 * module) and is exposed to subcomponents through {@link TimelineBarContext}.
 */

import { type Accessor, type Component, Show } from "solid-js";

import {
  COLORS,
  PLAYBACK,
  SIZES,
} from "../../solid-components/StyleConstants.ts";
import type { TimelineEditorMode } from "../../stores/timelineStore.ts";
import type { TimelineDisplayMode } from "./timelineDisplay.ts";
import type {
  TimelineRangeAssetOption,
  TimelineSequenceRangeKind,
} from "./timelineRangeEditing.ts";
import type {
  TimelineBindingEditorKind,
  TimelineBindingValueType,
  TimelineInterpolation,
  TimelineKeyframeValue,
} from "./timelineValueEditor.ts";

import { createTimelineBarSharedState } from "./createTimelineBarSharedState.ts";
import {
  TimelineBarContext,
  useTimelineBarContext,
} from "./TimelineBarContext.ts";
import { TimelineLaneEditor } from "./TimelineLaneEditor.tsx";
import { TimelinePlaybackBar } from "./TimelinePlaybackBar.tsx";
import { TimelineRulerHeader } from "./TimelineRulerHeader.tsx";
import { useTimelineKeyboard } from "./TimelineKeyboard.ts";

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
  duration: Accessor<number>;
  fps: Accessor<number>;
  displayRate?: Accessor<number>;
  timeDisplayMode?: Accessor<TimelineDisplayMode>;
  loop: Accessor<boolean>;
  speed: Accessor<number>;
  visible: Accessor<boolean>;
  editorMode?: Accessor<TimelineEditorMode>;
  time: Accessor<number>;
  timeReceiptTimestamp?: Accessor<number>;
  playing: Accessor<boolean>;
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
  setFps: (fps: number) => void;
  setSpeed: (speed: number) => void;
}

export const TimelineBar: Component<TimelineController> = (props) => {
  const shared = createTimelineBarSharedState(props);

  return (
    <TimelineBarContext.Provider value={shared}>
      <TimelineBarRoot />
    </TimelineBarContext.Provider>
  );
};

const TimelineBarRoot: Component = () => {
  const ctx = useTimelineBarContext();
  let timelineRootElement: HTMLDivElement | undefined;

  useTimelineKeyboard({
    props: ctx.props,
    timelineRootElement: () => timelineRootElement,
    selectedLaneSegment: ctx.selectedLaneSegment,
    displayPlaying: ctx.displayPlaying,
    requestPlayback: ctx.requestPlayback,
    stepByFrames: ctx.stepByFrames,
  });

  return (
    <Show when={ctx.props.visible() && ctx.props.duration() > 0}>
      <div
        ref={timelineRootElement}
        class="viser-timeline-root"
        onClick={(event) => event.stopPropagation()}
        onPointerDown={(event) => event.stopPropagation()}
        style={{
          position: "absolute",
          left: "0",
          right: "0",
          bottom: "0",
          "z-index": "180",
          display: "grid",
          gap: "0",
          "max-height": "var(--viser-timeline-safe-area, min(48vh, 16rem))",
          overflow: "auto",
          "background-color":
            "var(--vscode-editorWidget-background, var(--vscode-sideBar-background))",
          "border-top":
            "1px solid var(--vscode-editorWidget-border, rgba(255,255,255,0.1))",
          "box-shadow": "none",
          "backdrop-filter": "none",
          "pointer-events": "auto",
        }}
      >
        <div
          class="viser-timeline-content"
          style={{
            display: "grid",
            gap: SIZES.spacingXs,
            padding:
              `var(--viser-spacing-xs, 4px) var(--viser-spacing-sm, 8px)`,
          }}
        >
          <TimelinePlaybackBar />
          <TimelineRulerHeader
            setRangeRulerElement={ctx.setRangeRulerElement}
          />
          <TimelineLaneEditor />
        </div>
      </div>

      <style>{TIMELINE_BAR_STYLES}</style>
    </Show>
  );
};

const TIMELINE_BAR_STYLES = `
  .viser-timeline-scrubber:focus-visible {
    outline: 2px solid var(--vscode-focusBorder, ${COLORS.primary});
    outline-offset: 4px;
  }

  .viser-timeline-marker:focus-visible {
    outline: 2px solid var(--vscode-focusBorder, ${COLORS.primary});
    outline-offset: 4px;
  }

  [data-timeline-segment="true"]:focus-visible,
  [data-timeline-range-handle]:focus-visible {
    outline: 2px solid var(--vscode-focusBorder, ${COLORS.primary}) !important;
    outline-offset: 3px;
  }

  .viser-timeline-main-row {
    grid-template-columns: auto auto minmax(0, 1fr) auto;
  }

  .viser-timeline-main-row[data-camera-mode="true"] {
    grid-template-columns: auto auto minmax(0, 1fr);
  }

  @media (max-width: 768px) {
    .viser-timeline-root {
      max-height: min(52vh, var(--viser-timeline-safe-area, 18rem));
    }

    .viser-timeline-content {
      min-width: 0;
    }

    .viser-timeline-main-row,
    .viser-timeline-main-row[data-camera-mode="true"] {
      grid-template-columns: minmax(0, 1fr);
      align-items: stretch;
    }

    .viser-timeline-fields {
      justify-content: flex-start !important;
      overflow-x: auto !important;
      padding-bottom: 2px;
    }

    .viser-timeline-ruler-label:nth-of-type(even) {
      display: none;
    }
  }

  @media (max-width: 420px) {
    .viser-timeline-ruler-label:nth-of-type(4n + 3) {
      display: none;
    }
  }

  .viser-timeline-scrubber::-webkit-slider-thumb {
    -webkit-appearance: none;
    appearance: none;
    width: calc(${PLAYBACK.thumbSize} + 2px);
    height: calc(${PLAYBACK.thumbSize} + 2px);
    border-radius: 50%;
    background: ${COLORS.primary};
    cursor: pointer;
    border: 2px solid var(--vscode-editor-background);
    box-shadow: 0 2px 10px rgba(0, 0, 0, 0.3);
  }

  .viser-timeline-scrubber::-moz-range-thumb {
    width: calc(${PLAYBACK.thumbSize} + 2px);
    height: calc(${PLAYBACK.thumbSize} + 2px);
    border-radius: 50%;
    background: ${COLORS.primary};
    cursor: pointer;
    border: 2px solid var(--vscode-editor-background);
    box-shadow: 0 2px 10px rgba(0, 0, 0, 0.3);
  }
`;
