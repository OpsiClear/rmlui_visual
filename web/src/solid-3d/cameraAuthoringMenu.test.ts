import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import {
  collectCameraAuthoringMenuSections,
  collectCameraAuthoringRowSections,
} from "./cameraAuthoringMenu.ts";
import type {
  AnimationCameraBundle,
  AnimationDocument,
  AnimationRegistrySpec,
  AnimationSequenceAsset,
} from "../stores/animationStore.ts";

function createSpec(
  partial:
    & Partial<AnimationRegistrySpec>
    & Pick<
      AnimationRegistrySpec,
      | "owner_kind"
      | "property_id"
      | "display_name"
      | "category"
      | "value_type"
      | "default_interpolation"
      | "status"
      | "capture_supported"
      | "implemented"
    >,
): AnimationRegistrySpec {
  return {
    group: partial.category,
    ui_order: 0,
    keyable: true,
    visible_in_editor: true,
    editor_kind: partial.value_type === "quat"
      ? "quat"
      : partial.value_type === "vec3"
      ? "vec3"
      : "number",
    component_labels: partial.value_type === "quat"
      ? ["w", "x", "y", "z"]
      : partial.value_type === "vec3"
      ? ["x", "y", "z"]
      : null,
    allowed_interpolations: ["step", partial.default_interpolation],
    render_affecting: true,
    subgroup: null,
    read_only: false,
    advanced: false,
    unit: null,
    display_mode: null,
    time_display_preference: null,
    applicable_message_types: null,
    enum_values: null,
    ...partial,
  };
}

Deno.test("collectCameraAuthoringMenuSections groups camera bindings and output rows", () => {
  const registry: AnimationRegistrySpec[] = [
    createSpec({
      owner_kind: "scene",
      property_id: "time",
      display_name: "Scene Time",
      category: "Scene",
      value_type: "float",
      default_interpolation: "linear",
      status: "implemented",
      capture_supported: true,
      implemented: true,
      time_display_preference: "seconds",
    }),
    createSpec({
      owner_kind: "scene",
      property_id: "environment.hdri",
      display_name: "HDRI",
      category: "Scene",
      group: "Environment",
      value_type: "string",
      editor_kind: "string",
      component_labels: null,
      default_interpolation: "step",
      allowed_interpolations: ["step"],
      status: "implemented",
      capture_supported: true,
      implemented: true,
    }),
    createSpec({
      owner_kind: "viewport",
      property_id: "camera.position",
      display_name: "Camera Position",
      category: "Viewport / Camera",
      value_type: "vec3",
      default_interpolation: "linear",
      status: "implemented",
      capture_supported: true,
      implemented: true,
    }),
    createSpec({
      owner_kind: "viewport",
      property_id: "camera.wxyz",
      display_name: "Camera Orientation",
      category: "Viewport / Camera",
      value_type: "quat",
      default_interpolation: "slerp",
      allowed_interpolations: ["step", "linear", "slerp"],
      status: "implemented",
      capture_supported: true,
      implemented: true,
    }),
    createSpec({
      owner_kind: "viewport",
      property_id: "camera.look_at",
      display_name: "Camera Look At",
      category: "Viewport / Camera",
      value_type: "vec3",
      default_interpolation: "linear",
      status: "implemented",
      capture_supported: true,
      implemented: true,
      keyable: false,
      read_only: true,
      advanced: true,
      subgroup: "Derived",
    }),
    createSpec({
      owner_kind: "viewport",
      property_id: "camera.fov",
      display_name: "Camera FOV",
      category: "Viewport / Camera",
      value_type: "float",
      default_interpolation: "linear",
      status: "implemented",
      capture_supported: true,
      implemented: true,
    }),
    createSpec({
      owner_kind: "viewport",
      property_id: "post_fx.exposure",
      display_name: "Exposure",
      category: "Viewport / Post FX",
      group: "Viewport / Post FX",
      value_type: "float",
      default_interpolation: "linear",
      status: "implemented",
      capture_supported: true,
      implemented: true,
    }),
  ];

  const assets: AnimationSequenceAsset[] = [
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
              sequence_end_time: 2,
              source_start_time: 0,
              source_end_time: 2,
              enabled: true,
            },
          ],
        },
      ],
      markers: [],
      preview_range: null,
      work_range: null,
    },
  ];
  const cameraBundles: AnimationCameraBundle[] = [
    {
      id: "camera-bundle-1",
      asset_id: "sequence-asset-1",
      name: "Shot Camera",
      output_kind: "viewport",
      position_track_id: "sequence-track-1",
      wxyz_track_id: "sequence-track-2",
      fov_track_id: "sequence-track-3",
      scene_time_track_id: null,
    },
  ];

  const sections = collectCameraAuthoringMenuSections({
    registry,
    activeSceneId: "",
    activeBinding: {
      sceneId: "",
      ownerKind: "viewport",
      targetRef: "",
      propertyId: "camera.position",
    },
    sceneNodeTarget: null,
    sceneNodeMessageType: null,
    sequenceAssets: assets,
    cameraBundles,
  });

  assertEquals(sections.map((section) => section.label), [
    "Timing",
    "Transform",
    "Lens",
    "Output",
    "Post-FX",
    "Environment",
  ]);
  assertEquals(
    sections.find((section) => section.label === "Transform")?.items.map((
      item,
    ) => item.label),
    [
      "Viewport | Camera Orientation",
      "Viewport | Camera Position",
    ],
  );
  assertEquals(
    sections.find((section) => section.label === "Lens")?.items.map((item) =>
      item.label
    ),
    ["Viewport | Camera FOV"],
  );
  assertEquals(
    sections.find((section) => section.label === "Output")?.items.map((
      item,
    ) => ({
      label: item.label,
      selectable: item.selectable,
    })),
    [
      { label: "Bundle | Shot Camera", selectable: false },
      { label: "Track | Shot A | 1 cut | Shot Camera", selectable: false },
    ],
  );
});

Deno.test("collectCameraAuthoringRowSections reports row-level keyframe state", () => {
  const registry: AnimationRegistrySpec[] = [
    createSpec({
      owner_kind: "scene",
      property_id: "time",
      display_name: "Scene Time",
      category: "Scene",
      value_type: "float",
      default_interpolation: "linear",
      status: "implemented",
      capture_supported: true,
      implemented: true,
      time_display_preference: "seconds",
    }),
    createSpec({
      owner_kind: "viewport",
      property_id: "camera.position",
      display_name: "Camera Position",
      category: "Viewport / Camera",
      value_type: "vec3",
      default_interpolation: "linear",
      status: "implemented",
      capture_supported: true,
      implemented: true,
    }),
    createSpec({
      owner_kind: "viewport",
      property_id: "camera.fov",
      display_name: "Camera FOV",
      category: "Viewport / Camera",
      value_type: "float",
      default_interpolation: "linear",
      status: "implemented",
      capture_supported: true,
      implemented: true,
    }),
  ];

  const document: AnimationDocument = {
    scene_id: "",
    clips: [
      {
        id: "clip-1",
        name: "Shot",
        duration: 2,
        tracks: [
          {
            id: "track-time",
            binding: {
              owner_kind: "scene",
              scene_id: "",
              target_ref: "",
              property_id: "time",
            },
            enabled: true,
            keyframes: [
              {
                time: 0.25,
                value: 0.25,
                interpolation: "linear",
              },
            ],
          },
          {
            id: "track-position",
            binding: {
              owner_kind: "viewport",
              scene_id: "",
              target_ref: "",
              property_id: "camera.position",
            },
            enabled: true,
            keyframes: [
              {
                time: 0.5,
                value: [0, 1, 2],
                interpolation: "linear",
              },
              {
                time: 1.0,
                value: [1, 2, 3],
                interpolation: "linear",
              },
            ],
          },
          {
            id: "track-fov",
            binding: {
              owner_kind: "viewport",
              scene_id: "",
              target_ref: "",
              property_id: "camera.fov",
            },
            enabled: true,
            keyframes: [
              {
                time: 0.25,
                value: 60,
                interpolation: "linear",
              },
            ],
          },
        ],
      },
    ],
    sequence_instances: [],
  };
  const assets: AnimationSequenceAsset[] = [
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
              sequence_end_time: 1,
              source_start_time: 0,
              source_end_time: 1,
              enabled: true,
            },
            {
              id: "camera-output-section-2",
              target_kind: "camera_bundle",
              camera_bundle_id: "camera-bundle-2",
              sequence_start_time: 1,
              sequence_end_time: 2,
              source_start_time: 0,
              source_end_time: 1,
              enabled: true,
            },
          ],
        },
      ],
      markers: [],
      preview_range: null,
      work_range: null,
    },
  ];
  const cameraBundles: AnimationCameraBundle[] = [
    {
      id: "camera-bundle-1",
      asset_id: "sequence-asset-1",
      name: "Shot Camera A",
      output_kind: "viewport",
      position_track_id: "sequence-track-1",
      wxyz_track_id: "sequence-track-2",
      fov_track_id: "sequence-track-3",
      scene_time_track_id: null,
    },
    {
      id: "camera-bundle-2",
      asset_id: "sequence-asset-1",
      name: "Shot Camera B",
      output_kind: "viewport",
      position_track_id: "sequence-track-4",
      wxyz_track_id: "sequence-track-5",
      fov_track_id: "sequence-track-6",
      scene_time_track_id: null,
    },
  ];

  const sections = collectCameraAuthoringRowSections({
    registry,
    activeSceneId: "",
    activeBinding: {
      sceneId: "",
      ownerKind: "viewport",
      targetRef: "",
      propertyId: "camera.position",
    },
    sceneNodeTarget: null,
    sceneNodeMessageType: null,
    sequenceAssets: assets,
    cameraBundles,
    document,
    currentTime: 0.5,
  });

  assertEquals(
    sections.find((section) => section.label === "Transform")?.items,
    [
      {
        id: "|viewport||camera.position",
        label: "Viewport | Camera Position",
        selectable: true,
        rowKind: "binding",
        selected: true,
        markers: [0.5, 1.0],
        markerCount: 2,
        hasKeyAtCurrentTime: true,
        canJumpToPreviousKey: false,
        canJumpToNextKey: true,
        canAddKey: false,
        canOverwriteKey: true,
        canDeleteKey: true,
        statusText: null,
        createTargets: [],
        laneSegments: [],
      },
    ],
  );
  assertEquals(
    sections.find((section) => section.label === "Lens")?.items,
    [
      {
        id: "|viewport||camera.fov",
        label: "Viewport | Camera FOV",
        selectable: true,
        rowKind: "binding",
        selected: false,
        markers: [0.25],
        markerCount: 1,
        hasKeyAtCurrentTime: false,
        canJumpToPreviousKey: true,
        canJumpToNextKey: false,
        canAddKey: true,
        canOverwriteKey: false,
        canDeleteKey: false,
        statusText: null,
        createTargets: [],
        laneSegments: [],
      },
    ],
  );
  assertEquals(
    sections.find((section) => section.label === "Timing")?.items,
    [
      {
        id: "|scene||time",
        label: "Scene | Scene Time",
        selectable: true,
        rowKind: "binding",
        selected: false,
        markers: [0.25],
        markerCount: 1,
        hasKeyAtCurrentTime: false,
        canJumpToPreviousKey: true,
        canJumpToNextKey: false,
        canAddKey: true,
        canOverwriteKey: false,
        canDeleteKey: false,
        statusText: null,
        createTargets: [],
        laneSegments: [],
      },
    ],
  );
  assertEquals(
    sections.find((section) => section.label === "Output")?.items,
    [
      {
        id: "bundle:camera-bundle-1",
        label: "Bundle | Shot Camera A",
        selectable: false,
        rowKind: "camera_bundle",
        selected: false,
        markers: [0],
        markerCount: 1,
        hasKeyAtCurrentTime: true,
        canJumpToPreviousKey: true,
        canJumpToNextKey: false,
        canAddKey: false,
        canOverwriteKey: false,
        canDeleteKey: false,
        statusText: "1 cut | Active output",
        createTargets: [],
        laneSegments: [],
      },
      {
        id: "bundle:camera-bundle-2",
        label: "Bundle | Shot Camera B",
        selectable: false,
        rowKind: "camera_bundle",
        selected: false,
        markers: [1],
        markerCount: 1,
        hasKeyAtCurrentTime: false,
        canJumpToPreviousKey: false,
        canJumpToNextKey: true,
        canAddKey: false,
        canOverwriteKey: false,
        canDeleteKey: false,
        statusText: "1 cut",
        createTargets: [],
        laneSegments: [],
      },
      {
        id: "output:sequence-asset-1:camera-output-track-1",
        label: "Track | Shot A | 2 cuts | Shot Camera A / Shot Camera B",
        selectable: false,
        rowKind: "camera_output_track",
        selected: false,
        markers: [0, 1],
        markerCount: 2,
        hasKeyAtCurrentTime: true,
        canJumpToPreviousKey: true,
        canJumpToNextKey: true,
        canAddKey: false,
        canOverwriteKey: false,
        canDeleteKey: false,
        statusText: "2 cuts | Active Shot Camera A",
        createTargets: [
          {
            kind: "camera_output_track",
            assetId: "sequence-asset-1",
            trackId: "camera-output-track-1",
            cameraBundleId: "camera-bundle-1",
            label: "Shot Camera A",
            sequenceDuration: 2,
            sourceStartTime: 0,
            sourceEndTime: 2,
            availableAtCurrentTime: false,
          },
          {
            kind: "camera_output_track",
            assetId: "sequence-asset-1",
            trackId: "camera-output-track-1",
            cameraBundleId: "camera-bundle-2",
            label: "Shot Camera B",
            sequenceDuration: 2,
            sourceStartTime: 0,
            sourceEndTime: 2,
            availableAtCurrentTime: false,
          },
        ],
        cameraBundleOptions: [
          { id: "camera-bundle-1", label: "Shot Camera A" },
          { id: "camera-bundle-2", label: "Shot Camera B" },
        ],
        laneSegments: [
          {
            kind: "camera_output_section",
            assetId: "sequence-asset-1",
            trackId: "camera-output-track-1",
            sectionId: "camera-output-section-1",
            startTime: 0,
            endTime: 1,
            sourceStartTime: 0,
            sourceEndTime: 1,
            label: "Shot Camera A",
            active: true,
            enabled: true,
            loopMode: null,
            cameraBundleId: "camera-bundle-1",
          },
          {
            kind: "camera_output_section",
            assetId: "sequence-asset-1",
            trackId: "camera-output-track-1",
            sectionId: "camera-output-section-2",
            startTime: 1,
            endTime: 2,
            sourceStartTime: 0,
            sourceEndTime: 1,
            label: "Shot Camera B",
            active: false,
            enabled: true,
            loopMode: null,
            cameraBundleId: "camera-bundle-2",
          },
        ],
      },
    ],
  );
});

Deno.test("collectCameraAuthoringRowSections exposes per-bundle create targets for output rows", () => {
  const sections = collectCameraAuthoringRowSections({
    registry: [],
    activeSceneId: "",
    activeBinding: null,
    sceneNodeTarget: null,
    sceneNodeMessageType: null,
    sequenceAssets: [
      {
        id: "master-asset",
        name: "Master",
        duration: 6,
        time_settings: {
          display_rate: 24,
          tick_resolution: 96,
          clock_source: "timeline",
        },
        tracks: [],
        camera_output_tracks: [
          {
            id: "camera-output-track-1",
            output_kind: "viewport",
            enabled: true,
            sections: [],
          },
        ],
        markers: [],
        preview_range: { start_time: 0.5, end_time: 4.5 },
        work_range: { start_time: 0.0, end_time: 6.0 },
      },
      {
        id: "bundle-asset-a",
        name: "Bundle A Asset",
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
      {
        id: "bundle-asset-b",
        name: "Bundle B Asset",
        duration: 0,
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
    cameraBundles: [
      {
        id: "camera-bundle-1",
        asset_id: "bundle-asset-a",
        name: "Shot Camera A",
        output_kind: "viewport",
        position_track_id: "sequence-track-1",
        wxyz_track_id: "sequence-track-2",
        fov_track_id: "sequence-track-3",
        scene_time_track_id: null,
      },
      {
        id: "camera-bundle-2",
        asset_id: "bundle-asset-b",
        name: "Shot Camera B",
        output_kind: "viewport",
        position_track_id: "sequence-track-4",
        wxyz_track_id: "sequence-track-5",
        fov_track_id: "sequence-track-6",
        scene_time_track_id: null,
      },
    ],
    document: undefined,
    currentTime: 1.0,
  });

  assertEquals(
    sections.find((section) => section.label === "Output")?.items,
    [
      {
        id: "bundle:camera-bundle-1",
        label: "Bundle | Shot Camera A",
        selectable: false,
        rowKind: "camera_bundle",
        selected: false,
        markers: [],
        markerCount: 0,
        hasKeyAtCurrentTime: false,
        canJumpToPreviousKey: false,
        canJumpToNextKey: false,
        canAddKey: false,
        canOverwriteKey: false,
        canDeleteKey: false,
        // No output track sections reference this bundle, so the impl surfaces
        // the "unused" hint (see bundleRowStatusText in cameraAuthoringMenu.ts).
        statusText: "Unused by output tracks",
        createTargets: [],
        laneSegments: [],
      },
      {
        id: "bundle:camera-bundle-2",
        label: "Bundle | Shot Camera B",
        selectable: false,
        rowKind: "camera_bundle",
        selected: false,
        markers: [],
        markerCount: 0,
        hasKeyAtCurrentTime: false,
        canJumpToPreviousKey: false,
        canJumpToNextKey: false,
        canAddKey: false,
        canOverwriteKey: false,
        canDeleteKey: false,
        statusText: "Unused by output tracks",
        createTargets: [],
        laneSegments: [],
      },
      {
        id: "output:master-asset:camera-output-track-1",
        label: "Track | Master | 0 cuts",
        selectable: false,
        rowKind: "camera_output_track",
        selected: false,
        markers: [],
        markerCount: 0,
        rangeBoundaries: [0, 0.5, 4.5, 6],
        hasKeyAtCurrentTime: false,
        canJumpToPreviousKey: false,
        canJumpToNextKey: false,
        canAddKey: false,
        canOverwriteKey: false,
        canDeleteKey: false,
        // The output row treats a track with zero enabled sections as
        // disabled (see outputRowStatusText in cameraAuthoringMenu.ts), so an
        // empty track surfaces the "Track disabled" suffix regardless of the
        // track-level enabled flag.
        statusText: "0 cuts | Track disabled",
        createTargets: [
          {
            kind: "camera_output_track",
            assetId: "master-asset",
            trackId: "camera-output-track-1",
            cameraBundleId: "camera-bundle-1",
            label: "Shot Camera A",
            sequenceDuration: 2,
            sourceStartTime: 0,
            sourceEndTime: 2,
            availableAtCurrentTime: true,
          },
          {
            kind: "camera_output_track",
            assetId: "master-asset",
            trackId: "camera-output-track-1",
            cameraBundleId: "camera-bundle-2",
            label: "Shot Camera B",
            sequenceDuration: 1 / 24,
            sourceStartTime: 0,
            sourceEndTime: 0,
            availableAtCurrentTime: true,
          },
        ],
        cameraBundleOptions: [
          { id: "camera-bundle-1", label: "Shot Camera A" },
          { id: "camera-bundle-2", label: "Shot Camera B" },
        ],
        laneSegments: [],
      },
    ],
  );
});

Deno.test("collectCameraAuthoringRowSections exposes sequence sections on binding rows", () => {
  const registry: AnimationRegistrySpec[] = [
    createSpec({
      owner_kind: "viewport",
      property_id: "camera.position",
      display_name: "Camera Position",
      category: "Viewport / Camera",
      value_type: "vec3",
      default_interpolation: "linear",
      status: "implemented",
      capture_supported: true,
      implemented: true,
    }),
  ];

  const sections = collectCameraAuthoringRowSections({
    registry,
    activeSceneId: "",
    activeBinding: {
      sceneId: "",
      ownerKind: "viewport",
      targetRef: "",
      propertyId: "camera.position",
    },
    sceneNodeTarget: null,
    sceneNodeMessageType: null,
    sequenceAssets: [
      {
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
              owner_kind: "viewport",
              target_ref: "",
              property_id: "camera.position",
            },
            enabled: true,
            sections: [
              {
                id: "section-1",
                sequence_start_time: 0.25,
                sequence_end_time: 1.25,
                source_start_time: 0.0,
                source_end_time: 1.0,
                enabled: true,
                loop_mode: "none",
                ease_in_duration: null,
                ease_out_duration: null,
                blend_in_duration: null,
                blend_out_duration: null,
                channels: [],
                markers: [],
                events: [],
              },
            ],
          },
        ],
        camera_output_tracks: [],
        markers: [],
        preview_range: null,
        work_range: null,
      },
    ],
    cameraBundles: [],
    document: undefined,
    currentTime: 0.75,
  });

  assertEquals(
    sections.find((section) => section.label === "Transform")?.items,
    [
      {
        id: "|viewport||camera.position",
        label: "Viewport | Camera Position",
        selectable: true,
        rowKind: "binding",
        selected: true,
        markers: [],
        markerCount: 0,
        hasKeyAtCurrentTime: false,
        canJumpToPreviousKey: false,
        canJumpToNextKey: false,
        canAddKey: true,
        canOverwriteKey: false,
        canDeleteKey: false,
        statusText: "1 section | Active Shot A",
        createTargets: [
          {
            kind: "sequence_track",
            assetId: "sequence-asset-1",
            trackId: "sequence-track-1",
            label: "Shot A",
            availableAtCurrentTime: false,
          },
        ],
        laneSegments: [
          {
            kind: "sequence_section",
            assetId: "sequence-asset-1",
            trackId: "sequence-track-1",
            sectionId: "section-1",
            startTime: 0.25,
            endTime: 1.25,
            sourceStartTime: 0,
            sourceEndTime: 1,
            label: "Shot A",
            active: true,
            enabled: true,
            loopMode: "none",
          },
        ],
      },
    ],
  );
});

Deno.test("collectCameraAuthoringRowSections exposes per-track create targets for binding rows", () => {
  const registry: AnimationRegistrySpec[] = [
    createSpec({
      owner_kind: "scene",
      property_id: "time",
      display_name: "Scene Time",
      category: "Scene",
      value_type: "float",
      default_interpolation: "linear",
      status: "implemented",
      capture_supported: true,
      implemented: true,
    }),
  ];

  const sections = collectCameraAuthoringRowSections({
    registry,
    activeSceneId: "",
    activeBinding: {
      sceneId: "",
      ownerKind: "scene",
      targetRef: "",
      propertyId: "time",
    },
    sceneNodeTarget: null,
    sceneNodeMessageType: null,
    sequenceAssets: [
      {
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
                sequence_start_time: 0.0,
                sequence_end_time: 0.5,
                source_start_time: 0.0,
                source_end_time: 0.5,
                enabled: true,
                loop_mode: "none",
                ease_in_duration: null,
                ease_out_duration: null,
                blend_in_duration: null,
                blend_out_duration: null,
                channels: [],
                markers: [],
                events: [],
              },
            ],
          },
        ],
        camera_output_tracks: [],
        markers: [],
        preview_range: null,
        work_range: null,
      },
      {
        id: "sequence-asset-2",
        name: "Shot B",
        duration: 2,
        time_settings: {
          display_rate: 24,
          tick_resolution: 96,
          clock_source: "timeline",
        },
        tracks: [
          {
            id: "sequence-track-2",
            binding: {
              owner_kind: "scene",
              target_ref: "",
              property_id: "time",
            },
            enabled: true,
            sections: [],
          },
        ],
        camera_output_tracks: [],
        markers: [],
        preview_range: null,
        work_range: null,
      },
    ],
    cameraBundles: [],
    document: undefined,
    currentTime: 0.0,
  });

  assertEquals(
    sections.find((section) => section.label === "Timing")?.items[0]
      .createTargets,
    [
      {
        kind: "sequence_track",
        assetId: "sequence-asset-1",
        trackId: "sequence-track-1",
        label: "Shot A",
        availableAtCurrentTime: false,
      },
      {
        kind: "sequence_track",
        assetId: "sequence-asset-2",
        trackId: "sequence-track-2",
        label: "Shot B",
        availableAtCurrentTime: true,
      },
    ],
  );
});

Deno.test("collectCameraAuthoringRowSections exposes preview and work range boundaries", () => {
  const registry: AnimationRegistrySpec[] = [
    createSpec({
      owner_kind: "scene",
      property_id: "time",
      display_name: "Scene Time",
      category: "Scene",
      value_type: "float",
      default_interpolation: "linear",
      status: "implemented",
      capture_supported: true,
      implemented: true,
    }),
  ];

  const sections = collectCameraAuthoringRowSections({
    registry,
    activeSceneId: "",
    activeBinding: {
      sceneId: "",
      ownerKind: "scene",
      targetRef: "",
      propertyId: "time",
    },
    sceneNodeTarget: null,
    sceneNodeMessageType: null,
    sequenceAssets: [
      {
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
            sections: [],
          },
        ],
        camera_output_tracks: [],
        markers: [],
        preview_range: { start_time: 0.2, end_time: 1.4 },
        work_range: { start_time: 0.0, end_time: 1.8 },
      },
    ],
    cameraBundles: [],
    document: undefined,
    currentTime: 0.0,
  });

  assertEquals(
    sections.find((section) => section.label === "Timing")?.items[0]
      .rangeBoundaries,
    [0, 0.2, 1.4, 1.8],
  );
});
