import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";
import {
  createComponent,
  createEffect,
  createRoot,
  createSignal,
  onCleanup,
  onMount,
} from "npm:solid-js@^1.9.10/dist/solid.js";
import * as THREE from "three";

import type { SceneRootLifecycleHooks } from "./sceneRootLifecycle.ts";
import { setupSceneRootLifecycle } from "./sceneRootLifecycle.ts";

function flushEffects() {
  return new Promise<void>((resolve) => {
    setTimeout(resolve, 0);
  });
}

const TEST_HOOKS: SceneRootLifecycleHooks = {
  createEffect,
  onCleanup,
  onMount,
};

Deno.test("setupSceneRootLifecycle mounts, toggles visibility, and removes the scene root group", async () => {
  const scene = new THREE.Scene();
  const rootGroup = new THREE.Group();

  let setActive!: (value: boolean) => boolean;

  const dispose = createRoot((rootDispose: () => void) => {
    const [active, _setActive] = createSignal(false);
    setActive = _setActive;

    createComponent(() => {
      setupSceneRootLifecycle({
        rootGroup,
        active,
        three: { scene },
      }, TEST_HOOKS);
      return null;
    }, {});

    return rootDispose;
  });

  await flushEffects();

  assertEquals(scene.children.includes(rootGroup), true);
  assertEquals(rootGroup.visible, false);

  setActive(true);
  await flushEffects();
  assertEquals(rootGroup.visible, true);

  dispose();
  assertEquals(scene.children.includes(rootGroup), false);
});
