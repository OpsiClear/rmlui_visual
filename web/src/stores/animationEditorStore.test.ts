import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import { createAnimationEditorStore } from "./animationEditorStore.ts";

Deno.test("createAnimationEditorStore selects scene time and node position", () => {
  const store = createAnimationEditorStore();

  assertEquals(store.state.activeBinding, null);

  store.actions.selectSceneTime("scene-a");
  assertEquals(store.state.activeBinding, {
    sceneId: "scene-a",
    ownerKind: "scene",
    targetRef: "",
    propertyId: "time",
  });

  store.actions.selectSceneNodePosition("", "/box");
  assertEquals(store.state.activeBinding, {
    sceneId: "",
    ownerKind: "scene_node",
    targetRef: "/box",
    propertyId: "position",
  });
  assertEquals(store.state.sceneNodeTarget, {
    sceneId: "",
    targetRef: "/box",
  });

  store.actions.setActiveBinding({
    sceneId: "",
    ownerKind: "viewport",
    targetRef: "",
    propertyId: "camera.fov",
  });
  assertEquals(store.state.sceneNodeTarget, {
    sceneId: "",
    targetRef: "/box",
  });

  store.actions.reset();
  assertEquals(store.state.activeBinding, null);
  assertEquals(store.state.sceneNodeTarget, null);
});
