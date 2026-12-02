import {
  type Accessor,
  createEffect,
  createRoot,
  on,
  onCleanup,
  onMount,
  type Setter,
  untrack,
} from "solid-js";
import * as THREE from "three";

import type {
  ViewerSceneGraphMutable,
} from "../context/ViewerContext.tsx";
import type { SceneTreeStore } from "../stores/sceneTreeStore.ts";
import type {
  SceneNodeDomainState,
  SceneNodeRuntimeState,
} from "../apps/core/sceneModel.ts";
import type { ThreeState } from "../three/ThreeContext.tsx";
import type { Message, SceneNodeMessage } from "../WebsocketMessages.ts";
import {
  type FactoryViewerContext,
  type ObjectFactoryResult,
  tryExtractedFactory,
} from "./factories/index.ts";
import { disposeObject3DResources } from "../three/disposal.ts";

export interface SceneNodeObjectLifecycleHooks {
  createEffect: typeof createEffect;
  createRoot: typeof createRoot;
  on: typeof on;
  onCleanup: typeof onCleanup;
  onMount: typeof onMount;
  untrack: typeof untrack;
}

const defaultSceneNodeObjectLifecycleHooks: SceneNodeObjectLifecycleHooks = {
  createEffect,
  createRoot,
  on,
  onCleanup,
  onMount,
  untrack,
};

export type SceneNodeObjectFactoryCreator = (
  message: SceneNodeMessage | undefined,
  viewer: FactoryViewerContext,
  gl?: THREE.WebGLRenderer,
  sendMessage?: (message: Message) => void,
) => ObjectFactoryResult;

const MESSAGE_TYPES_WITH_SETUP_IMPERATIVE = new Set([
  "TransformControlsMessage",
  "BatchedCameraFrustumsMessage",
  "CameraFrustumMessage",
  "PivotControlsMessage",
]);

type SceneNodeSceneGraphMutable = Pick<ViewerSceneGraphMutable, "nodeNameFromRef">;

function createObjectFactory(
  message: SceneNodeMessage | undefined,
  viewer: FactoryViewerContext,
  gl?: THREE.WebGLRenderer,
  sendMessage?: (message: Message) => void,
): ObjectFactoryResult {
  if (message === undefined) {
    return { makeObject: () => new THREE.Group() };
  }

  const liveSendMessage = sendMessage ?? (() => {});
  const extracted = tryExtractedFactory(message, {
    viewer,
    gl,
    sendMessage: liveSendMessage,
  });
  if (extracted !== null) return extracted;

  return { makeObject: () => new THREE.Group() };
}

export function shouldUseMessageTypeVersionForRecreation(
  messageType: string | undefined,
): boolean {
  return MESSAGE_TYPES_WITH_SETUP_IMPERATIVE.has(messageType ?? "");
}

export function getSceneNodeRecreationVersion(
  domainNode: SceneNodeDomainState | undefined,
  runtimeNode: SceneNodeRuntimeState | undefined,
): number {
  if (!domainNode || !runtimeNode) return 0;
  return shouldUseMessageTypeVersionForRecreation(domainNode.message?.type)
    ? (runtimeNode.messageTypeVersion ?? 0)
    : (runtimeNode.messageVersion ?? 0);
}

export function setupSceneNodeContainerLifecycle(params: {
  name: string;
  parentGroup?: THREE.Group;
  three: Pick<ThreeState, "scene">;
  containerGroup: Accessor<THREE.Group | null>;
  setContainerGroup: Setter<THREE.Group | null>;
  nodeRefFromName: Record<string, THREE.Object3D | undefined>;
  sceneGraph: SceneNodeSceneGraphMutable;
}, hooks: SceneNodeObjectLifecycleHooks = defaultSceneNodeObjectLifecycleHooks) {
  hooks.onMount(() => {
    const group = new THREE.Group();
    group.name = `node:${params.name}`;

    if (params.parentGroup) {
      params.parentGroup.add(group);
    } else if (params.three.scene) {
      params.three.scene.add(group);
    } else {
      console.error(
        `[SceneTree] ERROR: No parent or scene for ${params.name}. three:`,
        params.three,
      );
    }

    params.setContainerGroup(group);
  });

  hooks.onCleanup(() => {
    const group = params.containerGroup();
    if (group) {
      if (params.parentGroup) {
        params.parentGroup.remove(group);
      } else if (params.three.scene) {
        params.three.scene.remove(group);
      }
      disposeObject3DResources(group);
    }

    const existingRef = params.nodeRefFromName[params.name];
    if (existingRef) {
      params.sceneGraph.nodeNameFromRef.delete(existingRef);
    }
    delete params.nodeRefFromName[params.name];
  });
}

export function setupSceneNodeObjectLifecycle(params: {
  name: string;
  containerGroup: Accessor<THREE.Group | null>;
  recreationVersion: Accessor<number>;
  message: Accessor<SceneNodeMessage | undefined>;
  nodeRefFromName: Record<string, THREE.Object3D | undefined>;
  store: SceneTreeStore;
  three: Pick<ThreeState, "gl">;
  factoryViewer: FactoryViewerContext;
  sceneGraph: SceneNodeSceneGraphMutable;
  sendMessage: (message: Message) => void;
  createObjectFactoryOverride?: SceneNodeObjectFactoryCreator;
}, hooks: SceneNodeObjectLifecycleHooks = defaultSceneNodeObjectLifecycleHooks) {
  hooks.createEffect(
    hooks.on(
      [params.containerGroup, params.recreationVersion],
      ([group, _version]) => {
        const msg = hooks.untrack(params.message);
        if (!msg || !group) return;

        const factoryCreator = params.createObjectFactoryOverride ??
          createObjectFactory;
        const factory = factoryCreator(
          msg,
          params.factoryViewer,
          params.three.gl,
          params.sendMessage,
        );

        let objRef: THREE.Object3D;
        try {
          objRef = factory.makeObject();
        } catch (error) {
          console.error(
            `[SceneTree] ERROR creating object for "${params.name}":`,
            error,
          );
          objRef = new THREE.Group();
        }

        group.add(objRef);
        params.nodeRefFromName[params.name] = objRef;
        params.sceneGraph.nodeNameFromRef.set(
          objRef,
          params.name,
        );

        let disposeImperative: (() => void) | undefined;
        if (factory.setupImperative) {
          const getProps = () => params.message()?.props;
          disposeImperative = hooks.createRoot((dispose: () => void) => {
            factory.setupImperative!(objRef, getProps);
            return dispose;
          });
        }

        hooks.untrack(() => {
          params.store.actions.updateNodeRuntimeState(params.name, {
            poseUpdateState: "needsUpdate",
          });
        });

        hooks.onCleanup(() => {
          factory.cleanup?.();
          disposeImperative?.();

          group.remove(objRef);
          disposeObject3DResources(objRef);

          if (params.nodeRefFromName[params.name] === objRef) {
            delete params.nodeRefFromName[params.name];
          }
          params.sceneGraph.nodeNameFromRef.delete(objRef);
        });
      },
      { defer: false },
    ),
  );
}
