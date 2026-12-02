import type { Accessor } from "solid-js";
import * as THREE from "three";

import type { SceneNodeDomainState } from "../apps/core/sceneModel.ts";
import type { ViewerInteractionMutable } from "../context/ViewerContext.tsx";
import type { SceneTreeStore } from "../stores/sceneTreeStore.ts";
import { useFrame } from "../three/useFrame.ts";

export interface SceneNodeHoverState {
  state: {
    current: {
      isHovered: boolean;
      instanceId: number | null;
    };
  };
  clickable: boolean;
}

export interface SceneNodeVisibilityState {
  overrideVisibility?: boolean;
  visibility?: boolean;
}

export function getSceneNodeVisible(
  domainNode: SceneNodeVisibilityState,
): boolean {
  return domainNode.overrideVisibility ?? domainNode.visibility ?? true;
}

export function shouldSkipSceneNodeFrameUpdate(params: {
  needsPoseUpdate: boolean;
  isHovered: boolean;
  prevIsHovered: boolean;
  visible: boolean;
  prevVisible: boolean;
  clickable: boolean;
  prevClickable: boolean;
  instanceId: number | null;
  prevInstanceId: number | null;
}): boolean {
  return !params.needsPoseUpdate &&
    params.isHovered === params.prevIsHovered &&
    params.visible === params.prevVisible &&
    params.clickable === params.prevClickable &&
    params.instanceId === params.prevInstanceId;
}

export function shouldApplySceneNodeQuaternion(
  messageType: string | undefined,
): boolean {
  return messageType !== "LabelMessage";
}

export interface SceneNodeFrameLifecycleHooks {
  useFrame: typeof useFrame;
}

const defaultSceneNodeFrameLifecycleHooks: SceneNodeFrameLifecycleHooks = {
  useFrame,
};

type SceneNodeFrameInteractionMutable = Pick<
  ViewerInteractionMutable,
  "hoveredNodeName" | "hoveredInstanceId"
>;

export function setupSceneNodeFrameLifecycle(params: {
  name: string;
  store: SceneTreeStore;
  containerGroup: Accessor<THREE.Group | null>;
  interaction: SceneNodeFrameInteractionMutable;
  hoverState: SceneNodeHoverState;
}, hooks: SceneNodeFrameLifecycleHooks = defaultSceneNodeFrameLifecycleHooks) {
  let prevVisible = true;
  let prevIsHovered = false;
  let prevClickable = false;
  let prevInstanceId: number | null = null;

  hooks.useFrame(() => {
    const domainNode = params.store.domainState[params.name];
    const runtimeNode = params.store.runtimeState[params.name];
    const group = params.containerGroup();
    if (!group || !domainNode || !runtimeNode) return;

    const interaction = params.interaction;
    const needsPoseUpdate = runtimeNode.poseUpdateState === "needsUpdate";
    const isHovered = interaction.hoveredNodeName === params.name;
    const visible = getSceneNodeVisible(domainNode);
    const clickable = domainNode.clickable;
    const instanceId = isHovered ? interaction.hoveredInstanceId : null;

    if (
      shouldSkipSceneNodeFrameUpdate({
        needsPoseUpdate,
        isHovered,
        prevIsHovered,
        visible,
        prevVisible,
        clickable,
        prevClickable,
        instanceId,
        prevInstanceId,
      })
    ) {
      return;
    }

    if (visible !== prevVisible) {
      group.visible = visible;
      prevVisible = visible;
    }

    if (needsPoseUpdate) {
      params.store.actions.updateNodeRuntimeState(params.name, {
        poseUpdateState: "updated",
      });

      if (shouldApplySceneNodeQuaternion(domainNode.message?.type)) {
        const wxyz = domainNode.wxyz ?? [1, 0, 0, 0];
        group.quaternion.set(wxyz[1], wxyz[2], wxyz[3], wxyz[0]);
      }

      const position = domainNode.position ?? [0, 0, 0];
      group.position.set(position[0], position[1], position[2]);
      group.updateMatrixWorld(true);
    }

    params.hoverState.clickable = clickable;
    params.hoverState.state.current.isHovered = isHovered;
    params.hoverState.state.current.instanceId = instanceId;
    prevIsHovered = isHovered;
    prevClickable = clickable;
    prevInstanceId = instanceId;
  }, -1000);
}
