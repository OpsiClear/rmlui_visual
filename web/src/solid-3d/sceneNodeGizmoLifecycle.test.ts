import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import {
  getSceneNodeGizmoSpace,
  shouldSetupSceneNodeGizmoControls,
} from "./sceneNodeGizmoLifecycle.ts";

Deno.test("getSceneNodeGizmoSpace forces local space for scale mode", () => {
  assertEquals(getSceneNodeGizmoSpace("scale", "world"), "local");
  assertEquals(getSceneNodeGizmoSpace("scale", "local"), "local");
});

Deno.test("getSceneNodeGizmoSpace preserves requested space otherwise", () => {
  assertEquals(getSceneNodeGizmoSpace("translate", "world"), "world");
  assertEquals(getSceneNodeGizmoSpace("rotate", "local"), "local");
});

Deno.test("shouldSetupSceneNodeGizmoControls requires resources and enabled state", () => {
  assertEquals(
    shouldSetupSceneNodeGizmoControls({
      hasGroup: true,
      hasCamera: true,
      hasScene: true,
      hasDomElement: true,
      isGizmoDragging: false,
      gizmoEnabled: true,
    }),
    true,
  );
  assertEquals(
    shouldSetupSceneNodeGizmoControls({
      hasGroup: false,
      hasCamera: true,
      hasScene: true,
      hasDomElement: true,
      isGizmoDragging: false,
      gizmoEnabled: true,
    }),
    false,
  );
  assertEquals(
    shouldSetupSceneNodeGizmoControls({
      hasGroup: true,
      hasCamera: true,
      hasScene: true,
      hasDomElement: true,
      isGizmoDragging: true,
      gizmoEnabled: true,
    }),
    false,
  );
  assertEquals(
    shouldSetupSceneNodeGizmoControls({
      hasGroup: true,
      hasCamera: true,
      hasScene: true,
      hasDomElement: true,
      isGizmoDragging: false,
      gizmoEnabled: false,
    }),
    false,
  );
});
