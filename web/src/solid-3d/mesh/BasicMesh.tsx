import { createMemo, onCleanup, onMount, type Component, type JSX } from "solid-js";
import * as THREE from "three";
import { createStandardMaterial } from "./MeshUtils.tsx";
import type { MeshMessage } from "../../WebsocketMessages.ts";
import { useThree } from "../../three/useThree.ts";

/**
 * Component for rendering basic THREE.js meshes in SolidJS
 */
export const BasicMesh: Component<{
  message: MeshMessage;
  children?: JSX.Element;
  onMeshCreated?: (mesh: THREE.Mesh) => void;
}> = (props) => {
  const three = useThree();
  let mesh: THREE.Mesh | null = null;
  let shadowMesh: THREE.Mesh | null = null;

  // Create material based on props
  const material = createMemo(() => {
    return createStandardMaterial(props.message.props);
  });

  // Setup geometry using memoization
  const geometry = createMemo(() => {
    const geometry = new THREE.BufferGeometry();
    geometry.setAttribute(
      "position",
      new THREE.BufferAttribute(
        new Float32Array(
          props.message.props.vertices.buffer.slice(
            props.message.props.vertices.byteOffset,
            props.message.props.vertices.byteOffset +
              props.message.props.vertices.byteLength,
          ),
        ),
        3,
      ),
    );
    geometry.setIndex(
      new THREE.BufferAttribute(
        new Uint32Array(
          props.message.props.faces.buffer.slice(
            props.message.props.faces.byteOffset,
            props.message.props.faces.byteOffset +
              props.message.props.faces.byteLength,
          ),
        ),
        1,
      ),
    );
    geometry.computeVertexNormals();
    geometry.computeBoundingSphere();
    return geometry;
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
    // Create main mesh
    mesh = new THREE.Mesh(geometry(), material());
    mesh.castShadow = props.message.props.cast_shadow;
    mesh.receiveShadow = props.message.props.receive_shadow === true;
    three.scene.add(mesh);

    // Create shadow mesh if needed
    if (shadowMaterial() && shadowOpacity() > 0) {
      shadowMesh = new THREE.Mesh(geometry(), shadowMaterial()!);
      shadowMesh.receiveShadow = true;
      mesh.add(shadowMesh);
    }

    // Notify parent if callback provided
    if (props.onMeshCreated) {
      props.onMeshCreated(mesh);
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
        three.scene.remove(mesh);
        if (mesh.material instanceof THREE.Material) {
          mesh.material.dispose();
        }
        mesh = null;
      }

      // Clean up geometry
      const geom = geometry();
      if (geom) {
        geom.dispose();
      }
    });
  });

  // Return null as we're creating objects imperatively
  return null;
};
