/**
 * Coordinate System Conversion Utilities for Viser
 *
 * This module provides utilities for converting between viser (OpenCV) and Three.js
 * coordinate systems. These utilities ensure consistency between the Python backend
 * and TypeScript frontend.
 *
 * ## Coordinate System Reference
 *
 * **Viser/OpenCV Convention:**
 * - +X: Right
 * - +Y: Down
 * - +Z: Forward (into the scene, camera looking direction)
 *
 * **Three.js Convention:**
 * - +X: Right
 * - +Y: Up
 * - +Z: Toward viewer (out of screen)
 *
 * ## Transformation
 *
 * The root node rotation that converts from viser to Three.js is:
 * - Euler angles: (PI/2, PI, -PI/2) in XYZ order
 * - This rotation transforms viser coordinates to Three.js world coordinates
 *
 * ## Quaternion Format
 *
 * - Viser/Python uses wxyz order: (w, x, y, z)
 * - Three.js Quaternion uses xyzw order internally: (x, y, z, w)
 * - All functions in this module accept and return wxyz format for consistency
 *   with the Python backend. Use wxyzToXyzw/xyzwToWxyz for Three.js interop.
 *
 * ## Usage
 *
 * ```typescript
 * import {
 *   viserToThreejsPosition,
 *   threejsToViserPosition,
 *   viserToThreejsQuaternion,
 *   threejsToViserQuaternion,
 * } from "./coordinateTransforms.ts";
 *
 * // Convert a position from viser to Three.js
 * const threejsPos = viserToThreejsPosition([0, 0, 1]); // Forward in viser
 * ```
 */

import * as THREE from "three";

// Type aliases
export type Position = readonly [number, number, number];
export type QuaternionWxyz = readonly [number, number, number, number];
export type QuaternionXyzw = readonly [number, number, number, number];

/**
 * The root rotation quaternion that transforms viser coordinates to Three.js world coordinates.
 *
 * This is computed from Euler angles (PI/2, PI, -PI/2) in XYZ order.
 * Stored as THREE.Quaternion for efficient operations.
 */
export const ROOT_ROTATION: THREE.Quaternion = new THREE.Quaternion()
  .setFromEuler(
    new THREE.Euler(Math.PI / 2, Math.PI, -Math.PI / 2),
  );

/**
 * The inverse root rotation that transforms Three.js coordinates back to viser coordinates.
 */
export const ROOT_ROTATION_INVERSE: THREE.Quaternion = ROOT_ROTATION.clone()
  .invert();

/**
 * Get the root rotation quaternion in wxyz format.
 *
 * @returns Tuple of [w, x, y, z] quaternion components.
 */
export function getRootRotationWxyz(): QuaternionWxyz {
  return [ROOT_ROTATION.w, ROOT_ROTATION.x, ROOT_ROTATION.y, ROOT_ROTATION.z];
}

/**
 * Get the root rotation quaternion in xyzw format (Three.js internal format).
 *
 * @returns Tuple of [x, y, z, w] quaternion components.
 */
export function getRootRotationXyzw(): QuaternionXyzw {
  return [ROOT_ROTATION.x, ROOT_ROTATION.y, ROOT_ROTATION.z, ROOT_ROTATION.w];
}

/**
 * Convert quaternion from wxyz to xyzw format.
 *
 * @param wxyz - Quaternion in [w, x, y, z] format.
 * @returns Quaternion in [x, y, z, w] format.
 */
export function wxyzToXyzw(wxyz: QuaternionWxyz): QuaternionXyzw {
  return [wxyz[1], wxyz[2], wxyz[3], wxyz[0]];
}

/**
 * Convert quaternion from xyzw to wxyz format.
 *
 * @param xyzw - Quaternion in [x, y, z, w] format.
 * @returns Quaternion in [w, x, y, z] format.
 */
export function xyzwToWxyz(xyzw: QuaternionXyzw): QuaternionWxyz {
  return [xyzw[3], xyzw[0], xyzw[1], xyzw[2]];
}

/**
 * Create a THREE.Quaternion from wxyz format.
 *
 * @param wxyz - Quaternion in [w, x, y, z] format.
 * @returns THREE.Quaternion instance.
 */
export function quaternionFromWxyz(wxyz: QuaternionWxyz): THREE.Quaternion {
  return new THREE.Quaternion(wxyz[1], wxyz[2], wxyz[3], wxyz[0]);
}

/**
 * Extract wxyz tuple from a THREE.Quaternion.
 *
 * @param q - THREE.Quaternion instance.
 * @returns Quaternion in [w, x, y, z] format.
 */
export function quaternionToWxyz(q: THREE.Quaternion): QuaternionWxyz {
  return [q.w, q.x, q.y, q.z];
}

/**
 * Transform a position from viser coordinates to Three.js world coordinates.
 *
 * This applies the root node rotation to convert from OpenCV convention
 * (+Z forward, +Y down) to Three.js convention (+Y up, +Z toward viewer).
 *
 * @param position - Position in viser coordinates [x, y, z].
 * @returns Position in Three.js world coordinates [x, y, z].
 */
export function viserToThreejsPosition(position: Position): Position {
  const vec = new THREE.Vector3(position[0], position[1], position[2]);
  vec.applyQuaternion(ROOT_ROTATION);
  return [vec.x, vec.y, vec.z];
}

/**
 * Transform a position from Three.js world coordinates to viser coordinates.
 *
 * This applies the inverse root node rotation to convert from Three.js convention
 * (+Y up, +Z toward viewer) to OpenCV convention (+Z forward, +Y down).
 *
 * @param position - Position in Three.js world coordinates [x, y, z].
 * @returns Position in viser coordinates [x, y, z].
 */
export function threejsToViserPosition(position: Position): Position {
  const vec = new THREE.Vector3(position[0], position[1], position[2]);
  vec.applyQuaternion(ROOT_ROTATION_INVERSE);
  return [vec.x, vec.y, vec.z];
}

/**
 * Transform a quaternion from viser coordinates to Three.js world coordinates.
 *
 * This composes the input quaternion with the root rotation:
 * q_threejs = q_root * q_viser
 *
 * @param wxyz - Quaternion in viser coordinates, wxyz format [w, x, y, z].
 * @returns Quaternion in Three.js world coordinates, wxyz format [w, x, y, z].
 */
export function viserToThreejsQuaternion(wxyz: QuaternionWxyz): QuaternionWxyz {
  const qViser = quaternionFromWxyz(wxyz);
  const qThreejs = ROOT_ROTATION.clone().multiply(qViser);
  return quaternionToWxyz(qThreejs);
}

/**
 * Transform a quaternion from Three.js world coordinates to viser coordinates.
 *
 * This composes the input quaternion with the inverse root rotation:
 * q_viser = q_root_inv * q_threejs
 *
 * @param wxyz - Quaternion in Three.js world coordinates, wxyz format [w, x, y, z].
 * @returns Quaternion in viser coordinates, wxyz format [w, x, y, z].
 */
export function threejsToViserQuaternion(wxyz: QuaternionWxyz): QuaternionWxyz {
  const qThreejs = quaternionFromWxyz(wxyz);
  const qViser = ROOT_ROTATION_INVERSE.clone().multiply(qThreejs);
  return quaternionToWxyz(qViser);
}

/**
 * Transform a ray from viser coordinates to Three.js world coordinates.
 *
 * @param origin - Ray origin in viser coordinates.
 * @param direction - Ray direction in viser coordinates.
 * @returns Object with origin and direction in Three.js world coordinates.
 */
export function viserToThreejsRay(
  origin: Position,
  direction: Position,
): { origin: Position; direction: Position } {
  const threejsOrigin = viserToThreejsPosition(origin);

  // Transform direction
  const dir = new THREE.Vector3(direction[0], direction[1], direction[2]);
  dir.applyQuaternion(ROOT_ROTATION);
  dir.normalize();

  return {
    origin: threejsOrigin,
    direction: [dir.x, dir.y, dir.z],
  };
}

/**
 * Transform a ray from Three.js world coordinates to viser coordinates.
 *
 * @param origin - Ray origin in Three.js world coordinates.
 * @param direction - Ray direction in Three.js world coordinates.
 * @returns Object with origin and direction in viser coordinates.
 */
export function threejsToViserRay(
  origin: Position,
  direction: Position,
): { origin: Position; direction: Position } {
  const viserOrigin = threejsToViserPosition(origin);

  // Transform direction
  const dir = new THREE.Vector3(direction[0], direction[1], direction[2]);
  dir.applyQuaternion(ROOT_ROTATION_INVERSE);
  dir.normalize();

  return {
    origin: viserOrigin,
    direction: [dir.x, dir.y, dir.z],
  };
}

/**
 * Transform a full pose from viser coordinates to Three.js world coordinates.
 *
 * @param position - Position in viser coordinates.
 * @param wxyz - Quaternion in viser coordinates, wxyz format.
 * @returns Object with position and quaternion in Three.js world coordinates.
 */
export function viserToThreejsTransform(
  position: Position,
  wxyz: QuaternionWxyz,
): { position: Position; wxyz: QuaternionWxyz } {
  return {
    position: viserToThreejsPosition(position),
    wxyz: viserToThreejsQuaternion(wxyz),
  };
}

/**
 * Transform a full pose from Three.js world coordinates to viser coordinates.
 *
 * @param position - Position in Three.js world coordinates.
 * @param wxyz - Quaternion in Three.js world coordinates, wxyz format.
 * @returns Object with position and quaternion in viser coordinates.
 */
export function threejsToViserTransform(
  position: Position,
  wxyz: QuaternionWxyz,
): { position: Position; wxyz: QuaternionWxyz } {
  return {
    position: threejsToViserPosition(position),
    wxyz: threejsToViserQuaternion(wxyz),
  };
}

/**
 * Apply a THREE.js Ray to viser coordinates for sending to the server.
 *
 * This is a convenience function for the common pattern of converting
 * a raycaster ray to viser format.
 *
 * @param ray - THREE.Ray in Three.js world coordinates.
 * @returns Object with origin and direction in viser coordinates.
 */
export function rayToViserCoords(ray: THREE.Ray): {
  origin: Position;
  direction: Position;
} {
  return threejsToViserRay(
    [ray.origin.x, ray.origin.y, ray.origin.z],
    [ray.direction.x, ray.direction.y, ray.direction.z],
  );
}

/**
 * Create a THREE.Matrix4 for the root rotation transform.
 *
 * This is useful when you need to apply the transform to geometry
 * or compose it with other transforms.
 *
 * @returns THREE.Matrix4 representing the root rotation.
 */
export function getRootRotationMatrix(): THREE.Matrix4 {
  return new THREE.Matrix4().makeRotationFromQuaternion(ROOT_ROTATION);
}

/**
 * Create a THREE.Matrix4 for the inverse root rotation transform.
 *
 * @returns THREE.Matrix4 representing the inverse root rotation.
 */
export function getRootRotationInverseMatrix(): THREE.Matrix4 {
  return new THREE.Matrix4().makeRotationFromQuaternion(ROOT_ROTATION_INVERSE);
}
