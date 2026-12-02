import { createMemo, useContext } from "solid-js";
import * as THREE from "three";
import { BatchedGlbMessage } from "../../WebsocketMessages.ts";
import { useGlbLoader } from "./GlbLoaderUtils.tsx";
import { ViewerContext } from "../../context/ViewerContext.tsx";
import { mergeBufferGeometries } from "three-stdlib";
import { BatchedMeshBase } from "./BatchedMeshBase.tsx";

/**
 * Component for rendering batched/instanced GLB models
 *
 * Note: Batched GLB has some limitations:
 * - Animations are not supported
 * - The hierarchy in the GLB is flattened
 * - Each mesh in the GLB is instanced separately
 */
export function BatchedGlbAsset(
  props: BatchedGlbMessage & { ref?: (group: THREE.Group) => void },
) {
  const viewer = useContext(ViewerContext)!;
  const clickable = () =>
    viewer.sceneTreeStore.domainState[props.name]?.clickable ?? false;

  // Note: We don't support animations for batched meshes.
  const { gltf } = useGlbLoader(props.props.glb_data);

  // Extract geometry and materials from the GLB.
  const geometryAndMaterial = createMemo(() => {
    const currentGltf = gltf();
    if (!currentGltf) return { geometry: null, material: null };

    // Collect meshes and their transforms from the original scene.
    const geometries: THREE.BufferGeometry[] = [];
    const materials: THREE.Material[] = [];
    currentGltf.scene.traverse((node) => {
      if (node instanceof THREE.Mesh && node.parent) {
        // Apply any transforms from the model hierarchy to the geometry.
        (node.geometry as THREE.BufferGeometry).applyMatrix4(node.matrixWorld);
        geometries.push(node.geometry);
        materials.push(node.material);
      }
    });

    // Merge geometries if needed.
    const mergedGeometry = geometries.length === 1
      ? geometries[0].clone()
      : mergeBufferGeometries(geometries, true);

    // Use either a single material or an array.
    const finalMaterial = materials.length === 1 ? materials[0] : materials;

    return {
      geometry: mergedGeometry,
      material: finalMaterial,
    };
  });

  const geometry = () => geometryAndMaterial().geometry;
  const material = () => geometryAndMaterial().material;

  return (
    <>
      {geometry() && material() && (
        <BatchedMeshBase
          geometry={geometry()!}
          material={material()!}
          batched_positions={props.props.batched_positions}
          batched_wxyzs={props.props.batched_wxyzs}
          batched_scales={props.props.batched_scales}
          batched_colors={null}
          lod={props.props.lod}
          cast_shadow={props.props.cast_shadow}
          receive_shadow={props.props.receive_shadow}
          clickable={clickable()}
        />
      )}
    </>
  );
}
