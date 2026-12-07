import {
  assert,
  assertEquals,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
import * as THREE from "three";

import {
  createPivotControls,
  createTransformControls,
  readGizmoCameraControl,
  readGizmoHoverMutable,
  readGizmoViewerResources,
  sameGizmoViewerResources,
} from "./gizmoFactories.ts";
import { createFactoryTestContext } from "./factoryTestUtils.ts";
import { tryExtractedFactory } from "./index.ts";

const transformMessage = {
  type: "TransformControlsMessage" as const,
  name: "/transform",
  scene_id: "",
  props: {
    scale: 1,
    line_width: 1,
    fixed: false,
    active_axes: [true, true, true] as [boolean, boolean, boolean],
    mode: "translate" as const,
    translation_limits: [
      [-1, 1],
      [-2, 2],
      [-3, 3],
    ] as [[number, number], [number, number], [number, number]],
    rotation_limits: [
      [-Math.PI, Math.PI],
      [-Math.PI, Math.PI],
      [-Math.PI, Math.PI],
    ] as [[number, number], [number, number], [number, number]],
    depth_test: true,
    opacity: 1,
    space: "world" as const,
  },
};

const pivotMessage = {
  type: "PivotControlsMessage" as const,
  name: "/pivot",
  scene_id: "",
  props: {
    scale: 1,
    line_width: 1,
    fixed: false,
    active_axes: [true, true, true] as [boolean, boolean, boolean],
    disable_axes: false,
    disable_sliders: false,
    disable_rotations: false,
    translation_limits: [
      [-1, 1],
      [-2, 2],
      [-3, 3],
    ] as [[number, number], [number, number], [number, number]],
    rotation_limits: [
      [-Math.PI, Math.PI],
      [-Math.PI, Math.PI],
      [-Math.PI, Math.PI],
    ] as [[number, number], [number, number], [number, number]],
    depth_test: true,
    opacity: 1,
    axis_colors: [
      [255, 0, 0],
      [0, 255, 0],
      [0, 0, 255],
    ] as [
      [number, number, number],
      [number, number, number],
      [number, number, number],
    ],
    hover_color: [255, 255, 0] as [number, number, number],
  },
};

Deno.test("createTransformControls returns a named group and imperative hook", () => {
  const result = createTransformControls(
    transformMessage,
    createFactoryTestContext(),
  );
  const object = result.makeObject();
  assert(object instanceof THREE.Group);
  assertEquals(object.name, "transform_controls:/transform");
  assertEquals(typeof result.setupImperative, "function");
});

Deno.test("createPivotControls returns a named group and imperative hook", () => {
  const result = createPivotControls(
    pivotMessage,
    createFactoryTestContext(),
  );
  const object = result.makeObject();
  assert(object instanceof THREE.Group);
  assertEquals(object.name, "pivot_controls:/pivot");
  assertEquals(typeof result.setupImperative, "function");
});

Deno.test("readGizmoViewerResources returns null until the viewport and wrapper are bound", () => {
  const context = createFactoryTestContext();
  const viewer = context.viewer!;
  const container = new THREE.Group();

  assertEquals(readGizmoViewerResources(viewer, container), null);

  const camera = new THREE.PerspectiveCamera();
  const canvas = { nodeName: "CANVAS" } as HTMLCanvasElement;
  const scene = new THREE.Scene();
  viewer.viewport.camera = camera;
  viewer.viewport.canvas = canvas;
  viewer.viewport.scene = scene;

  assertEquals(readGizmoViewerResources(viewer, container), null);

  const wrapper = new THREE.Group();
  wrapper.add(container);

  assertEquals(readGizmoViewerResources(viewer, container), {
    camera,
    canvas,
    scene,
    wrapper,
  });
});

Deno.test("sameGizmoViewerResources compares resource identity including the wrapper", () => {
  const camera = new THREE.PerspectiveCamera();
  const canvas = { nodeName: "CANVAS" } as HTMLCanvasElement;
  const scene = new THREE.Scene();
  const wrapper = new THREE.Group();
  const first = { camera, canvas, scene, wrapper };
  const second = { camera, canvas, scene, wrapper };
  const differentWrapper = {
    camera,
    canvas,
    scene,
    wrapper: new THREE.Group(),
  };

  assertEquals(sameGizmoViewerResources(first, second), true);
  assertEquals(sameGizmoViewerResources(first, differentWrapper), false);
  assertEquals(sameGizmoViewerResources(first, null), false);
});

Deno.test("gizmo helper readers expose focused camera control and hover mutable access", () => {
  const context = createFactoryTestContext();
  const viewer = context.viewer!;
  const cameraControl = { enabled: true };
  viewer.viewport.cameraControl = cameraControl;

  assert(readGizmoCameraControl(viewer) === cameraControl);
  assert(readGizmoHoverMutable(viewer) === viewer.interaction);
});

Deno.test("tryExtractedFactory dispatches extracted gizmo node types", () => {
  const context = createFactoryTestContext();
  assert(tryExtractedFactory(transformMessage, context) !== null);
  assert(tryExtractedFactory(pivotMessage, context) !== null);
});
