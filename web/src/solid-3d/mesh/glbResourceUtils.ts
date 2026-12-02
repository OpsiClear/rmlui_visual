import * as THREE from "three";
import type { GLTF } from "three-stdlib";

import { disposeMaterial } from "./MeshUtils.tsx";
import type { AllPossibleThreeJSMaterials } from "./MeshUtils.tsx";

export interface LoadedGltfResource {
  gltf: GLTF;
  mixer: THREE.AnimationMixer | null;
}

export function disposeGltfNode(node: THREE.Object3D) {
  if (node instanceof THREE.Mesh) {
    node.geometry?.dispose();
    if (Array.isArray(node.material)) {
      node.material.forEach((material: THREE.Material) =>
        disposeMaterial(material as AllPossibleThreeJSMaterials)
      );
    } else if (node.material) {
      disposeMaterial(node.material as AllPossibleThreeJSMaterials);
    }
  }
}

export function createLoadedGltfResource(gltf: GLTF): LoadedGltfResource {
  let mixer: THREE.AnimationMixer | null = null;
  if (gltf.animations.length > 0) {
    mixer = new THREE.AnimationMixer(gltf.scene);
    gltf.animations.forEach((clip: THREE.AnimationClip) =>
      mixer!.clipAction(clip).play()
    );
  }

  return { gltf, mixer };
}

export function disposeLoadedGltfResource(
  resource: LoadedGltfResource,
): void {
  resource.mixer?.stopAllAction();
  if (resource.mixer) {
    resource.mixer.uncacheRoot(resource.mixer.getRoot());
  }

  // If this scene was attached to a temporary container, detach it before
  // outer cleanup traverses that parent to avoid double-disposal.
  resource.gltf.scene.removeFromParent();
  resource.gltf.scene.traverse(disposeGltfNode);
}
