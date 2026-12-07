import {
  assert,
  assertEquals,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
import * as THREE from "three";

import {
  createBatchedCameraFrustums,
  createCameraFrustum,
  readBatchedFrustumCameraControl,
  readBatchedFrustumHoverMutable,
  readBatchedFrustumPreferredRenderer,
  readBatchedFrustumViewportResources,
  sameBatchedFrustumViewportResources,
  shouldRebuildBatchedFrustumsForRenderer,
} from "./cameraFactories.ts";
import { createFactoryTestContext } from "./factoryTestUtils.ts";
import { tryExtractedFactory } from "./index.ts";

const baseMessage = {
  type: "CameraFrustumMessage" as const,
  name: "/camera",
  scene_id: "",
  props: {
    fov: Math.PI / 3,
    aspect: 16 / 9,
    scale: 1,
    line_width: 2,
    color: [12, 34, 56] as [number, number, number],
    _format: "jpeg" as const,
    _image_data: null,
    cast_shadow: false,
    receive_shadow: false,
    variant: "wireframe" as const,
    image_position: "far" as const,
  },
};

function asBytes(values: Float32Array): Uint8Array<ArrayBuffer> {
  const buffer = new ArrayBuffer(values.byteLength);
  new Uint8Array(buffer).set(
    new Uint8Array(values.buffer, values.byteOffset, values.byteLength),
  );
  return new Uint8Array(buffer) as Uint8Array<ArrayBuffer>;
}

const batchedMessage = {
  type: "BatchedCameraFrustumsMessage" as const,
  name: "/batched-camera",
  scene_id: "",
  props: {
    batched_wxyzs: asBytes(new Float32Array([1, 0, 0, 0])),
    batched_positions: asBytes(new Float32Array([0, 0, 0])),
    batched_colors: new Uint8Array([255, 0, 0]),
    fov: Math.PI / 3,
    aspect: 16 / 9,
    scale: 1,
    line_width: 2,
    batched_fovs: null,
    batched_aspects: null,
  },
};

Deno.test("createCameraFrustum returns a group and imperative hook", () => {
  const result = createCameraFrustum(baseMessage);
  const object = result.makeObject();
  assert(object instanceof THREE.Group);
  assertEquals(typeof result.setupImperative, "function");
});

Deno.test("tryExtractedFactory dispatches extracted camera frustum nodes", () => {
  const result = tryExtractedFactory(baseMessage);
  assert(result !== null);
  assertEquals(typeof result.setupImperative, "function");
});

Deno.test("createBatchedCameraFrustums returns a group and imperative hook", () => {
  const result = createBatchedCameraFrustums(
    batchedMessage,
    createFactoryTestContext(),
  );
  const object = result.makeObject();
  assert(object instanceof THREE.Group);
  assertEquals(
    result.computeClickInstanceIndexFromInstanceId?.(7),
    7,
  );
  assertEquals(typeof result.setupImperative, "function");
});

Deno.test("readBatchedFrustumViewportResources returns null until the viewport is bound", () => {
  const context = createFactoryTestContext();
  assertEquals(readBatchedFrustumViewportResources(context.viewer!), null);

  const camera = new THREE.PerspectiveCamera();
  const canvas = { nodeName: "CANVAS" } as HTMLCanvasElement;
  const scene = new THREE.Scene();
  context.viewer!.viewport.camera = camera;
  context.viewer!.viewport.canvas = canvas;
  context.viewer!.viewport.scene = scene;

  assertEquals(readBatchedFrustumViewportResources(context.viewer!), {
    camera,
    canvas,
    scene,
  });
});

Deno.test("sameBatchedFrustumViewportResources compares resource identity", () => {
  const camera = new THREE.PerspectiveCamera();
  const canvas = { nodeName: "CANVAS" } as HTMLCanvasElement;
  const scene = new THREE.Scene();
  const first = { camera, canvas, scene };
  const second = { camera, canvas, scene };
  const different = {
    camera: new THREE.PerspectiveCamera(),
    canvas,
    scene,
  };

  assertEquals(sameBatchedFrustumViewportResources(first, second), true);
  assertEquals(sameBatchedFrustumViewportResources(first, different), false);
  assertEquals(sameBatchedFrustumViewportResources(first, null), false);
});

Deno.test("readBatchedFrustumPreferredRenderer prefers the live viewport renderer", () => {
  const context = createFactoryTestContext();
  const contextRenderer = {} as THREE.WebGLRenderer;
  assertEquals(
    readBatchedFrustumPreferredRenderer(context.viewer!, contextRenderer),
    contextRenderer,
  );

  const liveRenderer = {} as THREE.WebGLRenderer;
  context.viewer!.viewport.gl = liveRenderer;

  assertEquals(
    readBatchedFrustumPreferredRenderer(context.viewer!, contextRenderer),
    liveRenderer,
  );
});

Deno.test("batched frustum helper readers expose focused camera control and hover mutable access", () => {
  const context = createFactoryTestContext();
  const viewer = context.viewer!;
  const cameraControl = { enabled: true };
  viewer.viewport.cameraControl = cameraControl;

  assert(readBatchedFrustumCameraControl(viewer) === cameraControl);
  assert(readBatchedFrustumHoverMutable(viewer) === viewer.interaction);
});

Deno.test("shouldRebuildBatchedFrustumsForRenderer only rebuilds when a newer live renderer exists", () => {
  const currentRenderer = {} as THREE.WebGLRenderer;
  const desiredRenderer = {} as THREE.WebGLRenderer;

  assertEquals(
    shouldRebuildBatchedFrustumsForRenderer({
      currentRenderer,
      desiredRenderer: currentRenderer,
      usingFallbackRenderer: false,
    }),
    false,
  );
  assertEquals(
    shouldRebuildBatchedFrustumsForRenderer({
      currentRenderer,
      desiredRenderer,
      usingFallbackRenderer: false,
    }),
    true,
  );
  assertEquals(
    shouldRebuildBatchedFrustumsForRenderer({
      currentRenderer,
      desiredRenderer: currentRenderer,
      usingFallbackRenderer: true,
    }),
    true,
  );
  assertEquals(
    shouldRebuildBatchedFrustumsForRenderer({
      currentRenderer,
      desiredRenderer: null,
      usingFallbackRenderer: false,
    }),
    false,
  );
});

Deno.test("tryExtractedFactory dispatches extracted batched camera frustum nodes", () => {
  const result = tryExtractedFactory(
    batchedMessage,
    createFactoryTestContext(),
  );
  assert(result !== null);
  assertEquals(typeof result.setupImperative, "function");
});
