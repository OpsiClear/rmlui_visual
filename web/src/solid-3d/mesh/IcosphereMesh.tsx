import { createMemo, onCleanup, onMount, type Component, type JSX } from "solid-js";
import * as THREE from "three";
import { createStandardMaterial } from "./MeshUtils.tsx";
import type { IcosphereMessage } from "../../WebsocketMessages.ts";
import { useThree } from "../../three/useThree.ts";

// Cache icosphere geometries based on number of subdivisions. In theory this cache
// can grow indefinitely, but this doesn't seem worth the complexity of preventing.
const icosphereGeometryCache = new Map<number, THREE.IcosahedronGeometry>();

/**
 * Component for rendering icosphere meshes in SolidJS
 */
export const IcosphereMesh: Component<{
  message: IcosphereMessage;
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

  // Setup geometry using memoization
  const geometry = createMemo(() => {
    if (!icosphereGeometryCache.has(props.message.props.subdivisions)) {
      icosphereGeometryCache.set(
        props.message.props.subdivisions,
        new THREE.IcosahedronGeometry(1.0, props.message.props.subdivisions),
      );
    }
    return icosphereGeometryCache.get(props.message.props.subdivisions)!;
  });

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
    mesh = new THREE.Mesh(geometry(), material());
    mesh.scale.setScalar(props.message.props.radius);
    mesh.castShadow = props.message.props.cast_shadow;
    mesh.receiveShadow = props.message.props.receive_shadow === true;
    group.add(mesh);

    // Create shadow mesh if needed
    if (shadowMaterial() && shadowOpacity() > 0) {
      shadowMesh = new THREE.Mesh(geometry(), shadowMaterial()!);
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

      // Note: We don't dispose geometry here because it's cached
      // and shared across multiple instances
    });
  });

  // Return null as we're creating objects imperatively
  return null;
};
