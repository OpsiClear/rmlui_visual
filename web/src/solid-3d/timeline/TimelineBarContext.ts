/**
 * Internal context shared by the {@link TimelineBar} subcomponents.
 *
 * The composition root constructs a {@link TimelineBarSharedState} once and
 * wraps the rendered tree with this context. Each subcomponent reads only the
 * slice of state it needs through {@link useTimelineBarContext}, which keeps
 * the JSX in each file focused on layout and avoids deep prop drilling.
 */

import {
  type Accessor,
  createContext,
  useContext as solidUseContext,
} from "solid-js";

import type {
  TimelineBindingEditorKind,
  TimelineBindingValueType,
  TimelineInterpolation,
  TimelineKeyframeValue,
} from "./timelineValueEditor.ts";
import type { TimelineDisplayMode } from "./timelineDisplay.ts";
import type { TimelineEditorMode } from "../../stores/timelineStore.ts";
import type {
  TimelineLaneEditMode,
  TimelineLaneEditResult,
} from "./timelineLaneEditing.ts";
import type {
  TimelineRangeAssetOption,
  TimelineSequenceRange,
  TimelineSequenceRangeEdge,
  TimelineSequenceRangeKind,
} from "./timelineRangeEditing.ts";
import type {
  TimelineBindingRow,
  TimelineBindingRowSection,
  TimelineController,
  TimelineLaneSegment,
} from "./TimelineBar.tsx";
import type {
  ActiveTimelineLaneEdit,
  ActiveTimelineRangeEdit,
} from "./timelineBarHelpers.ts";

export interface TimelineBarSharedState {
  /** Original controller props passed to {@link TimelineBar}. */
  readonly props: TimelineController;

  /** Local UI state. */
  readonly displayTime: Accessor<number>;
  readonly playheadInputDraft: Accessor<string | null>;
  readonly setPlayheadInputDraft: (value: string | null) => void;
  readonly fpsInputDraft: Accessor<string | null>;
  readonly setFpsInputDraft: (value: string | null) => void;
  readonly speedInputDraft: Accessor<string | null>;
  readonly setSpeedInputDraft: (value: string | null) => void;
  readonly playheadInputInvalid: Accessor<boolean>;
  readonly setPlayheadInputInvalid: (value: boolean) => void;
  readonly fpsInputInvalid: Accessor<boolean>;
  readonly setFpsInputInvalid: (value: boolean) => void;
  readonly speedInputInvalid: Accessor<boolean>;
  readonly setSpeedInputInvalid: (value: boolean) => void;
  readonly bindingMenuOpen: Accessor<boolean>;
  readonly setBindingMenuOpen: (value: boolean) => void;
  readonly rangeAssetMenuOpen: Accessor<boolean>;
  readonly setRangeAssetMenuOpen: (value: boolean) => void;
  readonly enumMenuOpen: Accessor<boolean>;
  readonly setEnumMenuOpen: (value: boolean) => void;
  readonly boolMenuOpen: Accessor<boolean>;
  readonly setBoolMenuOpen: (value: boolean) => void;
  readonly interpolationMenuOpen: Accessor<boolean>;
  readonly setInterpolationMenuOpen: (value: boolean) => void;
  readonly valueDraft: Accessor<string[] | null>;
  readonly setValueDraft: (value: string[] | null) => void;
  readonly selectedTimelineMarkerTime: Accessor<number | null>;
  readonly setSelectedTimelineMarkerTime: (value: number | null) => void;
  readonly expandedBindingSectionId: Accessor<string | null>;
  readonly setExpandedBindingSectionId: (
    update: (current: string | null) => string | null,
  ) => void;
  readonly selectedLaneSegmentKey: Accessor<string | null>;
  readonly setSelectedLaneSegmentKey: (value: string | null) => void;
  readonly selectedRangeAssetId: Accessor<string | null>;
  readonly setSelectedRangeAssetId: (value: string | null) => void;
  readonly activeLaneEdit: Accessor<ActiveTimelineLaneEdit | null>;
  readonly activeRangeEdit: Accessor<ActiveTimelineRangeEdit | null>;

  /** Derived accessors. */
  readonly displayPlaying: Accessor<boolean>;
  readonly displayFps: Accessor<number>;
  readonly displaySpeed: Accessor<number>;
  readonly playbackFps: Accessor<number>;
  readonly timeDisplayMode: Accessor<TimelineDisplayMode>;
  readonly displayRate: Accessor<number>;
  readonly clampedDisplayTime: Accessor<number>;
  readonly currentDisplayLabel: Accessor<string>;
  readonly totalDisplayLabel: Accessor<string>;
  readonly playheadInputMode: Accessor<"numeric" | "decimal" | "text">;
  readonly playheadInputWidth: Accessor<string>;
  readonly playheadBadgeWidthRem: Accessor<number>;
  readonly playheadPercent: Accessor<number>;
  readonly rulerLabels: Accessor<readonly { percent: number; label: string }[]>;
  readonly markerPositions: Accessor<
    Array<{ time: number; percent: number }>
  >;
  readonly progressPercent: Accessor<number>;
  readonly sliderTrackBackground: Accessor<string>;
  readonly activeBindingValueType: Accessor<TimelineBindingValueType | null>;
  readonly activeBindingEditorKind: Accessor<TimelineBindingEditorKind | null>;
  readonly activeBindingComponentLabels: Accessor<readonly string[] | null>;
  readonly activeBindingValue: Accessor<TimelineKeyframeValue | null>;
  readonly activeKeyframeInterpolation: Accessor<TimelineInterpolation | null>;
  readonly activeKeyframeInterpolationOptions: Accessor<
    readonly TimelineInterpolation[]
  >;
  readonly activeBindingEnumValues: Accessor<readonly string[] | null>;
  readonly activeBindingEnumValue: Accessor<string | null>;
  readonly recordArmed: Accessor<boolean>;
  readonly recordHint: Accessor<string | null>;
  readonly editorMode: Accessor<TimelineEditorMode>;
  readonly cameraEditorMode: Accessor<boolean>;
  readonly canSetKeyframeValue: Accessor<boolean>;
  readonly bindingRowSections: Accessor<readonly TimelineBindingRowSection[]>;
  readonly rangeAssets: Accessor<readonly TimelineRangeAssetOption[]>;
  readonly hasBindingRowSections: Accessor<boolean>;
  readonly activeRangeAsset: Accessor<TimelineRangeAssetOption | null>;
  readonly rangeEditDuration: Accessor<number>;
  readonly displayedPreviewRange: Accessor<TimelineSequenceRange | null>;
  readonly displayedWorkRange: Accessor<TimelineSequenceRange | null>;
  readonly selectedLaneSegment: Accessor<
    {
      rowId: string;
      rowLabel: string;
      segment: TimelineLaneSegment;
    } | null
  >;
  readonly enumValueTriggerLabel: Accessor<string | null>;
  readonly boolValueTriggerLabel: Accessor<string>;
  readonly interpolationTriggerLabel: Accessor<string | null>;
  readonly valueEditorDraft: Accessor<string[]>;
  readonly valueEditorFieldSet: Accessor<readonly string[]>;
  readonly valueEditorHasInlineInputs: Accessor<boolean>;
  readonly valueEditorUsesTextInput: Accessor<boolean>;
  readonly valueEditorUsesColorChannels: Accessor<boolean>;
  readonly colorEditorHexValue: Accessor<string>;

  /** Imperative operations. */
  readonly stepByFrames: (direction: -1 | 1, frameCount: number) => void;
  readonly requestPlayback: (playing: boolean) => void;
  readonly requestFps: (fps: number) => void;
  readonly requestSpeed: (speed: number) => void;
  readonly seekImmediately: (time: number) => void;
  readonly seekToDisplayTime: (time: number) => void;
  readonly scheduleSliderSeek: (time: number) => void;
  readonly flushSliderSeek: () => void;
  readonly setIsDragging: (dragging: boolean) => void;
  readonly markerDisplayLabel: (time: number) => string;
  readonly isTimelineMarkerSelected: (time: number) => boolean;
  readonly seekToTimelineMarker: (time: number) => void;
  readonly updateValueDraftEntry: (index: number, nextText: string) => void;
  readonly commitValueDraft: () => void;
  readonly cancelValueDraft: () => void;
  readonly commitPlayheadInput: () => void;
  readonly cancelPlayheadInput: () => void;
  readonly commitFpsInput: () => void;
  readonly cancelFpsInput: () => void;
  readonly commitSpeedInput: () => void;
  readonly cancelSpeedInput: () => void;
  readonly createOrResetRange: (kind: TimelineSequenceRangeKind) => void;
  readonly clearRange: (kind: TimelineSequenceRangeKind) => void;
  readonly displayedRangeForKind: (
    kind: TimelineSequenceRangeKind,
  ) => TimelineSequenceRange | null;
  readonly handleRangeHandleKeyDown: (
    event: KeyboardEvent,
    kind: TimelineSequenceRangeKind,
    edge: TimelineSequenceRangeEdge,
    range: TimelineSequenceRange,
  ) => void;
  readonly handleLaneSegmentKeyDown: (
    event: KeyboardEvent,
    row: TimelineBindingRow,
    segment: TimelineLaneSegment,
    selected: boolean,
  ) => void;
  readonly handleLaneTrimHandleKeyDown: (
    event: KeyboardEvent,
    row: TimelineBindingRow,
    segment: TimelineLaneSegment,
    mode: TimelineLaneEditMode,
  ) => void;
  readonly beginLaneEdit: (
    event: PointerEvent,
    row: TimelineBindingRow,
    segment: TimelineLaneSegment,
    laneElement: HTMLDivElement | undefined,
    mode: TimelineLaneEditMode,
  ) => void;
  readonly beginRangeEdit: (
    event: PointerEvent,
    kind: TimelineSequenceRangeKind,
    edge: TimelineSequenceRangeEdge,
    range: TimelineSequenceRange,
    rulerElement: HTMLDivElement | undefined,
  ) => void;
  readonly selectLaneSegment: (segment: TimelineLaneSegment) => void;
  readonly laneSegmentsWithPreview: (
    segments: readonly TimelineLaneSegment[],
  ) => readonly TimelineLaneSegment[];
  readonly laneEditResult: Accessor<
    TimelineLaneEditResult<TimelineLaneSegment> | null
  >;
  readonly formatSegmentTime: (time: number) => string;
  readonly formatRangeSummary: (range: TimelineSequenceRange | null) => string;
  readonly setRangeRulerElement: (element: HTMLDivElement | undefined) => void;
}

const Context = createContext<TimelineBarSharedState | null>(null);

export const TimelineBarContext = Context;

export function useTimelineBarContext(): TimelineBarSharedState {
  const value = solidUseContext(Context);
  if (value === null) {
    throw new Error(
      "useTimelineBarContext must be used within <TimelineBarContext.Provider>",
    );
  }
  return value;
}
