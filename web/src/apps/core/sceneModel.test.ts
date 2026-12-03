import {
  assertEquals,
  assertNotStrictEquals,
} from "https://deno.land/std@0.224.0/assert/mod.ts";

import type { SceneNodeMessage } from "../../WebsocketMessages.ts";
import {
  applySceneVisibilityToSubtree,
  createInitialSceneDomainState,
  createInitialSceneProjectionState,
  createInitialSceneRuntimeState,
  createSceneNodeLayers,
  mergeSceneNodeMessageProps,
} from "./sceneModel.ts";

function makeSceneNode(
  name: string,
  type = "FrameMessage",
  props: Record<string, unknown> = {},
): SceneNodeMessage {
  return {
    type,
    name,
    props: {
      show_axes: false,
      axes_length: 0.5,
      axes_radius: 0.0125,
      origin_radius: 0.025,
      origin_color: [236, 236, 0],
      ...props,
    },
  } as SceneNodeMessage;
}

Deno.test("initial layered scene state factories return fresh node objects", () => {
  const firstDomain = createInitialSceneDomainState();
  const secondDomain = createInitialSceneDomainState();
  const firstProjection = createInitialSceneProjectionState();
  const secondProjection = createInitialSceneProjectionState();
  const firstRuntime = createInitialSceneRuntimeState();
  const secondRuntime = createInitialSceneRuntimeState();

  assertNotStrictEquals(firstDomain[""], secondDomain[""]);
  assertNotStrictEquals(firstProjection[""], secondProjection[""]);
  assertNotStrictEquals(firstRuntime[""], secondRuntime[""]);

  firstProjection[""]!.children.push("/Extra");
  assertEquals(secondProjection[""]?.children.includes("/Extra"), false);
});

Deno.test("createSceneNodeLayers preserves projection/runtime fields while tracking revisions", () => {
  const initial = createSceneNodeLayers(makeSceneNode("/node"));
  initial.projection.children.push("/node/child");
  initial.projection.effectiveVisibility = false;
  initial.runtime.labelVisible = true;
  initial.runtime.poseUpdateState = "needsUpdate";

  const updatedSameType = createSceneNodeLayers(
    makeSceneNode("/node", "FrameMessage", { show_axes: true }),
    initial,
  );
  assertEquals(updatedSameType.projection.children, ["/node/child"]);
  assertEquals(updatedSameType.projection.effectiveVisibility, false);
  assertEquals(updatedSameType.runtime.labelVisible, true);
  // createSceneNodeLayers intentionally resets poseUpdateState to
  // "waitForMakeObject" on every (re)create — the Three.js object must be
  // (re)made before the pose effect can transition the state to
  // "needsUpdate"/"updated". See ../../transport/SolidMessageHandler.tsx.
  assertEquals(updatedSameType.runtime.poseUpdateState, "waitForMakeObject");
  assertEquals(updatedSameType.runtime.messageVersion, 2);
  assertEquals(updatedSameType.runtime.messageTypeVersion, 1);

  const updatedDifferentType = createSceneNodeLayers(
    makeSceneNode("/node", "LabelMessage", { text: "renamed" }),
    updatedSameType,
  );
  assertEquals(updatedDifferentType.runtime.messageVersion, 3);
  assertEquals(updatedDifferentType.runtime.messageTypeVersion, 2);
});

Deno.test("mergeSceneNodeMessageProps preserves existing props", () => {
  const merged = mergeSceneNodeMessageProps(
    makeSceneNode("/node", "FrameMessage", {
      axes_length: 1,
      show_axes: false,
    }),
    {
      axes_length: 2,
      origin_radius: 0.5,
    },
  );

  const props = merged.props as Record<string, unknown>;
  assertEquals(props.axes_length, 2);
  assertEquals(props.origin_radius, 0.5);
  assertEquals(props.show_axes, false);
});

Deno.test("applySceneVisibilityToSubtree recomputes derived visibility from parent chain", () => {
  const domainState = createInitialSceneDomainState();
  const projectionState = createInitialSceneProjectionState();

  const parent = createSceneNodeLayers(makeSceneNode("/parent"));
  const child = createSceneNodeLayers(makeSceneNode("/parent/child"));

  domainState["/parent"] = parent.domain;
  domainState["/parent/child"] = child.domain;
  projectionState["/parent"] = parent.projection;
  projectionState["/parent/child"] = child.projection;
  projectionState["/parent"]!.children.push("/parent/child");
  projectionState[""]!.children.push("/parent");

  domainState["/parent"]!.visibility = false;
  domainState["/parent/child"]!.overrideVisibility = true;
  applySceneVisibilityToSubtree(domainState, projectionState, "/parent");

  assertEquals(projectionState["/parent"]?.effectiveVisibility, false);
  assertEquals(projectionState["/parent/child"]?.effectiveVisibility, false);

  domainState["/parent"]!.visibility = true;
  applySceneVisibilityToSubtree(domainState, projectionState, "/parent");

  assertEquals(projectionState["/parent"]?.effectiveVisibility, true);
  assertEquals(projectionState["/parent/child"]?.effectiveVisibility, true);
});
