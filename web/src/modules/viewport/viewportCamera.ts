import CameraControls from "camera-controls";
import * as THREE from "three";
import type { ProjectedViewportCamera } from "../scene/documentSceneProjection.ts";

CameraControls.install({ THREE });

// Three measures the polar angle from +Y; ViewportCamera measures pitch from XZ.
export const DEFAULT_VIEWPORT_CAMERA: Omit<ProjectedViewportCamera, "id"> = {
  position: new THREE.Vector3().setFromSphericalCoords(
    8,
    THREE.MathUtils.degToRad(90 - 25),
    THREE.MathUtils.degToRad(30),
  ).toArray(),
  target: [0, 0, 0],
  fov: 50,
  near: 0.1,
  far: 1000,
};

function sameCamera(
  a: ProjectedViewportCamera | null,
  b: ProjectedViewportCamera | null,
): boolean {
  return a === b || (a !== null && b !== null && a.id === b.id &&
    a.fov === b.fov && a.near === b.near && a.far === b.far &&
    a.position.every((v, i) => v === b.position[i]) &&
    a.target.every((v, i) => v === b.target[i]));
}

export function createViewportCamera(camera: THREE.PerspectiveCamera) {
  const controls = new CameraControls(camera);
  controls.minDistance = 0.5;
  controls.maxDistance = 500;
  controls.minPolarAngle = THREE.MathUtils.degToRad(1);
  controls.maxPolarAngle = THREE.MathUtils.degToRad(179);
  controls.smoothTime = 0.05;
  controls.draggingSmoothTime = 0;
  controls.dollySpeed = 0.3;
  controls.azimuthRotateSpeed = -0.5;
  controls.polarRotateSpeed = -0.5;
  // Touch remains with camera-controls. Mouse gestures share click slop with picking.
  controls.mouseButtons.left = CameraControls.ACTION.NONE;
  controls.mouseButtons.right = CameraControls.ACTION.NONE;
  controls.mouseButtons.middle = CameraControls.ACTION.NONE;
  controls.mouseButtons.wheel = CameraControls.ACTION.NONE;

  let active: ProjectedViewportCamera | null = null;
  const reset = () => {
    const pose = active ?? DEFAULT_VIEWPORT_CAMERA;
    camera.up.set(0, 1, 0);
    camera.fov = pose.fov;
    camera.near = pose.near;
    camera.far = pose.far;
    camera.updateProjectionMatrix();
    controls.updateCameraUp();
    controls.zoomTo(1, false);
    controls.setFocalOffset(0, 0, 0, false);
    controls.setLookAt(...pose.position, ...pose.target, false);
    controls.update(0);
    camera.updateMatrixWorld();
  };
  const sync = (cam: ProjectedViewportCamera | null) => {
    // A fresh projection on an unrelated edit must not undo an interactive orbit.
    if (sameCamera(active, cam)) return;
    active = cam;
    reset();
  };
  return { controls, reset, sync };
}

export function viewportWorldPerPixel(
  camera: THREE.PerspectiveCamera,
  distance: number,
  height: number,
): number {
  const halfFov = THREE.MathUtils.degToRad(camera.getEffectiveFOV()) / 2;
  return 2 * distance * Math.tan(halfFov) / Math.max(1, height);
}

export function zoomViewport(
  controls: Pick<CameraControls, "distance" | "dollyTo">,
  steps: number,
): void {
  controls.dollyTo(controls.distance * Math.pow(0.9, steps), false);
}
