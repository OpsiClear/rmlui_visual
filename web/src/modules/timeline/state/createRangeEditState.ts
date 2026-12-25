/**
 * Preview/work sequence range asset selection and pointer/keyboard range handle
 * editing state for {@link createTimelineBarSharedState}.
 */

import {
  type Accessor,
  createEffect,
  createMemo,
  createSignal,
  onCleanup,
  type Setter,
} from "solid-js";

import type {
  TimelineController,
  TimelineDisplayMode,
  TimelineLaneSegment,
  TimelineRangeAssetOption,
  TimelineSequenceRange,
  TimelineSequenceRangeEdge,
  TimelineSequenceRangeKind,
} from "../../../session/timelineTypes.ts";
import { t } from "../../../workbench/locale.ts";
import type { ActiveTimelineRangeEdit } from "../timelineBarHelpers.ts";
import { formatTimelineDisplayValue } from "../timelineDisplay.ts";
import {
  clampTimelineSequenceRange,
  createDefaultTimelineSequenceRange,
  resolveTimelineSequenceRangeHandleEdit,
} from "../timelineRangeEditing.ts";

export interface RangeEditStateInputs {
  readonly props: TimelineController;
  readonly timeDisplayMode: Accessor<TimelineDisplayMode>;
  readonly displayRate: Accessor<number>;
  readonly playbackFps: Accessor<number>;
  readonly clampedDisplayTime: Accessor<number>;
  readonly selectedRangeAssetId: Accessor<string | null>;
  readonly setSelectedRangeAssetId: Setter<string | null>;
  readonly selectedLaneSegment: Accessor<
    {
      rowId: string;
      rowLabel: string;
      segment: TimelineLaneSegment;
    } | null
  >;
  readonly selectedBindingRowRangeAssetId: Accessor<string | null>;
}

export function createRangeEditState(inputs: RangeEditStateInputs) {
  const {
    props,
    timeDisplayMode,
    displayRate,
    playbackFps,
    clampedDisplayTime,
    selectedRangeAssetId,
    setSelectedRangeAssetId,
    selectedLaneSegment,
    selectedBindingRowRangeAssetId,
  } = inputs;

  const [activeRangeEdit, setActiveRangeEdit] = createSignal<
    ActiveTimelineRangeEdit | null
  >(null);

  let rangeRulerElement: HTMLDivElement | undefined;
  let rangeEditListenerCleanup: (() => void) | null = null;

  const clearRangeEditListeners = () => {
    rangeEditListenerCleanup?.();
    rangeEditListenerCleanup = null;
  };
  const cancelRangeEdit = () => {
    clearRangeEditListeners();
    setActiveRangeEdit(null);
  };

  const rangeAssets = () => props.rangeAssets?.() ?? [];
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
      ? t("Set")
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

  onCleanup(clearRangeEditListeners);

  const setRangeRulerElement = (element: HTMLDivElement | undefined) => {
    rangeRulerElement = element;
  };
  void rangeRulerElement;

  return {
    activeRangeEdit,
    cancelRangeEdit,
    rangeAssets,
    activeRangeAsset,
    rangeEditDuration,
    displayedPreviewRange,
    displayedWorkRange,
    createOrResetRange,
    clearRange,
    displayedRangeForKind,
    handleRangeHandleKeyDown,
    beginRangeEdit,
    formatSegmentTime,
    formatRangeSummary,
    setRangeRulerElement,
  };
}
