import * as THREE from "three";
import { createEffect, createSignal, onCleanup } from "solid-js";
import { DRACOLoader, GLTF, GLTFLoader } from "three-stdlib";
import {
  replaceAsyncResource,
  shouldCommitAsyncResource,
} from "../asyncResourceUtils.ts";
import {
  createLoadedGltfResource,
  disposeLoadedGltfResource,
} from "./glbResourceUtils.ts";
import type { LoadedGltfResource } from "./glbResourceUtils.ts";

// We use a CDN for Draco. We could move this locally if we want to use Viser offline.
const dracoLoader = new DRACOLoader();
dracoLoader.setDecoderPath("https://www.gstatic.com/draco/v1/decoders/");

/**
 * Custom hook for loading a GLB model in SolidJS
 */
export function useGlbLoader(glb_data: Uint8Array) {
  // State for loaded model and meshes
  const [gltf, setGltf] = createSignal<GLTF>();
  const [meshes, setMeshes] = createSignal<THREE.Mesh[]>([]);

  // Animation mixer reference (not reactive, just a mutable reference)
  let mixerRef: THREE.AnimationMixer | null = null;
  let latestLoadRequestId = 0;
  let currentResource: LoadedGltfResource | undefined;

  // Load the GLB model
  createEffect(() => {
    const requestId = ++latestLoadRequestId;
    let cancelled = false;
    const loader = new GLTFLoader();
    loader.setDRACOLoader(dracoLoader);
    loader.parse(
      new Uint8Array(glb_data).buffer,
      "",
      (gltf) => {
        // Process all meshes in the scene
        const nextMeshes: THREE.Mesh[] = [];
        gltf?.scene.traverse((obj) => {
          if (obj instanceof THREE.Mesh) {
            obj.geometry.computeVertexNormals();
            obj.geometry.computeBoundingSphere();
            nextMeshes.push(obj);
          }
        });

        const nextResource = createLoadedGltfResource(gltf);
        if (
          !shouldCommitAsyncResource({
            cancelled,
            latestRequestId: latestLoadRequestId,
            requestId,
          })
        ) {
          disposeLoadedGltfResource(nextResource);
          return;
        }

        currentResource = replaceAsyncResource({
          currentResource,
          dispose: disposeLoadedGltfResource,
          nextResource,
        });
        mixerRef = nextResource.mixer;
        setMeshes(nextMeshes);
        setGltf(gltf);
      },
      (error) => {
        console.log("Error loading GLB!");
        console.log(error);
      },
    );

    // Cleanup function
    onCleanup(() => {
      cancelled = true;
    });
  });

  onCleanup(() => {
    currentResource = replaceAsyncResource({
      currentResource,
      dispose: disposeLoadedGltfResource,
    });
    mixerRef = null;
  });

  // Return the loaded model, meshes, and a function to get the mixer
  return {
    gltf,
    meshes,
    getMixer: () => mixerRef,
  };
}
