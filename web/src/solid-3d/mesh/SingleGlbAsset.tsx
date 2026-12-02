import { createEffect, createMemo, JSX, onCleanup } from "solid-js";
import * as THREE from "three";
import { GlbMessage } from "../../WebsocketMessages.ts";
import { useGlbLoader } from "./GlbLoaderUtils.tsx";
import { useFrame } from "../../three/useFrame.ts";
import { useThree } from "../../three/useThree.ts";
import { OutlinesMaterial } from "../Outlines.tsx";

/**
 * Component for rendering a single GLB model
 */
export function SingleGlbAsset(
  props: GlbMessage & {
    children?: JSX.Element;
    ref?: (group: THREE.Group) => void;
    hoverContext?: {
      state: { current: { isHovered: boolean; instanceId: number | null } };
      clickable: boolean;
    } | null;
  },
) {
  // Load model without passing shadow settings - we'll apply them in createEffect
  const { gltf, meshes, getMixer } = useGlbLoader(props.props.glb_data);

  // Apply shadow settings directly to the model
  createEffect(() => {
    const loadedGltf = gltf();
    if (!loadedGltf) return;

    loadedGltf.scene.traverse((obj) => {
      if (obj instanceof THREE.Mesh) {
        obj.castShadow = props.props.cast_shadow;
        // Only set receiveShadow if receive_shadow is a boolean true
        obj.receiveShadow = props.props.receive_shadow === true;
      }
    });
  });

  // Update animations on each frame if mixer exists
  useFrame((_, delta: number) => {
    getMixer()?.update(delta);
  });

  // Get rendering context for screen size
  const threeState = useThree();
  const contextSize = new THREE.Vector2();
  const lastContextSize = new THREE.Vector2();

  // Hover/clicking
  const outlineMaterial = createMemo(() => {
    const material = new OutlinesMaterial({
      side: THREE.BackSide,
    });
    threeState.gl.getDrawingBufferSize(contextSize);
    lastContextSize.copy(contextSize);
    material.size = contextSize;
    material.thickness = 10;
    material.color = new THREE.Color(0xfbff00); // Yellow highlight color
    material.uniforms.opacity.value = 0.8;
    material.transparent = true;
    material.screenspace = true; // Use screenspace for consistent thickness
    material.toneMapped = true;
    return material;
  });

  let outlineGroupRef: THREE.Group | null = null;
  const hoverContext = props.hoverContext;

  useFrame(() => {
    if (outlineGroupRef === null) return;
    threeState.gl.getDrawingBufferSize(contextSize);
    if (!contextSize.equals(lastContextSize)) {
      lastContextSize.copy(contextSize);
      outlineMaterial().size = contextSize;
    }
    outlineGroupRef.visible = hoverContext?.state.current.isHovered ?? false;
  });

  const clickable = hoverContext?.clickable ?? false;

  // Check if we should render shadow meshes
  const shadowOpacity = typeof props.props.receive_shadow === "number"
    ? props.props.receive_shadow
    : 0.0;

  // Create shadow material for shadow meshes
  const shadowMaterial = createMemo(() => {
    if (shadowOpacity === 0.0) return null;
    return new THREE.ShadowMaterial({
      opacity: shadowOpacity,
      color: 0x000000,
      depthWrite: false,
    });
  });

  // Create the group and add objects when GLTF is loaded
  let groupRef: THREE.Group | null = null;
  let shadowGroupRef: THREE.Group | null = null;
  let gltfSceneRef: THREE.Group | null = null;

  // Use createEffect to react when gltf() becomes available
  createEffect(() => {
    const loadedGltf = gltf();
    if (!loadedGltf) return;

    // Create new group
    if (!groupRef) {
      groupRef = new THREE.Group();
    }

    // Rebuild all GLB-derived decorations so mesh geometry stays aligned with
    // the latest asset instead of preserving stale shadow/outline meshes.
    if (gltfSceneRef) {
      groupRef.remove(gltfSceneRef);
      gltfSceneRef = null;
    }
    if (shadowGroupRef) {
      groupRef.remove(shadowGroupRef);
      shadowGroupRef = null;
    }
    if (outlineGroupRef) {
      groupRef.remove(outlineGroupRef);
      outlineGroupRef = null;
    }

    // Add the main GLB scene as a primitive
    gltfSceneRef = loadedGltf.scene.clone();
    gltfSceneRef.scale.set(
      props.props.scale,
      props.props.scale,
      props.props.scale,
    );
    groupRef.add(gltfSceneRef);

    // Add shadow meshes if needed
    if (shadowMaterial() && shadowOpacity > 0) {
      shadowGroupRef = new THREE.Group();
      shadowGroupRef.scale.set(
        props.props.scale,
        props.props.scale,
        props.props.scale,
      );

      meshes().forEach((mesh) => {
        const shadowMesh = new THREE.Mesh(
          mesh.geometry,
          shadowMaterial()!,
        );
        shadowMesh.receiveShadow = true;
        shadowMesh.position.copy(mesh.position);
        shadowMesh.rotation.copy(mesh.rotation);
        shadowMesh.scale.copy(mesh.scale);
        shadowGroupRef!.add(shadowMesh);
      });

      groupRef.add(shadowGroupRef);
    }

    // Add outline meshes if clickable
    if (clickable && outlineGroupRef === null) {
      outlineGroupRef = new THREE.Group();
      outlineGroupRef.visible = false;

      meshes().forEach((mesh) => {
        const outlineMesh = new THREE.Mesh(
          mesh.geometry,
          outlineMaterial(),
        );
        outlineGroupRef!.add(outlineMesh);
      });

      groupRef.add(outlineGroupRef);
    }

    // Call ref if provided
    if (props.ref) {
      props.ref(groupRef);
    }
  });

  onCleanup(() => {
    // Cleanup is handled by useGlbLoader
    const material = outlineMaterial();
    if (material) {
      material.dispose();
    }
    const shadow = shadowMaterial();
    if (shadow) {
      shadow.dispose();
    }
  });

  // Return null - the group is managed imperatively
  return null;
}
