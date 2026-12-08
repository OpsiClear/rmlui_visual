import type { Accessor } from "solid-js";

import type { TimelineController } from "./timelineTypes.ts";

function createRequiredAccessor<T>(
  source: Accessor<TimelineController | null>,
  read: (controller: TimelineController) => Accessor<T>,
  fallback: T,
): Accessor<T> {
  return () => {
    const controller = source();
    return controller ? read(controller)() : fallback;
  };
}

function createOptionalAccessor<T>(
  source: Accessor<TimelineController | null>,
  read: (controller: TimelineController) => Accessor<T> | undefined,
  fallback: T,
): Accessor<T> {
  return () => {
    const controller = source();
    const accessor = controller ? read(controller) : undefined;
    return accessor ? accessor() : fallback;
  };
}

function createRequiredAction<Args extends unknown[]>(
  source: Accessor<TimelineController | null>,
  read: (controller: TimelineController) => (...args: Args) => void,
): (...args: Args) => void {
  return (...args) => {
    const controller = source();
    if (!controller) {
      return;
    }
    read(controller)(...args);
  };
}

function createOptionalAction<Args extends unknown[]>(
  source: Accessor<TimelineController | null>,
  read: (
    controller: TimelineController,
  ) => ((...args: Args) => void) | undefined,
): (...args: Args) => void {
  return (...args) => {
    const controller = source();
    const action = controller ? read(controller) : undefined;
    action?.(...args);
  };
}

export function createTimelineControllerBridge(
  source: Accessor<TimelineController | null>,
): Accessor<TimelineController | null> {
  const stableController: TimelineController = {
    duration: createRequiredAccessor(
      source,
      (controller) => controller.duration,
      0,
    ),
    fps: createRequiredAccessor(source, (controller) => controller.fps, 1),
    displayRate: createOptionalAccessor(
      source,
      (controller) => controller.displayRate,
      1,
    ),
    timeDisplayMode: createOptionalAccessor(
      source,
      (controller) => controller.timeDisplayMode,
      "frames",
    ),
    loop: createRequiredAccessor(
      source,
      (controller) => controller.loop,
      false,
    ),
    speed: createRequiredAccessor(source, (controller) => controller.speed, 1),
    visible: createRequiredAccessor(
      source,
      (controller) => controller.visible,
      false,
    ),
    editorMode: createOptionalAccessor(
      source,
      (controller) => controller.editorMode,
      "advanced",
    ),
    time: createRequiredAccessor(source, (controller) => controller.time, 0),
    timeReceiptTimestamp: createOptionalAccessor(
      source,
      (controller) => controller.timeReceiptTimestamp,
      0,
    ),
    playing: createRequiredAccessor(
      source,
      (controller) => controller.playing,
      false,
    ),
    extrapolateTime: createOptionalAccessor(
      source,
      (controller) => controller.extrapolateTime,
      false,
    ),
    markers: createOptionalAccessor(
      source,
      (controller) => controller.markers,
      [],
    ),
    activeBindingLabel: createOptionalAccessor(
      source,
      (controller) => controller.activeBindingLabel,
      null,
    ),
    activeBindingValueType: createOptionalAccessor(
      source,
      (controller) => controller.activeBindingValueType,
      null,
    ),
    activeBindingEditorKind: createOptionalAccessor(
      source,
      (controller) => controller.activeBindingEditorKind,
      null,
    ),
    activeBindingComponentLabels: createOptionalAccessor(
      source,
      (controller) => controller.activeBindingComponentLabels,
      null,
    ),
    activeBindingValue: createOptionalAccessor(
      source,
      (controller) => controller.activeBindingValue,
      null,
    ),
    activeKeyframeInterpolation: createOptionalAccessor(
      source,
      (controller) => controller.activeKeyframeInterpolation,
      null,
    ),
    activeKeyframeInterpolationOptions: createOptionalAccessor(
      source,
      (controller) => controller.activeKeyframeInterpolationOptions,
      [],
    ),
    activeBindingEnumValues: createOptionalAccessor(
      source,
      (controller) => controller.activeBindingEnumValues,
      null,
    ),
    activeBindingEnumValue: createOptionalAccessor(
      source,
      (controller) => controller.activeBindingEnumValue,
      null,
    ),
    recordArmed: createOptionalAccessor(
      source,
      (controller) => controller.recordArmed,
      false,
    ),
    recordHint: createOptionalAccessor(
      source,
      (controller) => controller.recordHint,
      null,
    ),
    canSetKeyframeValue: createOptionalAccessor(
      source,
      (controller) => controller.canSetKeyframeValue,
      false,
    ),
    bindingOptions: createOptionalAccessor(
      source,
      (controller) => controller.bindingOptions,
      [],
    ),
    bindingSections: createOptionalAccessor(
      source,
      (controller) => controller.bindingSections,
      [],
    ),
    bindingRowSections: createOptionalAccessor(
      source,
      (controller) => controller.bindingRowSections,
      [],
    ),
    rangeAssets: createOptionalAccessor(
      source,
      (controller) => controller.rangeAssets,
      [],
    ),
    selectedBindingOptionId: createOptionalAccessor(
      source,
      (controller) => controller.selectedBindingOptionId,
      null,
    ),
    canAddKey: createOptionalAccessor(
      source,
      (controller) => controller.canAddKey,
      false,
    ),
    canDeleteKey: createOptionalAccessor(
      source,
      (controller) => controller.canDeleteKey,
      false,
    ),
    canOverwriteKey: createOptionalAccessor(
      source,
      (controller) => controller.canOverwriteKey,
      false,
    ),
    jumpToPreviousMarker: createOptionalAction(
      source,
      (controller) => controller.jumpToPreviousMarker,
    ),
    jumpToNextMarker: createOptionalAction(
      source,
      (controller) => controller.jumpToNextMarker,
    ),
    jumpToPreviousBindingMarker: createOptionalAction(
      source,
      (controller) => controller.jumpToPreviousBindingMarker,
    ),
    jumpToNextBindingMarker: createOptionalAction(
      source,
      (controller) => controller.jumpToNextBindingMarker,
    ),
    selectSceneTimeTarget: createOptionalAction(
      source,
      (controller) => controller.selectSceneTimeTarget,
    ),
    selectBindingOption: createOptionalAction(
      source,
      (controller) => controller.selectBindingOption,
    ),
    toggleRecordArmed: createOptionalAction(
      source,
      (controller) => controller.toggleRecordArmed,
    ),
    addBindingKey: createOptionalAction(
      source,
      (controller) => controller.addBindingKey,
    ),
    addKey: createOptionalAction(source, (controller) => controller.addKey),
    deleteBindingKey: createOptionalAction(
      source,
      (controller) => controller.deleteBindingKey,
    ),
    deleteKey: createOptionalAction(
      source,
      (controller) => controller.deleteKey,
    ),
    setKeyframeValue: createOptionalAction(
      source,
      (controller) => controller.setKeyframeValue,
    ),
    setKeyframeInterpolation: createOptionalAction(
      source,
      (controller) => controller.setKeyframeInterpolation,
    ),
    deleteLaneSegment: createOptionalAction(
      source,
      (controller) => controller.deleteLaneSegment,
    ),
    createLaneSection: createOptionalAction(
      source,
      (controller) => controller.createLaneSection,
    ),
    duplicateLaneSegment: createOptionalAction(
      source,
      (controller) => controller.duplicateLaneSegment,
    ),
    splitLaneSegment: createOptionalAction(
      source,
      (controller) => controller.splitLaneSegment,
    ),
    updateLaneSegment: createOptionalAction(
      source,
      (controller) => controller.updateLaneSegment,
    ),
    setSequenceRange: createOptionalAction(
      source,
      (controller) => controller.setSequenceRange,
    ),
    clearSequenceRange: createOptionalAction(
      source,
      (controller) => controller.clearSequenceRange,
    ),
    overwriteBindingKey: createOptionalAction(
      source,
      (controller) => controller.overwriteBindingKey,
    ),
    overwriteKey: createOptionalAction(
      source,
      (controller) => controller.overwriteKey,
    ),
    play: createRequiredAction(source, (controller) => controller.play),
    pause: createRequiredAction(source, (controller) => controller.pause),
    seek: createRequiredAction(source, (controller) => controller.seek),
    stepForward: createRequiredAction(
      source,
      (controller) => controller.stepForward,
    ),
    stepBackward: createRequiredAction(
      source,
      (controller) => controller.stepBackward,
    ),
    setFps: createRequiredAction(source, (controller) => controller.setFps),
    setSpeed: createRequiredAction(source, (controller) => controller.setSpeed),
  };

  return () => (source() === null ? null : stableController);
}
