import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import {
  getSceneNodeVisible,
  shouldApplySceneNodeQuaternion,
  shouldSkipSceneNodeFrameUpdate,
} from "./sceneNodeFrameLifecycle.ts";

Deno.test("getSceneNodeVisible prefers override visibility and defaults true", () => {
  assertEquals(
    getSceneNodeVisible({ visibility: false, overrideVisibility: true }),
    true,
  );
  assertEquals(
    getSceneNodeVisible({ visibility: true, overrideVisibility: false }),
    false,
  );
  assertEquals(getSceneNodeVisible({ visibility: false }), false);
  assertEquals(getSceneNodeVisible({}), true);
});

Deno.test("shouldSkipSceneNodeFrameUpdate only skips fully idle nodes", () => {
  assertEquals(
    shouldSkipSceneNodeFrameUpdate({
      needsPoseUpdate: false,
      isHovered: false,
      prevIsHovered: false,
      visible: true,
      prevVisible: true,
      clickable: true,
      prevClickable: true,
      instanceId: null,
      prevInstanceId: null,
    }),
    true,
  );
  assertEquals(
    shouldSkipSceneNodeFrameUpdate({
      needsPoseUpdate: true,
      isHovered: false,
      prevIsHovered: false,
      visible: true,
      prevVisible: true,
      clickable: true,
      prevClickable: true,
      instanceId: null,
      prevInstanceId: null,
    }),
    false,
  );
  assertEquals(
    shouldSkipSceneNodeFrameUpdate({
      needsPoseUpdate: false,
      isHovered: true,
      prevIsHovered: false,
      visible: true,
      prevVisible: true,
      clickable: true,
      prevClickable: true,
      instanceId: 2,
      prevInstanceId: null,
    }),
    false,
  );
  assertEquals(
    shouldSkipSceneNodeFrameUpdate({
      needsPoseUpdate: false,
      isHovered: false,
      prevIsHovered: false,
      visible: false,
      prevVisible: true,
      clickable: true,
      prevClickable: true,
      instanceId: null,
      prevInstanceId: null,
    }),
    false,
  );
  assertEquals(
    shouldSkipSceneNodeFrameUpdate({
      needsPoseUpdate: false,
      isHovered: false,
      prevIsHovered: false,
      visible: true,
      prevVisible: true,
      clickable: false,
      prevClickable: true,
      instanceId: null,
      prevInstanceId: null,
    }),
    false,
  );
  assertEquals(
    shouldSkipSceneNodeFrameUpdate({
      needsPoseUpdate: false,
      isHovered: true,
      prevIsHovered: true,
      visible: true,
      prevVisible: true,
      clickable: true,
      prevClickable: true,
      instanceId: 3,
      prevInstanceId: 2,
    }),
    false,
  );
});

Deno.test("shouldApplySceneNodeQuaternion skips label nodes only", () => {
  assertEquals(shouldApplySceneNodeQuaternion("LabelMessage"), false);
  assertEquals(shouldApplySceneNodeQuaternion("FrameMessage"), true);
  assertEquals(shouldApplySceneNodeQuaternion(undefined), true);
});
