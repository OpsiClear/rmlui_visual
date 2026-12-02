import {
  assertEquals,
  assertFalse,
} from "https://deno.land/std@0.224.0/assert/mod.ts";

import { createSceneManager } from "../stores/sceneManagerStore.ts";
import type { Message } from "../WebsocketMessages.ts";
import {
  createViewerMutable,
  createViewerSceneRuntime,
} from "./viewerMutable.ts";

Deno.test("createViewerMutable exposes grouped mutable subsystems only", () => {
  const mutable = createViewerMutable();

  const scene = { id: "scene" } as never;
  const camera = { id: "camera" } as never;
  const refs = { "/node": { id: "object" } as never };
  const sharedStates = { state: { value: 1 } };

  mutable.viewport.scene = scene;
  mutable.viewport.camera = camera;
  mutable.sceneGraph.nodeRefFromName = refs;
  mutable.transport.sharedStates = sharedStates;

  const replacementScene = { id: "replacement-scene" } as never;
  mutable.viewport.scene = replacementScene;

  assertEquals(mutable.viewport.scene, replacementScene);
  assertEquals(mutable.viewport.camera, camera);
  assertEquals(mutable.sceneGraph.nodeRefFromName, refs);
  assertEquals(typeof mutable.sender.sendMessage, "function");
  assertEquals(mutable.transport.sharedStates, sharedStates);
  assertFalse("lifecycle" in mutable);
  assertFalse("scene" in mutable);
  assertFalse("sendMessage" in mutable);
  assertFalse("_sceneTreeStore" in mutable);
});

Deno.test("createViewerMutable keeps transport.sendMessage as a live sender alias", () => {
  const mutable = createViewerMutable();
  const sent: Message[] = [];
  const resent: Message[] = [];
  const firstMessage = { type: "GuiUpdateMessage" } as Message;
  const secondMessage = { type: "GuiUpdateMessage" } as Message;

  mutable.sender.sendMessage = (message) => {
    sent.push(message);
  };
  mutable.transport.sendMessage(firstMessage);

  mutable.transport.sendMessage = (message) => {
    resent.push(message);
  };
  mutable.sender.sendMessage(secondMessage);

  assertEquals(sent, [firstMessage]);
  assertEquals(resent, [secondMessage]);
});

Deno.test("createViewerSceneRuntime bridges the default scene store and reset contract", () => {
  const sceneManager = createSceneManager();
  const sceneRuntime = createViewerSceneRuntime(sceneManager);
  const defaultScene = sceneManager.getScene("");
  if (!defaultScene) {
    throw new Error("Expected default scene");
  }

  defaultScene.store.actions.addSceneNode({
    type: "FrameMessage",
    name: "/persisted-default",
    props: {
      show_axes: false,
      axes_length: 0.5,
      axes_radius: 0.0125,
      origin_radius: 0.025,
      origin_color: [236, 236, 0],
    },
  } as never);
  sceneManager.createScene("scene-a", "Scene A");

  sceneRuntime.reset();

  assertEquals(sceneRuntime.sceneManager, sceneManager);
  assertEquals(sceneRuntime.sceneTreeStore, defaultScene.store);
  assertEquals(sceneManager.scenes().map((scene) => scene.id), [""]);
  assertEquals(
    Object.keys(sceneRuntime.sceneTreeStore.domainState).sort(),
    ["", "/WorldAxes"],
  );
});
