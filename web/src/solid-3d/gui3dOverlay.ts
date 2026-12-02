import * as THREE from "three";

export interface Gui3DOverlayProjectionInput {
  camera: THREE.Camera;
  object: THREE.Object3D;
  canvasWidth: number;
  canvasHeight: number;
}

export interface Gui3DOverlayProjection {
  x: number;
  y: number;
  depth: number;
}

/**
 * Project a 3D GUI anchor into canvas pixel coordinates.
 *
 * Returns null when the projected anchor is not in front of the camera or the
 * canvas dimensions are invalid.
 */
export function projectGui3DOverlayToCanvas(
  input: Gui3DOverlayProjectionInput,
): Gui3DOverlayProjection | null {
  const { camera, object, canvasWidth, canvasHeight } = input;

  if (canvasWidth <= 0 || canvasHeight <= 0) {
    return null;
  }

  const projected = object.getWorldPosition(new THREE.Vector3());
  projected.project(camera);

  if (
    !Number.isFinite(projected.x) ||
    !Number.isFinite(projected.y) ||
    !Number.isFinite(projected.z)
  ) {
    return null;
  }

  if (projected.z < -1 || projected.z > 1) {
    return null;
  }

  return {
    x: ((projected.x + 1) / 2) * canvasWidth,
    y: ((1 - projected.y) / 2) * canvasHeight,
    depth: projected.z,
  };
}
