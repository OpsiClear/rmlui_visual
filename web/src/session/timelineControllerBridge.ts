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
    time: createRequiredAccessor(source, (controller) => controller.time, 0),
    playing: createRequiredAccessor(
      source,
      (controller) => controller.playing,
      false,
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
    // A missing member is meaningful: the bar uses it to choose available
    // controls and defaults (notably the display rate falls back to fps).
    get animation() {
      return source()?.animation;
    },
    get displayRate() {
      return source()?.displayRate;
    },
    get timeDisplayMode() {
      return source()?.timeDisplayMode;
    },
    get editorMode() {
      return source()?.editorMode;
    },
    get timeReceiptTimestamp() {
      return source()?.timeReceiptTimestamp;
    },
    get canPlay() {
      return source()?.canPlay;
    },
    get extrapolateTime() {
      return source()?.extrapolateTime;
    },
    get markers() {
      return source()?.markers;
    },
    get activeBindingLabel() {
      return source()?.activeBindingLabel;
    },
    get activeBindingValueType() {
      return source()?.activeBindingValueType;
    },
    get activeBindingEditorKind() {
      return source()?.activeBindingEditorKind;
    },
    get activeBindingComponentLabels() {
      return source()?.activeBindingComponentLabels;
    },
    get activeBindingValue() {
      return source()?.activeBindingValue;
    },
    get activeKeyframeInterpolation() {
      return source()?.activeKeyframeInterpolation;
    },
    get activeKeyframeInterpolationOptions() {
      return source()?.activeKeyframeInterpolationOptions;
    },
    get activeBindingEnumValues() {
      return source()?.activeBindingEnumValues;
    },
    get activeBindingEnumValue() {
      return source()?.activeBindingEnumValue;
    },
    get recordArmed() {
      return source()?.recordArmed;
    },
    get recordHint() {
      return source()?.recordHint;
    },
    get canSetKeyframeValue() {
      return source()?.canSetKeyframeValue;
    },
    get bindingOptions() {
      return source()?.bindingOptions;
    },
    get bindingSections() {
      return source()?.bindingSections;
    },
    get bindingRowSections() {
      return source()?.bindingRowSections;
    },
    get rangeAssets() {
      return source()?.rangeAssets;
    },
    get selectedBindingOptionId() {
      return source()?.selectedBindingOptionId;
    },
    get canAddKey() {
      return source()?.canAddKey;
    },
    get canDeleteKey() {
      return source()?.canDeleteKey;
    },
    get canOverwriteKey() {
      return source()?.canOverwriteKey;
    },
    get jumpToPreviousMarker() {
      return source()?.jumpToPreviousMarker;
    },
    get jumpToNextMarker() {
      return source()?.jumpToNextMarker;
    },
    get jumpToPreviousBindingMarker() {
      return source()?.jumpToPreviousBindingMarker;
    },
    get jumpToNextBindingMarker() {
      return source()?.jumpToNextBindingMarker;
    },
    get selectSceneTimeTarget() {
      return source()?.selectSceneTimeTarget;
    },
    get selectBindingOption() {
      return source()?.selectBindingOption;
    },
    get toggleRecordArmed() {
      return source()?.toggleRecordArmed;
    },
    get addBindingKey() {
      return source()?.addBindingKey;
    },
    get addKey() {
      return source()?.addKey;
    },
    get deleteBindingKey() {
      return source()?.deleteBindingKey;
    },
    get deleteKey() {
      return source()?.deleteKey;
    },
    get setKeyframeValue() {
      return source()?.setKeyframeValue;
    },
    get setKeyframeInterpolation() {
      return source()?.setKeyframeInterpolation;
    },
    get deleteLaneSegment() {
      return source()?.deleteLaneSegment;
    },
    get createLaneSection() {
      return source()?.createLaneSection;
    },
    get duplicateLaneSegment() {
      return source()?.duplicateLaneSegment;
    },
    get splitLaneSegment() {
      return source()?.splitLaneSegment;
    },
    get updateLaneSegment() {
      return source()?.updateLaneSegment;
    },
    get setSequenceRange() {
      return source()?.setSequenceRange;
    },
    get clearSequenceRange() {
      return source()?.clearSequenceRange;
    },
    get overwriteBindingKey() {
      return source()?.overwriteBindingKey;
    },
    get overwriteKey() {
      return source()?.overwriteKey;
    },
    get toggleLoop() {
      return source()?.toggleLoop;
    },
    get setFps() {
      return source()?.setFps;
    },
    get setSpeed() {
      return source()?.setSpeed;
    },
  };

  return () => (source() === null ? null : stableController);
}
