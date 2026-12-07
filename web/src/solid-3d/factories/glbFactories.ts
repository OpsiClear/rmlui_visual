import * as THREE from "three";

import type { GlbMessage } from "../../WebsocketMessages.ts";
import { replaceAsyncResource } from "../asyncResourceUtils.ts";
import {
  createLoadedGltfResource,
  disposeLoadedGltfResource,
} from "../mesh/glbResourceUtils.ts";
import type { LoadedGltfResource } from "../mesh/glbResourceUtils.ts";
import type { ObjectFactoryResult } from "./factoryUtils.ts";

const DRACO_DECODER_PATH = "https://www.gstatic.com/draco/v1/decoders/";

export function createGlb(message: GlbMessage): ObjectFactoryResult {
  let cancelled = false;
  let currentResource: LoadedGltfResource | undefined;
  let activeDracoLoader: { dispose(): void } | null = null;
  let group: THREE.Group | null = null;
  let loadStarted = false;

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

      if (cancelled) {
        dracoLoader.dispose();
        activeDracoLoader = null;
        return;
      }

      loader.parse(
        new Uint8Array(props.glb_data).buffer,
        "",
        (gltf) => {
          const nextResource = createLoadedGltfResource(gltf);
          if (cancelled) {
            disposeLoadedGltfResource(nextResource);
            dracoLoader.dispose();
            activeDracoLoader = null;
            return;
          }

          nextResource.gltf.scene.scale.set(
            props.scale,
            props.scale,
            props.scale,
          );
          nextResource.gltf.scene.traverse((obj) => {
            if (obj instanceof THREE.Mesh) {
              obj.castShadow = props.cast_shadow;
              obj.receiveShadow = props.receive_shadow === true;
              obj.geometry.computeVertexNormals();
            }
          });

          const committedResource = replaceAsyncResource({
            currentResource,
            dispose: disposeLoadedGltfResource,
            nextResource,
          });
          currentResource = committedResource;
          if (group && committedResource) {
            group.add(committedResource.gltf.scene);
          }
          dracoLoader.dispose();
          activeDracoLoader = null;
        },
        (error) => {
          console.error("[SceneTree] Failed to load GLB:", error);
          dracoLoader.dispose();
          activeDracoLoader = null;
        },
      );
    }).catch((err) => {
      console.error("[SceneTree] Failed to import three-stdlib:", err);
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
    cleanup: () => {
      cancelled = true;
      currentResource = replaceAsyncResource({
        currentResource,
        dispose: disposeLoadedGltfResource,
      });
      if (activeDracoLoader) {
        activeDracoLoader.dispose();
        activeDracoLoader = null;
      }
    },
  };
}
