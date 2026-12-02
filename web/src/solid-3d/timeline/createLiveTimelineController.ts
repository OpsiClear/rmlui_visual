import { type Accessor, createEffect, createMemo, type Setter } from "solid-js";
import * as THREE from "three";

import type { ViewerContextValue } from "../../context/ViewerContext.tsx";
import type {
  AnimationCameraBundle,
  AnimationDocument,
  AnimationSequenceAsset,
} from "../../stores/animationStore.ts";
import type {
  AnimationSetKeyframeInterpolationMessage,
  AnimationSetKeyframeMessage,
  Message,
} from "../../WebsocketMessages.ts";
import { computeT_threeworld_world } from "../../SolidWorldTransformUtils.ts";
import {
  collectCameraAuthoringMenuSections,
  collectCameraAuthoringRowSections,
} from "../cameraAuthoringMenu.ts";
import {
  collectTimelineBindingOptions,
  findTimelineBindingOption,
} from "./timelineBindingOptions.ts";
import { resolveTimelineDisplaySettings } from "./timelineDisplaySettings.ts";
import {
  canSetTimelineKeyframeValue,
  timelineRecordModeHint,
} from "./timelineRecordMode.ts";
import {
  collectBindingMarkers,
  collectCameraBundleMarkers,
  findBindingKeyframeAtTime,
  findNextTimelineMarker,
  findPreviousTimelineMarker,
  hasTimelineMarkerAtTime,
} from "./timelineMarkers.ts";
import type {
  TimelineController,
  TimelineLaneCreateTarget,
  TimelineLaneSegment,
  TimelineLaneSegmentUpdate,
} from "./TimelineBar.tsx";
import { interpolationOptionsForSpec } from "./timelineValueEditor.ts";

type AnimationCameraOutputTrack =
  AnimationSequenceAsset["camera_output_tracks"][number];

interface CameraTimelineTarget {
  asset: AnimationSequenceAsset;
  outputTrack: AnimationCameraOutputTrack;
  cameraBundle: AnimationCameraBundle;
}

interface CameraTimelinePoseSnapshot {
  camera_position: [number, number, number];
  camera_wxyz: [number, number, number, number];
  camera_fov: number;
}

const R_THREECAM_CAM = new THREE.Quaternion().setFromEuler(
  new THREE.Euler(Math.PI, 0.0, 0.0),
);

function uniqueValues<T>(values: readonly T[]): T[] {
  return [...new Set(values)];
}

function resolveCameraTimelineTarget(options: {
  activeSceneId: string;
  document: AnimationDocument | undefined;
  sequenceAssets: readonly AnimationSequenceAsset[];
  cameraBundles: readonly AnimationCameraBundle[];
}): CameraTimelineTarget | null {
  const assetsById = new Map(
    options.sequenceAssets.map((asset) => [asset.id, asset]),
  );
  const cameraBundleById = new Map(
    options.cameraBundles.map((bundle) => [bundle.id, bundle]),
  );
  const instanceAssetIds = uniqueValues(
    (options.document?.sequence_instances ?? [])
      .filter((instance) =>
        instance.scene_id === options.activeSceneId && instance.enabled
      )
      .map((instance) => instance.asset_id),
  );
  const candidateAssets =
    (instanceAssetIds.length > 0
      ? instanceAssetIds.map((assetId) => assetsById.get(assetId))
      : options.sequenceAssets).filter(
        (asset): asset is AnimationSequenceAsset =>
          asset !== undefined && asset.camera_output_tracks.length === 1,
      );

  if (candidateAssets.length !== 1) {
    return null;
  }
  const asset = candidateAssets[0];
  const outputTrack = asset.camera_output_tracks[0];
  if (outputTrack === undefined || outputTrack.output_kind !== "viewport") {
    return null;
  }

  const sectionBundleIds = uniqueValues(
    outputTrack.sections.map((section) => section.camera_bundle_id),
  );
  const cameraBundle = sectionBundleIds.length === 1
    ? cameraBundleById.get(sectionBundleIds[0]) ?? null
    : outputTrack.sections.length === 0 && options.cameraBundles.length === 1
    ? options.cameraBundles[0]
    : null;
  if (
    cameraBundle === null ||
    cameraBundle.output_kind !== outputTrack.output_kind
  ) {
    return null;
  }

  return {
    asset,
    outputTrack,
    cameraBundle,
  };
}

type LiveTimelineControllerViewer = Pick<
  ViewerContextValue,
  | "animationEditorStore"
  | "animationStore"
  | "mutable"
  | "messageSource"
  | "sceneManager"
  | "sceneTreeStore"
  | "timelineStore"
  | "websocketConnected"
>;

function snapshotViewportCameraPose(
  viewer: Pick<ViewerContextValue, "mutable" | "sceneTreeStore">,
): CameraTimelinePoseSnapshot | null {
  const camera = viewer.mutable.viewport.camera;
  if (camera === null) {
    return null;
  }

  const T_world_threeworld = computeT_threeworld_world(viewer).clone().invert();
  const T_threeworld_threecam = new THREE.Matrix4()
    .makeRotationFromQuaternion(camera.quaternion)
    .setPosition(camera.position);
  const T_threecam_camera = new THREE.Matrix4().makeRotationFromQuaternion(
    R_THREECAM_CAM,
  );
  const T_world_camera = T_world_threeworld
    .multiply(T_threeworld_threecam)
    .multiply(T_threecam_camera);
  const position = new THREE.Vector3();
  const orientation = new THREE.Quaternion();
  const scale = new THREE.Vector3();
  T_world_camera.decompose(position, orientation, scale);

  return {
    camera_position: [position.x, position.y, position.z],
    camera_wxyz: [
      orientation.w,
      orientation.x,
      orientation.y,
      orientation.z,
    ],
    camera_fov: (camera.fov * Math.PI) / 180.0,
  };
}

interface CreateLiveTimelineControllerOptions {
  viewer: LiveTimelineControllerViewer;
  sendMessage: (message: Message) => void;
  timelineRecordArmed: Accessor<boolean>;
  setTimelineRecordArmed: Setter<boolean>;
}

export function createLiveTimelineController(
  options: CreateLiveTimelineControllerOptions,
): Accessor<TimelineController | null> {
  const {
    viewer,
    sendMessage,
    timelineRecordArmed,
    setTimelineRecordArmed,
  } = options;
  let previousRecordScope: string | null = null;
  const disarmRecordMode = () => {
    if (timelineRecordArmed()) {
      setTimelineRecordArmed(false);
    }
  };

  createEffect(() => {
    const activeBinding = viewer.animationEditorStore.state.activeBinding;
    const timelineConfigured = viewer.timelineStore.state.configured;
    const connected = viewer.websocketConnected();
    const scope = timelineConfigured && connected
      ? activeBinding === null
        ? [
          viewer.sceneManager.activeSceneId(),
          "scene",
          "",
          "time",
        ].join("|")
        : [
          activeBinding.sceneId,
          activeBinding.ownerKind,
          activeBinding.targetRef,
          activeBinding.propertyId,
        ].join("|")
      : null;

    if (
      previousRecordScope !== null &&
      scope !== previousRecordScope &&
      timelineRecordArmed()
    ) {
      setTimelineRecordArmed(false);
    }
    previousRecordScope = scope;
  });

  return createMemo<TimelineController | null>(() => {
    if (viewer.messageSource !== "websocket" || !viewer.websocketConnected()) {
      return null;
    }

    const timelineState = viewer.timelineStore.state;
    if (!timelineState.configured) {
      return null;
    }

    const sendTimelineMessage = (message: Message) => {
      sendMessage(message);
    };
    const createDefaultActiveBinding = () => ({
      sceneId: viewer.sceneManager.activeSceneId(),
      ownerKind: "scene" as const,
      targetRef: "",
      propertyId: "time",
    });
    const readActiveBinding = () =>
      viewer.animationEditorStore.state.activeBinding ??
        createDefaultActiveBinding();
    const readServerTime = () => viewer.timelineStore.state.playback.serverTime;
    const readTimelineConfig = () => viewer.timelineStore.state.config;
    const readAnimationDocument = (
      binding = readActiveBinding(),
    ) => viewer.animationStore.state.documentsBySceneId[binding.sceneId];
    const readCameraTimelineTarget = () => {
      const activeSceneId = viewer.sceneManager.activeSceneId();
      return resolveCameraTimelineTarget({
        activeSceneId,
        document: viewer.animationStore.state.documentsBySceneId[activeSceneId],
        sequenceAssets: viewer.animationStore.state.sequenceAssets,
        cameraBundles: viewer.animationStore.state.cameraBundles,
      });
    };
    const readActiveSpec = (binding = readActiveBinding()) =>
      viewer.animationStore.state.registry.find((spec) =>
        spec.owner_kind === binding.ownerKind &&
        spec.property_id === binding.propertyId
      );
    const readBindingMarkers = (binding = readActiveBinding()) =>
      collectBindingMarkers(readAnimationDocument(binding), binding);
    const readHasExactBindingKey = (binding = readActiveBinding()) =>
      hasTimelineMarkerAtTime(readBindingMarkers(binding), readServerTime());
    const editorMode = timelineState.config.editorMode;
    const activeBinding = readActiveBinding();
    const animationDocument = viewer.animationStore.state.documentsBySceneId[
      activeBinding.sceneId
    ];
    const activeSpec = viewer.animationStore.state.registry.find((spec) =>
      spec.owner_kind === activeBinding.ownerKind &&
      spec.property_id === activeBinding.propertyId
    );
    const currentSceneNodeTarget = activeBinding.ownerKind === "scene_node"
      ? {
        sceneId: activeBinding.sceneId,
        targetRef: activeBinding.targetRef,
      }
      : viewer.animationEditorStore.state.sceneNodeTarget;
    const sceneNodeMessageType = currentSceneNodeTarget === null
      ? null
      : viewer.sceneManager.getScene(currentSceneNodeTarget.sceneId)?.store
        .domainState[currentSceneNodeTarget.targetRef]?.message.type ?? null;
    const bindingOptions = collectTimelineBindingOptions(
      viewer.animationStore.state.registry,
      viewer.sceneManager.activeSceneId(),
      viewer.animationEditorStore.state.activeBinding,
      viewer.animationEditorStore.state.sceneNodeTarget,
      sceneNodeMessageType,
    );
    const bindingSections = collectCameraAuthoringMenuSections({
      registry: viewer.animationStore.state.registry,
      activeSceneId: viewer.sceneManager.activeSceneId(),
      activeBinding: viewer.animationEditorStore.state.activeBinding,
      sceneNodeTarget: viewer.animationEditorStore.state.sceneNodeTarget,
      sceneNodeMessageType,
      sequenceAssets: viewer.animationStore.state.sequenceAssets,
      cameraBundles: viewer.animationStore.state.cameraBundles,
    });
    const bindingRowSections = collectCameraAuthoringRowSections({
      registry: viewer.animationStore.state.registry,
      activeSceneId: viewer.sceneManager.activeSceneId(),
      activeBinding: viewer.animationEditorStore.state.activeBinding,
      sceneNodeTarget: viewer.animationEditorStore.state.sceneNodeTarget,
      sceneNodeMessageType,
      sequenceAssets: viewer.animationStore.state.sequenceAssets,
      cameraBundles: viewer.animationStore.state.cameraBundles,
      document: animationDocument,
      currentTime: timelineState.playback.serverTime,
    });
    const rowMarkerById = new Map(
      bindingRowSections.flatMap((section) =>
        section.items.map((item) => [item.id, item.markers] as const)
      ),
    );
    const bindingOptionById = new Map(
      bindingOptions.map((option) => [option.id, option]),
    );
    const activeBindingOption = findTimelineBindingOption(
      bindingOptions,
      activeBinding,
    );
    const bindingMarkers = collectBindingMarkers(
      animationDocument,
      activeBinding,
    );
    const cameraTarget = readCameraTimelineTarget();
    const cameraMarkers = collectCameraBundleMarkers(
      viewer.animationStore.state.sequenceAssets,
      cameraTarget?.cameraBundle ?? null,
    );
    const exactBindingKeyframe = findBindingKeyframeAtTime(
      animationDocument,
      activeBinding,
      timelineState.playback.serverTime,
    );
    const hasExactBindingKey = hasTimelineMarkerAtTime(
      bindingMarkers,
      timelineState.playback.serverTime,
    );
    const hasExactCameraKey = hasTimelineMarkerAtTime(
      cameraMarkers,
      timelineState.playback.serverTime,
    );
    const canCaptureKeyframes = activeSpec?.implemented === true &&
      activeSpec.capture_supported === true;
    const activeBindingValueType = activeSpec?.value_type ?? null;
    const activeBindingEditorKind = activeSpec?.editor_kind ?? null;
    const activeBindingComponentLabels = activeSpec?.component_labels ?? null;
    const activeBindingValue = exactBindingKeyframe?.value ?? null;
    const activeBindingInterpolation = hasExactBindingKey && activeSpec
      ? exactBindingKeyframe?.interpolation ?? activeSpec.default_interpolation
      : null;
    const canSetKeyframeValue = canSetTimelineKeyframeValue({
      implemented: activeSpec?.implemented === true,
      hasExactKeyframe: hasExactBindingKey,
      recordArmed: timelineRecordArmed(),
    });
    const recordHint = timelineRecordModeHint({
      implemented: activeSpec?.implemented === true,
      hasExactKeyframe: hasExactBindingKey,
      recordArmed: timelineRecordArmed(),
    });
    const activeBindingInterpolationOptions = interpolationOptionsForSpec(
      activeSpec ?? null,
    );
    const activeBindingEnumValues = activeBindingEditorKind === "enum"
      ? activeSpec?.enum_values ?? null
      : null;
    const activeBindingEnumValue = typeof activeBindingValue === "string"
      ? activeBindingValue
      : null;
    const activeBindingLabel = activeBinding.ownerKind === "scene"
      ? activeSpec?.display_name ?? activeBinding.propertyId
      : `${activeBinding.targetRef} \u00b7 ${
        activeSpec?.display_name ?? activeBinding.propertyId
      }`;
    const captureKeyframe = (mode: "add" | "overwrite") => {
      const binding = readActiveBinding();
      sendTimelineMessage({
        type: "AnimationCaptureKeyframeMessage",
        scene_id: binding.sceneId,
        owner_kind: binding.ownerKind,
        target_ref: binding.targetRef,
        property_id: binding.propertyId,
        time: readServerTime(),
        mode,
      } as Message);
    };
    const selectBindingById = (id: string) => {
      const option = bindingOptionById.get(id);
      if (!option) {
        return null;
      }
      viewer.animationEditorStore.actions.setActiveBinding(option.binding);
      disarmRecordMode();
      return option;
    };
    const captureKeyframeForBinding = (
      id: string,
      mode: "add" | "overwrite",
    ) => {
      const option = selectBindingById(id);
      if (!option || !option.implemented || !option.captureSupported) {
        return;
      }
      const markers = collectBindingMarkers(
        readAnimationDocument(option.binding),
        option.binding,
      );
      const serverTime = readServerTime();
      const hasExactKey = hasTimelineMarkerAtTime(
        markers,
        serverTime,
      );
      if (
        (mode === "add" && hasExactKey) ||
        (mode === "overwrite" && !hasExactKey)
      ) {
        return;
      }
      sendTimelineMessage({
        type: "AnimationCaptureKeyframeMessage",
        scene_id: option.binding.sceneId,
        owner_kind: option.binding.ownerKind,
        target_ref: option.binding.targetRef,
        property_id: option.binding.propertyId,
        time: serverTime,
        mode,
      } as Message);
    };
    const deleteKeyframe = () => {
      const binding = readActiveBinding();
      sendTimelineMessage({
        type: "AnimationDeleteKeyframeMessage",
        scene_id: binding.sceneId,
        owner_kind: binding.ownerKind,
        target_ref: binding.targetRef,
        property_id: binding.propertyId,
        time: readServerTime(),
      } as Message);
    };
    const captureCameraBundleKey = () => {
      const target = readCameraTimelineTarget();
      if (target === null) {
        return;
      }
      const pose = snapshotViewportCameraPose(viewer);
      if (pose === null) {
        return;
      }
      const markers = collectCameraBundleMarkers(
        viewer.animationStore.state.sequenceAssets,
        target.cameraBundle,
      );
      sendTimelineMessage({
        type: "AnimationCaptureCameraBundleKeyMessage",
        scene_id: viewer.sceneManager.activeSceneId(),
        camera_bundle_id: target.cameraBundle.id,
        time: readServerTime(),
        mode: hasTimelineMarkerAtTime(markers, readServerTime())
          ? "overwrite"
          : "add",
        ensure_output_asset_id: target.asset.id,
        ensure_output_track_id: target.outputTrack.id,
        ...pose,
      } as Message);
    };
    const deleteCameraBundleKey = () => {
      const target = readCameraTimelineTarget();
      if (target === null) {
        return;
      }
      const markers = collectCameraBundleMarkers(
        viewer.animationStore.state.sequenceAssets,
        target.cameraBundle,
      );
      if (!hasTimelineMarkerAtTime(markers, readServerTime())) {
        return;
      }
      sendTimelineMessage({
        type: "AnimationDeleteCameraBundleKeyMessage",
        scene_id: viewer.sceneManager.activeSceneId(),
        camera_bundle_id: target.cameraBundle.id,
        time: readServerTime(),
      } as Message);
    };
    const deleteKeyframeForBinding = (id: string) => {
      const option = selectBindingById(id);
      if (!option) {
        return;
      }
      const markers = collectBindingMarkers(
        readAnimationDocument(option.binding),
        option.binding,
      );
      const serverTime = readServerTime();
      if (
        !hasTimelineMarkerAtTime(markers, serverTime)
      ) {
        return;
      }
      sendTimelineMessage({
        type: "AnimationDeleteKeyframeMessage",
        scene_id: option.binding.sceneId,
        owner_kind: option.binding.ownerKind,
        target_ref: option.binding.targetRef,
        property_id: option.binding.propertyId,
        time: serverTime,
      } as Message);
    };
    const jumpToBindingMarker = (
      id: string,
      direction: "previous" | "next",
    ) => {
      const option = selectBindingById(id);
      const serverTime = readServerTime();
      const markers = option
        ? collectBindingMarkers(
          readAnimationDocument(option.binding),
          option.binding,
        )
        : rowMarkerById.get(id) ?? [];
      const marker = direction === "previous"
        ? findPreviousTimelineMarker(markers, serverTime)
        : findNextTimelineMarker(markers, serverTime);
      if (marker === null) {
        return;
      }
      sendTimelineMessage({
        type: "TimelineSeekMessage",
        time: marker,
      } as Message);
    };
    const sendSetKeyframeValue = (
      value: AnimationSetKeyframeMessage["value"],
    ) => {
      const binding = readActiveBinding();
      sendTimelineMessage({
        type: "AnimationSetKeyframeMessage",
        scene_id: binding.sceneId,
        owner_kind: binding.ownerKind,
        target_ref: binding.targetRef,
        property_id: binding.propertyId,
        time: readServerTime(),
        value,
      } as Message);
    };
    const sendSetKeyframeInterpolation = (
      interpolation: AnimationSetKeyframeInterpolationMessage["interpolation"],
    ) => {
      const binding = readActiveBinding();
      sendTimelineMessage({
        type: "AnimationSetKeyframeInterpolationMessage",
        scene_id: binding.sceneId,
        owner_kind: binding.ownerKind,
        target_ref: binding.targetRef,
        property_id: binding.propertyId,
        time: readServerTime(),
        interpolation,
      } as Message);
    };
    const updateLaneSegment = (
      segment: TimelineLaneSegment,
      update: TimelineLaneSegmentUpdate,
    ) => {
      if (
        update.cameraBundleId === undefined &&
        update.sequenceStartTime === undefined &&
        update.sequenceEndTime === undefined &&
        update.sourceStartTime === undefined &&
        update.sourceEndTime === undefined &&
        update.enabled === undefined
      ) {
        return;
      }

      const baseMessage = {
        asset_id: segment.assetId,
        track_id: segment.trackId,
        section_id: segment.sectionId,
        sequence_start_time: update.sequenceStartTime,
        sequence_end_time: update.sequenceEndTime,
        source_start_time: update.sourceStartTime,
        source_end_time: update.sourceEndTime,
        enabled: update.enabled,
      };
      sendTimelineMessage({
        type: segment.kind === "sequence_section"
          ? "AnimationUpdateSequenceSectionMessage"
          : "AnimationUpdateCameraOutputSectionMessage",
        ...baseMessage,
        ...(segment.kind === "camera_output_section" &&
            update.cameraBundleId !== undefined
          ? { camera_bundle_id: update.cameraBundleId }
          : {}),
      } as Message);
    };
    const createLaneSection = (target: TimelineLaneCreateTarget) => {
      if (target.kind === "sequence_track") {
        const binding = readActiveBinding();
        sendTimelineMessage({
          type: "AnimationCreateSequenceSectionMessage",
          scene_id: binding.sceneId,
          asset_id: target.assetId,
          track_id: target.trackId,
          sequence_start_time: readServerTime(),
        } as Message);
        return;
      }
      sendTimelineMessage({
        type: "AnimationCreateCameraOutputSectionMessage",
        asset_id: target.assetId,
        track_id: target.trackId,
        camera_bundle_id: target.cameraBundleId,
        sequence_start_time: readServerTime(),
        sequence_end_time: readServerTime() + target.sequenceDuration,
        source_start_time: target.sourceStartTime,
        source_end_time: target.sourceEndTime,
      } as Message);
    };
    const duplicateLaneSegment = (segment: TimelineLaneSegment) => {
      if (segment.kind !== "sequence_section") {
        return;
      }
      sendTimelineMessage({
        type: "AnimationDuplicateSequenceSectionMessage",
        asset_id: segment.assetId,
        track_id: segment.trackId,
        section_id: segment.sectionId,
      } as Message);
    };
    const splitLaneSegment = (segment: TimelineLaneSegment) => {
      if (segment.kind !== "sequence_section") {
        return;
      }
      sendTimelineMessage({
        type: "AnimationSplitSequenceSectionMessage",
        asset_id: segment.assetId,
        track_id: segment.trackId,
        section_id: segment.sectionId,
        sequence_time: readServerTime(),
      } as Message);
    };
    const deleteLaneSegment = (segment: TimelineLaneSegment) => {
      sendTimelineMessage({
        type: segment.kind === "sequence_section"
          ? "AnimationDeleteSequenceSectionMessage"
          : "AnimationDeleteCameraOutputSectionMessage",
        asset_id: segment.assetId,
        track_id: segment.trackId,
        section_id: segment.sectionId,
      } as Message);
    };
    const activeBindingText = activeBindingOption?.chipLabel ??
      (activeBinding.ownerKind === "scene"
        ? activeSpec?.display_name ?? activeBinding.propertyId
        : activeBinding.ownerKind === "scene_node"
        ? `${activeBinding.targetRef} | ${
          activeSpec?.display_name ?? activeBinding.propertyId
        }`
        : `Viewport | ${activeSpec?.display_name ?? activeBinding.propertyId}`);
    const { mode: timeDisplayMode, rate: displayRate } =
      resolveTimelineDisplaySettings({
        activeBinding,
        activeSpec: activeSpec ?? null,
        animationDocument,
        sequenceAssets: viewer.animationStore.state.sequenceAssets,
        fallbackFps: timelineState.config.fps,
      });
    const rangeAssets = viewer.animationStore.state.sequenceAssets.map((
      asset,
    ) => ({
      assetId: asset.id,
      label: asset.name,
      duration: asset.duration,
      previewRange: asset.preview_range === null ? null : {
        startTime: asset.preview_range.start_time,
        endTime: asset.preview_range.end_time,
      },
      workRange: asset.work_range === null ? null : {
        startTime: asset.work_range.start_time,
        endTime: asset.work_range.end_time,
      },
    }));
    const seekByFrameDelta = (delta: number) => {
      const config = readTimelineConfig();
      const timelineFps = Math.max(displayRate, 1);
      const timelineFrameCount = Math.max(
        1,
        Math.ceil(config.duration * timelineFps),
      );
      const maxTimelineFrameIndex = Math.max(0, timelineFrameCount - 1);
      const currentTimelineFrameIndex = Math.min(
        maxTimelineFrameIndex,
        Math.max(
          0,
          Math.floor(
            Math.min(
              Math.max(readServerTime(), 0),
              config.duration,
            ) * timelineFps,
          ),
        ),
      );
      let nextFrameIndex = currentTimelineFrameIndex + delta;
      if (config.loop) {
        nextFrameIndex = ((nextFrameIndex % timelineFrameCount) +
          timelineFrameCount) % timelineFrameCount;
      } else {
        nextFrameIndex = Math.min(
          maxTimelineFrameIndex,
          Math.max(0, nextFrameIndex),
        );
      }
      sendTimelineMessage({
        type: "TimelineSeekMessage",
        time: nextFrameIndex / timelineFps,
      } as Message);
    };
    const setSequenceRange = (
      assetId: string,
      kind: "preview" | "work",
      startTime: number,
      endTime: number,
    ) => {
      sendTimelineMessage({
        type: "AnimationSetSequenceRangeMessage",
        asset_id: assetId,
        range_kind: kind,
        start_time: startTime,
        end_time: endTime,
      } as Message);
    };
    const clearSequenceRange = (
      assetId: string,
      kind: "preview" | "work",
    ) => {
      sendTimelineMessage({
        type: "AnimationClearSequenceRangeMessage",
        asset_id: assetId,
        range_kind: kind,
      } as Message);
    };

    return {
      duration: () => timelineState.config.duration,
      fps: () => timelineState.config.fps,
      displayRate: () => displayRate,
      timeDisplayMode: () => timeDisplayMode,
      loop: () => timelineState.config.loop,
      speed: () => timelineState.playback.serverSpeed,
      visible: () => timelineState.config.visible,
      editorMode: () => editorMode,
      time: () => timelineState.playback.serverTime,
      timeReceiptTimestamp: () => timelineState.playback.receiptTimestamp,
      playing: () => timelineState.playback.playing,
      extrapolateTime: () => true,
      markers: () => editorMode === "camera" ? cameraMarkers : bindingMarkers,
      activeBindingLabel: () =>
        editorMode === "camera"
          ? cameraTarget?.cameraBundle.name ?? null
          : activeBindingText,
      activeBindingValueType: () => activeBindingValueType,
      activeBindingEditorKind: () => activeBindingEditorKind,
      activeBindingComponentLabels: () => activeBindingComponentLabels,
      activeBindingValue: () => activeBindingValue,
      activeKeyframeInterpolation: () => activeBindingInterpolation,
      activeKeyframeInterpolationOptions: () =>
        activeBindingInterpolationOptions,
      activeBindingEnumValues: () => activeBindingEnumValues,
      activeBindingEnumValue: () => activeBindingEnumValue,
      recordArmed: timelineRecordArmed,
      recordHint: () => recordHint,
      canSetKeyframeValue: () => canSetKeyframeValue,
      bindingSections: () =>
        bindingSections.map((section) => ({
          id: section.id,
          label: section.label,
          items: section.items.map((item) => ({
            id: item.id,
            label: item.label,
            selectable: item.selectable,
          })),
        })),
      bindingRowSections: () =>
        bindingRowSections.map((section) => ({
          id: section.id,
          label: section.label,
          items: section.items.map((item) => ({
            id: item.id,
            label: item.label,
            selectable: item.selectable,
            rowKind: item.rowKind,
            selected: item.selected,
            markers: [...item.markers],
            markerCount: item.markerCount,
            ...(item.rangeBoundaries === undefined
              ? {}
              : { rangeBoundaries: [...item.rangeBoundaries] }),
            hasKeyAtCurrentTime: item.hasKeyAtCurrentTime,
            canJumpToPreviousKey: item.canJumpToPreviousKey,
            canJumpToNextKey: item.canJumpToNextKey,
            canAddKey: item.canAddKey,
            canOverwriteKey: item.canOverwriteKey,
            canDeleteKey: item.canDeleteKey,
            statusText: item.statusText,
            createTargets: item.createTargets.map((target) => ({ ...target })),
            cameraBundleOptions: item.cameraBundleOptions?.map((option) => ({
              ...option,
            })),
            laneSegments: item.laneSegments.map((segment) => ({ ...segment })),
          })),
        })),
      rangeAssets: () =>
        rangeAssets.map((asset) => ({
          ...asset,
          previewRange: asset.previewRange === null
            ? null
            : { ...asset.previewRange },
          workRange: asset.workRange === null ? null : { ...asset.workRange },
        })),
      bindingOptions: () =>
        bindingOptions.map((option) => ({
          id: option.id,
          label: option.label,
        })),
      selectedBindingOptionId: () => activeBindingOption?.id ?? null,
      canAddKey: () =>
        editorMode === "camera"
          ? cameraTarget !== null && !hasExactCameraKey
          : canCaptureKeyframes && !hasExactBindingKey,
      canDeleteKey: () =>
        editorMode === "camera" ? hasExactCameraKey : hasExactBindingKey,
      canOverwriteKey: () =>
        editorMode === "camera"
          ? cameraTarget !== null && hasExactCameraKey
          : canCaptureKeyframes && hasExactBindingKey,
      jumpToPreviousMarker: () => {
        const cameraTarget = readCameraTimelineTarget();
        const markers = editorMode === "camera"
          ? collectCameraBundleMarkers(
            viewer.animationStore.state.sequenceAssets,
            cameraTarget?.cameraBundle ?? null,
          )
          : readBindingMarkers();
        const marker = findPreviousTimelineMarker(
          markers,
          readServerTime(),
        );
        if (marker === null) {
          return;
        }
        sendTimelineMessage({
          type: "TimelineSeekMessage",
          time: marker,
        } as Message);
      },
      jumpToNextMarker: () => {
        const cameraTarget = readCameraTimelineTarget();
        const markers = editorMode === "camera"
          ? collectCameraBundleMarkers(
            viewer.animationStore.state.sequenceAssets,
            cameraTarget?.cameraBundle ?? null,
          )
          : readBindingMarkers();
        const marker = findNextTimelineMarker(
          markers,
          readServerTime(),
        );
        if (marker === null) {
          return;
        }
        sendTimelineMessage({
          type: "TimelineSeekMessage",
          time: marker,
        } as Message);
      },
      jumpToPreviousBindingMarker: (id) => jumpToBindingMarker(id, "previous"),
      jumpToNextBindingMarker: (id) => jumpToBindingMarker(id, "next"),
      selectSceneTimeTarget: () => {
        viewer.animationEditorStore.actions.selectSceneTime(
          readActiveBinding().sceneId,
        );
        disarmRecordMode();
      },
      selectBindingOption: (id) => {
        selectBindingById(id);
      },
      addBindingKey: (id) => captureKeyframeForBinding(id, "add"),
      addKey: () => {
        if (editorMode === "camera") {
          if (readCameraTimelineTarget() === null || hasExactCameraKey) {
            return;
          }
          captureCameraBundleKey();
          return;
        }
        const spec = readActiveSpec();
        if (
          spec?.implemented !== true ||
          spec.capture_supported !== true ||
          readHasExactBindingKey()
        ) {
          return;
        }
        captureKeyframe("add");
      },
      deleteBindingKey: (id) => deleteKeyframeForBinding(id),
      deleteKey: () => {
        if (editorMode === "camera") {
          deleteCameraBundleKey();
          return;
        }
        if (!readHasExactBindingKey()) {
          return;
        }
        deleteKeyframe();
      },
      setKeyframeValue: (value) => {
        const spec = readActiveSpec();
        const hasExactKeyframe = readHasExactBindingKey();
        const shouldDisarmRecordAfterSet = timelineRecordArmed() &&
          !hasExactKeyframe;
        if (
          !canSetTimelineKeyframeValue({
            implemented: spec?.implemented === true,
            hasExactKeyframe,
            recordArmed: timelineRecordArmed(),
          })
        ) {
          return;
        }
        const activeBindingValueType = spec?.value_type ?? null;
        if (activeBindingValueType === "string") {
          if (typeof value !== "string") {
            return;
          }
          const activeBindingEnumValues = spec?.editor_kind === "enum"
            ? spec?.enum_values ?? null
            : null;
          if (
            activeBindingEnumValues !== null &&
            !activeBindingEnumValues.includes(value)
          ) {
            return;
          }
        }
        sendSetKeyframeValue(value);
        if (shouldDisarmRecordAfterSet) {
          setTimelineRecordArmed(false);
        }
      },
      setKeyframeInterpolation: (interpolation) => {
        const spec = readActiveSpec();
        const activeBindingInterpolationOptions = interpolationOptionsForSpec(
          spec ?? null,
        );
        if (
          !readHasExactBindingKey() ||
          spec?.implemented !== true ||
          !activeBindingInterpolationOptions.includes(interpolation)
        ) {
          return;
        }
        sendSetKeyframeInterpolation(interpolation);
      },
      createLaneSection,
      duplicateLaneSegment,
      splitLaneSegment,
      deleteLaneSegment,
      updateLaneSegment,
      setSequenceRange,
      clearSequenceRange,
      overwriteBindingKey: (id) => captureKeyframeForBinding(id, "overwrite"),
      overwriteKey: () => {
        if (editorMode === "camera") {
          if (readCameraTimelineTarget() === null || !hasExactCameraKey) {
            return;
          }
          captureCameraBundleKey();
          return;
        }
        const spec = readActiveSpec();
        if (
          spec?.implemented !== true ||
          spec.capture_supported !== true ||
          !readHasExactBindingKey()
        ) {
          return;
        }
        captureKeyframe("overwrite");
      },
      toggleRecordArmed: () => setTimelineRecordArmed((value) => !value),
      play: () =>
        sendTimelineMessage({
          type: "TimelinePlayPauseMessage",
          playing: true,
        } as Message),
      pause: () =>
        sendTimelineMessage({
          type: "TimelinePlayPauseMessage",
          playing: false,
        } as Message),
      seek: (time) =>
        sendTimelineMessage({
          type: "TimelineSeekMessage",
          time,
        } as Message),
      stepForward: () => seekByFrameDelta(1),
      stepBackward: () => seekByFrameDelta(-1),
      setFps: (fps) =>
        sendTimelineMessage({
          type: "TimelineSetFpsMessage",
          fps,
        } as Message),
      setSpeed: (speed) =>
        sendTimelineMessage({
          type: "TimelineSetSpeedMessage",
          speed,
        } as Message),
    };
  });
}
