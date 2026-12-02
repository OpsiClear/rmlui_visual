/**
 * Batched and compatibility scene node factories.
 *
 * Handles: BatchedAxes, SkinnedMesh, BatchedMeshes, BatchedGlb, and
 * GaussianSplats.
 */
import * as THREE from "three";
import { InstancedMesh2 } from "@three.ez/instanced-mesh";
import { MeshoptSimplifier } from "meshoptimizer";
import { onCleanup } from "solid-js";

import type {
  BatchedAxesMessage,
  BatchedGlbMessage,
  BatchedMeshesMessage,
  GaussianSplatsMessage,
  SkinnedMeshMessage,
} from "../../WebsocketMessages.ts";
import { useFrame } from "../../three/useFrame.ts";
import { disposeObject3DResources } from "../../three/disposal.ts";
import { createStandardMaterial } from "../mesh/MeshUtils.tsx";
import type {
  FactoryAnimationMutable,
  FactoryContext,
  ObjectFactoryResult,
} from "./factoryUtils.ts";
import {
  readFactoryAnimationMutable,
  readFactoryInteractionMutable,
  readFactoryViewportMutable,
} from "./factoryUtils.ts";
import { createSparkSplatNode } from "../splatting/SparkSplatRenderer.tsx";

const DRACO_DECODER_PATH = "https://www.gstatic.com/draco/v1/decoders/";

type LodSetting = "off" | "auto" | [number, number][];

type InstancedFactoryProps = {
  batched_positions: Uint8Array<ArrayBufferLike>;
  batched_wxyzs: Uint8Array<ArrayBufferLike>;
  batched_scales: Uint8Array<ArrayBufferLike> | null;
  batched_colors: Uint8Array<ArrayBufferLike> | null;
  cast_shadow: boolean;
  receive_shadow: boolean;
};

type InstancedFactoryOptions = {
  clickable: boolean;
  lod: LodSetting;
  renderer?: THREE.WebGLRenderer;
};

type HoverOutlineSource = {
  sourceObject: THREE.Object3D;
  baseGeometry: THREE.BufferGeometry;
};

type HoverOutlineEntry = {
  outlineMesh: THREE.Mesh;
  sourceObject: THREE.Object3D;
  material: THREE.ShaderMaterial;
};

export interface BatchedHoverOutlineRuntime {
  scene: THREE.Scene;
  readHoveredNodeName: () => string | null;
  readHoveredInstanceId: () => number | null;
}

export function readBatchedHoverOutlineRuntime(
  viewer: NonNullable<FactoryContext["viewer"]>,
): BatchedHoverOutlineRuntime | null {
  const scene = readFactoryViewportMutable(viewer).scene;
  if (!scene) {
    return null;
  }

  const interaction = readFactoryInteractionMutable(viewer);
  return {
    scene,
    readHoveredNodeName: () => interaction.hoveredNodeName,
    readHoveredInstanceId: () => interaction.hoveredInstanceId,
  };
}

export interface BatchedSkinnedMeshAnimationRuntime {
  readSkinnedMeshState: (
    name: string,
  ) =>
    | FactoryAnimationMutable["skinnedMeshState"][string]
    | undefined;
}

export function readBatchedSkinnedMeshAnimationRuntime(
  viewer: NonNullable<FactoryContext["viewer"]>,
): BatchedSkinnedMeshAnimationRuntime {
  const animation = readFactoryAnimationMutable(viewer);
  return {
    readSkinnedMeshState: (name) => animation.skinnedMeshState[name],
  };
}

const hoverOutlineVertexShader = `#include <common>
  #include <morphtarget_pars_vertex>
  #include <skinning_pars_vertex>
  uniform float thickness;
  uniform float screenspace;
  uniform vec2 size;
  void main() {
    #if defined (USE_SKINNING)
      #include <beginnormal_vertex>
      #include <morphnormal_vertex>
      #include <skinbase_vertex>
      #include <skinnormal_vertex>
      #include <defaultnormal_vertex>
    #endif
    #include <begin_vertex>
    #include <morphtarget_vertex>
    #include <skinning_vertex>
    #include <project_vertex>
    vec4 tNormal = vec4(normal, 0.0);
    vec4 tPosition = vec4(transformed, 1.0);
    #ifdef USE_INSTANCING
      tNormal = instanceMatrix * tNormal;
      tPosition = instanceMatrix * tPosition;
    #endif
    if (screenspace == 0.0) {
      vec3 newPosition = tPosition.xyz + tNormal.xyz * thickness;
      gl_Position = projectionMatrix * modelViewMatrix * vec4(newPosition, 1.0);
    } else {
      vec4 clipPosition = projectionMatrix * modelViewMatrix * tPosition;
      vec4 clipNormal = projectionMatrix * modelViewMatrix * tNormal;
      vec2 offset = normalize(clipNormal.xy) * thickness / size * clipPosition.w * 2.0;
      clipPosition.xy += offset;
      gl_Position = clipPosition;
    }
  }`;

const hoverOutlineFragmentShader = `uniform vec3 color;
  uniform float opacity;
  void main() {
    gl_FragColor = vec4(color, opacity);
    #include <tonemapping_fragment>
    #include <colorspace_fragment>
  }`;

function copyFloat32Array(
  data: Uint8Array<ArrayBufferLike>,
): Float32Array {
  return new Float32Array(
    data.buffer.slice(data.byteOffset, data.byteOffset + data.byteLength),
  );
}

function copyUint16Array(
  data: Uint8Array<ArrayBufferLike>,
): Uint16Array {
  return new Uint16Array(
    data.buffer.slice(data.byteOffset, data.byteOffset + data.byteLength),
  );
}

function copyUint32Array(
  data: Uint8Array<ArrayBufferLike>,
): Uint32Array {
  return new Uint32Array(
    data.buffer.slice(data.byteOffset, data.byteOffset + data.byteLength),
  );
}

function createIndexedGeometry(params: {
  vertices: Uint8Array<ArrayBufferLike>;
  faces: Uint8Array<ArrayBufferLike>;
  skin_indices?: Uint8Array<ArrayBufferLike>;
  skin_weights?: Uint8Array<ArrayBufferLike>;
}): THREE.BufferGeometry {
  const geometry = new THREE.BufferGeometry();
  geometry.setAttribute(
    "position",
    new THREE.BufferAttribute(copyFloat32Array(params.vertices), 3),
  );

  if (params.faces.byteLength > 0) {
    geometry.setIndex(
      new THREE.BufferAttribute(copyUint32Array(params.faces), 1),
    );
  }
  if (params.skin_indices && params.skin_indices.byteLength > 0) {
    geometry.setAttribute(
      "skinIndex",
      new THREE.BufferAttribute(copyUint16Array(params.skin_indices), 4),
    );
  }
  if (params.skin_weights && params.skin_weights.byteLength > 0) {
    geometry.setAttribute(
      "skinWeight",
      new THREE.BufferAttribute(copyFloat32Array(params.skin_weights), 4),
    );
  }

  geometry.computeVertexNormals();
  geometry.computeBoundingSphere();
  return geometry;
}

function getInstanceCount(
  batched_positions: Uint8Array<ArrayBufferLike>,
): number {
  return batched_positions.byteLength / (3 * Float32Array.BYTES_PER_ELEMENT);
}

function getNodeClickable(
  name: string,
  context?: FactoryContext,
): boolean {
  return context?.viewer?.sceneTreeStore?.domainState?.[name]?.clickable ??
    false;
}

function createLODs(
  mesh: InstancedMesh2,
  geometry: THREE.BufferGeometry,
  material: THREE.Material | THREE.Material[],
  lod: LodSetting,
): void {
  if (lod === "off" || geometry.index === null) return;

  let ratios: number[] = [];
  let distances: number[] = [];
  geometry.computeBoundingSphere();

  if (lod === "auto") {
    const boundingRadius = geometry.boundingSphere?.radius ?? 0;
    const vertexCount = geometry.attributes.position.count;
    let baseMultipliers: number[] = [];

    if (vertexCount < 256) {
      return;
    } else if (vertexCount < 1024) {
      ratios = [0.25];
      baseMultipliers = [2];
    } else if (vertexCount < 8192) {
      ratios = [0.5, 0.25];
      baseMultipliers = [1, 8];
    } else {
      ratios = [8192 / vertexCount, 2048 / vertexCount, 512 / vertexCount];
      baseMultipliers = [1, 2, 8];
    }

    const sizeFactor = Math.sqrt(boundingRadius + 1e-5);
    distances = baseMultipliers.map((multiplier) => multiplier * sizeFactor);
  } else {
    ratios = lod.map((pair) => pair[1]);
    distances = lod.map((pair) => pair[0]);
  }

  ratios.forEach((ratio, index) => {
    const sourceIndex = new Uint32Array(geometry.index!.array);
    const targetCount = Math.floor((sourceIndex.length * ratio) / 3) * 3;
    if (targetCount < 3) return;

    const lodGeometry = geometry.clone();
    const dstIndexArray = MeshoptSimplifier.simplify(
      sourceIndex,
      new Float32Array(lodGeometry.attributes.position.array),
      3,
      targetCount,
      0.02,
      ["LockBorder"],
    )[0];

    lodGeometry.index!.array.set(dstIndexArray);
    lodGeometry.index!.needsUpdate = true;
    lodGeometry.setDrawRange(0, dstIndexArray.length);

    const lodMaterial = Array.isArray(material)
      ? material.map((entry) => entry.clone())
      : material.clone();

    mesh.addLOD(lodGeometry, lodMaterial, distances[index]);
  });
}

function createHoverOutlineMesh(
  geometry: THREE.BufferGeometry,
  gl: THREE.WebGLRenderer,
): HoverOutlineEntry["outlineMesh"] {
  const size = new THREE.Vector2();
  gl.getDrawingBufferSize(size);
  const material = new THREE.ShaderMaterial({
    uniforms: {
      screenspace: { value: true },
      color: { value: new THREE.Color(0xfbff00) },
      opacity: { value: 0.8 },
      thickness: { value: 10 },
      size: { value: size.clone() },
    },
    vertexShader: hoverOutlineVertexShader,
    fragmentShader: hoverOutlineFragmentShader,
    side: THREE.BackSide,
  });
  material.transparent = true;
  material.toneMapped = true;

  const outlineMesh = new THREE.Mesh(geometry.clone(), material);
  outlineMesh.visible = false;
  outlineMesh.raycast = () => null;
  return outlineMesh;
}

export function composeBatchedInstanceWorldMatrix(params: {
  sourceMatrixWorld: THREE.Matrix4;
  instancePosition: THREE.Vector3;
  instanceQuaternion: THREE.Quaternion;
  instanceScale: THREE.Vector3;
  localMatrix: THREE.Matrix4;
  targetMatrix: THREE.Matrix4;
}): THREE.Matrix4 {
  params.localMatrix.compose(
    params.instancePosition,
    params.instanceQuaternion,
    params.instanceScale,
  );
  return params.targetMatrix.multiplyMatrices(
    params.sourceMatrixWorld,
    params.localMatrix,
  );
}

function setupBatchedHoverOutlines(params: {
  name: string;
  context: FactoryContext;
  batched_positions: Uint8Array<ArrayBufferLike>;
  batched_wxyzs: Uint8Array<ArrayBufferLike>;
  batched_scales: Uint8Array<ArrayBufferLike> | null;
  getSources: () => HoverOutlineSource[];
}) {
  const viewer = params.context.viewer;
  const gl = params.context.gl;
  const runtime = viewer ? readBatchedHoverOutlineRuntime(viewer) : null;
  if (!runtime || !gl) return;
  const { scene } = runtime;

  const entries: HoverOutlineEntry[] = [];
  const sourceToEntry = new WeakMap<THREE.Object3D, HoverOutlineEntry>();
  const reader = createTransformReader({
    batched_positions: params.batched_positions,
    batched_wxyzs: params.batched_wxyzs,
    batched_scales: params.batched_scales,
  });

  const bufferSize = new THREE.Vector2();
  const lastBufferSize = new THREE.Vector2();
  const localMatrix = new THREE.Matrix4();
  const worldMatrix = new THREE.Matrix4();
  const worldPosition = new THREE.Vector3();
  const worldQuaternion = new THREE.Quaternion();
  const worldScale = new THREE.Vector3(1, 1, 1);
  const instancePosition = new THREE.Vector3();
  const instanceQuaternion = new THREE.Quaternion();
  const instanceScale = new THREE.Vector3(1, 1, 1);

  const syncEntries = () => {
    for (const source of params.getSources()) {
      if (sourceToEntry.has(source.sourceObject)) continue;

      const outlineMesh = createHoverOutlineMesh(source.baseGeometry, gl);
      const material = outlineMesh.material as THREE.ShaderMaterial;
      const entry = {
        outlineMesh,
        sourceObject: source.sourceObject,
        material,
      };
      sourceToEntry.set(source.sourceObject, entry);
      entries.push(entry);
      scene.add(outlineMesh);
    }
  };

  syncEntries();

  useFrame(() => {
    syncEntries();

    gl.getDrawingBufferSize(bufferSize);
    if (!bufferSize.equals(lastBufferSize)) {
      lastBufferSize.copy(bufferSize);
      entries.forEach((entry) => {
        (entry.material.uniforms.size.value as THREE.Vector2).copy(bufferSize);
      });
    }

    const isHovered = runtime.readHoveredNodeName() === params.name;
    const instanceId = runtime.readHoveredInstanceId();
    if (!isHovered || instanceId === null) {
      entries.forEach((entry) => {
        entry.outlineMesh.visible = false;
      });
      return;
    }

    if (instanceId < 0 || instanceId >= reader.instanceCount) {
      entries.forEach((entry) => {
        entry.outlineMesh.visible = false;
      });
      return;
    }

    reader.applyTo(
      instanceId,
      instancePosition,
      instanceQuaternion,
      instanceScale,
    );

    entries.forEach((entry) => {
      composeBatchedInstanceWorldMatrix({
        sourceMatrixWorld: entry.sourceObject.matrixWorld,
        instancePosition,
        instanceQuaternion,
        instanceScale,
        localMatrix,
        targetMatrix: worldMatrix,
      });
      worldMatrix.decompose(worldPosition, worldQuaternion, worldScale);
      entry.outlineMesh.position.copy(worldPosition);
      entry.outlineMesh.quaternion.copy(worldQuaternion);
      entry.outlineMesh.scale.copy(worldScale);
      entry.outlineMesh.visible = true;
    });
  });

  onCleanup(() => {
    entries.forEach((entry) => {
      scene.remove(entry.outlineMesh);
      entry.outlineMesh.geometry.dispose();
      entry.material.dispose();
    });
  });
}

function createTransformReader(
  props: Pick<
    InstancedFactoryProps,
    "batched_positions" | "batched_wxyzs" | "batched_scales"
  >,
) {
  const instanceCount = getInstanceCount(props.batched_positions);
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

  return {
    instanceCount,
    applyTo: (
      index: number,
      position: THREE.Vector3,
      quaternion: THREE.Quaternion,
      scale: THREE.Vector3,
    ) => {
      if (props.batched_positions.byteLength > 0) {
        const posOffset = (index * 3 * 4) % props.batched_positions.byteLength;
        position.set(
          positionsView.getFloat32(posOffset, true),
          positionsView.getFloat32(posOffset + 4, true),
          positionsView.getFloat32(posOffset + 8, true),
        );
      } else {
        position.set(0, 0, 0);
      }

      if (props.batched_wxyzs.byteLength > 0) {
        const wxyzOffset = (index * 4 * 4) % props.batched_wxyzs.byteLength;
        quaternion.set(
          wxyzsView.getFloat32(wxyzOffset + 4, true),
          wxyzsView.getFloat32(wxyzOffset + 8, true),
          wxyzsView.getFloat32(wxyzOffset + 12, true),
          wxyzsView.getFloat32(wxyzOffset, true),
        );
      } else {
        quaternion.identity();
      }

      if (
        !scalesView || !props.batched_scales ||
        props.batched_scales.byteLength === 0
      ) {
        scale.set(1, 1, 1);
      } else if (
        props.batched_scales.byteLength ===
          instanceCount * 3 * Float32Array.BYTES_PER_ELEMENT
      ) {
        const scaleOffset = (index * 3 * 4) % props.batched_scales.byteLength;
        scale.set(
          scalesView.getFloat32(scaleOffset, true),
          scalesView.getFloat32(scaleOffset + 4, true),
          scalesView.getFloat32(scaleOffset + 8, true),
        );
      } else {
        const scaleOffset = (index * 4) % props.batched_scales.byteLength;
        scale.setScalar(scalesView.getFloat32(scaleOffset, true));
      }
    },
  };
}

function applyInstanceColors(
  mesh: InstancedMesh2,
  batched_colors: Uint8Array<ArrayBufferLike> | null,
): void {
  if (batched_colors === null || batched_colors.byteLength === 0) return;

  if (batched_colors.byteLength === 3) {
    const color = new THREE.Color(
      batched_colors[0] / 255,
      batched_colors[1] / 255,
      batched_colors[2] / 255,
    );
    for (let i = 0; i < mesh.instancesCount; i++) {
      mesh.setColorAt(i, color);
    }
    return;
  }

  if (batched_colors.byteLength !== mesh.instancesCount * 3) {
    console.error(
      `Invalid batched_colors length: ${batched_colors.byteLength}, expected 3 or ${
        mesh.instancesCount * 3
      }`,
    );
    return;
  }

  // Hoist the THREE.Color allocation outside the loop. Internally
  // `mesh.setColorAt` copies the channel values into the instance color
  // buffer, so we can mutate the same Color instance per iteration. The
  // previous per-iteration `new THREE.Color(...)` allocated N temporary
  // objects on every color update — material in hot resize/scene-replay
  // paths where N can be 100k+.
  const c = new THREE.Color();
  for (let i = 0; i < mesh.instancesCount; i++) {
    c.setRGB(
      batched_colors[i * 3] / 255,
      batched_colors[i * 3 + 1] / 255,
      batched_colors[i * 3 + 2] / 255,
    );
    mesh.setColorAt(i, c);
  }
}

function createInstancedMeshObject(
  geometry: THREE.BufferGeometry,
  material: THREE.Material | THREE.Material[],
  props: InstancedFactoryProps,
  options: InstancedFactoryOptions,
): InstancedMesh2 {
  const { instanceCount, applyTo } = createTransformReader(props);
  const mesh = new InstancedMesh2(geometry.clone(), material, {
    capacity: instanceCount,
    renderer: options.renderer,
  });
  mesh.castShadow = props.cast_shadow;
  mesh.receiveShadow = props.receive_shadow;
  mesh.frustumCulled = false;

  createLODs(mesh, geometry, material, options.lod);
  mesh.addInstances(instanceCount, () => {});

  const tempPosition = new THREE.Vector3();
  const tempQuaternion = new THREE.Quaternion();
  const tempScale = new THREE.Vector3(1, 1, 1);
  mesh.updateInstances((obj, index) => {
    applyTo(index, tempPosition, tempQuaternion, tempScale);
    obj.position.copy(tempPosition);
    obj.quaternion.copy(tempQuaternion);
    obj.scale.copy(tempScale);
  });

  applyInstanceColors(mesh, props.batched_colors);
  if (options.clickable || mesh.instancesCount > 50000) {
    mesh.computeBVH({
      margin: (mesh.geometry.boundingSphere?.radius ?? 0) * 0.2,
    });
  } else {
    mesh.disposeBVH();
  }

  if (mesh.LODinfo?.objects) {
    mesh.LODinfo.objects.forEach((object) => {
      object.castShadow = props.cast_shadow;
      object.receiveShadow = props.receive_shadow;
    });
  }

  return mesh;
}

function disposeInstancedMeshes(root: THREE.Object3D): void {
  root.traverse((node) => {
    const instanced = node as InstancedMesh2;
    if (!instanced.isInstancedMesh2) return;
    instanced.disposeBVH();
    instanced.dispose();
  });
}

function createSkinnedSkeleton(props: SkinnedMeshMessage["props"]): {
  bones: THREE.Bone[];
  skeleton: THREE.Skeleton;
} {
  const boneWxyzs = copyFloat32Array(props.bone_wxyzs);
  const bonePositions = copyFloat32Array(props.bone_positions);
  const bones: THREE.Bone[] = [];
  const boneInverses: THREE.Matrix4[] = [];
  const quaternion = new THREE.Quaternion();

  for (let i = 0; i < bonePositions.length / 3; i++) {
    const bone = new THREE.Bone();
    quaternion.set(
      boneWxyzs[i * 4 + 1],
      boneWxyzs[i * 4 + 2],
      boneWxyzs[i * 4 + 3],
      boneWxyzs[i * 4 + 0],
    );

    const position = new THREE.Vector3(
      bonePositions[i * 3 + 0],
      bonePositions[i * 3 + 1],
      bonePositions[i * 3 + 2],
    );

    bone.setRotationFromQuaternion(quaternion);
    bone.position.copy(position);

    const boneInverse = new THREE.Matrix4();
    boneInverse.makeRotationFromQuaternion(quaternion);
    boneInverse.setPosition(position);
    boneInverse.invert();

    bones.push(bone);
    boneInverses.push(boneInverse);
  }

  const skeleton = new THREE.Skeleton(bones, boneInverses);
  skeleton.init();
  return { bones, skeleton };
}

export function createBatchedAxes(
  message: BatchedAxesMessage,
): ObjectFactoryResult {
  let axisGeom: THREE.CylinderGeometry | null = null;
  const materials: THREE.MeshBasicMaterial[] = [];

  return {
    makeObject: () => {
      const group = new THREE.Group();
      const props = message.props;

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

      const numAxes = props.batched_positions.byteLength / 12;
      if (numAxes === 0) return group;

      axisGeom = new THREE.CylinderGeometry(
        props.axes_radius,
        props.axes_radius,
        props.axes_length,
        8,
      );

      const xMat = new THREE.MeshBasicMaterial({ color: 0xff0000 });
      const yMat = new THREE.MeshBasicMaterial({ color: 0x00ff00 });
      const zMat = new THREE.MeshBasicMaterial({ color: 0x0000ff });
      materials.push(xMat, yMat, zMat);

      const xInstances = new THREE.InstancedMesh(axisGeom, xMat, numAxes);
      const yInstances = new THREE.InstancedMesh(axisGeom, yMat, numAxes);
      const zInstances = new THREE.InstancedMesh(axisGeom, zMat, numAxes);

      const xRot = new THREE.Quaternion().setFromEuler(
        new THREE.Euler(0, 0, -Math.PI / 2),
      );
      const zRot = new THREE.Quaternion().setFromEuler(
        new THREE.Euler(Math.PI / 2, 0, 0),
      );
      const halfLen = props.axes_length / 2;

      const tmpMatrix = new THREE.Matrix4();
      const tmpQuat = new THREE.Quaternion();
      const tmpPos = new THREE.Vector3();
      const axisOffset = new THREE.Vector3();
      const unitScale = new THREE.Vector3(1, 1, 1);

      for (let i = 0; i < numAxes; i++) {
        const posOff = i * 12;
        const wxyzOff = i * 16;

        const px = positionsView.getFloat32(posOff, true);
        const py = positionsView.getFloat32(posOff + 4, true);
        const pz = positionsView.getFloat32(posOff + 8, true);

        const qw = wxyzsView.getFloat32(wxyzOff, true);
        const qx = wxyzsView.getFloat32(wxyzOff + 4, true);
        const qy = wxyzsView.getFloat32(wxyzOff + 8, true);
        const qz = wxyzsView.getFloat32(wxyzOff + 12, true);

        tmpQuat.set(qx, qy, qz, qw);

        axisOffset.set(halfLen, 0, 0).applyQuaternion(tmpQuat);
        tmpPos.set(px + axisOffset.x, py + axisOffset.y, pz + axisOffset.z);
        tmpMatrix.compose(tmpPos, tmpQuat.clone().multiply(xRot), unitScale);
        xInstances.setMatrixAt(i, tmpMatrix);

        axisOffset.set(0, halfLen, 0).applyQuaternion(tmpQuat);
        tmpPos.set(px + axisOffset.x, py + axisOffset.y, pz + axisOffset.z);
        tmpMatrix.compose(tmpPos, tmpQuat, unitScale);
        yInstances.setMatrixAt(i, tmpMatrix);

        axisOffset.set(0, 0, halfLen).applyQuaternion(tmpQuat);
        tmpPos.set(px + axisOffset.x, py + axisOffset.y, pz + axisOffset.z);
        tmpMatrix.compose(tmpPos, tmpQuat.clone().multiply(zRot), unitScale);
        zInstances.setMatrixAt(i, tmpMatrix);
      }

      xInstances.instanceMatrix.needsUpdate = true;
      yInstances.instanceMatrix.needsUpdate = true;
      zInstances.instanceMatrix.needsUpdate = true;

      group.add(xInstances, yInstances, zInstances);
      return group;
    },
    cleanup: () => {
      axisGeom?.dispose();
      materials.forEach((m) => m.dispose());
      axisGeom = null;
      materials.length = 0;
    },
  };
}

export function createSkinnedMesh(
  message: SkinnedMeshMessage,
  context?: FactoryContext,
): ObjectFactoryResult {
  const geometry = createIndexedGeometry({
    vertices: message.props.vertices,
    faces: message.props.faces,
    skin_indices: message.props.skin_indices,
    skin_weights: message.props.skin_weights,
  });
  const material = createStandardMaterial(message.props);
  const { bones, skeleton } = createSkinnedSkeleton(message.props);
  const group = new THREE.Group();

  const mesh = new THREE.SkinnedMesh(geometry, material);
  mesh.bind(skeleton);
  mesh.castShadow = message.props.cast_shadow;
  mesh.receiveShadow = message.props.receive_shadow === true;
  mesh.frustumCulled = false;
  group.add(mesh);

  if (
    typeof message.props.receive_shadow === "number" &&
    message.props.receive_shadow > 0
  ) {
    const shadowMesh = new THREE.SkinnedMesh(
      geometry,
      new THREE.ShadowMaterial({
        opacity: message.props.receive_shadow,
        color: 0x000000,
        depthWrite: false,
      }),
    );
    shadowMesh.bind(skeleton);
    shadowMesh.receiveShadow = true;
    shadowMesh.frustumCulled = false;
    group.add(shadowMesh);
  }

  return {
    makeObject: () => group,
    setupImperative: (container) => {
      const viewer = context?.viewer;
      if (!viewer) return;
      const animationRuntime = readBatchedSkinnedMeshAnimationRuntime(viewer);

      bones.forEach((bone) => container.add(bone));

      useFrame(() => {
        const state = animationRuntime.readSkinnedMeshState(message.name);
        if (!state?.dirty) return;

        bones.forEach((bone, index) => {
          const pose = state.poses[index];
          if (!pose) return;
          bone.quaternion.set(
            pose.wxyz[1],
            pose.wxyz[2],
            pose.wxyz[3],
            pose.wxyz[0],
          );
          bone.position.set(
            pose.position[0],
            pose.position[1],
            pose.position[2],
          );
        });
        state.dirty = false;
      });
    },
    cleanup: () => {
      skeleton.dispose();
    },
  };
}

export function createBatchedMeshes(
  message: BatchedMeshesMessage,
  context?: FactoryContext,
): ObjectFactoryResult {
  const geometry = createIndexedGeometry({
    vertices: message.props.vertices,
    faces: message.props.faces,
  });
  const material = createStandardMaterial(message.props);
  const mesh = createInstancedMeshObject(geometry, material, {
    batched_positions: message.props.batched_positions,
    batched_wxyzs: message.props.batched_wxyzs,
    batched_scales: message.props.batched_scales,
    batched_colors: message.props.batched_colors,
    cast_shadow: message.props.cast_shadow,
    receive_shadow: message.props.receive_shadow,
  }, {
    clickable: getNodeClickable(message.name, context),
    lod: message.props.lod,
    renderer: context?.gl,
  });

  return {
    makeObject: () => mesh,
    computeClickInstanceIndexFromInstanceId: (instanceId) => instanceId ?? null,
    setupImperative: () => {
      if (!getNodeClickable(message.name, context)) return;
      setupBatchedHoverOutlines({
        name: message.name,
        context: context ?? { sendMessage: () => {} },
        batched_positions: message.props.batched_positions,
        batched_wxyzs: message.props.batched_wxyzs,
        batched_scales: message.props.batched_scales,
        getSources: () => [{ sourceObject: mesh, baseGeometry: geometry }],
      });
    },
    cleanup: () => {
      mesh.disposeBVH();
      mesh.dispose();
    },
  };
}

export function createBatchedGlb(
  message: BatchedGlbMessage,
  context?: FactoryContext,
): ObjectFactoryResult {
  let cancelled = false;
  let group: THREE.Group | null = null;
  let loadStarted = false;
  let activeDracoLoader: { dispose(): void } | null = null;
  const outlineSources: HoverOutlineSource[] = [];

  const startLoading = () => {
    if (loadStarted) return;
    loadStarted = true;

    const props = message.props;
    import("three-stdlib").then(({ DRACOLoader, GLTFLoader }) => {
      if (cancelled) return;

      const loader = new GLTFLoader();
      const dracoLoader = new DRACOLoader();
      activeDracoLoader = dracoLoader;
      dracoLoader.setDecoderPath(DRACO_DECODER_PATH);
      loader.setDRACOLoader(dracoLoader);

      loader.parse(
        new Uint8Array(props.glb_data).buffer,
        "",
        (gltf) => {
          const loadedGroup = new THREE.Group();
          const loadedOutlineSources: HoverOutlineSource[] = [];
          gltf.scene.updateMatrixWorld(true);

          gltf.scene.traverse((node) => {
            if (!(node instanceof THREE.Mesh)) return;

            const geometry = (node.geometry as THREE.BufferGeometry).clone();
            geometry.applyMatrix4(node.matrixWorld);
            geometry.computeBoundingSphere();
            const material = Array.isArray(node.material)
              ? node.material.map((entry) => entry.clone())
              : node.material.clone();

            const child = createInstancedMeshObject(geometry, material, {
              batched_positions: props.batched_positions,
              batched_wxyzs: props.batched_wxyzs,
              batched_scales: props.batched_scales,
              batched_colors: null,
              cast_shadow: props.cast_shadow,
              receive_shadow: props.receive_shadow,
            }, {
              clickable: getNodeClickable(message.name, context),
              lod: props.lod,
              renderer: context?.gl,
            });
            child.name = node.name;
            loadedGroup.add(child);
            loadedOutlineSources.push({
              sourceObject: child,
              baseGeometry: geometry,
            });
          });

          gltf.scene.traverse((node) => {
            if (node instanceof THREE.Mesh) {
              (node.geometry as THREE.BufferGeometry).dispose();
              if (Array.isArray(node.material)) {
                node.material.forEach((material) => material.dispose());
              } else {
                node.material.dispose();
              }
            }
          });

          if (cancelled || !group) {
            disposeInstancedMeshes(loadedGroup);
            disposeObject3DResources(loadedGroup);
            dracoLoader.dispose();
            activeDracoLoader = null;
            return;
          }

          outlineSources.push(...loadedOutlineSources);
          group.add(...loadedGroup.children);
          dracoLoader.dispose();
          activeDracoLoader = null;
        },
        (error) => {
          console.error("[SceneTree] Failed to load batched GLB:", error);
          dracoLoader.dispose();
          activeDracoLoader = null;
        },
      );
    }).catch((error) => {
      console.error("[SceneTree] Failed to import batched GLB loaders:", error);
    });
  };

  return {
    makeObject: () => {
      if (group === null) {
        group = new THREE.Group();
      }
      startLoading();
      return group;
    },
    setupImperative: () => {
      if (!getNodeClickable(message.name, context)) return;
      setupBatchedHoverOutlines({
        name: message.name,
        context: context ?? { sendMessage: () => {} },
        batched_positions: message.props.batched_positions,
        batched_wxyzs: message.props.batched_wxyzs,
        batched_scales: message.props.batched_scales,
        getSources: () => outlineSources,
      });
    },
    cleanup: () => {
      cancelled = true;
      if (group) {
        disposeInstancedMeshes(group);
      }
      activeDracoLoader?.dispose();
      activeDracoLoader = null;
    },
  };
}

export function createGaussianSplats(
  message: GaussianSplatsMessage,
): ObjectFactoryResult {
  const props = message.props;
  return createSparkSplatNode({
    centers: new Float32Array(
      props.centers.buffer.slice(
        props.centers.byteOffset,
        props.centers.byteOffset + props.centers.byteLength,
      ),
    ),
    scales: new Float32Array(
      props.scales.buffer.slice(
        props.scales.byteOffset,
        props.scales.byteOffset + props.scales.byteLength,
      ),
    ),
    wxyzs: new Float32Array(
      props.wxyzs.buffer.slice(
        props.wxyzs.byteOffset,
        props.wxyzs.byteOffset + props.wxyzs.byteLength,
      ),
    ),
    rgbs: new Uint8Array(props.rgbs),
    opacities: new Uint8Array(props.opacities),
  });
}
