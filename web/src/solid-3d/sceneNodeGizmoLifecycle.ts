import { type Accessor, createEffect, createSignal, onCleanup } from "solid-js";
import * as THREE from "three";
import { TransformControls } from "three-stdlib";
import { asTransformControlsInternal } from "./gizmoTypes.ts";

import type { ViewerMutable } from "../context/viewerMutable.ts";
import type { SceneTreeStore } from "../stores/sceneTreeStore.ts";
import type { ThreeState } from "../three/ThreeContext.tsx";
import type { Message } from "../WebsocketMessages.ts";
import {
  cleanupGizmoControls,
  createRafThrottledCallback,
  installTransformControlsHoverBridge,
  setupGizmoDragHandlers,
} from "./gizmoUtils.ts";
import { syncTransformControlsVisibility } from "./transformControlsVisibility.ts";

export function getSceneNodeGizmoSpace(
  mode: "translate" | "rotate" | "scale",
  space: "world" | "local",
): "world" | "local" {
  return mode === "scale" ? "local" : space;
}

export function shouldSetupSceneNodeGizmoControls(params: {
  hasGroup: boolean;
  hasCamera: boolean;
  hasScene: boolean;
  hasDomElement: boolean;
  isGizmoDragging: boolean;
  gizmoEnabled: boolean | undefined;
}): boolean {
  return params.hasGroup &&
    params.hasCamera &&
    params.hasScene &&
    params.hasDomElement &&
    !params.isGizmoDragging &&
    !!params.gizmoEnabled;
}

type SceneNodeGizmoRuntime = Pick<
  ViewerMutable,
  "interaction" | "viewport"
>;

export interface SceneNodeGizmoLifecycleHooks {
  createEffect: typeof createEffect;
  createSignal: typeof createSignal;
  onCleanup: typeof onCleanup;
}

const defaultSceneNodeGizmoLifecycleHooks: SceneNodeGizmoLifecycleHooks = {
  createEffect,
  createSignal,
  onCleanup,
};

export function setupSceneNodeGizmoLifecycle(params: {
  name: string;
  store: SceneTreeStore;
  containerGroup: Accessor<THREE.Group | null>;
  three: ThreeState;
  runtime: SceneNodeGizmoRuntime;
  sendMessage: (message: Message) => void;
}, hooks: SceneNodeGizmoLifecycleHooks = defaultSceneNodeGizmoLifecycleHooks) {
  let isGizmoDragging = false;
  const [dragEndRevision, setDragEndRevision] = hooks.createSignal(0);

  hooks.createEffect(() => {
    dragEndRevision();

    const gizmoState = params.store.domainState[params.name]?.gizmo;
    const group = params.containerGroup();
    const { camera, scene, gl: { domElement } } = params.three;

    if (
      !shouldSetupSceneNodeGizmoControls({
        hasGroup: !!group,
        hasCamera: !!camera,
        hasScene: !!scene,
        hasDomElement: !!domElement,
        isGizmoDragging,
        gizmoEnabled: gizmoState?.enabled,
      })
    ) {
      return;
    }

    const activeGroup = group!;
    const activeCamera = camera!;
    const activeScene = scene!;
    const activeDomElement = domElement!;
    const activeGizmoState = gizmoState!;

    const controls = new TransformControls(activeCamera, activeDomElement);
    controls.attach(activeGroup);
    activeScene.add(controls);

    controls.setMode(activeGizmoState.mode);
    controls.setSpace(
      getSceneNodeGizmoSpace(activeGizmoState.mode, activeGizmoState.space),
    );
    controls.setSize(activeGizmoState.scale);

    const runtime = params.runtime;
    const interaction = runtime.interaction;
    const cleanupHoverBridge = installTransformControlsHoverBridge(
      activeDomElement,
      controls,
      interaction,
    );
    const getCameraControl = () => runtime.viewport.cameraControl;

    const dragHandlers = setupGizmoDragHandlers({
      controls,
      getCameraControl,
      resetHoveredOnEnd: true,
      viewerMutable: interaction,
      onDragStart: () => {
        isGizmoDragging = true;
        params.sendMessage({
          type: "SceneNodeGizmoDragStartMessage",
          name: params.name,
        });
      },
      onDragEnd: () => {
        isGizmoDragging = false;
        params.sendMessage({
          type: "SceneNodeGizmoDragEndMessage",
          name: params.name,
        });
        setDragEndRevision((value) => value + 1);
      },
    });

    const throttledChange = createRafThrottledCallback(() => {
      const pos = activeGroup.position;
      const quat = activeGroup.quaternion;
      params.sendMessage({
        type: "SceneNodeGizmoUpdateMessage",
        name: params.name,
        wxyz: [quat.w, quat.x, quat.y, quat.z],
        position: [pos.x, pos.y, pos.z],
      });
    });

    const handleChange = () => {
      if (!dragHandlers.isDragging()) return;
      throttledChange.trigger();
    };
    const internal = asTransformControlsInternal(controls);
    internal.addEventListener("change", handleChange);

    hooks.createEffect(() => {
      const currentNode = params.store.domainState[params.name];
      const isVisible = currentNode?.overrideVisibility ??
        currentNode?.visibility ?? true;
      syncTransformControlsVisibility(controls, isVisible);
    });

    hooks.onCleanup(() => {
      throttledChange.cancel();
      dragHandlers.cleanup();
      cleanupHoverBridge();
      internal.removeEventListener("change", handleChange);
      isGizmoDragging = false;
      cleanupGizmoControls(controls, activeScene);
    });
  });
}
