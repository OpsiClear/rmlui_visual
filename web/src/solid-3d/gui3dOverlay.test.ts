import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";
import * as THREE from "three";

import { projectGui3DOverlayToCanvas } from "./gui3dOverlay.ts";

Deno.test("projectGui3DOverlayToCanvas projects origin to canvas center", () => {
  const camera = new THREE.PerspectiveCamera(60, 2, 0.1, 100);
  camera.position.set(0, 0, 5);
  camera.lookAt(0, 0, 0);
  camera.updateMatrixWorld(true);
  camera.updateProjectionMatrix();

  const object = new THREE.Object3D();
  object.position.set(0, 0, 0);
  object.updateMatrixWorld(true);

  const projection = projectGui3DOverlayToCanvas({
    camera,
    object,
    canvasWidth: 800,
    canvasHeight: 400,
  });

  assertEquals(projection?.x, 400);
  assertEquals(projection?.y, 200);
});

Deno.test("projectGui3DOverlayToCanvas returns null for objects behind the camera", () => {
  const camera = new THREE.PerspectiveCamera(60, 1, 0.1, 100);
  camera.position.set(0, 0, 0);
  camera.lookAt(0, 0, -1);
  camera.updateMatrixWorld(true);
  camera.updateProjectionMatrix();

  const object = new THREE.Object3D();
  object.position.set(0, 0, 5);
  object.updateMatrixWorld(true);

  const projection = projectGui3DOverlayToCanvas({
    camera,
    object,
    canvasWidth: 800,
    canvasHeight: 600,
  });

  assertEquals(projection, null);
});

Deno.test("projectGui3DOverlayToCanvas returns null for zero-sized canvases", () => {
  const camera = new THREE.PerspectiveCamera(60, 1, 0.1, 100);
  camera.position.set(0, 0, 5);
  camera.lookAt(0, 0, 0);
  camera.updateMatrixWorld(true);
  camera.updateProjectionMatrix();

  const object = new THREE.Object3D();
  object.position.set(0, 0, 0);
  object.updateMatrixWorld(true);

  const projection = projectGui3DOverlayToCanvas({
    camera,
    object,
    canvasWidth: 0,
    canvasHeight: 600,
  });

  assertEquals(projection, null);
});
