import {
  type Accessor,
  createEffect,
  onCleanup,
  onMount,
} from "solid-js";
import * as THREE from "three";

import type { ThreeState } from "../three/ThreeContext.tsx";

export interface SceneRootLifecycleHooks {
  createEffect: typeof createEffect;
  onCleanup: typeof onCleanup;
  onMount: typeof onMount;
}

const defaultSceneRootLifecycleHooks: SceneRootLifecycleHooks = {
  createEffect,
  onCleanup,
  onMount,
};

export function setupSceneRootLifecycle(params: {
  rootGroup: THREE.Group;
  active: Accessor<boolean>;
  three: Pick<ThreeState, "scene">;
}, hooks: SceneRootLifecycleHooks = defaultSceneRootLifecycleHooks) {
  hooks.onMount(() => {
    if (params.three.scene) {
      params.three.scene.add(params.rootGroup);
    }
  });

  hooks.onCleanup(() => {
    if (params.three.scene) {
      params.three.scene.remove(params.rootGroup);
    }
  });

  hooks.createEffect(() => {
    params.rootGroup.visible = params.active();
  });
}
