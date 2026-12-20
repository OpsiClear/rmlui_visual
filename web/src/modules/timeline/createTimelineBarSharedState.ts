/**
 * Constructs the {@link TimelineBarSharedState} used by all
 * `modules/timeline/` subcomponents.
 *
 * Lives outside the composition root so {@link TimelineBar.tsx} can stay under
 * the ≤500 LOC budget while keeping every Solid signal, derived memo,
 * imperative operation, and effect in a single coherent module.
 *
 * Tests cover the underlying helpers (`timelineClock`, `timelineDisplay`,
 * `timelineLaneEditing`, `timelineRangeEditing`, `timelineValueEditor`); the
 * factory simply wires those into the reactive surface.
 */

import {
    createEffect,
    createMemo,
    createSignal,
    onCleanup,
    onMount,
    untrack,
} from "solid-js";

import {
    clampTimelineTime,
    createTimelineSeekFence,
    shouldHoldTimelineSeekFence,
    startTimelineClockLoop,
    type TimelineSeekFence,
} from "./timelineClock.ts";
import {
    createTimelineRulerLabels,
    formatTimelineDisplayTotal,
    formatTimelineDisplayValue,
    normalizeTimelineDisplayRate,
    parseTimelineDisplayValue,
} from "./timelineDisplay.ts";
import {
    collectTimelineLaneSnapTargets,
    resolveTimelineLaneSegmentEdit,
    type TimelineLaneEditMode,
    type TimelineLaneEditResult,
    timelineLanePointerDeltaTime,
    timelineLaneSnapThresholdTime,
} from "./timelineLaneEditing.ts";
import {
    clampTimelineSequenceRange,
    createDefaultTimelineSequenceRange,
    resolveTimelineSequenceRangeHandleEdit,
} from "./timelineRangeEditing.ts";
import {
    colorHexFromValue,
    formatInterpolationLabel,
    isVec3Value,
    parseDraftKeyframeValue,
    valueDraftFromKeyframeValue,
    valueEditorFieldLabels,
} from "./timelineValueEditor.ts";
import type {
    TimelineBindingRow,
    TimelineController,
    TimelineLaneSegment,
    TimelineLaneSegmentUpdate,
    TimelineRangeAssetOption,
    TimelineSequenceRange,
    TimelineSequenceRangeEdge,
    TimelineSequenceRangeKind,
} from "../../session/timelineTypes.ts";
import type { TimelineBarSharedState } from "./TimelineBarContext.ts";
import { onEditorWindow } from "../../workbench/editorDocuments.ts";
import {
    type ActiveTimelineLaneEdit,
    type ActiveTimelineRangeEdit,
    CONTROL_OPTIMISM_TIMEOUT_MS,
    CONTROL_VALUE_EPSILON,
    laneSegmentKey,
    parseFpsInput,
    parseSpeedInput,
    PLAYBACK_OPTIMISM_TIMEOUT_MS,
    SEEK_FENCE_TIMEOUT_MS,
} from "./timelineBarHelpers.ts";

export function createTimelineBarSharedState(
  props: TimelineController,
): TimelineBarSharedState {
  const [displayTime, setDisplayTime] = createSignal(0.0);
  const [optimisticPlaying, setOptimisticPlaying] = createSignal<
    boolean | null
  >(null);
  const [optimisticFps, setOptimisticFps] = createSignal<number | null>(null);
  const [optimisticSpeed, setOptimisticSpeed] = createSignal<number | null>(
    null,
  );
  const [playheadInputDraft, setPlayheadInputDraft] = createSignal<
    string | null
  >(null);
  const [fpsInputDraft, setFpsInputDraft] = createSignal<string | null>(null);
  const [speedInputDraft, setSpeedInputDraft] = createSignal<string | null>(
    null,
  );
  const [playheadInputInvalid, setPlayheadInputInvalid] = createSignal(false);
  const [fpsInputInvalid, setFpsInputInvalid] = createSignal(false);
  const [speedInputInvalid, setSpeedInputInvalid] = createSignal(false);
  const [bindingMenuOpen, setBindingMenuOpen] = createSignal(false);
  const [rangeAssetMenuOpen, setRangeAssetMenuOpen] = createSignal(false);
  const [enumMenuOpen, setEnumMenuOpen] = createSignal(false);
  const [boolMenuOpen, setBoolMenuOpen] = createSignal(false);
  const [interpolationMenuOpen, setInterpolationMenuOpen] = createSignal(false);
  const [valueDraft, setValueDraft] = createSignal<string[] | null>(null);
  const [selectedTimelineMarkerTime, setSelectedTimelineMarkerTime] =
    createSignal<number | null>(null);
  const [expandedBindingSectionId, setExpandedBindingSectionId] = createSignal<
    string | null
  >(null);
  const [selectedLaneSegmentKey, setSelectedLaneSegmentKey] = createSignal<
    string | null
  >(null);
  const [selectedRangeAssetId, setSelectedRangeAssetId] = createSignal<
    string | null
  >(null);
  const [activeLaneEdit, setActiveLaneEdit] = createSignal<
    ActiveTimelineLaneEdit | null
  >(null);
  const [activeRangeEdit, setActiveRangeEdit] = createSignal<
    ActiveTimelineRangeEdit | null
  >(null);

  const [ownerDocument, setOwnerDocument] = createSignal(document);
  let seekThrottleTimeout: number | null = null;
  let pendingSliderSeek: number | null = null;
  let pendingSeekFence: TimelineSeekFence | null = null;
  let playbackOptimismTimeout: number | null = null;
  let fpsOptimismTimeout: number | null = null;
  let speedOptimismTimeout: number | null = null;
  let isDragging = false;
  let previousValueEditorResetKey: string | null = null;
  let rangeRulerElement: HTMLDivElement | undefined;
  let laneEditListenerCleanup: (() => void) | null = null;
  let rangeEditListenerCleanup: (() => void) | null = null;

  const displayPlaying = () => optimisticPlaying() ?? props.playing();
  const displayFps = () => optimisticFps() ?? props.fps();
  const displaySpeed = () => optimisticSpeed() ?? props.speed();
  const timeDisplayMode = () => props.timeDisplayMode?.() ?? "frames";
  const displayRate = () =>
    normalizeTimelineDisplayRate(props.displayRate?.() ?? displayFps());
  const playbackFps = () => Math.max(displayRate(), 1);
  const seekAckToleranceSeconds = () => Math.max(1 / playbackFps() / 2, 0.001);
  const clampedDisplayTime = () =>
    clampTimelineTime(displayTime(), props.duration(), props.loop());
  const currentDisplayLabel = () =>
    formatTimelineDisplayValue(
      clampedDisplayTime(),
      timeDisplayMode(),
      displayRate(),
      props.duration(),
    );
  const totalDisplayLabel = () =>
    formatTimelineDisplayTotal(
      props.duration(),
      timeDisplayMode(),
      displayRate(),
    );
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
      timeDisplayMode() === "timecode"
        ? 10
        : timeDisplayMode() === "seconds"
        ? 12
        : 18,
    )
  );

  const totalPlaybackFrameCount = () =>
    Math.max(1, Math.ceil(props.duration() * playbackFps()));
  const maxPlaybackFrameIndex = () =>
    Math.max(0, totalPlaybackFrameCount() - 1);
  const currentPlaybackFrameIndex = () =>
    Math.min(
      maxPlaybackFrameIndex(),
      Math.max(
        0,
        Math.floor(
          clampTimelineTime(displayTime(), props.duration(), props.loop()) *
            playbackFps(),
        ),
      ),
    );

  const clearPlaybackOptimismTimeout = () => {
    if (playbackOptimismTimeout !== null) {
      globalThis.clearTimeout(playbackOptimismTimeout);
      playbackOptimismTimeout = null;
    }
  };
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
  const clearLaneEditListeners = () => {
    laneEditListenerCleanup?.();
    laneEditListenerCleanup = null;
  };
  const clearRangeEditListeners = () => {
    rangeEditListenerCleanup?.();
    rangeEditListenerCleanup = null;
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
    setOptimisticPlaying(playing);
    clearPlaybackOptimismTimeout();
    playbackOptimismTimeout = globalThis.setTimeout(() => {
      playbackOptimismTimeout = null;
      setOptimisticPlaying(null);
    }, PLAYBACK_OPTIMISM_TIMEOUT_MS);
    if (playing) {
      props.play();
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
    if (pendingSliderSeek === null) {
      return;
    }
    const nextTime = pendingSliderSeek;
    pendingSliderSeek = null;
    markPendingSeek(nextTime);
    props.seek(nextTime);
  };
  const scheduleSliderSeek = (time: number) => {
    const nextTime = clampTimelineTime(time, props.duration(), props.loop());
    setDisplayTime(nextTime);
    pendingSliderSeek = nextTime;
    if (seekThrottleTimeout !== null) {
      return;
    }

    seekThrottleTimeout = globalThis.setTimeout(() => {
      seekThrottleTimeout = null;
      flushSliderSeek();
    }, 67);
  };
  const stepByFrames = (direction: -1 | 1, frameCount: number) => {
    const totalFrames = totalPlaybackFrameCount();
    if (totalFrames <= 0) {
      return;
    }
    let nextFrameIndex = currentPlaybackFrameIndex() + direction * frameCount;
    if (props.loop()) {
      nextFrameIndex = ((nextFrameIndex % totalFrames) + totalFrames) %
        totalFrames;
    } else {
      nextFrameIndex = Math.min(
        maxPlaybackFrameIndex(),
        Math.max(0, nextFrameIndex),
      );
    }
    const nextTime = nextFrameIndex / playbackFps();
    seekImmediately(nextTime);
  };

  const markerPositions = createMemo(() => {
    const duration = props.duration();
    if (duration <= 0) {
      return [] as Array<{ time: number; percent: number }>;
    }

    const markerTimes = props.markers?.() ?? [];
    const unique = new Set<number>();
    for (const marker of markerTimes) {
      if (!Number.isFinite(marker)) {
        continue;
      }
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
    formatTimelineDisplayValue(
      time,
      timeDisplayMode(),
      displayRate(),
      props.duration(),
    );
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
    if (duration <= 0) {
      return 0;
    }
    return Math.min(
      100,
      Math.max(
        0,
        (clampTimelineTime(displayTime(), duration, props.loop()) /
          duration) * 100,
      ),
    );
  };
  const activeBindingValueType = () => props.activeBindingValueType?.() ?? null;
  const activeBindingEditorKind = () =>
    props.activeBindingEditorKind?.() ?? null;
  const activeBindingComponentLabels = () =>
    props.activeBindingComponentLabels?.() ?? null;
  const activeBindingValue = () => props.activeBindingValue?.() ?? null;
  const activeKeyframeInterpolation = () =>
    props.activeKeyframeInterpolation?.() ?? null;
  const activeKeyframeInterpolationOptions = () =>
    props.activeKeyframeInterpolationOptions?.() ?? [];
  const activeBindingEnumValues = () =>
    props.activeBindingEnumValues?.() ?? null;
  const activeBindingEnumValue = () => props.activeBindingEnumValue?.() ?? null;
  const recordArmed = () => props.recordArmed?.() ?? false;
  const recordHint = () => props.recordHint?.() ?? null;
  const editorMode = () => props.editorMode?.() ?? "advanced";
  const cameraEditorMode = () => editorMode() === "camera";
  const canSetKeyframeValue = () =>
    props.canSetKeyframeValue?.() ?? (props.setKeyframeValue !== undefined);
  const bindingRowSections = createMemo(() =>
    props.bindingRowSections?.() ?? []
  );
  const rangeAssets = () => props.rangeAssets?.() ?? [];
  const hasBindingRowSections = () =>
    bindingRowSections().some((section) => section.items.length > 0);
  const selectedBindingSectionId = createMemo(() => {
    for (const section of bindingRowSections()) {
      if (section.items.some((item) => item.selected)) {
        return section.id;
      }
    }
    return bindingRowSections()[0]?.id ?? null;
  });
  const selectLaneSegment = (segment: TimelineLaneSegment) => {
    setSelectedLaneSegmentKey(laneSegmentKey(segment));
    setSelectedRangeAssetId(segment.assetId);
  };
  const enumValueTriggerLabel = () => {
    const currentValue = activeBindingEnumValue();
    if (currentValue !== null) {
      return currentValue;
    }
    if ((activeBindingEnumValues()?.length ?? 0) > 0) {
      return "Set key value";
    }
    return null;
  };
  const boolValueTriggerLabel = () => {
    const currentValue = activeBindingValue();
    if (typeof currentValue === "boolean") {
      return currentValue ? "True" : "False";
    }
    return "Set key value";
  };
  const interpolationTriggerLabel = () => {
    const interpolation = activeKeyframeInterpolation();
    return interpolation === null
      ? null
      : formatInterpolationLabel(interpolation);
  };
  const valueEditorDraft = () =>
    valueDraft() ??
      valueDraftFromKeyframeValue(
        activeBindingValueType(),
        activeBindingValue(),
      );
  const valueEditorFieldSet = createMemo(() =>
    valueEditorFieldLabels(activeBindingComponentLabels())
  );
  const valueEditorHasInlineInputs = () => {
    const editorKind = activeBindingEditorKind();
    return editorKind !== null && editorKind !== "boolean" &&
      editorKind !== "enum";
  };
  const valueEditorUsesTextInput = () => activeBindingEditorKind() === "string";
  const valueEditorUsesColorChannels = () =>
    activeBindingEditorKind() === "color";
  const colorEditorHexValue = () => {
    const parsed = parseDraftKeyframeValue("color", valueEditorDraft());
    return isVec3Value(parsed) ? colorHexFromValue(parsed) : "#000000";
  };
  const updateValueDraftEntry = (index: number, nextText: string) => {
    const nextDraft = [...valueEditorDraft()];
    while (nextDraft.length <= index) {
      nextDraft.push("");
    }
    nextDraft[index] = nextText;
    setValueDraft(nextDraft);
  };
  const commitValueDraft = () => {
    const valueType = activeBindingValueType();
    if (
      valueType === null ||
      props.setKeyframeValue === undefined ||
      !canSetKeyframeValue()
    ) {
      return;
    }
    const parsed = parseDraftKeyframeValue(valueType, valueEditorDraft());
    if (parsed === null) {
      return;
    }
    props.setKeyframeValue(parsed);
    setValueDraft(null);
  };
  const cancelValueDraft = () => setValueDraft(null);
  const commitPlayheadInput = () => {
    const draft = playheadInputDraft();
    if (draft === null) {
      return;
    }
    const parsedTime = parseTimelineDisplayValue(
      draft,
      timeDisplayMode(),
      displayRate(),
    );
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
    if (draft === null) {
      return;
    }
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
    if (draft === null) {
      return;
    }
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
  const selectedLaneSegment = createMemo(() => {
    const selectedKey = selectedLaneSegmentKey();
    if (selectedKey === null) {
      return null;
    }
    for (const section of bindingRowSections()) {
      for (const row of section.items) {
        const segment = row.laneSegments.find((candidate) =>
          laneSegmentKey(candidate) === selectedKey
        );
        if (segment !== undefined) {
          return {
            rowId: row.id,
            rowLabel: row.label,
            segment,
          };
        }
      }
    }
    return null;
  });
  const selectedBindingRowRangeAssetId = createMemo(() => {
    for (const section of bindingRowSections()) {
      for (const row of section.items) {
        if (!row.selected) {
          continue;
        }
        const assetIds = new Set([
          ...row.laneSegments.map((segment) => segment.assetId),
          ...row.createTargets.map((target) => target.assetId),
        ]);
        if (assetIds.size === 1) {
          return [...assetIds][0];
        }
      }
    }
    return null;
  });
  const activeRangeAsset = createMemo<TimelineRangeAssetOption | null>(() => {
    const assetId = selectedRangeAssetId();
    if (assetId === null) {
      return null;
    }
    return rangeAssets().find((asset) => asset.assetId === assetId) ?? null;
  });
  const rangeEditDuration = () =>
    Math.max(
      0,
      Math.min(
        props.duration(),
        activeRangeAsset()?.duration ?? props.duration(),
      ),
    );
  const currentRangeValue = (
    asset: TimelineRangeAssetOption,
    kind: TimelineSequenceRangeKind,
  ) => kind === "preview" ? asset.previewRange : asset.workRange;
  const rangeValueForKind = createMemo(() => ({
    preview: activeRangeAsset() === null
      ? null
      : currentRangeValue(activeRangeAsset()!, "preview"),
    work: activeRangeAsset() === null
      ? null
      : currentRangeValue(activeRangeAsset()!, "work"),
  }));
  const rangeEditPreview = createMemo<TimelineSequenceRange | null>(() => {
    const edit = activeRangeEdit();
    if (edit === null) {
      return null;
    }
    return resolveTimelineSequenceRangeHandleEdit({
      edge: edit.edge,
      duration: rangeEditDuration(),
      fps: playbackFps(),
      initialStartTime: edit.initialStartTime,
      initialEndTime: edit.initialEndTime,
      pointerOriginX: edit.pointerOriginX,
      pointerCurrentX: edit.pointerCurrentX,
      rulerWidth: edit.rulerWidth,
    });
  });
  const displayedRangeForKind = (
    kind: TimelineSequenceRangeKind,
  ): TimelineSequenceRange | null => {
    const edit = activeRangeEdit();
    const preview = rangeEditPreview();
    if (
      edit !== null &&
      preview !== null &&
      activeRangeAsset()?.assetId === edit.assetId &&
      edit.kind === kind
    ) {
      return preview;
    }
    return rangeValueForKind()[kind];
  };
  const displayedPreviewRange = createMemo(() =>
    displayedRangeForKind("preview")
  );
  const displayedWorkRange = createMemo(() => displayedRangeForKind("work"));
  const formatSegmentTime = (time: number) =>
    formatTimelineDisplayValue(
      time,
      timeDisplayMode(),
      displayRate(),
      props.duration(),
    );
  const formatRangeSummary = (range: TimelineSequenceRange | null) =>
    range === null
      ? "Set"
      : `${formatSegmentTime(range.startTime)} - ${
        formatSegmentTime(range.endTime)
      }`;
  const createOrResetRange = (kind: TimelineSequenceRangeKind) => {
    const asset = activeRangeAsset();
    if (asset === null || props.setSequenceRange === undefined) {
      return;
    }
    const nextRange = createDefaultTimelineSequenceRange(
      kind,
      rangeEditDuration(),
      playbackFps(),
      clampedDisplayTime(),
    );
    if (nextRange === null) {
      return;
    }
    props.setSequenceRange(
      asset.assetId,
      kind,
      nextRange.startTime,
      nextRange.endTime,
    );
  };
  const clearRange = (kind: TimelineSequenceRangeKind) => {
    const asset = activeRangeAsset();
    if (asset === null || props.clearSequenceRange === undefined) {
      return;
    }
    props.clearSequenceRange(asset.assetId, kind);
  };

  const laneEditResult = createMemo<
    TimelineLaneEditResult<TimelineLaneSegment> | null
  >(() => {
    const edit = activeLaneEdit();
    if (edit === null) {
      return null;
    }
    return resolveTimelineLaneSegmentEdit({
      mode: edit.mode,
      duration: props.duration(),
      fps: playbackFps(),
      deltaTime: timelineLanePointerDeltaTime(
        edit.pointerOriginX,
        edit.pointerCurrentX,
        edit.laneWidth,
        props.duration(),
      ),
      initialSequenceStartTime: edit.initialSequenceStartTime,
      initialSequenceEndTime: edit.initialSequenceEndTime,
      initialSourceStartTime: edit.initialSourceStartTime,
      initialSourceEndTime: edit.initialSourceEndTime,
      siblings: edit.siblings,
      snapTargets: edit.snapTargets,
      snapThresholdTime: timelineLaneSnapThresholdTime(
        props.duration(),
        edit.laneWidth,
      ),
    });
  });
  const laneEditPreview = createMemo<TimelineLaneSegment | null>(() => {
    const edit = activeLaneEdit();
    const result = laneEditResult();
    if (edit === null || result === null) {
      return null;
    }
    return {
      ...edit.segment,
      startTime: result.sequenceStartTime,
      endTime: result.sequenceEndTime,
      sourceStartTime: result.sourceStartTime,
      sourceEndTime: result.sourceEndTime,
    };
  });

  const buildLaneSegmentUpdate = (
    segment: TimelineLaneSegment,
    result: TimelineLaneEditResult<TimelineLaneSegment>,
  ) => {
    const update: TimelineLaneSegmentUpdate = {};
    if (Math.abs(result.sequenceStartTime - segment.startTime) > 1e-6) {
      update.sequenceStartTime = result.sequenceStartTime;
    }
    if (Math.abs(result.sequenceEndTime - segment.endTime) > 1e-6) {
      update.sequenceEndTime = result.sequenceEndTime;
    }
    if (Math.abs(result.sourceStartTime - segment.sourceStartTime) > 1e-6) {
      update.sourceStartTime = result.sourceStartTime;
    }
    if (Math.abs(result.sourceEndTime - segment.sourceEndTime) > 1e-6) {
      update.sourceEndTime = result.sourceEndTime;
    }
    return update;
  };
  const commitLaneSegmentEdit = (
    segment: TimelineLaneSegment,
    result: TimelineLaneEditResult<TimelineLaneSegment> | null,
  ) => {
    if (
      result === null ||
      result.blocked ||
      props.updateLaneSegment === undefined
    ) {
      return false;
    }

    const update = buildLaneSegmentUpdate(segment, result);
    if (Object.keys(update).length <= 0) {
      return false;
    }
    props.updateLaneSegment(segment, update);
    return true;
  };
  const finishLaneEdit = (commit: boolean) => {
    const edit = activeLaneEdit();
    const result = laneEditResult();
    clearLaneEditListeners();
    setActiveLaneEdit(null);
    if (
      !commit ||
      edit === null ||
      result === null ||
      result.blocked ||
      props.updateLaneSegment === undefined
    ) {
      return;
    }
    commitLaneSegmentEdit(edit.segment, result);
  };
  const finishRangeEdit = (commit: boolean) => {
    const edit = activeRangeEdit();
    const preview = rangeEditPreview();
    clearRangeEditListeners();
    setActiveRangeEdit(null);
    if (
      !commit ||
      edit === null ||
      preview === null ||
      props.setSequenceRange === undefined
    ) {
      return;
    }

    const nextRange = clampTimelineSequenceRange(preview, rangeEditDuration());
    if (
      Math.abs(nextRange.startTime - edit.initialStartTime) <= 1e-6 &&
      Math.abs(nextRange.endTime - edit.initialEndTime) <= 1e-6
    ) {
      return;
    }
    props.setSequenceRange(
      edit.assetId,
      edit.kind,
      nextRange.startTime,
      nextRange.endTime,
    );
  };
  const nudgeSequenceRangeEdge = (
    kind: TimelineSequenceRangeKind,
    edge: TimelineSequenceRangeEdge,
    range: TimelineSequenceRange,
    deltaTime: number,
  ) => {
    const asset = activeRangeAsset();
    if (asset === null || props.setSequenceRange === undefined) {
      return;
    }
    const duration = rangeEditDuration();
    const nextRange = clampTimelineSequenceRange(
      edge === "start"
        ? {
          startTime: Math.min(
            range.endTime,
            Math.max(0, range.startTime + deltaTime),
          ),
          endTime: range.endTime,
        }
        : {
          startTime: range.startTime,
          endTime: Math.max(
            range.startTime,
            Math.min(duration, range.endTime + deltaTime),
          ),
        },
      duration,
    );
    if (
      Math.abs(nextRange.startTime - range.startTime) <= 1e-6 &&
      Math.abs(nextRange.endTime - range.endTime) <= 1e-6
    ) {
      return;
    }
    props.setSequenceRange(
      asset.assetId,
      kind,
      nextRange.startTime,
      nextRange.endTime,
    );
  };
  const handleRangeHandleKeyDown = (
    event: KeyboardEvent,
    kind: TimelineSequenceRangeKind,
    edge: TimelineSequenceRangeEdge,
    range: TimelineSequenceRange,
  ) => {
    if (event.code !== "ArrowLeft" && event.code !== "ArrowRight") {
      return;
    }
    event.preventDefault();
    event.stopPropagation();
    const direction = event.code === "ArrowLeft" ? -1 : 1;
    const frameCount = event.shiftKey ? 10 : 1;
    nudgeSequenceRangeEdge(
      kind,
      edge,
      range,
      (direction * frameCount) / playbackFps(),
    );
  };
  const commitLaneSegmentKeyboardEdit = (
    row: TimelineBindingRow,
    segment: TimelineLaneSegment,
    mode: TimelineLaneEditMode,
    deltaTime: number,
  ) => {
    if (props.updateLaneSegment === undefined) {
      return false;
    }
    const segmentKey = laneSegmentKey(segment);
    const siblings = row.laneSegments.filter((candidate) =>
      laneSegmentKey(candidate) !== segmentKey
    );
    const result = resolveTimelineLaneSegmentEdit({
      mode,
      duration: props.duration(),
      fps: playbackFps(),
      deltaTime,
      initialSequenceStartTime: segment.startTime,
      initialSequenceEndTime: segment.endTime,
      initialSourceStartTime: segment.sourceStartTime,
      initialSourceEndTime: segment.sourceEndTime,
      siblings,
      snapTargets: collectTimelineLaneSnapTargets({
        duration: props.duration(),
        markers: row.markers,
        siblingSegments: siblings,
        rangeBoundaries: row.rangeBoundaries ?? [],
      }),
      snapThresholdTime: 0,
    });
    return commitLaneSegmentEdit(segment, result);
  };
  const handleLaneSegmentKeyDown = (
    event: KeyboardEvent,
    row: TimelineBindingRow,
    segment: TimelineLaneSegment,
    selected: boolean,
  ) => {
    if (event.code === "Space" || event.code === "Enter") {
      event.preventDefault();
      event.stopPropagation();
      selectLaneSegment(segment);
      if (row.selectable) {
        props.selectBindingOption?.(row.id);
      }
      return;
    }

    if (
      (event.key === "Delete" || event.key === "Backspace") &&
      selected &&
      props.deleteLaneSegment !== undefined
    ) {
      event.preventDefault();
      event.stopPropagation();
      props.deleteLaneSegment(segment);
      return;
    }

    if (event.code !== "ArrowLeft" && event.code !== "ArrowRight") {
      return;
    }
    if (props.updateLaneSegment === undefined) {
      return;
    }
    event.preventDefault();
    event.stopPropagation();
    selectLaneSegment(segment);
    const direction = event.code === "ArrowLeft" ? -1 : 1;
    const frameCount = event.shiftKey ? 10 : 1;
    if (
      (event.altKey && direction < 0) ||
      ((event.ctrlKey || event.metaKey) && direction > 0)
    ) {
      return;
    }
    const deltaTime = (direction * frameCount) / playbackFps();
    const mode: TimelineLaneEditMode = event.altKey
      ? "trim_start"
      : event.ctrlKey || event.metaKey
      ? "trim_end"
      : "move";
    commitLaneSegmentKeyboardEdit(row, segment, mode, deltaTime);
  };
  const handleLaneTrimHandleKeyDown = (
    event: KeyboardEvent,
    row: TimelineBindingRow,
    segment: TimelineLaneSegment,
    mode: TimelineLaneEditMode,
  ) => {
    if (event.code !== "ArrowLeft" && event.code !== "ArrowRight") {
      return;
    }
    if (props.updateLaneSegment === undefined) {
      return;
    }
    event.preventDefault();
    event.stopPropagation();
    selectLaneSegment(segment);
    const direction = event.code === "ArrowLeft" ? -1 : 1;
    const frameCount = event.shiftKey ? 10 : 1;
    commitLaneSegmentKeyboardEdit(
      row,
      segment,
      mode,
      (direction * frameCount) / playbackFps(),
    );
  };
  const beginLaneEdit = (
    event: PointerEvent,
    row: TimelineBindingRow,
    segment: TimelineLaneSegment,
    laneElement: HTMLDivElement | undefined,
    mode: TimelineLaneEditMode,
  ) => {
    if (
      props.updateLaneSegment === undefined ||
      laneElement === undefined ||
      event.button !== 0 ||
      (event.isTrusted && !event.isPrimary)
    ) {
      return;
    }
    event.preventDefault();
    event.stopPropagation();
    clearLaneEditListeners();
    const bounds = laneElement.getBoundingClientRect();
    const segmentKey = laneSegmentKey(segment);
    const siblings = row.laneSegments.filter((candidate) =>
      laneSegmentKey(candidate) !== segmentKey
    );
    selectLaneSegment(segment);
    setActiveLaneEdit({
      pointerId: event.pointerId,
      mode,
      segment,
      laneWidth: bounds.width,
      pointerOriginX: event.clientX,
      pointerCurrentX: event.clientX,
      siblings,
      snapTargets: collectTimelineLaneSnapTargets({
        duration: props.duration(),
        markers: row.markers,
        siblingSegments: siblings,
        rangeBoundaries: row.rangeBoundaries ?? [],
      }),
      initialSequenceStartTime: segment.startTime,
      initialSequenceEndTime: segment.endTime,
      initialSourceStartTime: segment.sourceStartTime,
      initialSourceEndTime: segment.sourceEndTime,
    });

    const handlePointerMove = (moveEvent: PointerEvent) => {
      setActiveLaneEdit((current) =>
        current === null || current.pointerId !== moveEvent.pointerId
          ? current
          : {
            ...current,
            pointerCurrentX: moveEvent.clientX,
          }
      );
    };
    const handlePointerUp = (upEvent: PointerEvent) => {
      if (upEvent.pointerId !== event.pointerId) {
        return;
      }
      upEvent.preventDefault();
      finishLaneEdit(true);
    };
    const handlePointerCancel = (cancelEvent: PointerEvent) => {
      if (cancelEvent.pointerId !== event.pointerId) {
        return;
      }
      cancelEvent.preventDefault();
      finishLaneEdit(false);
    };

    const handleBlur = () => finishLaneEdit(false);
    const handleKeyDown = (keyEvent: KeyboardEvent) => {
      if (keyEvent.key !== "Escape") return;
      keyEvent.preventDefault();
      keyEvent.stopPropagation();
      finishLaneEdit(false);
    };

    const view = laneElement.ownerDocument.defaultView!;
    view.addEventListener("pointermove", handlePointerMove);
    view.addEventListener("pointerup", handlePointerUp);
    view.addEventListener("pointercancel", handlePointerCancel);
    view.addEventListener("blur", handleBlur);
    view.addEventListener("keydown", handleKeyDown, true);
    laneEditListenerCleanup = () => {
      view.removeEventListener("pointermove", handlePointerMove);
      view.removeEventListener("pointerup", handlePointerUp);
      view.removeEventListener("pointercancel", handlePointerCancel);
      view.removeEventListener("blur", handleBlur);
      view.removeEventListener("keydown", handleKeyDown, true);
    };
  };
  const beginRangeEdit = (
    event: PointerEvent,
    kind: TimelineSequenceRangeKind,
    edge: TimelineSequenceRangeEdge,
    range: TimelineSequenceRange,
    rulerElement: HTMLDivElement | undefined,
  ) => {
    const asset = activeRangeAsset();
    if (
      asset === null ||
      rulerElement === undefined ||
      props.setSequenceRange === undefined ||
      event.button !== 0 ||
      (event.isTrusted && !event.isPrimary)
    ) {
      return;
    }
    event.preventDefault();
    event.stopPropagation();
    clearRangeEditListeners();
    const bounds = rulerElement.getBoundingClientRect();
    setSelectedRangeAssetId(asset.assetId);
    setActiveRangeEdit({
      pointerId: event.pointerId,
      assetId: asset.assetId,
      kind,
      edge,
      rulerWidth: bounds.width,
      pointerOriginX: event.clientX,
      pointerCurrentX: event.clientX,
      initialStartTime: range.startTime,
      initialEndTime: range.endTime,
    });

    const handlePointerMove = (moveEvent: PointerEvent) => {
      setActiveRangeEdit((current) =>
        current === null || current.pointerId !== moveEvent.pointerId
          ? current
          : {
            ...current,
            pointerCurrentX: moveEvent.clientX,
          }
      );
    };
    const handlePointerUp = (upEvent: PointerEvent) => {
      if (upEvent.pointerId !== event.pointerId) {
        return;
      }
      upEvent.preventDefault();
      finishRangeEdit(true);
    };
    const handlePointerCancel = (cancelEvent: PointerEvent) => {
      if (cancelEvent.pointerId !== event.pointerId) {
        return;
      }
      cancelEvent.preventDefault();
      finishRangeEdit(false);
    };

    const handleBlur = () => finishRangeEdit(false);
    const handleKeyDown = (keyEvent: KeyboardEvent) => {
      if (keyEvent.key !== "Escape") return;
      keyEvent.preventDefault();
      keyEvent.stopPropagation();
      finishRangeEdit(false);
    };

    const view = rulerElement.ownerDocument.defaultView!;
    view.addEventListener("pointermove", handlePointerMove);
    view.addEventListener("pointerup", handlePointerUp);
    view.addEventListener("pointercancel", handlePointerCancel);
    view.addEventListener("blur", handleBlur);
    view.addEventListener("keydown", handleKeyDown, true);
    rangeEditListenerCleanup = () => {
      view.removeEventListener("pointermove", handlePointerMove);
      view.removeEventListener("pointerup", handlePointerUp);
      view.removeEventListener("pointercancel", handlePointerCancel);
      view.removeEventListener("blur", handleBlur);
      view.removeEventListener("keydown", handleKeyDown, true);
    };
  };
  const laneSegmentsWithPreview = (
    segments: readonly TimelineLaneSegment[],
  ) => {
    const preview = laneEditPreview();
    if (preview === null) {
      return segments;
    }
    const previewKey = laneSegmentKey(preview);
    return segments.map((segment) =>
      laneSegmentKey(segment) === previewKey ? preview : segment
    );
  };

  /* ---------- Effects ---------- */
  createEffect(() => {
    const nextResetKey = JSON.stringify({
      binding: props.activeBindingLabel?.() ?? null,
      editorKind: activeBindingEditorKind(),
      valueType: activeBindingValueType(),
      value: activeBindingValue(),
      interpolation: activeKeyframeInterpolation(),
    });
    if (nextResetKey === previousValueEditorResetKey) {
      return;
    }
    previousValueEditorResetKey = nextResetKey;
    setValueDraft(null);
    setEnumMenuOpen(false);
    setBoolMenuOpen(false);
    setInterpolationMenuOpen(false);
  });

  createEffect(() => {
    timeDisplayMode();
    displayRate();
    props.duration();
    setPlayheadInputInvalid(false);
    setPlayheadInputDraft(null);
  });

  createEffect(() => {
    const optimistic = optimisticPlaying();
    if (optimistic !== null && props.playing() === optimistic) {
      setOptimisticPlaying(null);
      clearPlaybackOptimismTimeout();
    }
  });

  createEffect(() => {
    const optimistic = optimisticFps();
    if (
      optimistic !== null &&
      Math.abs(props.fps() - optimistic) <= CONTROL_VALUE_EPSILON
    ) {
      setOptimisticFps(null);
      clearFpsOptimismTimeout();
    }
  });

  createEffect(() => {
    const optimistic = optimisticSpeed();
    if (
      optimistic !== null &&
      Math.abs(props.speed() - optimistic) <= CONTROL_VALUE_EPSILON
    ) {
      setOptimisticSpeed(null);
      clearSpeedOptimismTimeout();
    }
  });

  // Follow a change of target without reopening a manually collapsed group.
  createEffect(() => setExpandedBindingSectionId(selectedBindingSectionId()));

  createEffect(() => {
    const selected = selectedLaneSegment();
    if (selected === null && selectedLaneSegmentKey() !== null) {
      setSelectedLaneSegmentKey(null);
    }
  });

  createEffect(() => {
    const selectedTime = selectedTimelineMarkerTime();
    if (
      selectedTime !== null &&
      !markerPositions().some((marker) =>
        timelineTimeMatches(marker.time, selectedTime)
      )
    ) {
      setSelectedTimelineMarkerTime(null);
    }
  });

  createEffect((previousAssetId: string | null | undefined) => {
    const nextAssetId = selectedLaneSegment()?.segment.assetId ?? null;
    if (nextAssetId !== null && nextAssetId !== previousAssetId) {
      setSelectedRangeAssetId(nextAssetId);
    }
    return nextAssetId;
  });

  createEffect(() => {
    const assets = rangeAssets();
    const currentAssetId = selectedRangeAssetId();
    if (assets.length <= 0) {
      if (currentAssetId !== null) {
        setSelectedRangeAssetId(null);
      }
      return;
    }
    if (
      currentAssetId !== null &&
      assets.some((asset) => asset.assetId === currentAssetId)
    ) {
      return;
    }
    setSelectedRangeAssetId(
      selectedBindingRowRangeAssetId() ?? assets[0].assetId,
    );
  });

  createEffect(() => {
    const serverTime = clampTimelineTime(
      props.time(),
      props.duration(),
      props.loop(),
    );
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
    const usingOptimisticPlayback = optimisticPlaying() !== null &&
      optimisticPlaying() !== props.playing();
    const nextTime = shouldHoldSeekFence
      ? pendingSeekFence!.targetTime
      : usingOptimisticPlayback
      ? clampTimelineTime(
        untrack(displayTime),
        props.duration(),
        props.loop(),
      )
      : serverTime;
    const anchorTimestampSeconds = shouldHoldSeekFence
      ? nowMs / 1000
      : usingOptimisticPlayback
      ? nowMs / 1000
      : props.timeReceiptTimestamp?.();

    if (!shouldHoldSeekFence) {
      pendingSeekFence = null;
    }

    if (!isDragging) {
      setDisplayTime(nextTime);
    }

    if (props.extrapolateTime?.() === false) {
      return;
    }

    const view = ownerDocument().defaultView!;
    const stopClock = startTimelineClockLoop({
      time: nextTime,
      playing: displayPlaying(),
      speed: displaySpeed(),
      duration: props.duration(),
      loop: props.loop(),
      anchorTimestampSeconds,
      onTick: (nextTime) => {
        if (!isDragging) {
          setDisplayTime(nextTime);
        }
      },
      scheduleFrame: (callback) => view.requestAnimationFrame(callback),
      cancelFrame: (handle) => view.cancelAnimationFrame(handle),
    });

    onCleanup(stopClock);
  });

  onCleanup(() => {
    clearLaneEditListeners();
    clearRangeEditListeners();
    if (seekThrottleTimeout !== null) {
      globalThis.clearTimeout(seekThrottleTimeout);
      seekThrottleTimeout = null;
    }
    clearPlaybackOptimismTimeout();
    clearFpsOptimismTimeout();
    clearSpeedOptimismTimeout();
  });

  const setRangeRulerElement = (element: HTMLDivElement | undefined) => {
    rangeRulerElement = element;
  };
  void rangeRulerElement;

  const attachSurface = (surface: HTMLElement) => {
    onMount(() => {
      onCleanup(onEditorWindow(surface, (view) => {
        setOwnerDocument(view.document);
        return () => {
          clearLaneEditListeners();
          clearRangeEditListeners();
          setActiveLaneEdit(null);
          setActiveRangeEdit(null);
          isDragging = false;
          setOwnerDocument(document);
        };
      }));
    });
  };

  return {
    props,
    ownerDocument,
    attachSurface,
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
    bindingMenuOpen,
    setBindingMenuOpen,
    rangeAssetMenuOpen,
    setRangeAssetMenuOpen,
    enumMenuOpen,
    setEnumMenuOpen,
    boolMenuOpen,
    setBoolMenuOpen,
    interpolationMenuOpen,
    setInterpolationMenuOpen,
    valueDraft,
    setValueDraft,
    selectedTimelineMarkerTime,
    setSelectedTimelineMarkerTime,
    expandedBindingSectionId,
    setExpandedBindingSectionId,
    selectedLaneSegmentKey,
    setSelectedLaneSegmentKey,
    selectedRangeAssetId,
    setSelectedRangeAssetId,
    activeLaneEdit,
    activeRangeEdit,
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
    activeBindingValueType,
    activeBindingEditorKind,
    activeBindingComponentLabels,
    activeBindingValue,
    activeKeyframeInterpolation,
    activeKeyframeInterpolationOptions,
    activeBindingEnumValues,
    activeBindingEnumValue,
    recordArmed,
    recordHint,
    editorMode,
    cameraEditorMode,
    canSetKeyframeValue,
    bindingRowSections,
    rangeAssets,
    hasBindingRowSections,
    activeRangeAsset,
    rangeEditDuration,
    displayedPreviewRange,
    displayedWorkRange,
    selectedLaneSegment,
    enumValueTriggerLabel,
    boolValueTriggerLabel,
    interpolationTriggerLabel,
    valueEditorDraft,
    valueEditorFieldSet,
    valueEditorHasInlineInputs,
    valueEditorUsesTextInput,
    valueEditorUsesColorChannels,
    colorEditorHexValue,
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
    updateValueDraftEntry,
    commitValueDraft,
    cancelValueDraft,
    commitPlayheadInput,
    cancelPlayheadInput,
    commitFpsInput,
    cancelFpsInput,
    commitSpeedInput,
    cancelSpeedInput,
    createOrResetRange,
    clearRange,
    displayedRangeForKind,
    handleRangeHandleKeyDown,
    handleLaneSegmentKeyDown,
    handleLaneTrimHandleKeyDown,
    beginLaneEdit,
    beginRangeEdit,
    selectLaneSegment,
    laneSegmentsWithPreview,
    laneEditResult,
    formatSegmentTime,
    formatRangeSummary,
    setRangeRulerElement,
  };
}
