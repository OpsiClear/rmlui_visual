import {
  assert,
  assertEquals,
} from "https://deno.land/std@0.224.0/assert/mod.ts";

import type { SceneNodeMessage } from "../../WebsocketMessages.ts";
import { createFactoryTestContext } from "./factoryTestUtils.ts";
import { tryExtractedFactory } from "./index.ts";

function asBytes(
  values: Float32Array | Uint16Array | Uint32Array | Uint8Array,
): Uint8Array<ArrayBuffer> {
  const buffer = new ArrayBuffer(values.byteLength);
  new Uint8Array(buffer).set(
    new Uint8Array(values.buffer, values.byteOffset, values.byteLength),
  );
  return new Uint8Array(buffer) as Uint8Array<ArrayBuffer>;
}

const triangleVertices = asBytes(
  new Float32Array([
    0,
    0,
    0,
    1,
    0,
    0,
    0,
    1,
    0,
  ]),
);
const triangleFaces = asBytes(new Uint32Array([0, 1, 2]));
const singleQuaternion = asBytes(new Float32Array([1, 0, 0, 0]));
const singlePosition = asBytes(new Float32Array([0, 0, 0]));
const singleColor = asBytes(new Uint8Array([255, 0, 0]));
const emptyGlb = asBytes(new Uint8Array());

const dispatchFixtures = {
  CameraFrustumMessage: {
    type: "CameraFrustumMessage",
    name: "/camera",
    scene_id: "",
    props: {
      fov: Math.PI / 3,
      aspect: 1,
      scale: 1,
      line_width: 1,
      color: [255, 0, 0],
      _format: "jpeg",
      _image_data: null,
      cast_shadow: false,
      receive_shadow: false,
      variant: "wireframe",
      image_position: "far",
    },
  },
  BatchedCameraFrustumsMessage: {
    type: "BatchedCameraFrustumsMessage",
    name: "/batched-camera",
    scene_id: "",
    props: {
      batched_wxyzs: singleQuaternion,
      batched_positions: singlePosition,
      batched_colors: singleColor,
      fov: Math.PI / 3,
      aspect: 1,
      scale: 1,
      line_width: 1,
      batched_fovs: null,
      batched_aspects: null,
    },
  },
  GlbMessage: {
    type: "GlbMessage",
    name: "/glb",
    scene_id: "",
    props: {
      glb_data: emptyGlb,
      scale: 1,
      cast_shadow: false,
      receive_shadow: false,
    },
  },
  FrameMessage: {
    type: "FrameMessage",
    name: "/frame",
    scene_id: "",
    props: {
      show_axes: true,
      axes_length: 1,
      axes_radius: 0.05,
      origin_radius: 0.1,
      origin_color: [255, 255, 255],
    },
  },
  BatchedAxesMessage: {
    type: "BatchedAxesMessage",
    name: "/batched-axes",
    scene_id: "",
    props: {
      batched_wxyzs: singleQuaternion,
      batched_positions: singlePosition,
      batched_scales: null,
      axes_length: 1,
      axes_radius: 0.05,
    },
  },
  GridMessage: {
    type: "GridMessage",
    name: "/grid",
    scene_id: "",
    props: {
      width: 1,
      height: 1,
      plane: "xz",
      cell_color: [100, 100, 100],
      cell_thickness: 1,
      cell_size: 1,
      section_color: [200, 200, 200],
      section_thickness: 1,
      section_size: 5,
      infinite_grid: false,
      fade_distance: 0,
      fade_strength: 0,
      fade_from: "origin",
      shadow_opacity: 0,
    },
  },
  LabelMessage: {
    type: "LabelMessage",
    name: "/label",
    scene_id: "",
    props: {
      text: "label",
      font_size_mode: "screen",
      font_screen_scale: 1,
      font_scene_height: 0.1,
      depth_test: true,
      anchor: "top-left",
    },
  },
  Gui3DMessage: {
    type: "Gui3DMessage",
    name: "/gui",
    scene_id: "",
    props: {
      order: 0,
      container_uuid: "container",
    },
  },
  PointCloudMessage: {
    type: "PointCloudMessage",
    name: "/points",
    scene_id: "",
    props: {
      points: singlePosition,
      colors: singleColor,
      point_size: 1,
      point_shape: "circle",
      precision: "float32",
    },
  },
  DirectionalLightMessage: {
    type: "DirectionalLightMessage",
    name: "/dir-light",
    scene_id: "",
    props: {
      color: [255, 255, 255],
      intensity: 1,
      cast_shadow: false,
    },
  },
  AmbientLightMessage: {
    type: "AmbientLightMessage",
    name: "/ambient-light",
    scene_id: "",
    props: {
      color: [255, 255, 255],
      intensity: 1,
    },
  },
  HemisphereLightMessage: {
    type: "HemisphereLightMessage",
    name: "/hemi-light",
    scene_id: "",
    props: {
      sky_color: [255, 255, 255],
      ground_color: [0, 0, 0],
      intensity: 1,
    },
  },
  PointLightMessage: {
    type: "PointLightMessage",
    name: "/point-light",
    scene_id: "",
    props: {
      color: [255, 255, 255],
      intensity: 1,
      distance: 10,
      decay: 2,
      cast_shadow: false,
    },
  },
  RectAreaLightMessage: {
    type: "RectAreaLightMessage",
    name: "/rect-light",
    scene_id: "",
    props: {
      color: [255, 255, 255],
      intensity: 1,
      width: 1,
      height: 1,
    },
  },
  SpotLightMessage: {
    type: "SpotLightMessage",
    name: "/spot-light",
    scene_id: "",
    props: {
      color: [255, 255, 255],
      intensity: 1,
      distance: 10,
      angle: 0.5,
      penumbra: 0,
      decay: 2,
      cast_shadow: false,
    },
  },
  MeshMessage: {
    type: "MeshMessage",
    name: "/mesh",
    scene_id: "",
    props: {
      vertices: triangleVertices,
      faces: triangleFaces,
      color: [255, 0, 0],
      wireframe: false,
      opacity: null,
      flat_shading: false,
      side: "front",
      material: "standard",
      cast_shadow: false,
      receive_shadow: false,
    },
  },
  BoxMessage: {
    type: "BoxMessage",
    name: "/box",
    scene_id: "",
    props: {
      dimensions: [1, 1, 1],
      color: [255, 0, 0],
      wireframe: false,
      opacity: null,
      flat_shading: false,
      side: "front",
      material: "standard",
      cast_shadow: false,
      receive_shadow: false,
    },
  },
  IcosphereMessage: {
    type: "IcosphereMessage",
    name: "/icosphere",
    scene_id: "",
    props: {
      radius: 1,
      subdivisions: 1,
      color: [255, 0, 0],
      wireframe: false,
      opacity: null,
      flat_shading: false,
      side: "front",
      material: "standard",
      cast_shadow: false,
      receive_shadow: false,
    },
  },
  CylinderMessage: {
    type: "CylinderMessage",
    name: "/cylinder",
    scene_id: "",
    props: {
      radius: 1,
      height: 1,
      radial_segments: 8,
      color: [255, 0, 0],
      wireframe: false,
      opacity: null,
      flat_shading: false,
      side: "front",
      material: "standard",
      cast_shadow: false,
      receive_shadow: false,
    },
  },
  SkinnedMeshMessage: {
    type: "SkinnedMeshMessage",
    name: "/skinned",
    scene_id: "",
    props: {
      vertices: triangleVertices,
      faces: triangleFaces,
      color: [255, 0, 0],
      wireframe: false,
      opacity: null,
      flat_shading: false,
      side: "front",
      material: "standard",
      cast_shadow: false,
      receive_shadow: false,
      bone_wxyzs: singleQuaternion,
      bone_positions: singlePosition,
      skin_indices: asBytes(new Uint16Array([0, 0, 0, 0])),
      skin_weights: asBytes(new Float32Array([1, 0, 0, 0])),
    },
  },
  BatchedMeshesMessage: {
    type: "BatchedMeshesMessage",
    name: "/batched-meshes",
    scene_id: "",
    props: {
      batched_wxyzs: singleQuaternion,
      batched_positions: singlePosition,
      batched_scales: null,
      lod: "off",
      vertices: triangleVertices,
      faces: triangleFaces,
      batched_colors: singleColor,
      wireframe: false,
      opacity: null,
      flat_shading: false,
      side: "front",
      material: "standard",
      cast_shadow: false,
      receive_shadow: false,
    },
  },
  BatchedGlbMessage: {
    type: "BatchedGlbMessage",
    name: "/batched-glb",
    scene_id: "",
    props: {
      batched_wxyzs: singleQuaternion,
      batched_positions: singlePosition,
      batched_scales: null,
      lod: "off",
      glb_data: emptyGlb,
      cast_shadow: false,
      receive_shadow: false,
    },
  },
  TransformControlsMessage: {
    type: "TransformControlsMessage",
    name: "/transform",
    scene_id: "",
    props: {
      scale: 1,
      line_width: 1,
      fixed: false,
      active_axes: [true, true, true],
      mode: "translate",
      translation_limits: [
        [-1, 1],
        [-1, 1],
        [-1, 1],
      ],
      rotation_limits: [
        [-Math.PI, Math.PI],
        [-Math.PI, Math.PI],
        [-Math.PI, Math.PI],
      ],
      depth_test: true,
      opacity: 1,
      space: "world",
    },
  },
  PivotControlsMessage: {
    type: "PivotControlsMessage",
    name: "/pivot",
    scene_id: "",
    props: {
      scale: 1,
      line_width: 1,
      fixed: false,
      active_axes: [true, true, true],
      disable_axes: false,
      disable_sliders: false,
      disable_rotations: false,
      translation_limits: [
        [-1, 1],
        [-1, 1],
        [-1, 1],
      ],
      rotation_limits: [
        [-Math.PI, Math.PI],
        [-Math.PI, Math.PI],
        [-Math.PI, Math.PI],
      ],
      depth_test: true,
      opacity: 1,
      axis_colors: [
        [255, 0, 0],
        [0, 255, 0],
        [0, 0, 255],
      ],
      hover_color: [255, 255, 0],
    },
  },
  ImageMessage: {
    type: "ImageMessage",
    name: "/image",
    scene_id: "",
    props: {
      _format: "jpeg",
      _data: emptyGlb,
      render_width: 1,
      render_height: 1,
      cast_shadow: false,
      receive_shadow: false,
    },
  },
  LineSegmentsMessage: {
    type: "LineSegmentsMessage",
    name: "/segments",
    scene_id: "",
    props: {
      points: asBytes(new Float32Array([0, 0, 0, 1, 0, 0])),
      line_width: 1,
      colors: singleColor,
    },
  },
  CatmullRomSplineMessage: {
    type: "CatmullRomSplineMessage",
    name: "/catmull",
    scene_id: "",
    props: {
      points: asBytes(new Float32Array([0, 0, 0, 1, 0, 0])),
      curve_type: "centripetal",
      tension: 0.5,
      closed: false,
      line_width: 1,
      color: [255, 0, 0],
      segments: 2,
    },
  },
  CubicBezierSplineMessage: {
    type: "CubicBezierSplineMessage",
    name: "/bezier",
    scene_id: "",
    props: {
      points: asBytes(new Float32Array([0, 0, 0, 1, 0, 0])),
      control_points: asBytes(new Float32Array([0.25, 0.5, 0, 0.75, 0.5, 0])),
      line_width: 1,
      color: [255, 0, 0],
      segments: 2,
    },
  },
  GaussianSplatsMessage: {
    type: "GaussianSplatsMessage",
    name: "/splats",
    scene_id: "",
    props: {
      centers: singlePosition,
      scales: singlePosition,
      wxyzs: singleQuaternion,
      rgbs: singleColor,
      opacities: asBytes(new Uint8Array([255])),
    },
  },
} satisfies {
  [K in SceneNodeMessage["type"]]: Extract<SceneNodeMessage, { type: K }>;
};

Deno.test("tryExtractedFactory covers the full SceneNodeMessage union", () => {
  const messages = Object.values(dispatchFixtures);
  const context = createFactoryTestContext();

  assertEquals(messages.length, 29);

  for (const message of messages) {
    const result = tryExtractedFactory(message, context);
    assert(result !== null, `Expected extracted factory for ${message.type}`);
  }
});
