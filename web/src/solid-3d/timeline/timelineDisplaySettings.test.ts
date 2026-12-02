import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import type { AnimationEditorBinding } from "../../stores/animationEditorStore.ts";
import type {
  AnimationDocument,
  AnimationRegistrySpec,
  AnimationSequenceAsset,
} from "../../stores/animationStore.ts";
import { resolveTimelineDisplaySettings } from "./timelineDisplaySettings.ts";

function createAsset(
  id: string,
  displayRate: number,
  binding: Pick<
    AnimationEditorBinding,
    "ownerKind" | "targetRef" | "propertyId"
  >,
): AnimationSequenceAsset {
  return {
    id,
    name: id,
    duration: 2,
    time_settings: {
      display_rate: displayRate,
      tick_resolution: 96,
      clock_source: "timeline",
    },
    tracks: [
      {
        id: `${id}-track`,
        binding: {
          owner_kind: binding.ownerKind,
          target_ref: binding.targetRef,
          property_id: binding.propertyId,
        },
        enabled: true,
        sections: [],
      },
    ],
    camera_output_tracks: [],
    markers: [],
    preview_range: null,
    work_range: null,
  };
}

function createSpec(
  timeDisplayPreference: AnimationRegistrySpec["time_display_preference"],
): AnimationRegistrySpec {
  return {
    owner_kind: "scene",
    property_id: "time",
    display_name: "Scene Time",
    category: "Scene",
    group: "Scene",
    ui_order: 0,
    keyable: true,
    visible_in_editor: true,
    value_type: "float",
    editor_kind: "number",
    component_labels: null,
    default_interpolation: "linear",
    allowed_interpolations: ["step", "linear"],
    status: "implemented",
    capture_supported: true,
    implemented: true,
    render_affecting: true,
    subgroup: null,
    read_only: false,
    advanced: false,
    unit: null,
    display_mode: null,
    time_display_preference: timeDisplayPreference,
    applicable_message_types: null,
    enum_values: null,
  };
}

Deno.test("resolveTimelineDisplaySettings uses registry display preference", () => {
  const binding: AnimationEditorBinding = {
    sceneId: "",
    ownerKind: "scene",
    targetRef: "",
    propertyId: "time",
  };

  assertEquals(
    resolveTimelineDisplaySettings({
      activeBinding: binding,
      activeSpec: createSpec("seconds"),
      animationDocument: undefined,
      sequenceAssets: [],
      fallbackFps: 30,
    }),
    { mode: "seconds", rate: 30 },
  );
});

Deno.test("resolveTimelineDisplaySettings prefers enabled sequence asset matching the active binding", () => {
  const sceneTimeBinding: AnimationEditorBinding = {
    sceneId: "",
    ownerKind: "scene",
    targetRef: "",
    propertyId: "time",
  };
  const fovBinding: AnimationEditorBinding = {
    sceneId: "",
    ownerKind: "viewport",
    targetRef: "",
    propertyId: "camera.fov",
  };
  const assets = [
    createAsset("asset-a", 24, {
      ownerKind: sceneTimeBinding.ownerKind,
      targetRef: sceneTimeBinding.targetRef,
      propertyId: sceneTimeBinding.propertyId,
    }),
    createAsset("asset-b", 60, {
      ownerKind: fovBinding.ownerKind,
      targetRef: fovBinding.targetRef,
      propertyId: fovBinding.propertyId,
    }),
  ];
  const document: AnimationDocument = {
    scene_id: "",
    clips: [],
    sequence_instances: [
      {
        id: "inst-a",
        scene_id: "",
        asset_id: "asset-a",
        name: "A",
        enabled: true,
        speed: 1,
        loop: false,
        apply_mode: "restore",
        binding_overrides: [],
      },
      {
        id: "inst-b",
        scene_id: "",
        asset_id: "asset-b",
        name: "B",
        enabled: true,
        speed: 1,
        loop: false,
        apply_mode: "restore",
        binding_overrides: [],
      },
    ],
  };

  assertEquals(
    resolveTimelineDisplaySettings({
      activeBinding: fovBinding,
      activeSpec: createSpec(null),
      animationDocument: document,
      sequenceAssets: assets,
      fallbackFps: 30,
    }),
    { mode: "frames", rate: 60 },
  );
});

Deno.test("resolveTimelineDisplaySettings falls back to matching library asset before unrelated enabled assets", () => {
  const targetBinding: AnimationEditorBinding = {
    sceneId: "",
    ownerKind: "viewport",
    targetRef: "",
    propertyId: "camera.fov",
  };
  const assets = [
    createAsset("asset-a", 24, {
      ownerKind: "scene",
      targetRef: "",
      propertyId: "time",
    }),
    createAsset("asset-b", 48, {
      ownerKind: targetBinding.ownerKind,
      targetRef: targetBinding.targetRef,
      propertyId: targetBinding.propertyId,
    }),
  ];
  const document: AnimationDocument = {
    scene_id: "",
    clips: [],
    sequence_instances: [
      {
        id: "inst-a",
        scene_id: "",
        asset_id: "asset-a",
        name: "A",
        enabled: true,
        speed: 1,
        loop: false,
        apply_mode: "restore",
        binding_overrides: [],
      },
    ],
  };

  assertEquals(
    resolveTimelineDisplaySettings({
      activeBinding: targetBinding,
      activeSpec: createSpec("timecode"),
      animationDocument: document,
      sequenceAssets: assets,
      fallbackFps: 30,
    }),
    { mode: "timecode", rate: 48 },
  );
});

Deno.test("resolveTimelineDisplaySettings falls back to timeline fps when no sequence asset is available", () => {
  const binding: AnimationEditorBinding = {
    sceneId: "",
    ownerKind: "viewport",
    targetRef: "",
    propertyId: "camera.fov",
  };

  assertEquals(
    resolveTimelineDisplaySettings({
      activeBinding: binding,
      activeSpec: createSpec(null),
      animationDocument: {
        scene_id: "",
        clips: [],
        sequence_instances: [],
      },
      sequenceAssets: [],
      fallbackFps: 29.97,
    }),
    { mode: "frames", rate: 29.97 },
  );
});
