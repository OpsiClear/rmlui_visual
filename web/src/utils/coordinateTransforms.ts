import * as THREE from "three";

export function quaternionFromWxyz(
  wxyz: readonly [number, number, number, number],
): THREE.Quaternion {
  return new THREE.Quaternion(wxyz[1], wxyz[2], wxyz[3], wxyz[0]);
}
