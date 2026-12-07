import { assertEquals, assertExists } from "https://deno.land/std@0.224.0/assert/mod.ts";

import * as THREE from "three";
import type { GLTF } from "three-stdlib";

import {
  createLoadedGltfResource,
  disposeLoadedGltfResource,
} from "./glbResourceUtils.ts";

Deno.test("createLoadedGltfResource creates a mixer when animations exist", () => {
  const gltf = {
    scene: new THREE.Group(),
    animations: [
      new THREE.AnimationClip("spin", 1.0, [
        new THREE.NumberKeyframeTrack(".rotation[x]", [0.0, 1.0], [0.0, 1.0]),
      ]),
    ],
  } as GLTF;

  const resource = createLoadedGltfResource(gltf);

  assertExists(resource.mixer);
  disposeLoadedGltfResource(resource);
});

Deno.test("disposeLoadedGltfResource detaches the scene and disposes mixer and mesh resources", () => {
  const parent = new THREE.Group();
  const scene = new THREE.Group();
  const mesh = new THREE.Mesh(
    new THREE.BoxGeometry(),
    new THREE.MeshBasicMaterial(),
  );
  parent.add(scene);
  scene.add(mesh);

  let geometryDisposeCalls = 0;
  let materialDisposeCalls = 0;
  let stopAllActionCalls = 0;
  let uncacheRootCalls = 0;
  let uncacheRootArg: THREE.Object3D | null = null;

  mesh.geometry.dispose = () => {
    geometryDisposeCalls += 1;
  };
  mesh.material.dispose = () => {
    materialDisposeCalls += 1;
  };

  const fakeMixer = {
    stopAllAction() {
      stopAllActionCalls += 1;
      return this;
    },
    uncacheRoot(root: THREE.Object3D) {
      uncacheRootCalls += 1;
      uncacheRootArg = root;
    },
    getRoot() {
      return scene;
    },
  } as unknown as THREE.AnimationMixer;

  disposeLoadedGltfResource({
    gltf: { scene, animations: [] } as unknown as GLTF,
    mixer: fakeMixer,
  });

  assertEquals(parent.children.length, 0);
  assertEquals(geometryDisposeCalls, 1);
  assertEquals(materialDisposeCalls, 1);
  assertEquals(stopAllActionCalls, 1);
  assertEquals(uncacheRootCalls, 1);
  assertEquals(uncacheRootArg, scene);
});
