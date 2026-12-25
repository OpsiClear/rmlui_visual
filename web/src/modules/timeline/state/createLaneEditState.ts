/**
 * Binding row section expansion, lane segment selection, and pointer/keyboard
 * lane segment editing state for {@link createTimelineBarSharedState}.
 */

import { type Accessor, createEffect, createMemo, createSignal, onCleanup } from "solid-js";

import type {
  TimelineBindingRow,
  TimelineController,
  TimelineLaneSegment,
  TimelineLaneSegmentUpdate,
} from "../../../session/timelineTypes.ts";
import { type ActiveTimelineLaneEdit, laneSegmentKey } from "../timelineBarHelpers.ts";
import {
  collectTimelineLaneSnapTargets,
  resolveTimelineLaneSegmentEdit,
  type TimelineLaneEditMode,
  type TimelineLaneEditResult,
  timelineLanePointerDeltaTime,
  timelineLaneSnapThresholdTime,
} from "../timelineLaneEditing.ts";

export function createLaneEditState(
  props: TimelineController,
  playbackFps: Accessor<number>,
  onSelectRangeAssetId: (assetId: string) => void,
) {
  const [expandedBindingSectionId, setExpandedBindingSectionId] = createSignal<string | null>(null);
  const [selectedLaneSegmentKey, setSelectedLaneSegmentKey] = createSignal<string | null>(null);
  const [activeLaneEdit, setActiveLaneEdit] = createSignal<ActiveTimelineLaneEdit | null>(null);

  let laneEditListenerCleanup: (() => void) | null = null;

  const clearLaneEditListeners = () => {
    laneEditListenerCleanup?.();
    laneEditListenerCleanup = null;
  };
  const cancelLaneEdit = () => {
    clearLaneEditListeners();
    setActiveLaneEdit(null);
  };

  const bindingRowSections = createMemo(() => props.bindingRowSections?.() ?? []);
  const hasBindingRowSections = () =>
    bindingRowSections().some((section) => section.items.length > 0);
  const selectedBindingSectionId = createMemo(() => {
    for (const section of bindingRowSections()) {
      if (section.items.some((item) => item.selected)) return section.id;
    }
    return bindingRowSections()[0]?.id ?? null;
  });

  const selectLaneSegment = (segment: TimelineLaneSegment) => {
    setSelectedLaneSegmentKey(laneSegmentKey(segment));
    onSelectRangeAssetId(segment.assetId);
  };

  const selectedLaneSegment = createMemo(() => {
    const selectedKey = selectedLaneSegmentKey();
    if (selectedKey === null) return null;
    for (const section of bindingRowSections()) {
      for (const row of section.items) {
        const segment = row.laneSegments.find((c) => laneSegmentKey(c) === selectedKey);
        if (segment !== undefined) return { rowId: row.id, rowLabel: row.label, segment };
      }
    }
    return null;
  });

  const selectedBindingRowRangeAssetId = createMemo(() => {
    for (const section of bindingRowSections()) {
      for (const row of section.items) {
        if (!row.selected) continue;
        const assetIds = new Set([
          ...row.laneSegments.map((segment) => segment.assetId),
          ...row.createTargets.map((target) => target.assetId),
        ]);
        if (assetIds.size === 1) return [...assetIds][0];
      }
    }
    return null;
  });

  const laneEditResult = createMemo<TimelineLaneEditResult<TimelineLaneSegment> | null>(() => {
    const edit = activeLaneEdit();
    if (edit === null) return null;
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
      snapThresholdTime: timelineLaneSnapThresholdTime(props.duration(), edit.laneWidth),
    });
  });

  const laneEditPreview = createMemo<TimelineLaneSegment | null>(() => {
    const edit = activeLaneEdit();
    const result = laneEditResult();
    if (edit === null || result === null) return null;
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
    if (result === null || result.blocked || props.updateLaneSegment === undefined) return false;
    const update = buildLaneSegmentUpdate(segment, result);
    if (Object.keys(update).length <= 0) return false;
    props.updateLaneSegment(segment, update);
    return true;
  };

  const finishLaneEdit = (commit: boolean) => {
    const edit = activeLaneEdit();
    const result = laneEditResult();
    clearLaneEditListeners();
    setActiveLaneEdit(null);
    if (
      !commit || edit === null || result === null || result.blocked ||
      props.updateLaneSegment === undefined
    ) {
      return;
    }
    commitLaneSegmentEdit(edit.segment, result);
  };

  const commitLaneSegmentKeyboardEdit = (
    row: TimelineBindingRow,
    segment: TimelineLaneSegment,
    mode: TimelineLaneEditMode,
    deltaTime: number,
  ) => {
    if (props.updateLaneSegment === undefined) return false;
    const segmentKey = laneSegmentKey(segment);
    const siblings = row.laneSegments.filter((c) => laneSegmentKey(c) !== segmentKey);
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
      if (row.selectable) props.selectBindingOption?.(row.id);
      return;
    }
    if (
      (event.key === "Delete" || event.key === "Backspace") &&
      selected && props.deleteLaneSegment !== undefined
    ) {
      event.preventDefault();
      event.stopPropagation();
      props.deleteLaneSegment(segment);
      return;
    }
    if (event.code !== "ArrowLeft" && event.code !== "ArrowRight") return;
    if (props.updateLaneSegment === undefined) return;
    event.preventDefault();
    event.stopPropagation();
    selectLaneSegment(segment);
    const direction = event.code === "ArrowLeft" ? -1 : 1;
    const frameCount = event.shiftKey ? 10 : 1;
    if ((event.altKey && direction < 0) || ((event.ctrlKey || event.metaKey) && direction > 0)) {
      return;
    }
    const mode: TimelineLaneEditMode = event.altKey
      ? "trim_start"
      : event.ctrlKey || event.metaKey
      ? "trim_end"
      : "move";
    commitLaneSegmentKeyboardEdit(row, segment, mode, (direction * frameCount) / playbackFps());
  };

  const handleLaneTrimHandleKeyDown = (
    event: KeyboardEvent,
    row: TimelineBindingRow,
    segment: TimelineLaneSegment,
    mode: TimelineLaneEditMode,
  ) => {
    if (event.code !== "ArrowLeft" && event.code !== "ArrowRight") return;
    if (props.updateLaneSegment === undefined) return;
    event.preventDefault();
    event.stopPropagation();
    selectLaneSegment(segment);
    const direction = event.code === "ArrowLeft" ? -1 : 1;
    const frameCount = event.shiftKey ? 10 : 1;
    commitLaneSegmentKeyboardEdit(row, segment, mode, (direction * frameCount) / playbackFps());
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
    const siblings = row.laneSegments.filter((c) => laneSegmentKey(c) !== segmentKey);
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
          : { ...current, pointerCurrentX: moveEvent.clientX }
      );
    };
    const handlePointerUp = (upEvent: PointerEvent) => {
      if (upEvent.pointerId !== event.pointerId) return;
      upEvent.preventDefault();
      finishLaneEdit(true);
    };
    const handlePointerCancel = (cancelEvent: PointerEvent) => {
      if (cancelEvent.pointerId !== event.pointerId) return;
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

  const laneSegmentsWithPreview = (segments: readonly TimelineLaneSegment[]) => {
    const preview = laneEditPreview();
    if (preview === null) return segments;
    const previewKey = laneSegmentKey(preview);
    return segments.map((segment) => laneSegmentKey(segment) === previewKey ? preview : segment);
  };

  // Follow a change of target without reopening a manually collapsed group.
  createEffect(() => setExpandedBindingSectionId(selectedBindingSectionId()));
  createEffect(() => {
    if (selectedLaneSegment() === null && selectedLaneSegmentKey() !== null) {
      setSelectedLaneSegmentKey(null);
    }
  });
  onCleanup(clearLaneEditListeners);

  return {
    expandedBindingSectionId,
    setExpandedBindingSectionId,
    selectedLaneSegmentKey,
    setSelectedLaneSegmentKey,
    activeLaneEdit,
    cancelLaneEdit,
    bindingRowSections,
    hasBindingRowSections,
    selectedLaneSegment,
    selectedBindingRowRangeAssetId,
    selectLaneSegment,
    laneEditResult,
    laneSegmentsWithPreview,
    handleLaneSegmentKeyDown,
    handleLaneTrimHandleKeyDown,
    beginLaneEdit,
  };
}
