import {
  assert,
  assertEquals,
  assertExists,
  assertNotEquals,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
import {
  createComponent,
  createEffect,
  createRoot,
  createSignal,
  on,
  onCleanup,
  onMount,
  untrack,
} from "npm:solid-js@^1.9.10/dist/solid.js";
import * as THREE from "three";

import type { ViewerContextValue } from "../context/ViewerContext.tsx";
import { createViewerMutable } from "../context/viewerMutable.ts";
import type { SceneTreeStore } from "../stores/sceneTreeStore.ts";
import type {
  CameraFrustumMessage,
  Message,
  FrameMessage,
  SceneNodeMessage,
} from "../WebsocketMessages.ts";
import {
  getSceneNodeRecreationVersion,
  type SceneNodeObjectFactoryCreator,
  type SceneNodeObjectLifecycleHooks,
  setupSceneNodeContainerLifecycle,
  setupSceneNodeObjectLifecycle,
  shouldUseMessageTypeVersionForRecreation,
} from "./sceneNodeObjectLifecycle.ts";
import { createFactoryViewerContext } from "./factories/index.ts";

function flushEffects() {
  return new Promise<void>((resolve) => {
    setTimeout(resolve, 0);
  });
}

const TEST_HOOKS: SceneNodeObjectLifecycleHooks = {
  createEffect,
  createRoot,
  on,
  onCleanup,
  onMount,
  untrack,
};

function createViewerStub(): ViewerContextValue {
  return {
    mutable: createViewerMutable(),
  } as ViewerContextValue;
}

function createStoreSpy() {
  const updates: Array<{
    name: string;
    attributes: Record<string, unknown>;
  }> = [];

  return {
    updates,
    store: {
      actions: {
        updateNodeRuntimeState: (
          name: string,
          attributes: Record<string, unknown>,
        ) => {
          updates.push({ name, attributes });
        },
      },
    } as SceneTreeStore,
  };
}

function makeFrameMessage(name: string): FrameMessage {
  return {
    type: "FrameMessage",
    name,
    scene_id: "",
    props: {
      show_axes: true,
      axes_length: 1,
      axes_radius: 0.05,
      origin_radius: 0.1,
      origin_color: [255, 255, 255],
    },
  };
}

function makeCameraFrustumMessage(name: string): CameraFrustumMessage {
  return {
    type: "CameraFrustumMessage",
    name,
    scene_id: "",
    props: {
      fov: Math.PI / 3,
      aspect: 16 / 9,
      scale: 1,
      line_width: 1,
      color: [255, 0, 0],
      _format: "jpeg",
      _image_data: null,
      cast_shadow: false,
      receive_shadow: false,
      variant: "wireframe",
      image_position: "far",
    },
  };
}

Deno.test("shouldUseMessageTypeVersionForRecreation matches setupImperative message types", () => {
  assertEquals(
    shouldUseMessageTypeVersionForRecreation("TransformControlsMessage"),
    true,
  );
  assertEquals(
    shouldUseMessageTypeVersionForRecreation("BatchedCameraFrustumsMessage"),
    true,
  );
  assertEquals(
    shouldUseMessageTypeVersionForRecreation("CameraFrustumMessage"),
    true,
  );
  assertEquals(
    shouldUseMessageTypeVersionForRecreation("PivotControlsMessage"),
    true,
  );
  assertEquals(shouldUseMessageTypeVersionForRecreation("MeshMessage"), false);
  assertEquals(shouldUseMessageTypeVersionForRecreation(undefined), false);
});

Deno.test("getSceneNodeRecreationVersion prefers messageTypeVersion for imperative nodes", () => {
  assertEquals(
    getSceneNodeRecreationVersion(
      {
        message: {
          type: "TransformControlsMessage",
          name: "/node",
          scene_id: "",
          props: {
            scale: 1,
            line_width: 1,
            fixed: false,
            active_axes: [true, true, true],
            mode: "translate",
            translation_limits: [[0, 0], [0, 0], [0, 0]],
            rotation_limits: [[0, 0], [0, 0], [0, 0]],
            depth_test: true,
            opacity: 1,
            space: "world",
          },
        },
        clickable: false,
        hoverable: false,
      },
      {
        messageVersion: 3,
        messageTypeVersion: 7,
      },
    ),
    7,
  );
});

Deno.test("getSceneNodeRecreationVersion prefers messageVersion for plain nodes", () => {
  assertEquals(
    getSceneNodeRecreationVersion(
      {
        message: {
          type: "MeshMessage",
          name: "/node",
          scene_id: "",
          props: {
            vertices: new Uint8Array(),
            faces: new Uint8Array(),
            color: [255, 255, 255],
            wireframe: false,
            opacity: null,
            flat_shading: false,
            side: "front",
            material: "standard",
            cast_shadow: false,
            receive_shadow: false,
          },
        },
        clickable: false,
        hoverable: false,
      },
      {
        messageVersion: 5,
        messageTypeVersion: 9,
      },
    ),
    5,
  );
});

Deno.test("getSceneNodeRecreationVersion falls back to zero for missing nodes", () => {
  assertEquals(getSceneNodeRecreationVersion(undefined, undefined), 0);
  assertEquals(
    getSceneNodeRecreationVersion(
      {
        message: {
          type: "MeshMessage",
          name: "/node",
          scene_id: "",
          props: {
            vertices: new Uint8Array(),
            faces: new Uint8Array(),
            color: [255, 255, 255],
            wireframe: false,
            opacity: null,
            flat_shading: false,
            side: "front",
            material: "standard",
            cast_shadow: false,
            receive_shadow: false,
          },
        },
        clickable: false,
        hoverable: false,
      },
      undefined,
    ),
    0,
  );
});

Deno.test("setupSceneNodeContainerLifecycle mounts into the scene and cleans refs on dispose", async () => {
  const viewer = createViewerStub();
  const scene = new THREE.Scene();
  const nodeRefFromName: Record<string, THREE.Object3D | undefined> = {};

  let containerGroup!: () => THREE.Group | null;

  const dispose = createRoot((rootDispose: () => void) => {
    const [group, setGroup] = createSignal<THREE.Group | null>(null);
    containerGroup = group;

    createComponent(() => {
      setupSceneNodeContainerLifecycle({
        name: "/node",
        three: { scene } as { scene: THREE.Scene },
        containerGroup: group,
        setContainerGroup: setGroup,
        nodeRefFromName,
        sceneGraph: viewer.mutable.sceneGraph,
      }, TEST_HOOKS);
      return null;
    }, {});

    return rootDispose;
  });

  await flushEffects();

  const group = containerGroup();
  assertExists(group);
  assert(scene.children.includes(group));
  assertEquals(group.name, "node:/node");

  const ref = new THREE.Object3D();
  nodeRefFromName["/node"] = ref;
  viewer.mutable.sceneGraph.nodeNameFromRef.set(ref, "/node");

  dispose();

  assertEquals(scene.children.includes(group), false);
  assertEquals(nodeRefFromName["/node"], undefined);
  assertEquals(viewer.mutable.sceneGraph.nodeNameFromRef.has(ref), false);
});

Deno.test("setupSceneNodeObjectLifecycle mounts objects, runs imperative setup, and recreates on version changes", async () => {
  const viewer = createViewerStub();
  const { store, updates } = createStoreSpy();
  const factoryViewer = createFactoryViewerContext({
    mutable: {
      viewport: viewer.mutable.viewport,
      interaction: viewer.mutable.interaction,
      animation: viewer.mutable.animation,
    },
    sceneTreeStore: store,
  });
  const group = new THREE.Group();
  const nodeRefFromName: Record<string, THREE.Object3D | undefined> = {};
  const imperativeSetupCalls: string[] = [];
  let cleanupCalls = 0;
  const createObjectFactoryOverride: SceneNodeObjectFactoryCreator = () => ({
    makeObject: () => new THREE.Group(),
    setupImperative: (container) => {
      imperativeSetupCalls.push(container.uuid);
      container.add(new THREE.Object3D());
    },
    cleanup: () => {
      cleanupCalls += 1;
    },
  });

  let setRecreationVersion!: (value: number) => number;

  const dispose = createRoot((rootDispose: () => void) => {
    const [recreationVersion, _setRecreationVersion] = createSignal(0);
    const [message] = createSignal<SceneNodeMessage | undefined>(
      makeCameraFrustumMessage("/node"),
    );
    setRecreationVersion = _setRecreationVersion;

    createComponent(() => {
      setupSceneNodeObjectLifecycle({
        name: "/node",
        containerGroup: () => group,
        recreationVersion,
        message,
        nodeRefFromName,
        store,
        three: { gl: undefined as unknown as THREE.WebGLRenderer },
        factoryViewer,
        sceneGraph: viewer.mutable.sceneGraph,
        sendMessage: (message: Message) => viewer.mutable.transport.sendMessage(message),
        createObjectFactoryOverride,
      }, TEST_HOOKS);
      return null;
    }, {});

    return rootDispose;
  });

  await flushEffects();
  await flushEffects();

  const firstObject = nodeRefFromName["/node"];
  assertExists(firstObject);
  assert(group.children.includes(firstObject));
  assertEquals(viewer.mutable.sceneGraph.nodeNameFromRef.get(firstObject), "/node");
  assertEquals((firstObject as THREE.Group).children.length > 0, true);
  assertEquals(imperativeSetupCalls, [firstObject.uuid]);
  assertEquals(cleanupCalls, 0);
  assertEquals(updates, [{
    name: "/node",
    attributes: { poseUpdateState: "needsUpdate" },
  }]);

  setRecreationVersion(1);
  await flushEffects();
  await flushEffects();

  const secondObject = nodeRefFromName["/node"];
  assertExists(secondObject);
  assertNotEquals(secondObject, firstObject);
  assertEquals(group.children.includes(firstObject), false);
  assert(group.children.includes(secondObject));
  assertEquals(viewer.mutable.sceneGraph.nodeNameFromRef.has(firstObject), false);
  assertEquals(
    viewer.mutable.sceneGraph.nodeNameFromRef.get(secondObject),
    "/node",
  );
  assertEquals(imperativeSetupCalls, [firstObject.uuid, secondObject.uuid]);
  assertEquals(cleanupCalls, 1);
  assertEquals(updates.length, 2);
  assertEquals(updates[1], {
    name: "/node",
    attributes: { poseUpdateState: "needsUpdate" },
  });

  dispose();
  assertEquals(group.children.length, 0);
  assertEquals(viewer.mutable.sceneGraph.nodeNameFromRef.has(secondObject), false);
  assertEquals(cleanupCalls, 2);
});

Deno.test("setupSceneNodeObjectLifecycle passes a live sendMessage wrapper to factory creators", async () => {
  const viewer = createViewerStub();
  const { store } = createStoreSpy();
  const factoryViewer = createFactoryViewerContext({
    mutable: {
      viewport: viewer.mutable.viewport,
      interaction: viewer.mutable.interaction,
      animation: viewer.mutable.animation,
    },
    sceneTreeStore: store,
  });
  const sent: Message[] = [];
  const resent: Message[] = [];
  viewer.mutable.transport.sendMessage = (message: Message) => {
    sent.push(message);
  };

  const group = new THREE.Group();
  const nodeRefFromName: Record<string, THREE.Object3D | undefined> = {};
  let capturedSendMessage: ((message: Message) => void) | null = null;

  const createObjectFactoryOverride: SceneNodeObjectFactoryCreator = (
    _message,
    _factoryViewer,
    _gl,
    sendMessage,
  ) => {
    capturedSendMessage = sendMessage ?? null;
    return {
      makeObject: () => new THREE.Group(),
    };
  };

  const dispose = createRoot((rootDispose: () => void) => {
    const [recreationVersion] = createSignal(0);
    const [message] = createSignal<SceneNodeMessage | undefined>(
      makeFrameMessage("/node"),
    );

    createComponent(() => {
      setupSceneNodeObjectLifecycle({
        name: "/node",
        containerGroup: () => group,
        recreationVersion,
        message,
        nodeRefFromName,
        store,
        three: { gl: undefined as unknown as THREE.WebGLRenderer },
        factoryViewer,
        sceneGraph: viewer.mutable.sceneGraph,
        sendMessage: (message: Message) => viewer.mutable.transport.sendMessage(message),
        createObjectFactoryOverride,
      }, TEST_HOOKS);
      return null;
    }, {});

    return rootDispose;
  });

  await flushEffects();

  assertExists(capturedSendMessage);
  const sendMessage: (message: Message) => void = capturedSendMessage ??
    (() => {
      throw new Error("Expected factory creator to capture sendMessage");
    });
  const firstMessage = { type: "GuiUpdateMessage" } as Message;
  const secondMessage = { type: "GuiUpdateMessage" } as Message;

  sendMessage(firstMessage);
  viewer.mutable.transport.sendMessage = (message: Message) => {
    resent.push(message);
  };
  sendMessage(secondMessage);

  assertEquals(sent, [firstMessage]);
  assertEquals(resent, [secondMessage]);

  dispose();
});

Deno.test("setupSceneNodeObjectLifecycle leaves externally replaced refs intact during cleanup", async () => {
  const viewer = createViewerStub();
  const { store } = createStoreSpy();
  const factoryViewer = createFactoryViewerContext({
    mutable: {
      viewport: viewer.mutable.viewport,
      interaction: viewer.mutable.interaction,
      animation: viewer.mutable.animation,
    },
    sceneTreeStore: store,
  });
  const group = new THREE.Group();
  const nodeRefFromName: Record<string, THREE.Object3D | undefined> = {};

  const dispose = createRoot((rootDispose: () => void) => {
    const [recreationVersion] = createSignal(0);
    const [message] = createSignal<SceneNodeMessage | undefined>(
      makeFrameMessage("/node"),
    );

    createComponent(() => {
      setupSceneNodeObjectLifecycle({
        name: "/node",
        containerGroup: () => group,
        recreationVersion,
        message,
        nodeRefFromName,
        store,
        three: { gl: undefined as unknown as THREE.WebGLRenderer },
        factoryViewer,
        sceneGraph: viewer.mutable.sceneGraph,
        sendMessage: (message: Message) => viewer.mutable.transport.sendMessage(message),
      }, TEST_HOOKS);
      return null;
    }, {});

    return rootDispose;
  });

  await flushEffects();

  const createdObject = nodeRefFromName["/node"];
  assertExists(createdObject);

  const foreignRef = new THREE.Object3D();
  nodeRefFromName["/node"] = foreignRef;
  viewer.mutable.sceneGraph.nodeNameFromRef.set(foreignRef, "/node");

  dispose();

  assertEquals(nodeRefFromName["/node"], foreignRef);
  assertEquals(viewer.mutable.sceneGraph.nodeNameFromRef.has(createdObject), false);
  assertEquals(viewer.mutable.sceneGraph.nodeNameFromRef.has(foreignRef), true);
});
