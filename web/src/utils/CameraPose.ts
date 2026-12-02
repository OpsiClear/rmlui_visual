import * as THREE from "three";

/**
 * Uniform camera pose representation using quaternion + position.
 * All other representations (look_at, up_direction) are computed on-demand.
 */
export class CameraPose {
  public position: THREE.Vector3;
  public orientation: THREE.Quaternion; // wxyz format

  constructor(
    position: THREE.Vector3 = new THREE.Vector3(0, 0, 5),
    orientation: THREE.Quaternion = new THREE.Quaternion(),
  ) {
    this.position = position.clone();
    this.orientation = orientation.clone();
  }

  /**
   * Compute look-at point from pose.
   * @param distance Distance in front of camera (default: 5.0)
   */
  getLookAt(distance: number = 5.0): THREE.Vector3 {
    const forward = new THREE.Vector3(0, 0, -1); // -Z = forward in THREE.js
    forward.applyQuaternion(this.orientation);
    return this.position.clone().add(forward.multiplyScalar(distance));
  }

  /**
   * Compute up direction from pose.
   */
  getUpDirection(): THREE.Vector3 {
    const up = new THREE.Vector3(0, 1, 0); // +Y = up in THREE.js
    up.applyQuaternion(this.orientation);
    return up;
  }

  /**
   * Create pose from position, look-at, and up direction.
   * This is for compatibility with existing camera-controls API.
   */
  static fromLookAt(
    position: THREE.Vector3,
    lookAt: THREE.Vector3,
    up: THREE.Vector3 = new THREE.Vector3(0, 1, 0),
  ): CameraPose {
    const forward = lookAt.clone().sub(position).normalize();
    const right = new THREE.Vector3().crossVectors(forward, up).normalize();
    const correctedUp = new THREE.Vector3().crossVectors(right, forward)
      .normalize();

    // Build rotation matrix
    const matrix = new THREE.Matrix4();
    matrix.makeBasis(right, correctedUp, forward.negate()); // -Z forward

    const orientation = new THREE.Quaternion().setFromRotationMatrix(matrix);
    return new CameraPose(position, orientation);
  }

  /**
   * Clone this pose.
   */
  clone(): CameraPose {
    return new CameraPose(this.position, this.orientation);
  }

  /**
   * Copy from another pose.
   */
  copy(other: CameraPose): this {
    this.position.copy(other.position);
    this.orientation.copy(other.orientation);
    return this;
  }
}
