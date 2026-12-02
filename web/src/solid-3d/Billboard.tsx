import { JSX, onCleanup, onMount, useContext } from "solid-js";
import { useFrame } from "../three/useFrame.ts";
import { useThree } from "../three/useThree.ts";
import { Object3DContext } from "../three/Object3DContext.tsx";
import * as THREE from "three";

export interface BillboardProps {
  children?: JSX.Element;
  /** Lock rotation on X axis */
  lockX?: boolean;
  /** Lock rotation on Y axis */
  lockY?: boolean;
  /** Lock rotation on Z axis */
  lockZ?: boolean;
  /** Unrotated children. **/
  unrotatedChildren?: JSX.Element;
  ref?: (group: THREE.Group) => void;
}

/**
 * Billboard component that faces the camera.
 * Based on drei's Billboard component.
 * Ported to SolidJS with imperative Three.js object creation.
 */
export function Billboard(props: BillboardProps) {
  const { scene } = useThree();
  const parent = useContext(Object3DContext);

  // create groups imperatively
  const outer = new THREE.Group();
  const inner = new THREE.Group();
  outer.add(inner);

  // Reuse objects to avoid allocations.
  const q = new THREE.Quaternion();
  const prevRotation = new THREE.Euler();

  onMount(() => {
    // Attach to parent (or scene if no parent context)
    const currentParent = parent || scene;
    currentParent.add(outer);

    if (props.ref) props.ref(outer);
  });

  onCleanup(() => {
    outer.removeFromParent();
  });

  useFrame(({ camera }) => {
    // Save previous rotation in case we're locking an axis.
    prevRotation.copy(inner.rotation);

    // Always face the camera (billboard behavior).
    outer.updateMatrix();
    outer.updateWorldMatrix(false, false);
    outer.getWorldQuaternion(q);
    camera.getWorldQuaternion(inner.quaternion).premultiply(q.invert());

    // Readjust any axis that is locked.
    if (props.lockX) inner.rotation.x = prevRotation.x;
    if (props.lockY) inner.rotation.y = prevRotation.y;
    if (props.lockZ) inner.rotation.z = prevRotation.z;
  });

  return (
    <>
      <Object3DContext.Provider value={inner}>
        {props.children}
      </Object3DContext.Provider>
      <Object3DContext.Provider value={outer}>
        {props.unrotatedChildren}
      </Object3DContext.Provider>
    </>
  );
}
