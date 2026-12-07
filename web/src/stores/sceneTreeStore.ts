import { batch } from "solid-js";
import { createStore, produce, reconcile } from "solid-js/store";
import * as THREE from "three";

import {
  applySceneVisibilityToSubtree,
  collectSceneVisibilityRoots,
  createInitialSceneDomainState,
  createInitialSceneProjectionState,
  createInitialSceneRuntimeState,
  createSceneNodeLayers,
  hasSceneNodeLayeredPatchChanges,
  type InstanceGizmoState,
  isSceneLayeredVisibilityPatch,
  mergeSceneNodeMessageProps,
  rootNodeMessageTemplate,
  type SceneDomainTreeState,
  type SceneNodeDomainStatePatch,
  type SceneNodeGizmo,
  type SceneNodeLayeredPatch,
  type SceneNodeProjectionStatePatch,
  type SceneNodeRuntimeStatePatch,
  type SceneProjectionTreeState,
  type SceneRuntimeTreeState,
} from "../apps/core/sceneModel.ts";
import type { SceneNodeMessage } from "../WebsocketMessages.ts";
import { LogCategory, logger } from "../utils/logger.ts";

export type {
  InstanceGizmoState,
  SceneDomainTreeState,
  SceneNodeDomainStatePatch,
  SceneNodeGizmo,
  SceneNodeLayeredPatch,
  SceneNodeProjectionStatePatch,
  SceneNodeRuntimeStatePatch,
  SceneProjectionTreeState,
  SceneRuntimeTreeState,
};
export { rootNodeMessageTemplate };
export {
  rootNodeDomainTemplate,
  worldAxesNodeDomainTemplate,
} from "../apps/core/sceneModel.ts";

export interface SceneTreeActions {
  addSceneNode: (message: SceneNodeMessage) => void;
  removeSceneNode: (name: string) => void;
  updateSceneNodeProps: (name: string, updates: Record<string, unknown>) => void;
  resetScene: () => void;
  updateNodeDomainState: (
    name: string,
    attributes: SceneNodeDomainStatePatch,
  ) => void;
  updateNodeRuntimeState: (
    name: string,
    attributes: SceneNodeRuntimeStatePatch,
  ) => void;
  /** Apply batched message-handler updates with explicit layer ownership. */
  applyNodePatchesBulk: (
    updates: Record<string, SceneNodeLayeredPatch>,
  ) => void;
  computeEffectiveVisibility: (name: string) => void;
}

export interface SceneTreeStore {
  domainState: SceneDomainTreeState;
  projectionState: SceneProjectionTreeState;
  runtimeState: SceneRuntimeTreeState;
  actions: SceneTreeActions;
}

export function createSceneTreeStore(
  nodeRefFromName: { [name: string]: undefined | THREE.Object3D },
): SceneTreeStore {
  const [domainState, setDomainState] = createStore<SceneDomainTreeState>(
    createInitialSceneDomainState(),
  );
  const [projectionState, setProjectionState] = createStore<
    SceneProjectionTreeState
  >(
    createInitialSceneProjectionState(),
  );
  const [runtimeState, setRuntimeState] = createStore<SceneRuntimeTreeState>(
    createInitialSceneRuntimeState(),
  );

  function applyLayeredNodePatchesBulk(
    updates: Record<string, SceneNodeLayeredPatch>,
  ): void {
    const nodeNames = Object.keys(updates);
    if (nodeNames.length === 0) return;

    const filteredUpdates: Record<string, SceneNodeLayeredPatch> = {};
    const filteredNames: string[] = [];
    const nodesNeedingVisibilityUpdate: string[] = [];

    for (const name of nodeNames) {
      const domainNode = domainState[name];
      const projectionNode = projectionState[name];
      const runtimeNode = runtimeState[name];

      if (!domainNode || !projectionNode || !runtimeNode) {
        logger.debug(
          LogCategory.SCENE,
          `Bulk update: skipping non-existent node ${name}`,
        );
        continue;
      }

      const patch = updates[name];
      if (
        hasSceneNodeLayeredPatchChanges(
          domainNode,
          projectionNode,
          runtimeNode,
          patch,
        )
      ) {
        filteredUpdates[name] = patch;
        filteredNames.push(name);
        if (isSceneLayeredVisibilityPatch(patch)) {
          nodesNeedingVisibilityUpdate.push(name);
        }
      }
    }

    if (filteredNames.length === 0) return;

    const visibilityRoots = collectSceneVisibilityRoots(
      nodesNeedingVisibilityUpdate,
    );

    batch(() => {
      setDomainState(
        produce((s) => {
          for (const name of filteredNames) {
            const patch = filteredUpdates[name].domain;
            if (!patch || !s[name]) continue;
            Object.assign(s[name], patch);
          }
        }),
      );

      setRuntimeState(
        produce((s) => {
          for (const name of filteredNames) {
            const patch = filteredUpdates[name].runtime;
            if (!patch || !s[name]) continue;
            Object.assign(s[name], patch);
          }
        }),
      );

      setProjectionState(
        produce((s) => {
          for (const name of filteredNames) {
            const patch = filteredUpdates[name].projection;
            if (!patch || !s[name]) continue;
            Object.assign(s[name], patch);
          }

          for (const rootName of visibilityRoots) {
            applySceneVisibilityToSubtree(domainState, s, rootName);
          }
        }),
      );
    });
  }

  const actions: SceneTreeActions = {
    addSceneNode: (message) => {
      const hadExistingNode = domainState[message.name] !== undefined;
      const { domain, projection, runtime } = createSceneNodeLayers(message, {
        domain: domainState[message.name],
        projection: projectionState[message.name],
        runtime: runtimeState[message.name],
      });
      const parentName = message.name.split("/").slice(0, -1).join("/");

      batch(() => {
        setDomainState(
          produce((s) => {
            s[message.name] = domain;
          }),
        );

        setRuntimeState(
          produce((s) => {
            s[message.name] = runtime;
          }),
        );

        setProjectionState(
          produce((s) => {
            s[message.name] = projection;
            const parentNode = s[parentName];
            if (parentNode && !parentNode.children.includes(message.name)) {
              parentNode.children.push(message.name);
            }
          }),
        );
      });

      if (hadExistingNode) {
        delete nodeRefFromName[message.name];
      }
    },

    removeSceneNode: (name) => {
      const removeNames: string[] = [];

      function findChildrenRecursive(nodeName: string) {
        removeNames.push(nodeName);
        const node = projectionState[nodeName];
        if (node) {
          node.children.forEach(findChildrenRecursive);
        }
      }

      findChildrenRecursive(name);
      const parentName = name.split("/").slice(0, -1).join("/");

      batch(() => {
        setDomainState(
          produce((s) => {
            removeNames.forEach((removeName) => {
              delete s[removeName];
            });
          }),
        );

        setRuntimeState(
          produce((s) => {
            removeNames.forEach((removeName) => {
              delete s[removeName];
            });
          }),
        );

        setProjectionState(
          produce((s) => {
            removeNames.forEach((removeName) => {
              delete s[removeName];
            });

            const parentNode = s[parentName];
            if (parentNode) {
              parentNode.children = parentNode.children.filter((childName) =>
                childName !== name
              );
            }
          }),
        );
      });

      removeNames.forEach((removeName) => {
        delete nodeRefFromName[removeName];
      });
    },

    updateSceneNodeProps: (name, updates) => {
      const node = domainState[name];
      if (node === undefined) {
        logger.error(
          LogCategory.SCENE,
          `Attempted to update props of non-existent node ${name}`,
          updates,
        );
        return;
      }

      batch(() => {
        setDomainState(
          produce((s) => {
            const currentMessage = s[name]?.message;
            if (!currentMessage || !s[name]) return;
            s[name]!.message = mergeSceneNodeMessageProps(
              currentMessage,
              updates,
            );
          }),
        );

        setRuntimeState(
          produce((s) => {
            if (!s[name]) return;
            s[name]!.messageVersion = (s[name]!.messageVersion ?? 0) + 1;
          }),
        );
      });
    },

    resetScene: () => {
      batch(() => {
        setDomainState(reconcile(createInitialSceneDomainState()));
        setProjectionState(reconcile(createInitialSceneProjectionState()));
        setRuntimeState(reconcile(createInitialSceneRuntimeState()));
      });
    },

    updateNodeDomainState: (name, attributes) => {
      const domainNode = domainState[name];
      const projectionNode = projectionState[name];
      const runtimeNode = runtimeState[name];

      if (
        domainNode === undefined || projectionNode === undefined ||
        runtimeNode === undefined
      ) {
        logger.debug(
          LogCategory.SCENE,
          `Attempted to update attributes of non-existent node ${name}`,
          attributes,
        );
        return;
      }

      if (
        !hasSceneNodeLayeredPatchChanges(
          domainNode,
          projectionNode,
          runtimeNode,
          { domain: attributes },
        )
      ) {
        return;
      }

      applyLayeredNodePatchesBulk({
        [name]: { domain: attributes },
      });
    },

    updateNodeRuntimeState: (name, attributes) => {
      const domainNode = domainState[name];
      const projectionNode = projectionState[name];
      const runtimeNode = runtimeState[name];

      if (
        domainNode === undefined || projectionNode === undefined ||
        runtimeNode === undefined
      ) {
        logger.debug(
          LogCategory.SCENE,
          `Attempted to update runtime state of non-existent node ${name}`,
          attributes,
        );
        return;
      }

      if (
        !hasSceneNodeLayeredPatchChanges(
          domainNode,
          projectionNode,
          runtimeNode,
          { runtime: attributes },
        )
      ) {
        return;
      }

      applyLayeredNodePatchesBulk({
        [name]: { runtime: attributes },
      });
    },

    applyNodePatchesBulk: (updates) => {
      applyLayeredNodePatchesBulk(updates);
    },

    computeEffectiveVisibility: (name) => {
      if (!projectionState[name]) return;

      setProjectionState(
        produce((s) => {
          applySceneVisibilityToSubtree(domainState, s, name);
        }),
      );
    },
  };

  return { domainState, projectionState, runtimeState, actions };
}
