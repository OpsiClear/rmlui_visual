import {
  assertAlmostEquals,
  assertEquals,
  assertExists,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
import { createRoot, createSignal } from "npm:solid-js@^1.9.10/dist/solid.js";
import * as THREE from "three";

import { createAnimationEditorStore } from "../../stores/animationEditorStore.ts";
import {
  type AnimationCameraBundle,
  type AnimationRegistrySpec,
  type AnimationSequenceAsset,
  createAnimationStore,
} from "../../stores/animationStore.ts";
import { createSceneManager } from "../../stores/sceneManagerStore.ts";
import { createTimelineStore } from "../../stores/timelineStore.ts";
import { createViewerMutable } from "../../context/viewerMutable.ts";
import type { Message } from "../../WebsocketMessages.ts";
import { createLiveTimelineController } from "./createLiveTimelineController.ts";
import { getTimelineBindingId } from "./timelineBindingOptions.ts";

function flushEffects() {
  return new Promise<void>((resolve) => {
    setTimeout(resolve, 0);
  });
}

function createViewerStub() {
  const animationEditorStore = createAnimationEditorStore();
  const animationStore = createAnimationStore();
  const sceneManager = createSceneManager();
  const defaultScene = sceneManager.getScene("");
  if (defaultScene === undefined) {
    throw new Error("Scene manager must expose a default scene");
  }
  const timelineStore = createTimelineStore();
  const mutable = createViewerMutable();
  const [websocketConnected] = createSignal(true);

  timelineStore.actions.configure({
    duration: 5,
    fps: 10,
    loop: false,
    speed: 1,
    visible: true,
  });
  timelineStore.actions.updatePlayback(false, 1.3, 1);

  return {
    animationEditorStore,
    animationStore,
    mutable,
    messageSource: "websocket" as const,
    sceneManager,
    sceneTreeStore: defaultScene.store,
    timelineStore,
    websocketConnected,
  };
}

function createSceneTimeBinding() {
  return {
    sceneId: "",
    ownerKind: "scene" as const,
    targetRef: "",
    propertyId: "time",
  };
}

function createSceneTimeSpec(): AnimationRegistrySpec {
  return {
    owner_kind: "scene" as const,
    property_id: "time",
    display_name: "Time",
    category: "Scene",
    group: "Timing",
    ui_order: 0,
    visible_in_editor: true,
    keyable: true,
    value_type: "float" as const,
    editor_kind: "number" as const,
    component_labels: null,
    enum_values: null,
    default_interpolation: "linear" as const,
    allowed_interpolations: ["step", "linear", "cubic"],
    status: "implemented" as const,
    capture_supported: true,
    implemented: true,
    render_affecting: true,
    subgroup: null,
    read_only: false,
    advanced: false,
    unit: null,
    display_mode: null,
    time_display_preference: "seconds",
    applicable_message_types: null,
  };
}

function createSceneTimeDocument(time: number) {
  return {
    scene_id: "",
    clips: [
      {
        id: "clip-1",
        name: "Timeline",
        duration: 5,
        tracks: [
          {
            id: "track-time",
            binding: {
              owner_kind: "scene" as const,
              scene_id: "",
              target_ref: "",
              property_id: "time",
            },
            enabled: true,
            keyframes: [
              {
                time,
                value: time,
                interpolation: "linear" as const,
              },
            ],
          },
        ],
      },
    ],
    sequence_instances: [],
  };
}

function createSequenceAssetSnapshot(): AnimationSequenceAsset {
  return {
    id: "sequence-asset-1",
    name: "Shot A",
    duration: 2,
    time_settings: {
      display_rate: 24,
      tick_resolution: 96,
      clock_source: "timeline",
    },
    tracks: [],
    markers: [],
    preview_range: {
      start_time: 0.2,
      end_time: 1.2,
    },
    work_range: {
      start_time: 0,
      end_time: 2,
    },
    camera_output_tracks: [],
  };
}

function createCameraOutputAssetSnapshot(): AnimationSequenceAsset {
  return {
    id: "camera-output-asset",
    name: "Camera Timeline",
    duration: 5,
    time_settings: {
      display_rate: 24,
      tick_resolution: 96,
      clock_source: "timeline",
    },
    tracks: [],
    markers: [],
    preview_range: null,
    work_range: null,
    camera_output_tracks: [
      {
        id: "camera-output-track-1",
        output_kind: "viewport",
        enabled: true,
        sections: [
          {
            id: "camera-output-section-1",
            target_kind: "camera_bundle",
            camera_bundle_id: "camera-bundle-1",
            sequence_start_time: 0,
            sequence_end_time: 5,
            source_start_time: 0,
            source_end_time: 5,
            enabled: true,
          },
        ],
      },
    ],
  };
}

function createCameraBundleAssetSnapshot(): AnimationSequenceAsset {
  return {
    id: "camera-bundle-asset",
    name: "Camera Bundle",
    duration: 5,
    time_settings: {
      display_rate: 24,
      tick_resolution: 96,
      clock_source: "timeline",
    },
    markers: [],
    preview_range: null,
    work_range: null,
    camera_output_tracks: [],
    tracks: [
      {
        id: "camera-position-track",
        binding: {
          owner_kind: "viewport",
          target_ref: "",
          property_id: "camera.position",
        },
        enabled: true,
        sections: [
          {
            id: "camera-position-section",
            sequence_start_time: 0,
            sequence_end_time: 5,
            source_start_time: 0,
            source_end_time: 5,
            enabled: true,
            loop_mode: "none",
            ease_in_duration: null,
            ease_out_duration: null,
            blend_in_duration: null,
            blend_out_duration: null,
            markers: [],
            events: [],
            channels: [
              {
                id: "camera-position-channel",
                channel_type: "vec3",
                keyframes: [
                  {
                    time: 0.5,
                    value: [0, 0, 0],
                    interpolation: "linear",
                  },
                  {
                    time: 1.3,
                    value: [1, 2, 3],
                    interpolation: "linear",
                  },
                ],
              },
            ],
          },
        ],
      },
      {
        id: "camera-wxyz-track",
        binding: {
          owner_kind: "viewport",
          target_ref: "",
          property_id: "camera.wxyz",
        },
        enabled: true,
        sections: [],
      },
      {
        id: "camera-fov-track",
        binding: {
          owner_kind: "viewport",
          target_ref: "",
          property_id: "camera.fov",
        },
        enabled: true,
        sections: [],
      },
    ],
  };
}

function createCameraBundleSnapshot(): AnimationCameraBundle {
  return {
    id: "camera-bundle-1",
    asset_id: "camera-bundle-asset",
    name: "Cinematic Camera",
    output_kind: "viewport",
    position_track_id: "camera-position-track",
    wxyz_track_id: "camera-wxyz-track",
    fov_track_id: "camera-fov-track",
    scene_time_track_id: null,
  };
}

Deno.test("retained timeline controller stepForward uses live server time", async () => {
  const viewer = createViewerStub();
  const sent: Message[] = [];

  const dispose = createRoot((rootDispose: () => void) => {
    const [timelineRecordArmed, setTimelineRecordArmed] = createSignal(false);
    const controller = createLiveTimelineController({
      viewer,
      sendMessage: (message) => sent.push(message),
      timelineRecordArmed,
      setTimelineRecordArmed,
    });

    return { controller, rootDispose };
  });

  try {
    await flushEffects();

    const retainedController = dispose.controller();
    assertExists(retainedController);

    viewer.timelineStore.actions.updatePlayback(false, 2.4, 1);
    await flushEffects();

    retainedController.stepForward();

    assertEquals(sent.at(-1), {
      type: "TimelineSeekMessage",
      time: 2.5,
    });
  } finally {
    dispose.rootDispose();
  }
});

Deno.test("retained timeline controller frame stepping uses display rate", async () => {
  const viewer = createViewerStub();
  viewer.animationStore.actions.setSequenceLibrary(
    [createSequenceAssetSnapshot()],
    [],
  );
  const sent: Message[] = [];

  const dispose = createRoot((rootDispose: () => void) => {
    const [timelineRecordArmed, setTimelineRecordArmed] = createSignal(false);
    const controller = createLiveTimelineController({
      viewer,
      sendMessage: (message) => sent.push(message),
      timelineRecordArmed,
      setTimelineRecordArmed,
    });

    return { controller, rootDispose };
  });

  try {
    await flushEffects();

    const retainedController = dispose.controller();
    assertExists(retainedController);
    assertEquals(retainedController.displayRate?.(), 24);

    viewer.timelineStore.actions.updatePlayback(false, 2.4, 1);
    await flushEffects();

    retainedController.stepForward();

    const message = sent.at(-1);
    assertExists(message);
    assertEquals(message.type, "TimelineSeekMessage");
    assertAlmostEquals((message as { time: number }).time, 58 / 24);
  } finally {
    dispose.rootDispose();
  }
});

Deno.test("retained timeline controller createLaneSection uses the live active binding scene id", async () => {
  const viewer = createViewerStub();
  viewer.sceneManager.createScene("scene-b", "Scene B");
  viewer.animationEditorStore.actions.setActiveBinding({
    sceneId: "",
    ownerKind: "scene",
    targetRef: "",
    propertyId: "time",
  });

  const sent: Message[] = [];

  const dispose = createRoot((rootDispose: () => void) => {
    const [timelineRecordArmed, setTimelineRecordArmed] = createSignal(false);
    const controller = createLiveTimelineController({
      viewer,
      sendMessage: (message) => sent.push(message),
      timelineRecordArmed,
      setTimelineRecordArmed,
    });

    return { controller, rootDispose };
  });

  try {
    await flushEffects();

    const retainedController = dispose.controller();
    assertExists(retainedController);

    viewer.animationEditorStore.actions.setActiveBinding({
      sceneId: "scene-b",
      ownerKind: "scene",
      targetRef: "",
      propertyId: "time",
    });
    viewer.timelineStore.actions.updatePlayback(false, 3.2, 1);
    await flushEffects();

    retainedController.createLaneSection?.({
      kind: "sequence_track",
      assetId: "asset-1",
      trackId: "track-1",
      label: "Track 1",
      availableAtCurrentTime: true,
    });

    const message = sent.at(-1);
    assertExists(message);
    assertEquals(message.type, "AnimationCreateSequenceSectionMessage");
    assertEquals((message as { scene_id: string }).scene_id, "scene-b");
    assertEquals((message as { asset_id: string }).asset_id, "asset-1");
    assertEquals((message as { track_id: string }).track_id, "track-1");
    assertEquals(
      (message as { sequence_start_time: number }).sequence_start_time,
      3.2,
    );
  } finally {
    dispose.rootDispose();
  }
});

Deno.test("retained timeline controller createLaneSection dispatches camera-output section creates", async () => {
  const viewer = createViewerStub();
  const sent: Message[] = [];

  const dispose = createRoot((rootDispose: () => void) => {
    const [timelineRecordArmed, setTimelineRecordArmed] = createSignal(false);
    const controller = createLiveTimelineController({
      viewer,
      sendMessage: (message) => sent.push(message),
      timelineRecordArmed,
      setTimelineRecordArmed,
    });

    return { controller, rootDispose };
  });

  try {
    await flushEffects();

    const retainedController = dispose.controller();
    assertExists(retainedController);

    viewer.timelineStore.actions.updatePlayback(false, 2.25, 1);
    await flushEffects();

    retainedController.createLaneSection?.({
      kind: "camera_output_track",
      assetId: "asset-1",
      trackId: "output-track-1",
      cameraBundleId: "camera-bundle-1",
      label: "Shot Camera A",
      sequenceDuration: 2,
      sourceStartTime: 0,
      sourceEndTime: 2,
      availableAtCurrentTime: true,
    });

    assertEquals(sent.at(-1), {
      type: "AnimationCreateCameraOutputSectionMessage",
      asset_id: "asset-1",
      track_id: "output-track-1",
      camera_bundle_id: "camera-bundle-1",
      sequence_start_time: 2.25,
      sequence_end_time: 4.25,
      source_start_time: 0,
      source_end_time: 2,
    });
  } finally {
    dispose.rootDispose();
  }
});

Deno.test("camera timeline mode exposes camera bundle markers", async () => {
  const viewer = createViewerStub();
  viewer.timelineStore.actions.configure({
    duration: 5,
    fps: 10,
    loop: false,
    speed: 1,
    visible: true,
    editorMode: "camera",
  });
  viewer.animationStore.actions.setSequenceLibrary(
    [createCameraOutputAssetSnapshot(), createCameraBundleAssetSnapshot()],
    [createCameraBundleSnapshot()],
  );
  const sent: Message[] = [];

  const dispose = createRoot((rootDispose: () => void) => {
    const [timelineRecordArmed, setTimelineRecordArmed] = createSignal(false);
    const controller = createLiveTimelineController({
      viewer,
      sendMessage: (message) => sent.push(message),
      timelineRecordArmed,
      setTimelineRecordArmed,
    });

    return { controller, rootDispose };
  });

  try {
    await flushEffects();

    const retainedController = dispose.controller();
    assertExists(retainedController);
    assertEquals(retainedController.editorMode?.(), "camera");
    assertEquals(retainedController.markers?.(), [0.5, 1.3]);
    assertEquals(retainedController.canAddKey?.(), false);
    assertEquals(retainedController.canOverwriteKey?.(), true);
    assertEquals(retainedController.canDeleteKey?.(), true);
  } finally {
    dispose.rootDispose();
  }
});

Deno.test("camera timeline mode sends camera-bundle add and delete messages", async () => {
  const viewer = createViewerStub();
  const camera = new THREE.PerspectiveCamera(45, 1, 0.01, 100);
  camera.position.set(4, 5, 6);
  viewer.mutable.viewport.camera = camera;
  viewer.timelineStore.actions.configure({
    duration: 5,
    fps: 10,
    loop: false,
    speed: 1,
    visible: true,
    editorMode: "camera",
  });
  viewer.animationStore.actions.setSequenceLibrary(
    [createCameraOutputAssetSnapshot(), createCameraBundleAssetSnapshot()],
    [createCameraBundleSnapshot()],
  );
  const sent: Message[] = [];

  const dispose = createRoot((rootDispose: () => void) => {
    const [timelineRecordArmed, setTimelineRecordArmed] = createSignal(false);
    const controller = createLiveTimelineController({
      viewer,
      sendMessage: (message) => sent.push(message),
      timelineRecordArmed,
      setTimelineRecordArmed,
    });

    return { controller, rootDispose };
  });

  try {
    await flushEffects();

    const retainedController = dispose.controller();
    assertExists(retainedController);
    assertEquals(retainedController.canAddKey?.(), false);
    assertEquals(retainedController.canOverwriteKey?.(), true);
    retainedController.addKey?.();
    assertEquals(sent.length, 0);

    retainedController.overwriteKey?.();
    const captureMessage = sent.at(-1);
    assertEquals(
      captureMessage?.type,
      "AnimationCaptureCameraBundleKeyMessage",
    );
    if (captureMessage?.type !== "AnimationCaptureCameraBundleKeyMessage") {
      throw new Error("Expected camera bundle capture message");
    }
    assertEquals(captureMessage.scene_id, "");
    assertEquals(captureMessage.camera_bundle_id, "camera-bundle-1");
    assertEquals(captureMessage.time, 1.3);
    assertEquals(captureMessage.mode, "overwrite");
    assertEquals(captureMessage.ensure_output_asset_id, "camera-output-asset");
    assertEquals(
      captureMessage.ensure_output_track_id,
      "camera-output-track-1",
    );
    const cameraPosition = captureMessage.camera_position;
    const cameraWxyz = captureMessage.camera_wxyz;
    const cameraFov = captureMessage.camera_fov;
    assertExists(cameraPosition);
    assertExists(cameraWxyz);
    assertExists(cameraFov);
    assertAlmostEquals(cameraPosition[0], -6, 1e-12);
    assertAlmostEquals(cameraPosition[1], -4, 1e-12);
    assertAlmostEquals(cameraPosition[2], 5, 1e-12);
    assertAlmostEquals(cameraWxyz[0], -0.5, 1e-12);
    assertAlmostEquals(cameraWxyz[1], 0.5, 1e-12);
    assertAlmostEquals(cameraWxyz[2], -0.5, 1e-12);
    assertAlmostEquals(cameraWxyz[3], 0.5, 1e-12);
    assertAlmostEquals(cameraFov, Math.PI / 4, 1e-12);

    retainedController.deleteKey?.();
    assertEquals(sent.at(-1), {
      type: "AnimationDeleteCameraBundleKeyMessage",
      scene_id: "",
      camera_bundle_id: "camera-bundle-1",
      time: 1.3,
    });
  } finally {
    dispose.rootDispose();
  }
});

Deno.test("camera timeline mode sends camera-bundle add messages away from existing keys", async () => {
  const viewer = createViewerStub();
  const camera = new THREE.PerspectiveCamera(45, 1, 0.01, 100);
  viewer.mutable.viewport.camera = camera;
  viewer.timelineStore.actions.configure({
    duration: 5,
    fps: 10,
    loop: false,
    speed: 1,
    visible: true,
    editorMode: "camera",
  });
  viewer.timelineStore.actions.updatePlayback(false, 1.0, 1);
  viewer.animationStore.actions.setSequenceLibrary(
    [createCameraOutputAssetSnapshot(), createCameraBundleAssetSnapshot()],
    [createCameraBundleSnapshot()],
  );
  const sent: Message[] = [];

  const dispose = createRoot((rootDispose: () => void) => {
    const [timelineRecordArmed, setTimelineRecordArmed] = createSignal(false);
    const controller = createLiveTimelineController({
      viewer,
      sendMessage: (message) => sent.push(message),
      timelineRecordArmed,
      setTimelineRecordArmed,
    });

    return { controller, rootDispose };
  });

  try {
    await flushEffects();

    const retainedController = dispose.controller();
    assertExists(retainedController);
    assertEquals(retainedController.canAddKey?.(), true);
    assertEquals(retainedController.canOverwriteKey?.(), false);
    retainedController.addKey?.();
    const addMessage = sent.at(-1);
    assertEquals(addMessage?.type, "AnimationCaptureCameraBundleKeyMessage");
    if (addMessage?.type !== "AnimationCaptureCameraBundleKeyMessage") {
      throw new Error("Expected camera bundle add message");
    }
    assertEquals(addMessage.time, 1);
    assertEquals(addMessage.mode, "add");
  } finally {
    dispose.rootDispose();
  }
});

Deno.test("retained timeline controller deleteBindingKey uses the live animation document", async () => {
  const viewer = createViewerStub();
  const binding = createSceneTimeBinding();
  const bindingId = getTimelineBindingId(binding);
  viewer.animationStore.actions.setRegistry([createSceneTimeSpec()]);
  viewer.animationEditorStore.actions.setActiveBinding(binding);

  const sent: Message[] = [];

  const dispose = createRoot((rootDispose: () => void) => {
    const [timelineRecordArmed, setTimelineRecordArmed] = createSignal(false);
    const controller = createLiveTimelineController({
      viewer,
      sendMessage: (message) => sent.push(message),
      timelineRecordArmed,
      setTimelineRecordArmed,
    });

    return { controller, rootDispose };
  });

  try {
    await flushEffects();

    const retainedController = dispose.controller();
    assertExists(retainedController);

    retainedController.deleteBindingKey(bindingId);
    assertEquals(sent.length, 0);

    viewer.animationStore.actions.setDocument("", createSceneTimeDocument(1.3));
    await flushEffects();

    retainedController.deleteBindingKey(bindingId);

    assertEquals(sent.at(-1), {
      type: "AnimationDeleteKeyframeMessage",
      scene_id: "",
      owner_kind: "scene",
      target_ref: "",
      property_id: "time",
      time: 1.3,
    });
  } finally {
    dispose.rootDispose();
  }
});

Deno.test("retained timeline controller disarms record mode after creating a value key", async () => {
  const viewer = createViewerStub();
  const binding = createSceneTimeBinding();
  viewer.animationStore.actions.setRegistry([createSceneTimeSpec()]);
  viewer.animationEditorStore.actions.setActiveBinding(binding);
  const sent: Message[] = [];

  const dispose = createRoot((rootDispose: () => void) => {
    const [timelineRecordArmed, setTimelineRecordArmed] = createSignal(true);
    const controller = createLiveTimelineController({
      viewer,
      sendMessage: (message) => sent.push(message),
      timelineRecordArmed,
      setTimelineRecordArmed,
    });

    return { controller, timelineRecordArmed, rootDispose };
  });

  try {
    await flushEffects();

    const retainedController = dispose.controller();
    assertExists(retainedController);
    assertEquals(dispose.timelineRecordArmed(), true);
    retainedController.setKeyframeValue?.(2.5);
    assertEquals(sent.at(-1), {
      type: "AnimationSetKeyframeMessage",
      scene_id: "",
      owner_kind: "scene",
      target_ref: "",
      property_id: "time",
      time: 1.3,
      value: 2.5,
    });
    assertEquals(dispose.timelineRecordArmed(), false);
  } finally {
    dispose.rootDispose();
  }
});

Deno.test("retained timeline controller disarms record mode when selecting another binding", async () => {
  const viewer = createViewerStub();
  viewer.animationEditorStore.actions.setActiveBinding({
    sceneId: "",
    ownerKind: "scene",
    targetRef: "",
    propertyId: "alternate_time",
  });

  const dispose = createRoot((rootDispose: () => void) => {
    const [timelineRecordArmed, setTimelineRecordArmed] = createSignal(false);
    const controller = createLiveTimelineController({
      viewer,
      sendMessage: () => {},
      timelineRecordArmed,
      setTimelineRecordArmed,
    });

    return {
      controller,
      timelineRecordArmed,
      setTimelineRecordArmed,
      rootDispose,
    };
  });

  try {
    await flushEffects();
    assertExists(dispose.controller());
    dispose.setTimelineRecordArmed(true);
    await flushEffects();
    assertEquals(dispose.timelineRecordArmed(), true);

    dispose.controller()?.selectSceneTimeTarget?.();
    assertEquals(dispose.timelineRecordArmed(), false);
  } finally {
    dispose.rootDispose();
  }
});

Deno.test("retained timeline controller setSequenceRange dispatches range updates", async () => {
  const viewer = createViewerStub();
  viewer.animationStore.actions.setSequenceLibrary(
    [createSequenceAssetSnapshot()],
    [],
  );
  const sent: Message[] = [];

  const dispose = createRoot((rootDispose: () => void) => {
    const [timelineRecordArmed, setTimelineRecordArmed] = createSignal(false);
    const controller = createLiveTimelineController({
      viewer,
      sendMessage: (message) => sent.push(message),
      timelineRecordArmed,
      setTimelineRecordArmed,
    });

    return { controller, rootDispose };
  });

  try {
    await flushEffects();

    const retainedController = dispose.controller();
    assertExists(retainedController);

    assertEquals(retainedController.rangeAssets?.()[0], {
      assetId: "sequence-asset-1",
      label: "Shot A",
      duration: 2,
      previewRange: { startTime: 0.2, endTime: 1.2 },
      workRange: { startTime: 0, endTime: 2 },
    });

    retainedController.setSequenceRange?.(
      "sequence-asset-1",
      "preview",
      0.4,
      1.6,
    );

    assertEquals(sent.at(-1), {
      type: "AnimationSetSequenceRangeMessage",
      asset_id: "sequence-asset-1",
      range_kind: "preview",
      start_time: 0.4,
      end_time: 1.6,
    });
  } finally {
    dispose.rootDispose();
  }
});

Deno.test("retained timeline controller clearSequenceRange dispatches range clears", async () => {
  const viewer = createViewerStub();
  viewer.animationStore.actions.setSequenceLibrary(
    [createSequenceAssetSnapshot()],
    [],
  );
  const sent: Message[] = [];

  const dispose = createRoot((rootDispose: () => void) => {
    const [timelineRecordArmed, setTimelineRecordArmed] = createSignal(false);
    const controller = createLiveTimelineController({
      viewer,
      sendMessage: (message) => sent.push(message),
      timelineRecordArmed,
      setTimelineRecordArmed,
    });

    return { controller, rootDispose };
  });

  try {
    await flushEffects();

    const retainedController = dispose.controller();
    assertExists(retainedController);

    retainedController.clearSequenceRange?.("sequence-asset-1", "work");

    assertEquals(sent.at(-1), {
      type: "AnimationClearSequenceRangeMessage",
      asset_id: "sequence-asset-1",
      range_kind: "work",
    });
  } finally {
    dispose.rootDispose();
  }
});
