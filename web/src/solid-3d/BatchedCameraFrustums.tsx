/**
 * BatchedCameraFrustums - Efficient instanced rendering of camera frustums
 *
 * Uses InstancedBufferGeometry with custom shaders for rendering 100+ frustums
 * with minimal draw calls. Frustums with identical intrinsics share geometry.
 *
 * Click detection uses invisible InstancedMesh2 proxy spheres at frustum origins
 * for efficient BVH-accelerated raycasting with automatic instanceId detection.
 */

import * as THREE from "three";
import { InstancedMesh2 } from "@three.ez/instanced-mesh";

// Module-level geometry cache for frustum wireframes
// Key: "fov_aspect_scale" string, Value: BufferGeometry
const frustumGeometryCache = new Map<string, THREE.BufferGeometry>();

/**
 * Create frustum wireframe geometry for given intrinsics
 * Uses volume-preserving normalization matching CameraFrustumMessage
 */
function createFrustumGeometry(
  fov: number,
  aspect: number,
  scale: number,
): THREE.BufferGeometry {
  // Calculate frustum dimensions with volume normalization
  let y = Math.tan(fov / 2.0);
  let x = y * aspect;
  let z = 1.0;

  const volumeScale = Math.cbrt((x * y * z) / 3.0);
  x = (x / volumeScale) * scale;
  y = (y / volumeScale) * scale;
  z = (z / volumeScale) * scale;

  // 18 vertices for wireframe:
  // - Far plane rectangle: 4 edges = 8 vertices
  // - Lines to origin: 4 edges = 8 vertices
  // - Up indicator: 1 edge = 2 vertices
  const positions = new Float32Array([
    // Far plane rectangle
    -x,
    -y,
    z,
    x,
    -y,
    z, // bottom edge
    x,
    -y,
    z,
    x,
    y,
    z, // right edge
    x,
    y,
    z,
    -x,
    y,
    z, // top edge
    -x,
    y,
    z,
    -x,
    -y,
    z, // left edge
    // Lines from corners to origin
    -x,
    -y,
    z,
    0,
    0,
    0,
    x,
    -y,
    z,
    0,
    0,
    0,
    -x,
    y,
    z,
    0,
    0,
    0,
    x,
    y,
    z,
    0,
    0,
    0,
    // Up direction indicator
    0,
    -1.2 * y,
    z,
    0,
    -0.9 * y,
    z,
  ]);

  const geometry = new THREE.BufferGeometry();
  geometry.setAttribute("position", new THREE.BufferAttribute(positions, 3));
  return geometry;
}

/**
 * Get or create cached frustum geometry
 */
function getCachedFrustumGeometry(
  fov: number,
  aspect: number,
  scale: number,
): THREE.BufferGeometry {
  // Use fixed precision for cache key to group similar intrinsics
  const key = `${fov.toFixed(6)}_${aspect.toFixed(6)}_${scale.toFixed(6)}`;
  let geometry = frustumGeometryCache.get(key);
  if (!geometry) {
    geometry = createFrustumGeometry(fov, aspect, scale);
    frustumGeometryCache.set(key, geometry);
  }
  return geometry;
}

// Custom vertex shader for instanced frustum lines
// Uses vec3 instanceScale for non-uniform scaling (matches scale gizmo axes)
const instancedLineVertexShader = `
  attribute vec3 instancePosition;
  attribute vec4 instanceQuaternion;
  attribute vec3 instanceColor;
  attribute vec3 instanceScale;

  varying vec3 vColor;

  // Apply quaternion rotation to a vector
  vec3 applyQuaternion(vec3 v, vec4 q) {
    // q is in wxyz order: q.x = w, q.yzw = xyz
    vec3 qvec = q.yzw;
    float qw = q.x;
    return v + 2.0 * cross(qvec, cross(qvec, v) + qw * v);
  }

  void main() {
    vColor = instanceColor;

    // Apply instance transform: non-uniform scale, then rotate, then translate
    // instanceScale.xyz corresponds to gizmo X/Y/Z axes
    vec3 scaled = position * instanceScale;
    vec3 transformed = applyQuaternion(scaled, instanceQuaternion) + instancePosition;

    gl_Position = projectionMatrix * modelViewMatrix * vec4(transformed, 1.0);
  }
`;

const instancedLineFragmentShader = `
  varying vec3 vColor;

  void main() {
    gl_FragColor = vec4(vColor, 1.0);
  }
`;

/**
 * Intrinsics group for rendering frustums with identical FOV/aspect
 */
interface IntrinsicsGroup {
  fov: number;
  aspect: number;
  indices: number[];
}

/**
 * Group frustums by unique intrinsics (FOV + aspect ratio)
 */
function groupByIntrinsics(
  numFrustums: number,
  sharedFov: number,
  sharedAspect: number,
  batchedFovs: DataView | null,
  batchedAspects: DataView | null,
): IntrinsicsGroup[] {
  const groups = new Map<string, IntrinsicsGroup>();

  for (let i = 0; i < numFrustums; i++) {
    const fov = batchedFovs ? batchedFovs.getFloat32(i * 4, true) : sharedFov;
    const aspect = batchedAspects
      ? batchedAspects.getFloat32(i * 4, true)
      : sharedAspect;

    const key = `${fov.toFixed(6)}_${aspect.toFixed(6)}`;
    let group = groups.get(key);
    if (!group) {
      group = { fov, aspect, indices: [] };
      groups.set(key, group);
    }
    group.indices.push(i);
  }

  return Array.from(groups.values());
}

/**
 * Props for BatchedCameraFrustums message
 */
export interface BatchedCameraFrustumsProps {
  batched_wxyzs: Uint8Array;
  batched_positions: Uint8Array;
  batched_colors: Uint8Array;
  fov: number;
  aspect: number;
  scale: number;
  line_width: number;
  batched_fovs: Uint8Array | null;
  batched_aspects: Uint8Array | null;
}

/**
 * Mapping from original frustum index to its location in grouped geometry.
 * This is needed because frustums are grouped by intrinsics, so each group
 * has its own geometry buffer with local indices.
 */
export interface FrustumInstanceMapping {
  geometry: THREE.InstancedBufferGeometry;
  localIndex: number;
}

/**
 * Create a THREE.Group containing instanced frustum line segments
 *
 * Returns { group, cleanup, hitMesh, instanceMapping } where:
 * - group: The THREE.Group containing all visual elements
 * - cleanup: Function to dispose all resources
 * - hitMesh: InstancedMesh2 for click detection (invisible spheres at frustum origins)
 * - instanceMapping: Map from original frustum index to (geometry, localIndex) for updates
 */
export function createBatchedCameraFrustums(
  props: BatchedCameraFrustumsProps,
  renderer: THREE.WebGLRenderer,
): {
  group: THREE.Group;
  cleanup: () => void;
  hitMesh: InstancedMesh2 | null;
  instanceMapping: Map<number, FrustumInstanceMapping>;
} {
  const group = new THREE.Group();
  const disposables: { dispose: () => void }[] = [];

  // Parse input arrays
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
  const colorsArray = props.batched_colors;

  const numFrustums = props.batched_positions.byteLength / 12; // 3 floats * 4 bytes

  // Parse optional per-frustum intrinsics
  const batchedFovsView = props.batched_fovs
    ? new DataView(
      props.batched_fovs.buffer,
      props.batched_fovs.byteOffset,
      props.batched_fovs.byteLength,
    )
    : null;
  const batchedAspectsView = props.batched_aspects
    ? new DataView(
      props.batched_aspects.buffer,
      props.batched_aspects.byteOffset,
      props.batched_aspects.byteLength,
    )
    : null;

  // Check if per-frustum colors are provided
  const hasPerFrustumColors = colorsArray.byteLength === numFrustums * 3;

  // Group frustums by intrinsics
  const groups = groupByIntrinsics(
    numFrustums,
    props.fov,
    props.aspect,
    batchedFovsView,
    batchedAspectsView,
  );

  // Instance mapping: original frustum index -> (geometry, localIndex)
  // This is CRITICAL for correct updates when frustums are grouped by intrinsics
  const instanceMapping = new Map<number, FrustumInstanceMapping>();

  // Create instanced geometry for each group
  for (const intrinsicsGroup of groups) {
    const indices = intrinsicsGroup.indices;
    const instanceCount = indices.length;

    // Get or create cached base geometry
    const baseGeometry = getCachedFrustumGeometry(
      intrinsicsGroup.fov,
      intrinsicsGroup.aspect,
      props.scale,
    );

    // Create instanced geometry by copying attributes from base geometry
    const instancedGeometry = new THREE.InstancedBufferGeometry();
    // Copy position attribute from base geometry
    const positionAttr = baseGeometry.getAttribute("position");
    instancedGeometry.setAttribute("position", positionAttr.clone());
    disposables.push(instancedGeometry);

    // Create instance attribute buffers
    const instancePositions = new Float32Array(instanceCount * 3);
    const instanceQuaternions = new Float32Array(instanceCount * 4);
    const instanceColors = new Float32Array(instanceCount * 3);
    const instanceScales = new Float32Array(instanceCount * 3);
    // Initialize all scales to (1.0, 1.0, 1.0) for each instance
    for (let i = 0; i < instanceCount; i++) {
      instanceScales[i * 3] = 1.0;
      instanceScales[i * 3 + 1] = 1.0;
      instanceScales[i * 3 + 2] = 1.0;
    }

    for (let i = 0; i < instanceCount; i++) {
      const frustumIndex = indices[i];

      // CRITICAL: Record the mapping from original frustum index to local index
      // This is used by updateSingleInstance* functions to find the correct buffer offset
      instanceMapping.set(frustumIndex, {
        geometry: instancedGeometry,
        localIndex: i,
      });

      // Read position
      const posOffset = frustumIndex * 12;
      instancePositions[i * 3] = positionsView.getFloat32(posOffset, true);
      instancePositions[i * 3 + 1] = positionsView.getFloat32(
        posOffset + 4,
        true,
      );
      instancePositions[i * 3 + 2] = positionsView.getFloat32(
        posOffset + 8,
        true,
      );

      // Read quaternion (wxyz format)
      const wxyzOffset = frustumIndex * 16;
      instanceQuaternions[i * 4] = wxyzsView.getFloat32(wxyzOffset, true); // w
      instanceQuaternions[i * 4 + 1] = wxyzsView.getFloat32(
        wxyzOffset + 4,
        true,
      ); // x
      instanceQuaternions[i * 4 + 2] = wxyzsView.getFloat32(
        wxyzOffset + 8,
        true,
      ); // y
      instanceQuaternions[i * 4 + 3] = wxyzsView.getFloat32(
        wxyzOffset + 12,
        true,
      ); // z

      // Read color
      if (hasPerFrustumColors) {
        instanceColors[i * 3] = colorsArray[frustumIndex * 3] / 255;
        instanceColors[i * 3 + 1] = colorsArray[frustumIndex * 3 + 1] / 255;
        instanceColors[i * 3 + 2] = colorsArray[frustumIndex * 3 + 2] / 255;
      } else {
        // Shared color (first 3 bytes)
        instanceColors[i * 3] = colorsArray[0] / 255;
        instanceColors[i * 3 + 1] = colorsArray[1] / 255;
        instanceColors[i * 3 + 2] = colorsArray[2] / 255;
      }
    }

    // Set instance attributes
    instancedGeometry.setAttribute(
      "instancePosition",
      new THREE.InstancedBufferAttribute(instancePositions, 3),
    );
    instancedGeometry.setAttribute(
      "instanceQuaternion",
      new THREE.InstancedBufferAttribute(instanceQuaternions, 4),
    );
    instancedGeometry.setAttribute(
      "instanceColor",
      new THREE.InstancedBufferAttribute(instanceColors, 3),
    );
    instancedGeometry.setAttribute(
      "instanceScale",
      new THREE.InstancedBufferAttribute(instanceScales, 3),
    );

    // Create custom shader material for instanced lines
    const material = new THREE.ShaderMaterial({
      vertexShader: instancedLineVertexShader,
      fragmentShader: instancedLineFragmentShader,
      // Note: linewidth has limited support in WebGL, works mainly on Windows
    });
    disposables.push(material);

    // Create instanced line segments
    const lineSegments = new THREE.LineSegments(instancedGeometry, material);
    lineSegments.frustumCulled = false; // Disable frustum culling for instanced geometry
    group.add(lineSegments);
  }

  // Create invisible hit-detection spheres at frustum origins for click detection
  // This is necessary because LineSegments don't support instanceId in raycasting
  // Calculate bounding sphere radius to cover entire frustum
  const calculateFrustumBoundingRadius = (
    fov: number,
    aspect: number,
    scale: number,
  ): number => {
    let y = Math.tan(fov / 2.0);
    let x = y * aspect;
    let z = 1.0;
    const volumeScale = Math.cbrt((x * y * z) / 3.0);
    x = (x / volumeScale) * scale;
    y = (y / volumeScale) * scale;
    z = (z / volumeScale) * scale;
    return Math.sqrt(x * x + y * y + z * z);
  };
  const hitRadius = calculateFrustumBoundingRadius(
    props.fov,
    props.aspect,
    props.scale,
  );
  const hitGeometry = new THREE.SphereGeometry(hitRadius, 8, 6);
  const hitMaterial = new THREE.MeshBasicMaterial({
    visible: false, // Invisible - only for hit detection
    depthWrite: false,
  });
  disposables.push(hitGeometry);
  disposables.push(hitMaterial);

  let hitMesh: InstancedMesh2 | null = null;
  try {
    hitMesh = new InstancedMesh2(hitGeometry, hitMaterial, {
      capacity: numFrustums,
      renderer: renderer,
    });
    hitMesh.frustumCulled = false;
    hitMesh.name = "__hitMesh"; // For identification in raycaster

    // Populate hit mesh instances with frustum positions
    hitMesh.addInstances(numFrustums, () => {});
    hitMesh.updateInstances((obj, index) => {
      const posOffset = index * 12;
      obj.position.set(
        positionsView.getFloat32(posOffset, true),
        positionsView.getFloat32(posOffset + 4, true),
        positionsView.getFloat32(posOffset + 8, true),
      );
      // No rotation needed for spheres - they're rotationally symmetric
    });

    // Compute BVH for O(log N) raycasting performance
    hitMesh.computeBVH({ margin: hitRadius * 0.2 });

    group.add(hitMesh);
    disposables.push(hitMesh);
  } catch (e) {
    console.warn("[BatchedCameraFrustums] Failed to create hit mesh:", e);
  }

  return {
    group,
    cleanup: () => {
      if (hitMesh) {
        hitMesh.disposeBVH();
      }
      for (const disposable of disposables) {
        disposable.dispose();
      }
    },
    hitMesh,
    instanceMapping,
  };
}

/**
 * Dispose cached geometries (call on application shutdown if needed)
 */
export function disposeFrustumGeometryCache(): void {
  for (const geometry of frustumGeometryCache.values()) {
    geometry.dispose();
  }
  frustumGeometryCache.clear();
}

/**
 * Update hit mesh positions when batched_positions changes
 * This keeps the invisible hit detection spheres in sync with visible frustums
 */
export function updateHitMeshPositions(
  hitMesh: InstancedMesh2,
  positions: Uint8Array,
): void {
  const positionsView = new DataView(
    positions.buffer,
    positions.byteOffset,
    positions.byteLength,
  );

  hitMesh.updateInstances((obj, index) => {
    const posOffset = index * 12;
    obj.position.set(
      positionsView.getFloat32(posOffset, true),
      positionsView.getFloat32(posOffset + 4, true),
      positionsView.getFloat32(posOffset + 8, true),
    );
  });
}

/**
 * Update a single instance's position and quaternion in the visual frustum geometry.
 * This provides instant visual feedback during gizmo drag without recreating all geometry.
 *
 * @param instanceMapping - The mapping from createBatchedCameraFrustums result
 * @param frustumIndex - The original frustum index (not local index in group)
 * @param position - New position [x, y, z] in container-local coordinates
 * @param quaternion - New quaternion [w, x, y, z] in container-local coordinates
 */
export function updateSingleInstanceTransform(
  instanceMapping: Map<number, FrustumInstanceMapping>,
  frustumIndex: number,
  position: [number, number, number],
  quaternion: [number, number, number, number],
): void {
  const mapping = instanceMapping.get(frustumIndex);
  if (!mapping) {
    console.warn(
      `[BatchedCameraFrustums] No mapping found for frustum index ${frustumIndex}`,
    );
    return;
  }

  const { geometry, localIndex } = mapping;

  // Update instancePosition attribute using the correct LOCAL index
  const posAttr = geometry.getAttribute(
    "instancePosition",
  ) as THREE.InstancedBufferAttribute;
  if (posAttr) {
    const posOffset = localIndex * 3;
    posAttr.array[posOffset] = position[0];
    posAttr.array[posOffset + 1] = position[1];
    posAttr.array[posOffset + 2] = position[2];
    posAttr.needsUpdate = true;
  }

  // Update instanceQuaternion attribute (wxyz order in buffer)
  const quatAttr = geometry.getAttribute(
    "instanceQuaternion",
  ) as THREE.InstancedBufferAttribute;
  if (quatAttr) {
    const quatOffset = localIndex * 4;
    quatAttr.array[quatOffset] = quaternion[0]; // w
    quatAttr.array[quatOffset + 1] = quaternion[1]; // x
    quatAttr.array[quatOffset + 2] = quaternion[2]; // y
    quatAttr.array[quatOffset + 3] = quaternion[3]; // z
    quatAttr.needsUpdate = true;
  }
}

/**
 * Update a single instance's color in the visual frustum geometry.
 * Used for hover highlighting by recoloring the existing frustum.
 *
 * @param instanceMapping - The mapping from createBatchedCameraFrustums result
 * @param frustumIndex - The original frustum index (not local index in group)
 * @param color - New color [r, g, b] normalized 0-1
 * @returns The previous color [r, g, b] for restoration, or null if not found
 */
export function updateSingleInstanceColor(
  instanceMapping: Map<number, FrustumInstanceMapping>,
  frustumIndex: number,
  color: [number, number, number],
): [number, number, number] | null {
  const mapping = instanceMapping.get(frustumIndex);
  if (!mapping) {
    console.warn(
      `[BatchedCameraFrustums] No mapping found for frustum index ${frustumIndex}`,
    );
    return null;
  }

  const { geometry, localIndex } = mapping;
  const colorAttr = geometry.getAttribute(
    "instanceColor",
  ) as THREE.InstancedBufferAttribute;

  if (!colorAttr) {
    return null;
  }

  const colorOffset = localIndex * 3;

  // Store previous color before updating
  const previousColor: [number, number, number] = [
    colorAttr.array[colorOffset],
    colorAttr.array[colorOffset + 1],
    colorAttr.array[colorOffset + 2],
  ];

  // Update color
  colorAttr.array[colorOffset] = color[0];
  colorAttr.array[colorOffset + 1] = color[1];
  colorAttr.array[colorOffset + 2] = color[2];
  colorAttr.needsUpdate = true;

  return previousColor;
}

/**
 * Update a single instance's scale in the visual frustum geometry.
 * Supports both uniform scaling (number) and non-uniform scaling ([x, y, z]).
 * Used for hover highlighting and scale gizmo preview.
 *
 * @param instanceMapping - The mapping from createBatchedCameraFrustums result
 * @param frustumIndex - The original frustum index (not local index in group)
 * @param scale - Scale factor: number for uniform, [x, y, z] for non-uniform
 * @returns The previous scale as [x, y, z] for restoration, or null if not found
 */
export function updateSingleInstanceScale(
  instanceMapping: Map<number, FrustumInstanceMapping>,
  frustumIndex: number,
  scale: number | [number, number, number],
): [number, number, number] | null {
  const mapping = instanceMapping.get(frustumIndex);
  if (!mapping) {
    console.warn(
      `[BatchedCameraFrustums] No mapping found for frustum index ${frustumIndex}`,
    );
    return null;
  }

  const { geometry, localIndex } = mapping;
  const scaleAttr = geometry.getAttribute(
    "instanceScale",
  ) as THREE.InstancedBufferAttribute;

  if (!scaleAttr) {
    return null;
  }

  // Normalize input to [x, y, z]
  const scaleVec: [number, number, number] = typeof scale === "number"
    ? [scale, scale, scale]
    : scale;

  const baseIdx = localIndex * 3;

  // Store previous scale before updating
  const previousScale: [number, number, number] = [
    scaleAttr.array[baseIdx],
    scaleAttr.array[baseIdx + 1],
    scaleAttr.array[baseIdx + 2],
  ];

  // Update scale (vec3)
  scaleAttr.array[baseIdx] = scaleVec[0];
  scaleAttr.array[baseIdx + 1] = scaleVec[1];
  scaleAttr.array[baseIdx + 2] = scaleVec[2];
  scaleAttr.needsUpdate = true;

  return previousScale;
}
