import { assert, assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";
import * as THREE from "three";

import { createBox, createMesh } from "./geometryFactories.ts";

function asBytes(values: Float32Array | Uint32Array): Uint8Array<ArrayBuffer> {
  const buffer = new ArrayBuffer(values.byteLength);
  new Uint8Array(buffer).set(
    new Uint8Array(values.buffer, values.byteOffset, values.byteLength),
  );
  return new Uint8Array(buffer) as Uint8Array<ArrayBuffer>;
}

Deno.test("createBox applies shared material props including opacity", () => {
  const object = createBox({
    type: "BoxMessage",
    name: "/box",
    scene_id: "",
    props: {
      dimensions: [1, 2, 3],
      color: [255, 0, 0],
      wireframe: false,
      opacity: 0.4,
      flat_shading: false,
      side: "double",
      material: "toon3",
      cast_shadow: true,
      receive_shadow: true,
    },
  }).makeObject() as THREE.Mesh;

  assert(object.material instanceof THREE.MeshToonMaterial);
  assertEquals(object.castShadow, true);
  assertEquals(object.receiveShadow, true);
  assertEquals(object.material.transparent, true);
  assertEquals(object.material.opacity, 0.4);
  assertEquals(object.material.wireframe, false);
  assertEquals(object.material.side, THREE.DoubleSide);
});

Deno.test("createMesh applies opacity and shadow props", () => {
  const object = createMesh({
    type: "MeshMessage",
    name: "/mesh",
    scene_id: "",
    props: {
      vertices: asBytes(
        new Float32Array([
          0, 0, 0,
          1, 0, 0,
          0, 1, 0,
        ]),
      ),
      faces: asBytes(new Uint32Array([0, 1, 2])),
      color: [0, 255, 0],
      wireframe: false,
      opacity: 0.25,
      flat_shading: true,
      side: "front",
      material: "standard",
      cast_shadow: true,
      receive_shadow: true,
    },
  }).makeObject() as THREE.Mesh;

  assert(object.material instanceof THREE.MeshStandardMaterial);
  assertEquals(object.castShadow, true);
  assertEquals(object.receiveShadow, true);
  assertEquals(object.material.transparent, true);
  assertEquals(object.material.opacity, 0.25);
  assertEquals(object.material.flatShading, true);
});
