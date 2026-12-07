import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import type { SceneNodeMessage } from "../WebsocketMessages.ts";
import { createSceneTreeStore } from "./sceneTreeStore.ts";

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

Deno.test("updateNodeDomainState recomputes effective visibility for descendants in the same write path", () => {
  const store = createSceneTreeStore({});

  store.actions.addSceneNode(makeSceneNode("/parent"));
  store.actions.addSceneNode(makeSceneNode("/parent/child"));

  store.actions.updateNodeDomainState("/parent", { visibility: false });

  assertEquals(store.projectionState["/parent"]?.effectiveVisibility, false);
  assertEquals(
    store.projectionState["/parent/child"]?.effectiveVisibility,
    false,
  );

  store.actions.updateNodeDomainState("/parent", { visibility: true });

  assertEquals(store.projectionState["/parent"]?.effectiveVisibility, true);
  assertEquals(
    store.projectionState["/parent/child"]?.effectiveVisibility,
    true,
  );
});

Deno.test("addSceneNode tracks message and type revisions independently", () => {
  const store = createSceneTreeStore({});

  store.actions.addSceneNode(makeSceneNode("/node", "FrameMessage"));
  assertEquals(store.runtimeState["/node"]?.messageVersion, 1);
  assertEquals(store.runtimeState["/node"]?.messageTypeVersion, 1);

  store.actions.addSceneNode(
    makeSceneNode("/node", "FrameMessage", { show_axes: true }),
  );
  assertEquals(store.runtimeState["/node"]?.messageVersion, 2);
  assertEquals(store.runtimeState["/node"]?.messageTypeVersion, 1);

  store.actions.addSceneNode(
    makeSceneNode("/node", "LabelMessage", { text: "renamed" }),
  );
  assertEquals(store.runtimeState["/node"]?.messageVersion, 3);
  assertEquals(store.runtimeState["/node"]?.messageTypeVersion, 2);
});

Deno.test("updateSceneNodeProps merges props and bumps messageVersion without dropping existing keys", () => {
  const store = createSceneTreeStore({});

  store.actions.addSceneNode(
    makeSceneNode("/node", "FrameMessage", {
      show_axes: false,
      axes_length: 1,
    }),
  );

  store.actions.updateSceneNodeProps("/node", {
    axes_length: 2,
    origin_radius: 0.5,
  });

  const props = store.domainState["/node"]?.message.props as
    | Record<string, unknown>
    | undefined;
  assertEquals(store.runtimeState["/node"]?.messageVersion, 2);
  assertEquals(props?.axes_length, 2);
  assertEquals(props?.origin_radius, 0.5);
  assertEquals(props?.show_axes, false);
});

Deno.test("updateNodeRuntimeState updates local render state without touching domain fields", () => {
  const store = createSceneTreeStore({});

  store.actions.addSceneNode(makeSceneNode("/node"));

  store.actions.updateNodeRuntimeState("/node", {
    poseUpdateState: "needsUpdate",
    labelVisible: true,
  });

  assertEquals(store.runtimeState["/node"]?.poseUpdateState, "needsUpdate");
  assertEquals(store.runtimeState["/node"]?.labelVisible, true);
  assertEquals(store.domainState["/node"]?.clickable, false);
});

Deno.test("applyNodePatchesBulk stores domain, projection, and runtime updates separately", () => {
  const store = createSceneTreeStore({});

  store.actions.addSceneNode(makeSceneNode("/parent"));
  store.actions.addSceneNode(makeSceneNode("/parent/child"));

  store.actions.applyNodePatchesBulk({
    "/parent": {
      domain: { visibility: false },
    },
    "/parent/child": {
      domain: { clickable: true, overrideVisibility: true },
      runtime: { poseUpdateState: "needsUpdate", labelVisible: true },
    },
  });

  assertEquals(store.domainState["/parent"]?.visibility, false);
  assertEquals(store.domainState["/parent/child"]?.clickable, true);
  assertEquals(
    store.runtimeState["/parent/child"]?.poseUpdateState,
    "needsUpdate",
  );
  assertEquals(store.runtimeState["/parent/child"]?.labelVisible, true);
  assertEquals(
    store.projectionState["/parent/child"]?.effectiveVisibility,
    false,
  );
});
