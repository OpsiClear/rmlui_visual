import {
  assertEquals,
  assertFalse,
  assertStrictEquals,
} from "https://deno.land/std@0.224.0/assert/mod.ts";

import type { Message } from "../WebsocketMessages.ts";
import { createAppRegistry } from "../apps/registry.ts";
import {
  createAnimationStore,
  createEditorStore,
  createSharedStateStore,
  createTimelineStore,
} from "../stores/index.ts";
import { createSceneManager } from "../stores/sceneManagerStore.ts";
import { createToolbarStore } from "../stores/toolbarStore.ts";
import {
  createViewerMutable,
  createViewerSceneRuntime,
} from "../context/viewerMutable.ts";
import { createModuleRegistry } from "../modules/registry.ts";
import { createHandlerContext } from "./registry.ts";

function createViewer() {
  const sent: Message[] = [];
  const resent: Message[] = [];
  let useResent = false;
  const mutable = createViewerMutable();
  const sender = mutable.sender;
  sender.sendMessage = (message: Message) => {
    (useResent ? resent : sent).push(message);
  };

  const sceneManager = createSceneManager();
  const sceneRuntime = createViewerSceneRuntime(sceneManager);
  const moduleRegistry = createModuleRegistry((message) => {
    sender.sendMessage(message as Message);
  });
  const appRegistry = createAppRegistry(
    (message) => {
      sender.sendMessage(message as Message);
    },
    moduleRegistry,
    {
      getSceneRuntime: () => sceneRuntime,
    },
  );
  const defaultScene = sceneManager.getScene("");
  if (!defaultScene) {
    throw new Error("Expected a default scene");
  }

  const viewer = {
    mutable,
    animationStore: createAnimationStore(),
    sceneTreeStore: defaultScene.store,
    sceneManager,
    appRegistry,
    moduleRegistry,
    toolbarStore: createToolbarStore(),
    editorStore: createEditorStore(),
    sharedStateStore: createSharedStateStore(),
    timelineStore: createTimelineStore(),
    setCanvasCursor: () => {},
    setLogContentFromUuid: () => {},
    setShareUrl: () => {},
    setUploadsInProgress: () => {},
  } satisfies Parameters<typeof createHandlerContext>[0];

  return {
    resent,
    sent,
    swapSender() {
      useResent = true;
    },
    viewer,
  };
}

Deno.test("createHandlerContext exposes explicit runtime slices", () => {
  const { viewer } = createViewer();
  const addSceneNodeMakeParents = () => {};

  const context = createHandlerContext(viewer, addSceneNodeMakeParents);

  assertStrictEquals(context.runtime.viewport, viewer.mutable.viewport);
  assertStrictEquals(context.runtime.interaction, viewer.mutable.interaction);
  assertStrictEquals(context.runtime.transport, viewer.mutable.transport);
  assertStrictEquals(context.runtime.animation, viewer.mutable.animation);
  assertStrictEquals(
    context.addSceneNodeMakeParents,
    addSceneNodeMakeParents,
  );
  assertFalse("mutable" in (context.viewer as object));
});

Deno.test("createHandlerContext sendMessage uses the live sender surface", () => {
  const { resent, sent, swapSender, viewer } = createViewer();
  const context = createHandlerContext(viewer, () => {});
  const firstMessage = { type: "GuiUpdateMessage" } as Message;
  const secondMessage = { type: "GuiUpdateMessage" } as Message;

  context.sendMessage(firstMessage);
  swapSender();
  context.sendMessage(secondMessage);

  assertEquals(sent, [firstMessage]);
  assertEquals(resent, [secondMessage]);
});
