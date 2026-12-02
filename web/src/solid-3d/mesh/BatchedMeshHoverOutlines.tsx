import { createMemo, onCleanup, onMount, useContext } from "solid-js";
import * as THREE from "three";
import { useFrame } from "../../three/useFrame.ts";
import { useThree } from "../../three/useThree.ts";
import { HoverableContext } from "../SceneTree.tsx";
import { OutlinesMaterial } from "../Outlines.tsx";

/**
 * Props for BatchedMeshHoverOutlines component
 */
interface BatchedMeshHoverOutlinesProps {
  geometry: THREE.BufferGeometry;
  /** Raw bytes containing float32 position values (xyz) */
  batched_positions: Uint8Array;
  /** Raw bytes containing float32 quaternion values (wxyz) */
  batched_wxyzs: Uint8Array;
  /** Raw bytes containing float32 scale values (uniform or per-axis XYZ) */
  batched_scales: Uint8Array | null;
  meshTransform?: {
    position: THREE.Vector3;
    rotation: THREE.Quaternion;
    scale: THREE.Vector3;
  };
  // Function to compute batch index from instance index - needed for cases like InstancedAxes.
  // where instanceId (from hover) doesn't match batched_positions indexing
  computeBatchIndexFromInstanceIndex?: (instanceId: number) => number;
}

/**
 * A reusable component that renders hover outlines for batched/instanced meshes
 * Shows a highlighted outline around the instance that is currently being hovered
 */
// Static reusable objects for matrix operations.
const _tempObjects = {
  instanceMatrix: new THREE.Matrix4(),
  transformMatrix: new THREE.Matrix4(),
  finalMatrix: new THREE.Matrix4(),
  position: new THREE.Vector3(),
  quaternion: new THREE.Quaternion(),
  scale: new THREE.Vector3(),
  oneVector: new THREE.Vector3(1, 1, 1),
};

export function BatchedMeshHoverOutlines(props: BatchedMeshHoverOutlinesProps) {
  // Get hover state from context.
  const hoverContext = useContext(HoverableContext);

  // Create outline mesh reference.
  let outlineMesh: THREE.Mesh | undefined;

  // Get rendering context for screen size.
  const { gl, scene } = useThree();
  const contextSize = new THREE.Vector2();
  const lastContextSize = new THREE.Vector2();

  // Create outline geometry based on the original geometry using memoization.
  const outlineGeometry = createMemo(() => {
    if (!props.geometry) return null;
    // Clone the geometry to create an independent copy for the outline.
    return props.geometry.clone();
  });

  // Create outline material with fixed properties.
  const outlineMaterial = createMemo(() => {
    const material = new OutlinesMaterial({
      side: THREE.BackSide,
    });

    gl.getDrawingBufferSize(contextSize);
    lastContextSize.copy(contextSize);
    material.size = contextSize;

    // Set fixed properties to match OutlinesIfHovered.
    material.thickness = 10;
    material.color = new THREE.Color(0xfbff00); // Yellow highlight color
    material.uniforms.opacity.value = 0.8;
    material.transparent = true;
    material.screenspace = true; // Use screenspace for consistent thickness
    material.toneMapped = true;

    return material;
  });

  // Create the outline mesh and add to scene
  onMount(() => {
    const geom = outlineGeometry();
    const mat = outlineMaterial();

    if (geom && mat) {
      outlineMesh = new THREE.Mesh(geom, mat);
      outlineMesh.visible = false;
      scene.add(outlineMesh);
    }

    onCleanup(() => {
      if (outlineMesh) {
        scene.remove(outlineMesh);
        outlineMesh.geometry.dispose();
        if (Array.isArray(outlineMesh.material)) {
          outlineMesh.material.forEach((material) => material.dispose());
        } else {
          outlineMesh.material.dispose();
        }
      }
    });
  });

  // Update outline position based on hover state.
  useFrame(() => {
    const material = outlineMaterial();
    gl.getDrawingBufferSize(contextSize);
    if (!contextSize.equals(lastContextSize)) {
      lastContextSize.copy(contextSize);
      material.size = contextSize;
    }

    if (!outlineMesh || !outlineGeometry() || !hoverContext) return;

    // Hide by default.
    outlineMesh.visible = false;

    // Check if we're hovering and have a valid instanceId.
    if (
      hoverContext.state.current.isHovered &&
      hoverContext.state.current.instanceId !== null
    ) {
      // Get the instance ID from the hover state.
      const hoveredInstanceId = hoverContext.state.current.instanceId;

      // Calculate the actual batch index using the mapping function if provided.
      const batchIndex = props.computeBatchIndexFromInstanceIndex
        ? props.computeBatchIndexFromInstanceIndex(hoveredInstanceId)
        : hoveredInstanceId; // Default is identity mapping

      // Create DataViews to read float values.
      const positionsView = new DataView(
        props.batched_positions.buffer,
        props.batched_positions.byteOffset,
        props.batched_positions.byteLength,
      );

      const wxyzsView = new DataView(
        props.batched_wxyzs.buffer,
        props.batched_wxyzs.byteOffset,
        props.batched_wxyzs.byteLength,
      );

      const scalesView = props.batched_scales
        ? new DataView(
          props.batched_scales.buffer,
          props.batched_scales.byteOffset,
          props.batched_scales.byteLength,
        )
        : null;

      // Only show outline if the batch index is valid (check bytes per position = 3 floats * 4 bytes)
      if (
        batchIndex >= 0 && batchIndex * 12 < props.batched_positions.byteLength
      ) {
        // Calculate byte offsets.
        // Use modulo as a defensive check to prevent out-of-bounds reads.
        const posOffset = (batchIndex * 3 * 4) %
          props.batched_positions.byteLength;
        const wxyzOffset = (batchIndex * 4 * 4) %
          props.batched_wxyzs.byteLength;

        // Position the outline at the hovered instance.
        outlineMesh.position.set(
          positionsView.getFloat32(posOffset, true), // x
          positionsView.getFloat32(posOffset + 4, true), // y
          positionsView.getFloat32(posOffset + 8, true), // z
        );

        // Set rotation to match the hovered instance.
        outlineMesh.quaternion.set(
          wxyzsView.getFloat32(wxyzOffset + 4, true), // x
          wxyzsView.getFloat32(wxyzOffset + 8, true), // y
          wxyzsView.getFloat32(wxyzOffset + 12, true), // z
          wxyzsView.getFloat32(wxyzOffset, true), // w
        );

        // Set scale to match the hovered instance
        if (scalesView && props.batched_scales) {
          // Check if we have per-axis scaling (N,3) or uniform scaling (N,).
          if (
            props.batched_scales.byteLength ===
              (props.batched_wxyzs.byteLength / 4) * 3
          ) {
            // Per-axis scaling: read 3 floats.
            const scaleOffset = (batchIndex * 3 * 4) %
              props.batched_scales.byteLength;
            outlineMesh.scale.set(
              scalesView.getFloat32(scaleOffset, true), // x scale
              scalesView.getFloat32(scaleOffset + 4, true), // y scale
              scalesView.getFloat32(scaleOffset + 8, true), // z scale
            );
          } else {
            // Uniform scaling: read 1 float and apply to all axes.
            const scaleOffset = (batchIndex * 4) %
              props.batched_scales.byteLength;
            const scale = scalesView.getFloat32(scaleOffset, true);
            outlineMesh.scale.setScalar(scale);
          }
        } else {
          outlineMesh.scale.set(1, 1, 1);
        }

        // Apply mesh transform if provided (for GLB assets)
        if (props.meshTransform) {
          // Create instance matrix from batched data.
          _tempObjects.instanceMatrix.compose(
            outlineMesh.position,
            outlineMesh.quaternion,
            outlineMesh.scale,
          );

          // Create mesh transform matrix.
          _tempObjects.transformMatrix.compose(
            props.meshTransform.position,
            props.meshTransform.rotation,
            props.meshTransform.scale,
          );

          // Create final matrix by right-multiplying (match how it's done in ThreeAssets.tsx).
          _tempObjects.finalMatrix
            .copy(_tempObjects.instanceMatrix)
            .multiply(_tempObjects.transformMatrix);

          // Decompose the final matrix into position, quaternion, scale.
          _tempObjects.finalMatrix.decompose(
            _tempObjects.position,
            _tempObjects.quaternion,
            _tempObjects.scale,
          );

          // Apply the decomposed transformation.
          outlineMesh.position.copy(_tempObjects.position);
          outlineMesh.quaternion.copy(_tempObjects.quaternion);
          outlineMesh.scale.copy(_tempObjects.scale);
        }

        // Show the outline.
        outlineMesh.visible = true;
      }
    }
  });

  if (!hoverContext || !hoverContext.clickable || !outlineGeometry()) {
    return null;
  }

  return null;
}
