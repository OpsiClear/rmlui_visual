import { createEffect, createMemo, JSX, onCleanup, onMount } from "solid-js";
import * as THREE from "three";
import { createStandardMaterial } from "./MeshUtils.tsx";
import { SkinnedMeshMessage } from "../../WebsocketMessages.ts";
import {
  useViewerAnimationMutable,
  useViewerSceneGraphMutable,
} from "../../context/ViewerContext.tsx";
import { useFrame } from "../../three/useFrame.ts";

/**
 * Component for rendering skinned meshes with animations
 */
export function SkinnedMesh(
  props: SkinnedMeshMessage & {
    children?: JSX.Element;
    ref?: (mesh: THREE.SkinnedMesh) => void;
  },
) {
  const animation = useViewerAnimationMutable();
  const sceneGraph = useViewerSceneGraphMutable();

  // Create material based on props
  const material = createMemo(() => {
    return createStandardMaterial(props.props);
  });

  // Reference to bones for animation updates
  let bonesRef: THREE.Bone[] | undefined;

  // Create geometry and skeleton using memoization
  const { geometry, skeleton } = createMemo(() => {
    // Setup geometry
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

    // Setup skinned mesh bones
    const bone_wxyzs = new Float32Array(
      props.props.bone_wxyzs.buffer.slice(
        props.props.bone_wxyzs.byteOffset,
        props.props.bone_wxyzs.byteOffset +
          props.props.bone_wxyzs.byteLength,
      ),
    );
    const bone_positions = new Float32Array(
      props.props.bone_positions.buffer.slice(
        props.props.bone_positions.byteOffset,
        props.props.bone_positions.byteOffset +
          props.props.bone_positions.byteLength,
      ),
    );

    const bones: THREE.Bone[] = [];
    bonesRef = bones;
    for (let i = 0; i < bone_positions.length / 3; i++) {
      bones.push(new THREE.Bone());
    }
    const boneInverses: THREE.Matrix4[] = [];
    const xyzw_quat = new THREE.Quaternion();
    bones.forEach((bone, i) => {
      xyzw_quat.set(
        bone_wxyzs[i * 4 + 1],
        bone_wxyzs[i * 4 + 2],
        bone_wxyzs[i * 4 + 3],
        bone_wxyzs[i * 4 + 0],
      );

      const boneInverse = new THREE.Matrix4();
      boneInverse.makeRotationFromQuaternion(xyzw_quat);
      boneInverse.setPosition(
        bone_positions[i * 3 + 0],
        bone_positions[i * 3 + 1],
        bone_positions[i * 3 + 2],
      );
      boneInverse.invert();
      boneInverses.push(boneInverse);

      bone.setRotationFromQuaternion(xyzw_quat);
      bone.position.set(
        bone_positions[i * 3 + 0],
        bone_positions[i * 3 + 1],
        bone_positions[i * 3 + 2],
      );
    });
    const skeleton = new THREE.Skeleton(bones, boneInverses);

    geometry.setAttribute(
      "skinIndex",
      new THREE.BufferAttribute(
        new Uint16Array(
          props.props.skin_indices.buffer.slice(
            props.props.skin_indices.byteOffset,
            props.props.skin_indices.byteOffset +
              props.props.skin_indices.byteLength,
          ),
        ),
        4,
      ),
    );
    geometry.setAttribute(
      "skinWeight",
      new THREE.BufferAttribute(
        new Float32Array(
          props.props.skin_weights!.buffer.slice(
            props.props.skin_weights!.byteOffset,
            props.props.skin_weights!.byteOffset +
              props.props.skin_weights!.byteLength,
          ),
        ),
        4,
      ),
    );

    skeleton.init();
    return { geometry, skeleton };
  })();

  // Check if we should render a shadow mesh
  const shadowOpacity = typeof props.props.receive_shadow === "number"
    ? props.props.receive_shadow
    : 0.0;

  // Create shadow material for shadow mesh
  const shadowMaterial = createMemo(() => {
    if (shadowOpacity === 0.0) return null;
    return new THREE.ShadowMaterial({
      opacity: shadowOpacity,
      color: 0x000000,
      depthWrite: false,
    });
  });

  // Create the skinned mesh
  let skinnedMeshRef: THREE.SkinnedMesh;
  let shadowMeshRef: THREE.SkinnedMesh | null = null;
  let parentGroup: THREE.Group;

  onMount(() => {
    // Create parent group to hold both main and shadow mesh
    parentGroup = new THREE.Group();

    // Create main skinned mesh
    skinnedMeshRef = new THREE.SkinnedMesh(geometry, material());
    skinnedMeshRef.bind(skeleton);
    skinnedMeshRef.castShadow = props.props.cast_shadow;
    skinnedMeshRef.receiveShadow = props.props.receive_shadow === true;
    skinnedMeshRef.frustumCulled = false;
    parentGroup.add(skinnedMeshRef);

    // Create shadow mesh if needed
    if (shadowMaterial() && shadowOpacity > 0) {
      shadowMeshRef = new THREE.SkinnedMesh(geometry, shadowMaterial()!);
      shadowMeshRef.bind(skeleton);
      shadowMeshRef.receiveShadow = true;
      shadowMeshRef.frustumCulled = false;
      parentGroup.add(shadowMeshRef);
    }

    // Call ref if provided
    if (props.ref) {
      props.ref(skinnedMeshRef);
    }

    // Initialize state
    const state = animation.skinnedMeshState[props.name];
    state.initialized = false;

    // Add to viewer's node reference
    sceneGraph.nodeRefFromName[props.name] = parentGroup;
  });

  // Handle initialization and cleanup
  createEffect(() => {
    const state = animation.skinnedMeshState[props.name];
    state.initialized = false;
  });

  onCleanup(() => {
    if (skeleton) skeleton.dispose();
    if (geometry) geometry.dispose();
    if (material()) material()!.dispose();
    if (shadowMaterial()) shadowMaterial()!.dispose();
    if (parentGroup) {
      sceneGraph.nodeRefFromName[props.name] = undefined;
    }
  });

  // Update bone transforms for animation
  useFrame(() => {
    const state = animation.skinnedMeshState[props.name];
    const bones = bonesRef;
    if (skeleton !== undefined && bones !== undefined) {
      if (!state.initialized) {
        const parentNode = sceneGraph.nodeRefFromName[props.name];
        if (parentNode === undefined) return;
        bones.forEach((bone) => {
          parentNode.add(bone);
        });
        state.initialized = true;
      }

      // Only update bones if dirty flag is set
      if (state.dirty) {
        bones.forEach((bone, i) => {
          const wxyz = state.poses[i].wxyz;
          const position = state.poses[i].position;
          bone.quaternion.set(wxyz[1], wxyz[2], wxyz[3], wxyz[0]);
          bone.position.set(position[0], position[1], position[2]);
        });
        state.dirty = false; // Reset dirty flag after update
      }
    }
  });

  // Return null - the mesh is added directly to the scene in onMount
  return null;
}
