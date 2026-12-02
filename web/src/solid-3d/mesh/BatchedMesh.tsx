import { createMemo, useContext } from "solid-js";
import * as THREE from "three";
import { createStandardMaterial } from "./MeshUtils.tsx";
import { BatchedMeshesMessage } from "../../WebsocketMessages.ts";
import { InstancedMesh2 } from "@three.ez/instanced-mesh";
import { ViewerContext } from "../../context/ViewerContext.tsx";
import { BatchedMeshBase } from "./BatchedMeshBase.tsx";

/**
 * Component for rendering batched/instanced meshes
 */
export function BatchedMesh(
  props: BatchedMeshesMessage & { ref?: (mesh: InstancedMesh2) => void },
) {
  const viewer = useContext(ViewerContext)!;
  const clickable = () =>
    viewer.sceneTreeStore.domainState[props.name]?.clickable ?? false;

  // Create a material based on the message props.
  const material = createMemo(() => {
    // Create the material with properties from the message.
    const mat = createStandardMaterial({
      material: props.props.material,
      wireframe: props.props.wireframe,
      opacity: props.props.opacity,
      flat_shading: props.props.flat_shading,
      side: props.props.side,
    });

    // Set additional properties.
    if (props.props.opacity !== null && props.props.opacity < 1.0) {
      mat.transparent = true;
    }

    return mat;
  });

  // Setup geometry using memoization.
  const geometry = createMemo(() => {
    const geometry = new THREE.BufferGeometry();
    geometry.setAttribute(
      "position",
      new THREE.BufferAttribute(
        new Float32Array(
          props.props.vertices.buffer.slice(
            props.props.vertices.byteOffset,
            props.props.vertices.byteOffset +
              props.props.vertices.byteLength,
          ),
        ),
        3,
      ),
    );
    geometry.setIndex(
      new THREE.BufferAttribute(
        new Uint32Array(
          props.props.faces.buffer.slice(
            props.props.faces.byteOffset,
            props.props.faces.byteOffset + props.props.faces.byteLength,
          ),
        ),
        1,
      ),
    );
    geometry.computeVertexNormals();
    geometry.computeBoundingSphere();
    return geometry;
  });

  return (
    <BatchedMeshBase
      ref={props.ref}
      geometry={geometry()}
      material={material()}
      batched_positions={props.props.batched_positions}
      batched_wxyzs={props.props.batched_wxyzs}
      batched_scales={props.props.batched_scales}
      batched_colors={props.props.batched_colors}
      lod={props.props.lod}
      cast_shadow={props.props.cast_shadow}
      receive_shadow={props.props.receive_shadow}
      clickable={clickable()}
    />
  );
}
