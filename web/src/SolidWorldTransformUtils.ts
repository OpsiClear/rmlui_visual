import * as THREE from "three";

export interface WorldTransformViewerContext {
  sceneTreeStore: {
    domainState: Record<
      string,
      | {
        position?: [number, number, number];
        wxyz?: [number, number, number, number];
      }
      | undefined
    >;
  };
}

// Preallocated temporaries — avoids allocating new objects on every call.
// These functions are called during gizmo drags, camera updates, and click
// events (hot paths at 60fps).
const _mat4 = new THREE.Matrix4();
const _quat = new THREE.Quaternion();

/** Helper for computing the transformation between the three.js world and the
 * Python-exposed world frames. This is useful for things like switching
 * between +Y and +Z up directions for the world frame.
 *
 * SolidJS version - uses ViewerContextValue store pattern.
 * Note: returns a shared Matrix4 — clone if you need to keep the result.
 */
export function computeT_threeworld_world(viewer: WorldTransformViewerContext) {
  const rootNode = viewer.sceneTreeStore.domainState[""];
  const wxyz = rootNode?.wxyz ?? [1, 0, 0, 0];
  const position = rootNode?.position ?? [0, 0, 0];
  return _mat4
    .makeRotationFromQuaternion(
      _quat.set(wxyz[1], wxyz[2], wxyz[3], wxyz[0]),
    )
    .setPosition(position[0], position[1], position[2]);
}

/** Helper for converting a ray from the three.js world frame to the Python
 * world frame. Applies the transformation from computeT_threeworld_world.
 *
 * SolidJS version - uses ViewerContextValue store pattern.
 */
export function rayToViserCoords(
  viewer: WorldTransformViewerContext,
  ray: THREE.Ray,
): THREE.Ray {
  const T_world_threeworld = computeT_threeworld_world(viewer).invert();

  const origin = ray.origin.clone().applyMatrix4(T_world_threeworld);

  // Compute just the rotation term without new memory allocation; this
  // will mutate T_world_threeworld!
  const R_world_threeworld = T_world_threeworld.setPosition(0.0, 0.0, 0);
  const direction = ray.direction.clone().applyMatrix4(R_world_threeworld);

  return new THREE.Ray(origin, direction);
}
