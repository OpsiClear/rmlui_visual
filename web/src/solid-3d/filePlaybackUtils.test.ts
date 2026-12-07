import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import type { SceneNodeMessage } from "../WebsocketMessages.ts";
import {
  createInitialSceneDomainState,
  createSceneNodeLayers,
} from "../apps/core/sceneModel.ts";
import { getPlaybackSceneNodeNamesToHide } from "./filePlaybackUtils.ts";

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

Deno.test("getPlaybackSceneNodeNamesToHide preserves structural frames", () => {
  const domainState = createInitialSceneDomainState();

  domainState["/frame"] = createSceneNodeLayers(makeSceneNode("/frame")).domain;
  domainState["/mesh"] = createSceneNodeLayers(
    makeSceneNode("/mesh", "MeshMessage"),
  ).domain;
  domainState["/axes"] = createSceneNodeLayers(
    makeSceneNode("/axes", "FrameMessage", { show_axes: true }),
  ).domain;

  assertEquals(getPlaybackSceneNodeNamesToHide(domainState), [
    "/WorldAxes",
    "/mesh",
    "/axes",
  ]);
});

Deno.test("getPlaybackSceneNodeNamesToHide skips missing and root entries", () => {
  const domainState = createInitialSceneDomainState();

  assertEquals(getPlaybackSceneNodeNamesToHide(domainState), ["/WorldAxes"]);
});
