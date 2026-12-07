import {
  assert,
  assertEquals,
  assertExists,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
import {
  createComponent,
  createEffect,
  createMemo,
  createRoot,
  createSignal,
  on,
  onCleanup,
  onMount,
  untrack,
} from "npm:solid-js@^1.9.10/dist/solid.js";
import * as THREE from "three";
import { TransformControls } from "three-stdlib";

import type { SceneNodeGizmo } from "../apps/core/sceneModel.ts";
import type { ViewerContextValue } from "../context/ViewerContext.tsx";
import { createViewerMutable } from "../context/viewerMutable.ts";
import { createSceneTreeStore } from "../stores/sceneTreeStore.ts";
import type { ThreeState } from "../three/ThreeContext.tsx";
import { createFrameLoop } from "../three/frameLoop.ts";
import type { FrameCallback } from "../three/useFrame.ts";
import {
  type SceneNodeFrameLifecycleHooks,
  setupSceneNodeFrameLifecycle,
} from "./sceneNodeFrameLifecycle.ts";
import {
  type SceneNodeGizmoLifecycleHooks,
  setupSceneNodeGizmoLifecycle,
} from "./sceneNodeGizmoLifecycle.ts";
import {
  getSceneNodeRecreationVersion,
  type SceneNodeObjectLifecycleHooks,
  setupSceneNodeContainerLifecycle,
  setupSceneNodeObjectLifecycle,
} from "./sceneNodeObjectLifecycle.ts";
import type { FrameMessage, Message } from "../WebsocketMessages.ts";
import { createFactoryViewerContext } from "./factories/index.ts";

function flushEffects() {
  return new Promise<void>((resolve) => {
    setTimeout(resolve, 0);
  });
}

const OBJECT_HOOKS: SceneNodeObjectLifecycleHooks = {
  createEffect,
  createRoot,
  on,
  onCleanup,
  onMount,
  untrack,
};

function createFrameUseFrameHook(
  frameLoop: ThreeState["frameLoop"],
): SceneNodeFrameLifecycleHooks["useFrame"] {
  return (callback: FrameCallback, priority = 0) => {
    const unregister = frameLoop.register(callback, priority);
    onCleanup(unregister);
  };
}

const GIZMO_HOOKS: SceneNodeGizmoLifecycleHooks = {
  createEffect,
  createSignal,
  onCleanup,
};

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

function createViewerStub(): ViewerContextValue {
  return {
    mutable: createViewerMutable(),
  } as ViewerContextValue;
}

function createListenerTarget() {
  const listeners = new Map<string, Set<EventListenerOrEventListenerObject>>();

  return {
    listeners,
    addEventListener: (
      type: string,
      listener: EventListenerOrEventListenerObject,
    ) => {
      const entries = listeners.get(type) ?? new Set();
      entries.add(listener);
      listeners.set(type, entries);
    },
    removeEventListener: (
      type: string,
      listener: EventListenerOrEventListenerObject,
    ) => {
      const entries = listeners.get(type);
      if (!entries) return;
      entries.delete(listener);
      if (entries.size === 0) listeners.delete(type);
    },
    activeListenerCount: () =>
      Array.from(listeners.values()).reduce(
        (count, entries) => count + entries.size,
        0,
      ),
  };
}

Deno.test("scene node lifecycle composition wires container, object, frame, and gizmo cleanup together", async () => {
  const viewer = createViewerStub();
  const parentGroup = new THREE.Group();
  const scene = new THREE.Scene();
  scene.add(parentGroup);

  const documentTarget = createListenerTarget();
  const documentStub = {
    ...documentTarget,
    body: {},
    pointerLockElement: null,
  };

  const domTarget = createListenerTarget();
  const domElement = {
    ...domTarget,
    style: {},
    ownerDocument: documentStub,
    getBoundingClientRect: () => ({
      left: 0,
      top: 0,
      width: 100,
      height: 100,
    }),
    setPointerCapture: () => {},
    releasePointerCapture: () => {},
  } as unknown as HTMLElement;

  const globalRecord = globalThis as Record<string, unknown>;
  const previousDocument = globalRecord.document;
  globalRecord.document = documentStub;

  const frameLoop = createFrameLoop<ThreeState>();
  const camera = new THREE.PerspectiveCamera();
  const three = {
    gl: { domElement } as unknown as THREE.WebGLRenderer,
    scene,
    camera,
    size: { width: 100, height: 100 },
    clock: new THREE.Clock(),
    frameLoop,
  } as ThreeState;

  const nodeRefFromName: Record<string, THREE.Object3D | undefined> = {};
  const store = createSceneTreeStore(nodeRefFromName);
  const factoryViewer = createFactoryViewerContext({
    mutable: {
      viewport: viewer.mutable.viewport,
      interaction: viewer.mutable.interaction,
      animation: viewer.mutable.animation,
    },
    sceneTreeStore: store,
  });
  store.actions.addSceneNode(makeFrameMessage("/node"));
  store.actions.updateNodeDomainState("/node", {
    clickable: true,
    position: [1, 2, 3],
    wxyz: [0, 1, 0, 0],
    gizmo: {
      enabled: true,
      mode: "translate",
      space: "world",
      scale: 1,
      lineWidth: 1,
      depthTest: true,
      opacity: 1,
    } satisfies SceneNodeGizmo,
  });

  const hoverState = {
    state: { current: { isHovered: false, instanceId: null as number | null } },
    clickable: false,
  };
  const FRAME_HOOKS: SceneNodeFrameLifecycleHooks = {
    useFrame: createFrameUseFrameHook(frameLoop),
  };

  let containerGroup!: () => THREE.Group | null;

  try {
    const dispose = createRoot((rootDispose: () => void) => {
      createComponent(() => {
        const [group, setGroup] = createSignal<THREE.Group | null>(null);
        containerGroup = group;

        const message = createMemo(() => store.domainState["/node"]?.message);
        const recreationVersion = createMemo(() => {
          return getSceneNodeRecreationVersion(
            store.domainState["/node"],
            store.runtimeState["/node"],
          );
        });

        setupSceneNodeContainerLifecycle({
          name: "/node",
          parentGroup,
          three,
          containerGroup: group,
          setContainerGroup: setGroup,
          nodeRefFromName,
          sceneGraph: viewer.mutable.sceneGraph,
        }, OBJECT_HOOKS);

        setupSceneNodeObjectLifecycle({
          name: "/node",
          containerGroup: group,
          recreationVersion,
          message,
          nodeRefFromName,
          store,
          three,
          factoryViewer,
          sceneGraph: viewer.mutable.sceneGraph,
          sendMessage: (message: Message) => viewer.mutable.transport.sendMessage(message),
        }, OBJECT_HOOKS);

        setupSceneNodeFrameLifecycle({
          name: "/node",
          store,
          containerGroup: group,
          interaction: viewer.mutable.interaction,
          hoverState,
        }, FRAME_HOOKS);

        setupSceneNodeGizmoLifecycle({
          name: "/node",
          store,
          containerGroup: group,
          three,
          runtime: {
            interaction: viewer.mutable.interaction,
            viewport: viewer.mutable.viewport,
          },
          sendMessage: (message: Message) => viewer.mutable.sender.sendMessage(message),
        }, GIZMO_HOOKS);

        return null;
      }, {});

      return rootDispose;
    });

    await flushEffects();
    await flushEffects();

    const group = containerGroup();
    assertExists(group);
    assertEquals(group.name, "node:/node");
    assert(parentGroup.children.includes(group));

    const objectRef = nodeRefFromName["/node"];
    assertExists(objectRef);
    assert(group.children.includes(objectRef));
    assertEquals(store.runtimeState["/node"]?.poseUpdateState, "needsUpdate");
    assertEquals(viewer.mutable.sceneGraph.nodeNameFromRef.get(objectRef), "/node");

    const gizmoControls = scene.children.find((child) =>
      child instanceof TransformControls
    );
    assertExists(gizmoControls);
    assertEquals(gizmoControls.visible, true);
    assertEquals(domTarget.activeListenerCount() > 0, true);
    assertEquals(documentTarget.activeListenerCount() > 0, true);

    frameLoop.execute(1 / 60, three);
    assertEquals(store.runtimeState["/node"]?.poseUpdateState, "updated");
    assertEquals(group.position.toArray(), [1, 2, 3]);
    assertEquals(group.quaternion.toArray(), [1, 0, 0, 0]);

    viewer.mutable.interaction.hoveredNodeName = "/node";
    viewer.mutable.interaction.hoveredInstanceId = 7;
    frameLoop.execute(1 / 60, three);
    assertEquals(hoverState.clickable, true);
    assertEquals(hoverState.state.current, {
      isHovered: true,
      instanceId: 7,
    });

    dispose();
    assertEquals(parentGroup.children.length, 0);
    assertEquals(nodeRefFromName["/node"], undefined);
    assertEquals(viewer.mutable.sceneGraph.nodeNameFromRef.has(objectRef), false);
    assertEquals(scene.children.includes(gizmoControls), false);
    assertEquals(domTarget.activeListenerCount(), 0);
    assertEquals(documentTarget.activeListenerCount(), 0);
  } finally {
    globalRecord.document = previousDocument;
  }
});
