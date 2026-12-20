import {
  assertAlmostEquals,
  assertEquals,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
import { DOMRect as BrowserRect } from "npm:happy-dom@20.8.9";
import * as THREE from "three";
import type { ProjectedViewportCamera } from "../scene/documentSceneProjection.ts";
import {
  createViewportCamera,
  DEFAULT_VIEWPORT_CAMERA,
  viewportWorldPerPixel,
  zoomViewport,
} from "./viewportCamera.ts";

function createView() {
  const { fov, near, far, position } = DEFAULT_VIEWPORT_CAMERA;
  const camera = new THREE.PerspectiveCamera(fov, 744 / 480, near, far);
  camera.position.set(...position);
  // camera-controls allocates its interaction rectangles even before connecting a canvas.
  const needsRect = typeof DOMRect === "undefined";
  if (needsRect) Reflect.set(globalThis, "DOMRect", BrowserRect);
  try {
    return { camera, ...createViewportCamera(camera) };
  } finally {
    if (needsRect) Reflect.deleteProperty(globalThis, "DOMRect");
  }
}

function projectedBounds(camera: THREE.PerspectiveCamera) {
  camera.updateMatrixWorld();
  const box = new THREE.Box3(
    new THREE.Vector3(-0.5, -0.5, -0.5),
    new THREE.Vector3(0.5, 0.5, 0.5),
  ).applyMatrix4(new THREE.Matrix4().multiplyMatrices(
    camera.projectionMatrix,
    camera.matrixWorldInverse,
  ));
  return [
    (1 + box.min.x) * 372,
    (1 - box.max.y) * 240,
    (1 + box.max.x) * 372,
    (1 - box.min.y) * 240,
  ].map(Math.round);
}

Deno.test("native unit-box projection survives pan, orbit, zoom and reset", () => {
  const { camera, controls, reset } = createView();
  try {
    const initial = projectedBounds(camera);
    assertEquals(initial, [326, 195, 416, 290]);
    assertAlmostEquals(THREE.MathUtils.radToDeg(controls.azimuthAngle), 30);
    assertAlmostEquals(90 - THREE.MathUtils.radToDeg(controls.polarAngle), 25);
    const scale = viewportWorldPerPixel(camera, controls.distance, 480);
    controls.truck(-32 * scale, -14 * scale, false);
    controls.update(0);
    camera.updateMatrixWorld();
    const projected = new THREE.Vector3().project(camera);
    assertAlmostEquals(projected.x * 372, 32);
    assertAlmostEquals(-projected.y * 240, 14);
    controls.rotate(2, -Math.PI, false);
    assertAlmostEquals(THREE.MathUtils.radToDeg(controls.polarAngle), 1);
    zoomViewport(controls, 1000);
    assertAlmostEquals(controls.distance, 0.5);
    zoomViewport(controls, -1000);
    assertAlmostEquals(controls.distance, 500);
    reset();
    assertEquals(projectedBounds(camera), initial);
    assertAlmostEquals(controls.distance, 8);
  } finally {
    controls.dispose();
  }
});

Deno.test("active camera controls reset to authored view without snapping on unrelated edits", () => {
  const { camera, controls, sync, reset } = createView();
  const authored: ProjectedViewportCamera = {
    id: "side",
    position: [3, 2, 7],
    target: [3, 2, 1],
    fov: 61,
    near: 0.25,
    far: 230,
  };
  try {
    const initial = projectedBounds(camera);
    sync(authored);
    assertEquals([camera.fov, camera.near, camera.far], [61, 0.25, 230]);
    assertAlmostEquals(controls.distance, 6);
    controls.truck(1.5, 0.5, false);
    controls.rotate(0.2, 0.4, false);
    controls.zoomTo(2, false);
    controls.update(0);
    const moved = camera.position.clone();
    sync({ ...authored, position: [...authored.position], target: [...authored.target] });
    assertAlmostEquals(camera.position.distanceTo(moved), 0);
    camera.up.set(1, 0, 0);
    controls.updateCameraUp();
    reset();
    assertAlmostEquals(camera.position.distanceTo(new THREE.Vector3(...authored.position)), 0);
    assertEquals(controls.getTarget(new THREE.Vector3()).toArray(), authored.target);
    assertEquals(camera.up.toArray(), [0, 1, 0]);
    assertEquals(camera.zoom, 1);
    sync({ ...authored, position: [3, 2, 12], fov: 39 });
    assertEquals(camera.fov, 39);
    assertAlmostEquals(controls.distance, 11);
    sync(null);
    assertEquals([camera.fov, camera.near, camera.far], [50, 0.1, 1000]);
    assertEquals(projectedBounds(camera), initial);
    zoomViewport(controls, 1);
    sync(null);
    assertAlmostEquals(controls.distance, 7.2);
  } finally {
    controls.dispose();
  }
});
