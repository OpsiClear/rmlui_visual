/**
 * Batched Transform Utilities
 *
 * Centralized utilities for transforming batched instance coordinates
 * from viser/container-local space to Three.js world space.
 *
 * Coordinate System Reference:
 * - Python (viser): OpenCV convention (+Z forward, +X right, +Y down)
 * - TypeScript (Three.js): Y-up convention
 * - Root node rotation (Euler PI/2, PI, -PI/2) converts between systems
 * - container.matrixWorld encodes the full transform chain
 *
 * Key principle: All batched instance positions are in viser/container-local
 * coordinates. To render anything at an instance position, transform through
 * container.matrixWorld.
 */

import * as THREE from "three";

/**
 * Transform a position and quaternion from container-local (viser) space
 * to Three.js world space.
 *
 * This applies the container's world matrix which includes:
 * - The root node rotation (OpenCV -> Three.js coordinate conversion)
 * - Any parent transforms in the scene hierarchy
 *
 * @param container - The Object3D container (parent of batched instances)
 * @param localPosition - Position in viser/container-local coordinates
 * @param localQuaternion - Quaternion in viser/container-local coordinates
 * @returns World-space position and quaternion for Three.js rendering
 */
export function transformToWorldSpace(
  container: THREE.Object3D,
  localPosition: THREE.Vector3,
  localQuaternion: THREE.Quaternion,
): { worldPosition: THREE.Vector3; worldQuaternion: THREE.Quaternion } {
  // Ensure container's world matrix is up-to-date
  container.updateMatrixWorld(true);
  const containerWorldMatrix = container.matrixWorld;

  // Transform position: local -> world
  const worldPosition = localPosition.clone().applyMatrix4(
    containerWorldMatrix,
  );

  // Transform quaternion: local -> world
  const containerWorldQuaternion = new THREE.Quaternion();
  containerWorldMatrix.decompose(
    new THREE.Vector3(), // position (unused)
    containerWorldQuaternion,
    new THREE.Vector3(), // scale (unused)
  );
  const worldQuaternion = containerWorldQuaternion
    .clone()
    .multiply(localQuaternion);

  return { worldPosition, worldQuaternion };
}

/**
 * Read instance position from batched positions buffer.
 *
 * @param buffer - Uint8Array containing float32 positions (xyz * N instances)
 * @param instanceIndex - Zero-based index of the instance
 * @returns THREE.Vector3 with the instance position, or null if out of bounds
 */
export function readInstancePosition(
  buffer: Uint8Array,
  instanceIndex: number,
): THREE.Vector3 | null {
  const byteOffset = instanceIndex * 12; // 3 floats * 4 bytes
  if (byteOffset + 12 > buffer.byteLength) return null;

  const view = new DataView(
    buffer.buffer,
    buffer.byteOffset,
    buffer.byteLength,
  );
  return new THREE.Vector3(
    view.getFloat32(byteOffset, true),
    view.getFloat32(byteOffset + 4, true),
    view.getFloat32(byteOffset + 8, true),
  );
}

/**
 * Read instance quaternion from batched wxyzs buffer.
 * Note: viser uses wxyz order, Three.js Quaternion constructor takes (x,y,z,w)
 *
 * @param buffer - Uint8Array containing float32 quaternions (wxyz * N instances)
 * @param instanceIndex - Zero-based index of the instance
 * @returns THREE.Quaternion with the instance rotation, or null if out of bounds
 */
export function readInstanceQuaternion(
  buffer: Uint8Array,
  instanceIndex: number,
): THREE.Quaternion | null {
  const byteOffset = instanceIndex * 16; // 4 floats * 4 bytes
  if (byteOffset + 16 > buffer.byteLength) return null;

  const view = new DataView(
    buffer.buffer,
    buffer.byteOffset,
    buffer.byteLength,
  );
  return new THREE.Quaternion(
    view.getFloat32(byteOffset + 4, true), // x
    view.getFloat32(byteOffset + 8, true), // y
    view.getFloat32(byteOffset + 12, true), // z
    view.getFloat32(byteOffset, true), // w
  );
}

/**
 * Get instance transform in world space from batched buffers.
 * Convenience function that combines readInstancePosition, readInstanceQuaternion,
 * and transformToWorldSpace.
 *
 * @param container - The Object3D container (parent of batched instances)
 * @param positionsBuffer - Uint8Array containing float32 positions
 * @param wxyzsBuffer - Uint8Array containing float32 quaternions (wxyz order)
 * @param instanceIndex - Zero-based index of the instance
 * @returns World-space position and quaternion, or null if out of bounds
 */
export function getInstanceWorldTransform(
  container: THREE.Object3D,
  positionsBuffer: Uint8Array,
  wxyzsBuffer: Uint8Array,
  instanceIndex: number,
): { worldPosition: THREE.Vector3; worldQuaternion: THREE.Quaternion } | null {
  const localPosition = readInstancePosition(positionsBuffer, instanceIndex);
  const localQuaternion = readInstanceQuaternion(wxyzsBuffer, instanceIndex);

  if (!localPosition || !localQuaternion) return null;

  return transformToWorldSpace(container, localPosition, localQuaternion);
}
