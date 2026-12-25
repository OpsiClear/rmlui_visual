/**
 * Composes the {@link TimelineBarSharedState} used by all `modules/timeline/`
 * subcomponents from four cohesive state slices:
 * - {@link createPlaybackClockState} — clock loop, transport, FPS/speed, markers
 * - {@link createValueEditorState} — active binding value editor & menu flags
 * - {@link createLaneEditState} — binding sections & lane segment editing
 * - {@link createRangeEditState} — preview/work sequence range editing
 */

import { createSignal, onCleanup, onMount } from "solid-js";

import type { TimelineController } from "../../session/timelineTypes.ts";
import { onEditorWindow } from "../../workbench/editorDocuments.ts";
import type { TimelineBarSharedState } from "./TimelineBarContext.ts";
import { createLaneEditState } from "./state/createLaneEditState.ts";
import { createPlaybackClockState } from "./state/createPlaybackClockState.ts";
import { createRangeEditState } from "./state/createRangeEditState.ts";
import { createValueEditorState } from "./state/createValueEditorState.ts";

export function createTimelineBarSharedState(
  props: TimelineController,
  initialDocument: Document = document,
): TimelineBarSharedState {
  const [ownerDocument, setOwnerDocument] = createSignal(initialDocument);
  const [selectedRangeAssetId, setSelectedRangeAssetId] = createSignal<
    string | null
  >(null);

  const clock = createPlaybackClockState(props, ownerDocument);
  const valueEditor = createValueEditorState(props);
  const laneEdit = createLaneEditState(
    props,
    clock.playbackFps,
    (assetId) => setSelectedRangeAssetId(assetId),
  );
  const rangeEdit = createRangeEditState({
    props,
    timeDisplayMode: clock.timeDisplayMode,
    displayRate: clock.displayRate,
    playbackFps: clock.playbackFps,
    clampedDisplayTime: clock.clampedDisplayTime,
    selectedRangeAssetId,
    setSelectedRangeAssetId,
    selectedLaneSegment: laneEdit.selectedLaneSegment,
    selectedBindingRowRangeAssetId: laneEdit.selectedBindingRowRangeAssetId,
  });

  const attachSurface = (surface: HTMLElement) => {
    onMount(() => {
      onCleanup(onEditorWindow(surface, (view) => {
        setOwnerDocument(view.document);
        return () => {
          laneEdit.cancelLaneEdit();
          rangeEdit.cancelRangeEdit();
          clock.setIsDragging(false);
          setOwnerDocument(initialDocument);
        };
      }));
    });
  };

  return {
    props,
    ownerDocument,
    attachSurface,
    displayTime: clock.displayTime,
    playheadInputDraft: clock.playheadInputDraft,
    setPlayheadInputDraft: clock.setPlayheadInputDraft,
    fpsInputDraft: clock.fpsInputDraft,
    setFpsInputDraft: clock.setFpsInputDraft,
    speedInputDraft: clock.speedInputDraft,
    setSpeedInputDraft: clock.setSpeedInputDraft,
    playheadInputInvalid: clock.playheadInputInvalid,
    setPlayheadInputInvalid: clock.setPlayheadInputInvalid,
    fpsInputInvalid: clock.fpsInputInvalid,
    setFpsInputInvalid: clock.setFpsInputInvalid,
    speedInputInvalid: clock.speedInputInvalid,
    setSpeedInputInvalid: clock.setSpeedInputInvalid,
    bindingMenuOpen: valueEditor.bindingMenuOpen,
    setBindingMenuOpen: valueEditor.setBindingMenuOpen,
    rangeAssetMenuOpen: valueEditor.rangeAssetMenuOpen,
    setRangeAssetMenuOpen: valueEditor.setRangeAssetMenuOpen,
    enumMenuOpen: valueEditor.enumMenuOpen,
    setEnumMenuOpen: valueEditor.setEnumMenuOpen,
    boolMenuOpen: valueEditor.boolMenuOpen,
    setBoolMenuOpen: valueEditor.setBoolMenuOpen,
    interpolationMenuOpen: valueEditor.interpolationMenuOpen,
    setInterpolationMenuOpen: valueEditor.setInterpolationMenuOpen,
    valueDraft: valueEditor.valueDraft,
    setValueDraft: valueEditor.setValueDraft,
    selectedTimelineMarkerTime: clock.selectedTimelineMarkerTime,
    setSelectedTimelineMarkerTime: clock.setSelectedTimelineMarkerTime,
    expandedBindingSectionId: laneEdit.expandedBindingSectionId,
    setExpandedBindingSectionId: laneEdit.setExpandedBindingSectionId,
    selectedLaneSegmentKey: laneEdit.selectedLaneSegmentKey,
    setSelectedLaneSegmentKey: laneEdit.setSelectedLaneSegmentKey,
    selectedRangeAssetId,
    setSelectedRangeAssetId,
    activeLaneEdit: laneEdit.activeLaneEdit,
    activeRangeEdit: rangeEdit.activeRangeEdit,
    displayPlaying: clock.displayPlaying,
    displayFps: clock.displayFps,
    displaySpeed: clock.displaySpeed,
    playbackFps: clock.playbackFps,
    timeDisplayMode: clock.timeDisplayMode,
    displayRate: clock.displayRate,
    clampedDisplayTime: clock.clampedDisplayTime,
    currentDisplayLabel: clock.currentDisplayLabel,
    totalDisplayLabel: clock.totalDisplayLabel,
    playheadInputMode: clock.playheadInputMode,
    playheadInputWidth: clock.playheadInputWidth,
    rulerLabels: clock.rulerLabels,
    markerPositions: clock.markerPositions,
    progressPercent: clock.progressPercent,
    activeBindingValueType: valueEditor.activeBindingValueType,
    activeBindingEditorKind: valueEditor.activeBindingEditorKind,
    activeBindingComponentLabels: valueEditor.activeBindingComponentLabels,
    activeBindingValue: valueEditor.activeBindingValue,
    activeKeyframeInterpolation: valueEditor.activeKeyframeInterpolation,
    activeKeyframeInterpolationOptions:
      valueEditor.activeKeyframeInterpolationOptions,
    activeBindingEnumValues: valueEditor.activeBindingEnumValues,
    activeBindingEnumValue: valueEditor.activeBindingEnumValue,
    recordArmed: valueEditor.recordArmed,
    recordHint: valueEditor.recordHint,
    editorMode: valueEditor.editorMode,
    cameraEditorMode: valueEditor.cameraEditorMode,
    canSetKeyframeValue: valueEditor.canSetKeyframeValue,
    bindingRowSections: laneEdit.bindingRowSections,
    rangeAssets: rangeEdit.rangeAssets,
    hasBindingRowSections: laneEdit.hasBindingRowSections,
    activeRangeAsset: rangeEdit.activeRangeAsset,
    rangeEditDuration: rangeEdit.rangeEditDuration,
    displayedPreviewRange: rangeEdit.displayedPreviewRange,
    displayedWorkRange: rangeEdit.displayedWorkRange,
    selectedLaneSegment: laneEdit.selectedLaneSegment,
    enumValueTriggerLabel: valueEditor.enumValueTriggerLabel,
    boolValueTriggerLabel: valueEditor.boolValueTriggerLabel,
    interpolationTriggerLabel: valueEditor.interpolationTriggerLabel,
    valueEditorDraft: valueEditor.valueEditorDraft,
    valueEditorFieldSet: valueEditor.valueEditorFieldSet,
    valueEditorHasInlineInputs: valueEditor.valueEditorHasInlineInputs,
    valueEditorUsesTextInput: valueEditor.valueEditorUsesTextInput,
    valueEditorUsesColorChannels: valueEditor.valueEditorUsesColorChannels,
    colorEditorHexValue: valueEditor.colorEditorHexValue,
    stepByFrames: clock.stepByFrames,
    requestPlayback: clock.requestPlayback,
    requestFps: clock.requestFps,
    requestSpeed: clock.requestSpeed,
    seekImmediately: clock.seekImmediately,
    seekToDisplayTime: clock.seekToDisplayTime,
    scheduleSliderSeek: clock.scheduleSliderSeek,
    flushSliderSeek: clock.flushSliderSeek,
    setIsDragging: clock.setIsDragging,
    markerDisplayLabel: clock.markerDisplayLabel,
    isTimelineMarkerSelected: clock.isTimelineMarkerSelected,
    seekToTimelineMarker: clock.seekToTimelineMarker,
    updateValueDraftEntry: valueEditor.updateValueDraftEntry,
    commitValueDraft: valueEditor.commitValueDraft,
    cancelValueDraft: valueEditor.cancelValueDraft,
    commitPlayheadInput: clock.commitPlayheadInput,
    cancelPlayheadInput: clock.cancelPlayheadInput,
    commitFpsInput: clock.commitFpsInput,
    cancelFpsInput: clock.cancelFpsInput,
    commitSpeedInput: clock.commitSpeedInput,
    cancelSpeedInput: clock.cancelSpeedInput,
    createOrResetRange: rangeEdit.createOrResetRange,
    clearRange: rangeEdit.clearRange,
    displayedRangeForKind: rangeEdit.displayedRangeForKind,
    handleRangeHandleKeyDown: rangeEdit.handleRangeHandleKeyDown,
    handleLaneSegmentKeyDown: laneEdit.handleLaneSegmentKeyDown,
    handleLaneTrimHandleKeyDown: laneEdit.handleLaneTrimHandleKeyDown,
    beginLaneEdit: laneEdit.beginLaneEdit,
    beginRangeEdit: rangeEdit.beginRangeEdit,
    selectLaneSegment: laneEdit.selectLaneSegment,
    laneSegmentsWithPreview: laneEdit.laneSegmentsWithPreview,
    laneEditResult: laneEdit.laneEditResult,
    formatSegmentTime: rangeEdit.formatSegmentTime,
    formatRangeSummary: rangeEdit.formatRangeSummary,
    setRangeRulerElement: rangeEdit.setRangeRulerElement,
  };
}
