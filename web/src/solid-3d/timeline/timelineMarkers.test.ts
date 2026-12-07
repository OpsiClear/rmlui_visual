import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import type {
  AnimationDocument,
  AnimationSequenceAsset,
} from "../../stores/animationStore.ts";
import {
  collectBindingMarkers,
  collectSequenceAssetTimelineMarkers,
  collectSequenceAssetTimelineRanges,
  collectTimelineMarkers,
  findBindingKeyframeAtTime,
  findNextTimelineMarker,
  findPreviousTimelineMarker,
  hasTimelineMarkerAtTime,
} from "./timelineMarkers.ts";

Deno.test("collectTimelineMarkers flattens enabled keyframe times in order", () => {
  const markers = collectTimelineMarkers({
    scene_id: "",
    clips: [
      {
        id: "clip-1",
        name: "A",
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
              { time: 1, value: 1, interpolation: "linear" },
              { time: 0, value: 0, interpolation: "linear" },
            ],
            enabled: true,
          },
          {
            id: "track-2",
            binding: {
              owner_kind: "scene",
              scene_id: "",
              target_ref: "",
              property_id: "time",
            },
            keyframes: [
              { time: 0.5, value: 0.5, interpolation: "linear" },
              { time: 1, value: 1, interpolation: "linear" },
            ],
            enabled: false,
          },
        ],
      },
      {
        id: "clip-2",
        name: "B",
        duration: 2,
        tracks: [
          {
            id: "track-3",
            binding: {
              owner_kind: "scene_node",
              scene_id: "",
              target_ref: "/box",
              property_id: "position",
            },
            keyframes: [
              { time: 0.25, value: [0, 0, 0], interpolation: "linear" },
              { time: 0.75, value: [1, 1, 1], interpolation: "linear" },
            ],
            enabled: true,
          },
        ],
      },
    ],
    sequence_instances: [],
  });

  assertEquals(markers, [0, 0.25, 0.75, 1]);
});

Deno.test("findPreviousTimelineMarker skips the current marker", () => {
  assertEquals(findPreviousTimelineMarker([0, 0.5, 1], 0.5), 0);
  assertEquals(findPreviousTimelineMarker([0, 0.5, 1], 0.0000001), null);
});

Deno.test("findNextTimelineMarker skips the current marker", () => {
  assertEquals(findNextTimelineMarker([0, 0.5, 1], 0.5), 1);
  assertEquals(findNextTimelineMarker([0, 0.5, 1], 1), null);
});

Deno.test("collectBindingMarkers filters to the selected binding", () => {
  const document: AnimationDocument = {
    scene_id: "",
    clips: [
      {
        id: "clip-1",
        name: "Timeline",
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
              { time: 0, value: 0, interpolation: "linear" },
              { time: 1, value: 1, interpolation: "linear" },
            ],
            enabled: true,
          },
          {
            id: "track-2",
            binding: {
              owner_kind: "scene_node",
              scene_id: "",
              target_ref: "/box",
              property_id: "position",
            },
            keyframes: [
              { time: 0.25, value: [0, 0, 0], interpolation: "linear" },
              { time: 0.75, value: [1, 1, 1], interpolation: "linear" },
            ],
            enabled: true,
          },
        ],
      },
    ],
    sequence_instances: [],
  };

  assertEquals(
    collectBindingMarkers(document, {
      sceneId: "",
      ownerKind: "scene_node",
      targetRef: "/box",
      propertyId: "position",
    }),
    [0.25, 0.75],
  );
});

Deno.test("hasTimelineMarkerAtTime accepts epsilon matches", () => {
  assertEquals(hasTimelineMarkerAtTime([0, 0.5, 1], 0.50000001), true);
  assertEquals(hasTimelineMarkerAtTime([0, 0.5, 1], 0.25), false);
});

Deno.test("collectSequenceAssetTimelineMarkers expands section markers and events", () => {
  const asset: AnimationSequenceAsset = {
    id: "sequence-asset-1",
    name: "Shot A",
    duration: 2,
    time_settings: {
      display_rate: 24,
      tick_resolution: 96,
      clock_source: "timeline",
    },
    markers: [{ id: "marker-1", time: 0.1, label: "shot" }],
    preview_range: { start_time: 0.2, end_time: 1.2 },
    work_range: { start_time: 0, end_time: 2 },
    camera_output_tracks: [],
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
            sequence_start_time: 0,
            sequence_end_time: 2,
            source_start_time: 0.5,
            source_end_time: 1,
            enabled: true,
            loop_mode: "loop",
            ease_in_duration: null,
            ease_out_duration: null,
            blend_in_duration: null,
            blend_out_duration: null,
            channels: [
              {
                id: "channel-1",
                channel_type: "scalar",
                keyframes: [{ time: 0, value: 0, interpolation: "linear" }],
              },
            ],
            markers: [{
              id: "section-marker-1",
              local_time: 0.25,
              label: "beat",
            }],
            events: [
              {
                id: "section-event-1",
                local_time: 0.4,
                event_name: "flash",
                payload: null,
              },
            ],
          },
        ],
      },
    ],
  };

  assertEquals(
    collectSequenceAssetTimelineMarkers(asset).map((marker) => ({
      time: marker.time,
      label: marker.label,
      kind: marker.kind,
      enabled: marker.enabled,
    })),
    [
      { time: 0.1, label: "shot", kind: "sequence_marker", enabled: true },
      { time: 0.25, label: "beat", kind: "section_marker", enabled: true },
      { time: 0.4, label: "flash", kind: "section_event", enabled: true },
      { time: 0.75, label: "beat", kind: "section_marker", enabled: true },
      { time: 0.9, label: "flash", kind: "section_event", enabled: true },
      { time: 1.25, label: "beat", kind: "section_marker", enabled: true },
      { time: 1.4, label: "flash", kind: "section_event", enabled: true },
      { time: 1.75, label: "beat", kind: "section_marker", enabled: true },
      { time: 1.9, label: "flash", kind: "section_event", enabled: true },
    ],
  );
});

Deno.test("collectSequenceAssetTimelineRanges returns preview and work ranges", () => {
  const asset: AnimationSequenceAsset = {
    id: "sequence-asset-1",
    name: "Shot A",
    duration: 2,
    time_settings: {
      display_rate: 24,
      tick_resolution: 96,
      clock_source: "timeline",
    },
    markers: [],
    preview_range: { start_time: 0.2, end_time: 1.2 },
    work_range: { start_time: 0, end_time: 2 },
    camera_output_tracks: [],
    tracks: [],
  };

  assertEquals(collectSequenceAssetTimelineRanges(asset), [
    { kind: "preview", startTime: 0.2, endTime: 1.2 },
    { kind: "work", startTime: 0, endTime: 2 },
  ]);
  assertEquals(collectSequenceAssetTimelineRanges(undefined), []);
});

Deno.test("findBindingKeyframeAtTime returns the exact matching keyframe", () => {
  const document: AnimationDocument = {
    scene_id: "",
    clips: [
      {
        id: "clip-1",
        name: "Timeline",
        duration: 1,
        tracks: [
          {
            id: "track-1",
            binding: {
              owner_kind: "scene_node",
              scene_id: "",
              target_ref: "/grid",
              property_id: "plane",
            },
            keyframes: [
              { time: 0.25, value: "xy", interpolation: "step" },
              { time: 0.75, value: "yz", interpolation: "step" },
            ],
            enabled: true,
          },
        ],
      },
    ],
    sequence_instances: [],
  };

  assertEquals(
    findBindingKeyframeAtTime(
      document,
      {
        sceneId: "",
        ownerKind: "scene_node",
        targetRef: "/grid",
        propertyId: "plane",
      },
      0.7500000001,
    )?.value,
    "yz",
  );
  assertEquals(
    findBindingKeyframeAtTime(
      document,
      {
        sceneId: "",
        ownerKind: "scene_node",
        targetRef: "/grid",
        propertyId: "plane",
      },
      0.5,
    ),
    null,
  );
});
