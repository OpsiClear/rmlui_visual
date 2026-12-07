import {
  assert,
  assertEquals,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
import { InstancedMesh2 } from "@three.ez/instanced-mesh";
import * as THREE from "three";

import {
  composeBatchedInstanceWorldMatrix,
  createBatchedAxes,
  createBatchedGlb,
  createBatchedMeshes,
  createSkinnedMesh,
  readBatchedHoverOutlineRuntime,
  readBatchedSkinnedMeshAnimationRuntime,
} from "./batchFactories.ts";
import { createFactoryTestContext } from "./factoryTestUtils.ts";
import { tryExtractedFactory } from "./index.ts";

function asBytes(
  values: Float32Array | Uint32Array | Uint16Array | Uint8Array,
): Uint8Array<ArrayBuffer> {
  const buffer = new ArrayBuffer(values.byteLength);
  new Uint8Array(buffer).set(
    new Uint8Array(values.buffer, values.byteOffset, values.byteLength),
  );
  return new Uint8Array(buffer) as Uint8Array<ArrayBuffer>;
}

function makeFactoryContext(name: string, clickable = false) {
  return createFactoryTestContext({
    domainState: {
      [name]: { clickable },
    },
  });
}

function createTriangleGlb(): Uint8Array<ArrayBuffer> {
  const positions = new Float32Array([
    0,
    0,
    0,
    1,
    0,
    0,
    0,
    1,
    0,
  ]);
  const indices = new Uint16Array([0, 1, 2]);

  const binChunk = new Uint8Array(44);
  binChunk.set(new Uint8Array(positions.buffer), 0);
  binChunk.set(new Uint8Array(indices.buffer), positions.byteLength);

  const json = JSON.stringify({
    asset: { version: "2.0" },
    buffers: [{ byteLength: binChunk.byteLength }],
    bufferViews: [
      {
        buffer: 0,
        byteOffset: 0,
        byteLength: positions.byteLength,
        target: 34962,
      },
      {
        buffer: 0,
        byteOffset: positions.byteLength,
        byteLength: indices.byteLength,
        target: 34963,
      },
    ],
    accessors: [
      {
        bufferView: 0,
        componentType: 5126,
        count: 3,
        type: "VEC3",
        max: [1, 1, 0],
        min: [0, 0, 0],
      },
      {
        bufferView: 1,
        componentType: 5123,
        count: 3,
        type: "SCALAR",
      },
    ],
    meshes: [{
      primitives: [{ attributes: { POSITION: 0 }, indices: 1, mode: 4 }],
    }],
    nodes: [{ mesh: 0 }],
    scenes: [{ nodes: [0] }],
    scene: 0,
  });

  const jsonChunk = new TextEncoder().encode(json);
  const paddedJsonLength = Math.ceil(jsonChunk.byteLength / 4) * 4;
  const totalLength = 12 + 8 + paddedJsonLength + 8 + binChunk.byteLength;
  const glb = new Uint8Array(totalLength);
  const view = new DataView(glb.buffer);

  view.setUint32(0, 0x46546C67, true);
  view.setUint32(4, 2, true);
  view.setUint32(8, totalLength, true);

  view.setUint32(12, paddedJsonLength, true);
  view.setUint32(16, 0x4E4F534A, true);
  glb.set(jsonChunk, 20);
  glb.fill(0x20, 20 + jsonChunk.byteLength, 20 + paddedJsonLength);

  const binHeaderOffset = 20 + paddedJsonLength;
  view.setUint32(binHeaderOffset, binChunk.byteLength, true);
  view.setUint32(binHeaderOffset + 4, 0x004E4942, true);
  glb.set(binChunk, binHeaderOffset + 8);

  return glb as Uint8Array<ArrayBuffer>;
}

async function waitFor(
  predicate: () => boolean,
  timeoutMs = 2000,
): Promise<void> {
  const deadline = Date.now() + timeoutMs;
  while (Date.now() < deadline) {
    if (predicate()) return;
    await new Promise((resolve) => setTimeout(resolve, 10));
  }
  throw new Error("Timed out waiting for async factory work");
}

Deno.test("createBatchedAxes builds three instanced axis meshes", () => {
  const result = createBatchedAxes({
    type: "BatchedAxesMessage",
    name: "/axes",
    scene_id: "",
    props: {
      batched_wxyzs: asBytes(new Float32Array([1, 0, 0, 0, 1, 0, 0, 0])),
      batched_positions: asBytes(new Float32Array([0, 0, 0, 1, 2, 3])),
      batched_scales: null,
      axes_length: 2,
      axes_radius: 0.1,
    },
  });
  const object = result.makeObject() as THREE.Group;

  assertEquals(object.children.length, 3);
  for (const child of object.children) {
    assert(child instanceof THREE.InstancedMesh);
    assertEquals(child.count, 2);
  }

  result.cleanup?.();
});

Deno.test("composeBatchedInstanceWorldMatrix combines node and instance transforms", () => {
  const sourcePosition = new THREE.Vector3(5, 0, 0);
  const sourceQuaternion = new THREE.Quaternion().setFromEuler(
    new THREE.Euler(0, 0, Math.PI / 2),
  );
  const sourceScale = new THREE.Vector3(2, 2, 2);
  const sourceMatrixWorld = new THREE.Matrix4().compose(
    sourcePosition,
    sourceQuaternion,
    sourceScale,
  );

  const instancePosition = new THREE.Vector3(1, 2, 0);
  const instanceQuaternion = new THREE.Quaternion().setFromEuler(
    new THREE.Euler(Math.PI, 0, 0),
  );
  const instanceScale = new THREE.Vector3(3, 4, 1);

  const worldMatrix = composeBatchedInstanceWorldMatrix({
    sourceMatrixWorld,
    instancePosition,
    instanceQuaternion,
    instanceScale,
    localMatrix: new THREE.Matrix4(),
    targetMatrix: new THREE.Matrix4(),
  });

  const worldPosition = new THREE.Vector3();
  const worldQuaternion = new THREE.Quaternion();
  const worldScale = new THREE.Vector3();
  worldMatrix.decompose(worldPosition, worldQuaternion, worldScale);

  assertEquals(
    worldPosition.toArray().map((value) => Number(value.toFixed(6))),
    [
      1,
      2,
      0,
    ],
  );
  assertEquals(worldScale.toArray().map((value) => Number(value.toFixed(6))), [
    6,
    8,
    2,
  ]);
  const expectedQuaternion = sourceQuaternion.clone().multiply(
    instanceQuaternion,
  );
  assertEquals(
    Number(worldQuaternion.angleTo(expectedQuaternion).toFixed(6)),
    0,
  );
});

Deno.test("createSkinnedMesh creates a usable skinned mesh group", () => {
  const result = createSkinnedMesh({
    type: "SkinnedMeshMessage",
    name: "/skinned",
    scene_id: "",
    props: {
      vertices: asBytes(new Float32Array([0, 0, 0, 1, 0, 0, 0, 1, 0])),
      faces: asBytes(new Uint32Array([0, 1, 2])),
      color: [255, 0, 0],
      wireframe: false,
      opacity: 1,
      flat_shading: false,
      side: "front",
      material: "standard",
      cast_shadow: true,
      receive_shadow: 0.25,
      bone_wxyzs: asBytes(new Float32Array([1, 0, 0, 0])),
      bone_positions: asBytes(new Float32Array([0, 0, 0])),
      skin_indices: asBytes(
        new Uint16Array([
          0,
          0,
          0,
          0,
          0,
          0,
          0,
          0,
          0,
          0,
          0,
          0,
        ]),
      ),
      skin_weights: asBytes(
        new Float32Array([
          1,
          0,
          0,
          0,
          1,
          0,
          0,
          0,
          1,
          0,
          0,
          0,
        ]),
      ),
    },
  });
  const object = result.makeObject() as THREE.Group;

  assertEquals(object.children.length, 2);
  assert(object.children[0] instanceof THREE.SkinnedMesh);
  assert(object.children[1] instanceof THREE.SkinnedMesh);
  const mesh = object.children[0] as THREE.SkinnedMesh;
  assertEquals(mesh.skeleton.bones.length, 1);
  assertEquals(mesh.geometry.getAttribute("skinIndex").itemSize, 4);
  assertEquals(mesh.geometry.getAttribute("skinWeight").itemSize, 4);
  assertEquals(typeof result.setupImperative, "function");
  assert(object.children[1].material instanceof THREE.ShadowMaterial);

  result.cleanup?.();
});

Deno.test("readBatchedHoverOutlineRuntime returns the live scene and hover readers", () => {
  const context = createFactoryTestContext();
  assertEquals(readBatchedHoverOutlineRuntime(context.viewer!), null);

  const scene = new THREE.Scene();
  context.viewer!.viewport.scene = scene;

  const runtime = readBatchedHoverOutlineRuntime(context.viewer!);
  assert(runtime !== null);
  assertEquals(runtime.scene, scene);
  assertEquals(runtime.readHoveredNodeName(), null);
  assertEquals(runtime.readHoveredInstanceId(), null);

  context.viewer!.interaction.hoveredNodeName = "/batched";
  context.viewer!.interaction.hoveredInstanceId = 3;

  assertEquals(runtime.readHoveredNodeName(), "/batched");
  assertEquals(runtime.readHoveredInstanceId(), 3);
});

Deno.test("readBatchedSkinnedMeshAnimationRuntime resolves the live skinned mesh state", () => {
  const context = createFactoryTestContext();
  const runtime = readBatchedSkinnedMeshAnimationRuntime(context.viewer!);

  assertEquals(runtime.readSkinnedMeshState("/skinned"), undefined);

  const initialState = {
    initialized: false,
    dirty: true,
    poses: [{
      wxyz: [1, 0, 0, 0] as [number, number, number, number],
      position: [0, 0, 0] as [number, number, number],
    }],
  };
  context.viewer!.animation.skinnedMeshState["/skinned"] = initialState;
  assertEquals(runtime.readSkinnedMeshState("/skinned"), initialState);

  const replacementState = {
    initialized: true,
    dirty: false,
    poses: [{
      wxyz: [1, 0, 0, 0] as [number, number, number, number],
      position: [1, 2, 3] as [number, number, number],
    }],
  };
  context.viewer!.animation.skinnedMeshState["/skinned"] =
    replacementState;
  assertEquals(runtime.readSkinnedMeshState("/skinned"), replacementState);
});

Deno.test("createBatchedMeshes restores IM2 LOD and BVH behavior", () => {
  const result = createBatchedMeshes({
    type: "BatchedMeshesMessage",
    name: "/batched-meshes",
    scene_id: "",
    props: {
      batched_wxyzs: asBytes(new Float32Array([1, 0, 0, 0, 1, 0, 0, 0])),
      batched_positions: asBytes(new Float32Array([0, 0, 0, 1, 2, 3])),
      batched_scales: asBytes(new Float32Array([1, 2])),
      lod: [[1, 0.5]],
      vertices: asBytes(new Float32Array([0, 0, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0])),
      faces: asBytes(new Uint32Array([0, 1, 2, 0, 2, 3])),
      batched_colors: new Uint8Array([255, 0, 0, 0, 255, 0]),
      wireframe: false,
      opacity: 1,
      flat_shading: false,
      side: "front",
      material: "standard",
      cast_shadow: true,
      receive_shadow: false,
    },
  }, makeFactoryContext("/batched-meshes", true));
  const object = result.makeObject() as unknown as InstancedMesh2;

  assertEquals(typeof result.setupImperative, "function");
  assertEquals(object.isInstancedMesh2, true);
  assertEquals(object.instancesCount, 2);
  assertEquals(object.geometry.getAttribute("position").count, 4);
  assertEquals(object.geometry.getIndex()?.count, 6);
  assertEquals(result.computeClickInstanceIndexFromInstanceId?.(7), 7);
  assertEquals(
    result.computeClickInstanceIndexFromInstanceId?.(undefined),
    null,
  );
  assert(object.bvh !== null);
  assertEquals(
    object.LODinfo?.render?.levels.length,
    2,
  );

  const color = new THREE.Color();
  object.getColorAt(1, color);
  assertEquals(color.getHex(), 0x00ff00);

  result.cleanup?.();
});

Deno.test("createBatchedGlb loads renderable content after async parse", async () => {
  const result = createBatchedGlb({
    type: "BatchedGlbMessage",
    name: "/batched-glb",
    scene_id: "",
    props: {
      batched_wxyzs: asBytes(new Float32Array([1, 0, 0, 0, 1, 0, 0, 0])),
      batched_positions: asBytes(new Float32Array([0, 0, 0, 2, 0, 0])),
      batched_scales: null,
      lod: "off",
      glb_data: createTriangleGlb(),
      cast_shadow: false,
      receive_shadow: false,
    },
  }, makeFactoryContext("/batched-glb", true));
  const object = result.makeObject() as THREE.Group;

  assertEquals(typeof result.setupImperative, "function");
  assertEquals(object.children.length, 0);
  await waitFor(() => object.children.length === 1);

  const child = object.children[0] as unknown as InstancedMesh2;
  assertEquals(child.isInstancedMesh2, true);
  assertEquals(child.instancesCount, 2);
  assert(child.bvh !== null);

  result.cleanup?.();
});

Deno.test("tryExtractedFactory dispatches extracted batched node types", () => {
  const messages = [
    {
      type: "BatchedAxesMessage",
      name: "/axes",
      scene_id: "",
      props: {
        batched_wxyzs: asBytes(new Float32Array([1, 0, 0, 0])),
        batched_positions: asBytes(new Float32Array([0, 0, 0])),
        batched_scales: null,
        axes_length: 1,
        axes_radius: 0.05,
      },
    },
    {
      type: "SkinnedMeshMessage",
      name: "/skinned",
      scene_id: "",
      props: {
        vertices: asBytes(new Float32Array([0, 0, 0, 1, 0, 0, 0, 1, 0])),
        faces: asBytes(new Uint32Array([0, 1, 2])),
        color: [0, 0, 0] as [number, number, number],
        wireframe: false,
        opacity: 1,
        flat_shading: false,
        side: "front" as const,
        material: "standard" as const,
        cast_shadow: false,
        receive_shadow: false,
        bone_wxyzs: asBytes(new Float32Array([1, 0, 0, 0])),
        bone_positions: asBytes(new Float32Array([0, 0, 0])),
        skin_indices: asBytes(
          new Uint16Array([0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0]),
        ),
        skin_weights: asBytes(
          new Float32Array([1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0]),
        ),
      },
    },
    {
      type: "BatchedMeshesMessage",
      name: "/batched-meshes",
      scene_id: "",
      props: {
        batched_wxyzs: asBytes(new Float32Array([1, 0, 0, 0])),
        batched_positions: asBytes(new Float32Array([0, 0, 0])),
        batched_scales: null,
        lod: "off" as const,
        vertices: asBytes(new Float32Array([0, 0, 0, 1, 0, 0, 0, 1, 0])),
        faces: asBytes(new Uint32Array([0, 1, 2])),
        batched_colors: new Uint8Array([255, 0, 0]),
        wireframe: false,
        opacity: 1,
        flat_shading: false,
        side: "front" as const,
        material: "standard" as const,
        cast_shadow: false,
        receive_shadow: false,
      },
    },
    {
      type: "BatchedGlbMessage",
      name: "/batched-glb",
      scene_id: "",
      props: {
        batched_wxyzs: asBytes(new Float32Array([1, 0, 0, 0])),
        batched_positions: asBytes(new Float32Array([0, 0, 0])),
        batched_scales: null,
        lod: "off" as const,
        glb_data: createTriangleGlb(),
        cast_shadow: false,
        receive_shadow: false,
      },
    },
  ] as const;

  for (const message of messages) {
    assert(tryExtractedFactory(message as never) !== null);
  }
});
