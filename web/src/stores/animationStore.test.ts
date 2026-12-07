import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import { createAnimationStore } from "./animationStore.ts";
import type {
  AnimationCameraBundle,
  AnimationSequenceAsset,
} from "./animationStore.ts";
import {
  collectSequenceAssetTimelineMarkers,
  collectSequenceAssetTimelineRanges,
} from "../solid-3d/timeline/timelineMarkers.ts";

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
    tracks: [
      {
        id: "sequence-track-1",
        binding: {
          owner_kind: "scene",
          target_ref: "",
          property_id: "time",
        },
        enabled: true,
        sections: [
          {
            id: "section-1",
            sequence_start_time: 0.5,
            sequence_end_time: 2,
            source_start_time: 0,
            source_end_time: 1,
            enabled: true,
            loop_mode: "none",
            ease_in_duration: null,
            ease_out_duration: null,
            blend_in_duration: null,
            blend_out_duration: null,
            channels: [
              {
                id: "channel-1",
                channel_type: "scalar",
                keyframes: [
                  {
                    time: 0,
                    value: 0,
                    interpolation: "linear",
                  },
                ],
              },
            ],
            markers: [
              {
                id: "section-marker-1",
                local_time: 0.25,
                label: "beat",
              },
            ],
            events: [
              {
                id: "section-event-1",
                local_time: 0.75,
                event_name: "flash",
                payload: "white",
              },
            ],
          },
        ],
      },
    ],
    markers: [
      {
        id: "sequence-marker-1",
        time: 0.25,
        label: "intro",
      },
    ],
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

function createCameraBundleSnapshot(): AnimationCameraBundle {
  return {
    id: "camera-bundle-1",
    asset_id: "sequence-asset-1",
    name: "Shot Camera",
    output_kind: "viewport",
    position_track_id: "sequence-track-2",
    wxyz_track_id: "sequence-track-3",
    fov_track_id: "sequence-track-4",
    scene_time_track_id: null,
  };
}

Deno.test("createAnimationStore stores registry specs", () => {
  const store = createAnimationStore();

  store.actions.setRegistry([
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
      allowed_interpolations: ["step", "linear", "cubic"],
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
  ]);

  assertEquals(store.state.registryLoaded, true);
  assertEquals(store.state.registry.length, 1);
  assertEquals(store.state.registry[0].property_id, "time");
  assertEquals(store.state.registry[0].editor_kind, "number");
  assertEquals(store.state.registry[0].component_labels, null);
});

Deno.test("createAnimationStore stores and clears scene documents", () => {
  const store = createAnimationStore();

  store.actions.setDocument("", {
    scene_id: "",
    clips: [
      {
        id: "clip-1",
        name: "Intro",
        duration: 1,
        tracks: [
          {
            id: "track-1",
            binding: {
              owner_kind: "scene",
              scene_id: "",
              target_ref: "",
              property_id: "time",
            },
            keyframes: [
              {
                time: 0,
                value: 0,
                interpolation: "linear",
              },
            ],
            enabled: true,
          },
        ],
      },
    ],
    sequence_instances: [],
  });

  assertEquals(store.state.documentsBySceneId[""]?.clips.length, 1);
  assertEquals(
    store.state.documentsBySceneId[""]?.clips[0].tracks[0].binding.property_id,
    "time",
  );

  store.actions.setDocument("", null);
  assertEquals(store.state.documentsBySceneId[""], undefined);
});

Deno.test("createAnimationStore stores sequence instance binding overrides", () => {
  const store = createAnimationStore();

  store.actions.setDocument("", {
    scene_id: "",
    clips: [],
    sequence_instances: [
      {
        id: "sequence-instance-1",
        scene_id: "",
        asset_id: "sequence-asset-1",
        name: "Shot A",
        enabled: true,
        speed: 1,
        loop: false,
        apply_mode: "restore",
        binding_overrides: [
          {
            handle: {
              owner_kind: "scene_node",
              target_ref: "/source-box",
              property_id: "position",
            },
            binding: {
              owner_kind: "scene_node",
              scene_id: "",
              target_ref: "/target-box",
              property_id: "position",
            },
          },
        ],
      },
    ],
  });

  assertEquals(store.state.documentsBySceneId[""]?.sequence_instances.length, 1);
  assertEquals(
    store.state.documentsBySceneId[""]?.sequence_instances[0].binding_overrides[0]
      .handle.target_ref,
    "/source-box",
  );
  assertEquals(
    store.state.documentsBySceneId[""]?.sequence_instances[0].binding_overrides[0]
      .binding.target_ref,
    "/target-box",
  );
});

Deno.test("createAnimationStore stores sequence assets", () => {
  const store = createAnimationStore();

  store.actions.setSequenceLibrary(
    [createSequenceAssetSnapshot()],
    [createCameraBundleSnapshot()],
  );

  assertEquals(store.state.sequenceLibraryLoaded, true);
  assertEquals(store.state.sequenceAssets.length, 1);
  assertEquals(store.state.cameraBundles.length, 1);
  assertEquals(store.state.sequenceAssets[0].name, "Shot A");
  assertEquals(store.state.sequenceAssets[0].duration, 2);
  assertEquals(store.state.sequenceAssets[0].time_settings.display_rate, 24);
  assertEquals(store.state.sequenceAssets[0].tracks.length, 1);
  assertEquals(store.state.sequenceAssets[0].camera_output_tracks.length, 0);
  assertEquals(
    store.state.sequenceAssets[0].tracks[0].sections[0].sequence_end_time,
    2,
  );
  assertEquals(
    store.state.sequenceAssets[0].tracks[0].sections[0].channels[0].channel_type,
    "scalar",
  );
  assertEquals(store.state.sequenceAssets[0].markers[0].label, "intro");
  assertEquals(
    store.state.sequenceAssets[0].tracks[0].sections[0].events[0].event_name,
    "flash",
  );
  assertEquals(store.state.sequenceAssets[0].preview_range?.end_time, 1.2);
  assertEquals(store.state.sequenceAssets[0].work_range?.end_time, 2);
  assertEquals(store.state.cameraBundles[0].name, "Shot Camera");
});

Deno.test("createAnimationStore updates event markers and ranges with library snapshots", () => {
  const store = createAnimationStore();

  store.actions.setSequenceLibrary(
    [createSequenceAssetSnapshot()],
    [createCameraBundleSnapshot()],
  );

  assertEquals(
    collectSequenceAssetTimelineMarkers(store.state.sequenceAssets[0]).map((
      marker,
    ) => ({
      time: marker.time,
      label: marker.label,
      kind: marker.kind,
    })),
    [
      { time: 0.25, label: "intro", kind: "sequence_marker" },
      { time: 0.75, label: "beat", kind: "section_marker" },
      { time: 1.25, label: "flash", kind: "section_event" },
    ],
  );
  assertEquals(collectSequenceAssetTimelineRanges(store.state.sequenceAssets[0]), [
    { kind: "preview", startTime: 0.2, endTime: 1.2 },
    { kind: "work", startTime: 0, endTime: 2 },
  ]);

  const clearedAsset: AnimationSequenceAsset = {
    ...createSequenceAssetSnapshot(),
    tracks: [
      {
        ...createSequenceAssetSnapshot().tracks[0],
        sections: [
          {
            ...createSequenceAssetSnapshot().tracks[0].sections[0],
            markers: [],
            events: [],
          },
        ],
      },
    ],
    markers: [],
    preview_range: null,
    work_range: null,
  };
  store.actions.setSequenceLibrary([clearedAsset], []);

  assertEquals(collectSequenceAssetTimelineMarkers(store.state.sequenceAssets[0]), []);
  assertEquals(collectSequenceAssetTimelineRanges(store.state.sequenceAssets[0]), []);
  assertEquals(store.state.cameraBundles, []);
});

Deno.test("createAnimationStore reset clears registry, assets, bundles, and documents", () => {
  const store = createAnimationStore();

  store.actions.setRegistry([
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
  ]);
  store.actions.setSequenceLibrary(
    [createSequenceAssetSnapshot()],
    [createCameraBundleSnapshot()],
  );
  store.actions.setDocument("", {
    scene_id: "",
    clips: [],
    sequence_instances: [],
  });

  store.actions.reset();

  assertEquals(store.state.registryLoaded, false);
  assertEquals(store.state.registry, []);
  assertEquals(store.state.sequenceLibraryLoaded, false);
  assertEquals(store.state.sequenceAssets, []);
  assertEquals(store.state.cameraBundles, []);
  assertEquals(store.state.documentsBySceneId, {});
});
