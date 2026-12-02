import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import { animationHandler } from "./animation.ts";
import { createAnimationStore } from "../../stores/animationStore.ts";
import type { MessageHandlerContext } from "../types.ts";

function createContext(): MessageHandlerContext {
  return {
    viewer: {
      animationStore: createAnimationStore(),
    },
  } as MessageHandlerContext;
}

Deno.test("animationHandler replaces registry snapshots and clears stale documents", () => {
  const context = createContext();

  context.viewer.animationStore.actions.setDocument("scene-a", {
    scene_id: "scene-a",
    clips: [],
    sequence_instances: [],
  });

  animationHandler.handle({
    type: "AnimationRegistryMessage",
    specs: [
      {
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
        time_display_preference: "seconds",
        applicable_message_types: null,
        enum_values: null,
      },
    ],
  } as never, context);

  assertEquals(context.viewer.animationStore.state.registryLoaded, true);
  assertEquals(context.viewer.animationStore.state.registry.length, 1);
  assertEquals(context.viewer.animationStore.state.documentsBySceneId, {});
});

Deno.test("animationHandler replaces sequence library snapshots", () => {
  const context = createContext();

  animationHandler.handle({
    type: "AnimationSequenceLibraryMessage",
    assets: [
      {
        id: "sequence-asset-1",
        name: "Shot A",
        duration: 2,
        time_settings: {
          display_rate: 24,
          tick_resolution: 96,
          clock_source: "timeline",
        },
        tracks: [],
        camera_output_tracks: [],
        markers: [],
        preview_range: null,
        work_range: null,
      },
    ],
    camera_bundles: [
      {
        id: "camera-bundle-1",
        asset_id: "sequence-asset-1",
        name: "Shot Camera",
        output_kind: "viewport",
        position_track_id: "track-position",
        wxyz_track_id: "track-wxyz",
        fov_track_id: "track-fov",
        scene_time_track_id: null,
      },
    ],
  } as never, context);

  assertEquals(context.viewer.animationStore.state.sequenceLibraryLoaded, true);
  assertEquals(context.viewer.animationStore.state.sequenceAssets.length, 1);
  assertEquals(context.viewer.animationStore.state.cameraBundles.length, 1);
  assertEquals(
    context.viewer.animationStore.state.sequenceAssets[0].time_settings
      .display_rate,
    24,
  );
});

Deno.test("animationHandler applies and removes scene document snapshots", () => {
  const context = createContext();

  animationHandler.handle({
    type: "AnimationDocumentMessage",
    scene_id: "scene-a",
    document: {
      scene_id: "scene-a",
      clips: [
        {
          id: "clip-1",
          name: "Intro",
          duration: 1,
          tracks: [],
        },
      ],
      sequence_instances: [],
    },
  } as never, context);

  assertEquals(
    context.viewer.animationStore.state.documentsBySceneId["scene-a"]?.clips[0]
      .id,
    "clip-1",
  );

  animationHandler.handle({
    type: "AnimationDocumentMessage",
    scene_id: "scene-a",
    document: null,
  } as never, context);

  assertEquals(
    context.viewer.animationStore.state.documentsBySceneId["scene-a"],
    undefined,
  );
});

Deno.test("animationHandler tolerates document replay before sequence library", () => {
  const context = createContext();

  animationHandler.handle({
    type: "AnimationDocumentMessage",
    scene_id: "scene-a",
    document: {
      scene_id: "scene-a",
      clips: [],
      sequence_instances: [
        {
          id: "sequence-instance-1",
          scene_id: "scene-a",
          asset_id: "sequence-asset-1",
          name: "Shot A",
          enabled: true,
          speed: 1,
          loop: false,
          apply_mode: "restore",
          binding_overrides: [],
        },
      ],
    },
  } as never, context);

  animationHandler.handle({
    type: "AnimationSequenceLibraryMessage",
    assets: [
      {
        id: "sequence-asset-1",
        name: "Shot A",
        duration: 2,
        time_settings: {
          display_rate: 24,
          tick_resolution: 96,
          clock_source: "timeline",
        },
        tracks: [],
        camera_output_tracks: [],
        markers: [],
        preview_range: null,
        work_range: null,
      },
    ],
    camera_bundles: [],
  } as never, context);

  assertEquals(
    context.viewer.animationStore.state.documentsBySceneId["scene-a"]
      ?.sequence_instances[0]?.asset_id,
    "sequence-asset-1",
  );
  assertEquals(
    context.viewer.animationStore.state.sequenceAssets[0]?.id,
    "sequence-asset-1",
  );
});
