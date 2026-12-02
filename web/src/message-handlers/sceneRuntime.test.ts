import {
  assertEquals,
  assertStrictEquals,
} from "https://deno.land/std@0.224.0/assert/mod.ts";

import type { ViewerContextValue } from "../context/ViewerContext.tsx";
import { createAnimationStore } from "../stores/animationStore.ts";
import { createSceneManager } from "../stores/sceneManagerStore.ts";
import {
  createScene,
  getSceneActions,
  getSceneStore,
  removeScene,
  setActiveScene,
} from "./sceneRuntime.ts";

function createViewerStub() {
  const sceneManager = createSceneManager();
  const animationStore = createAnimationStore();
  const sceneTreeStore = sceneManager.getActiveStore();

  return {
    viewer: {
      animationStore,
      sceneManager,
      sceneTreeStore,
    } as Pick<
      ViewerContextValue,
      "animationStore" | "sceneManager" | "sceneTreeStore"
    >,
    animationStore,
    sceneManager,
    sceneTreeStore,
  };
}

Deno.test("sceneRuntime store and actions resolve scene-specific stores with default fallback", () => {
  const { viewer, sceneManager, sceneTreeStore } = createViewerStub();

  createScene(viewer, "scene-a", "Scene A");

  const sceneStore = getSceneStore(viewer, "scene-a");
  const defaultStore = getSceneStore(viewer, "missing");

  assertStrictEquals(sceneStore, sceneManager.getScene("scene-a")?.store);
  assertStrictEquals(defaultStore, sceneTreeStore);
  assertStrictEquals(getSceneActions(viewer, "scene-a"), sceneStore.actions);
  assertStrictEquals(getSceneActions(viewer, "missing"), sceneTreeStore.actions);
});

Deno.test("sceneRuntime createScene and setActiveScene drive the scene manager", () => {
  const { viewer, sceneManager } = createViewerStub();

  createScene(viewer, "scene-a", "Scene A");
  setActiveScene(viewer, "scene-a");

  assertEquals(sceneManager.getScene("scene-a")?.label, "Scene A");
  assertEquals(sceneManager.activeSceneId(), "scene-a");
});

Deno.test("sceneRuntime removeScene clears the animation document for that scene", () => {
  const { animationStore, viewer } = createViewerStub();

  createScene(viewer, "scene-a", "Scene A");
  animationStore.actions.setDocument("scene-a", {
    scene_id: "scene-a",
    clips: [],
    sequence_instances: [],
  });

  removeScene(viewer, "scene-a");

  assertEquals(viewer.sceneManager.getScene("scene-a"), undefined);
  assertEquals(animationStore.state.documentsBySceneId["scene-a"], undefined);
});
