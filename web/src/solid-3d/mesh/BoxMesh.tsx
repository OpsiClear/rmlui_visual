import { createMemo, onCleanup, onMount, type Component, type JSX } from "solid-js";
import * as THREE from "three";
import { createStandardMaterial } from "./MeshUtils.tsx";
import type { BoxMessage } from "../../WebsocketMessages.ts";
import { useThree } from "../../three/useThree.ts";

let boxGeometry: THREE.BoxGeometry | null = null;

/**
 * Component for rendering box meshes in SolidJS
 */
export const BoxMesh: Component<{
  message: BoxMessage;
  children?: JSX.Element;
  onGroupCreated?: (group: THREE.Group) => void;
}> = (props) => {
  const three = useThree();
  let group: THREE.Group | null = null;
  let mesh: THREE.Mesh | null = null;
  let shadowMesh: THREE.Mesh | null = null;

  // Create material based on props
  const material = createMemo(() => {
    return createStandardMaterial(props.message.props);
  });

  // Create box geometry only once (shared across all instances)
  if (boxGeometry === null) {
    boxGeometry = new THREE.BoxGeometry(1.0, 1.0, 1.0);
  }

  // Check if we should render a shadow mesh
  const shadowOpacity = createMemo(() => {
    return typeof props.message.props.receive_shadow === "number"
      ? props.message.props.receive_shadow
      : 0.0;
  });

  // Create shadow material for shadow mesh
  const shadowMaterial = createMemo(() => {
    if (shadowOpacity() === 0.0) return null;
    return new THREE.ShadowMaterial({
      opacity: shadowOpacity(),
      color: 0x000000,
      depthWrite: false,
    });
  });

  onMount(() => {
    // Create group
    group = new THREE.Group();
    three.scene.add(group);

    // Create main mesh
    mesh = new THREE.Mesh(boxGeometry!, material());
    mesh.scale.set(...props.message.props.dimensions);
    mesh.castShadow = props.message.props.cast_shadow;
    mesh.receiveShadow = props.message.props.receive_shadow === true;
    group.add(mesh);

    // Create shadow mesh if needed
    if (shadowMaterial() && shadowOpacity() > 0) {
      shadowMesh = new THREE.Mesh(boxGeometry!, shadowMaterial()!);
      shadowMesh.receiveShadow = true;
      mesh.add(shadowMesh);
    }

    // Notify parent if callback provided
    if (props.onGroupCreated) {
      props.onGroupCreated(group);
    }

    onCleanup(() => {
      // Clean up shadow mesh
      if (shadowMesh) {
        mesh?.remove(shadowMesh);
        if (shadowMesh.material instanceof THREE.Material) {
          shadowMesh.material.dispose();
        }
        shadowMesh = null;
      }

      // Clean up main mesh
      if (mesh) {
        group?.remove(mesh);
        if (mesh.material instanceof THREE.Material) {
          mesh.material.dispose();
        }
        mesh = null;
      }

      // Clean up group
      if (group) {
        three.scene.remove(group);
        group = null;
      }
    });
  });

  // Return null as we're creating objects imperatively
  return null;
};
