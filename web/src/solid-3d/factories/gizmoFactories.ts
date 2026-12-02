import { createEffect, on, onCleanup, untrack } from "solid-js";
import * as THREE from "three";
import { TransformControls } from "three-stdlib";

import type {
  PivotControlsMessage,
  TransformControlsMessage,
} from "../../WebsocketMessages.ts";
import {
  cleanupGizmoControls,
  createRafThrottledCallback,
  installTransformControlsHoverBridge,
  setupGizmoDragHandlers,
  worldToViserCoords,
} from "../gizmoUtils.ts";
import {
  asTransformControlsInternal,
  clearAttachedTransformControlsIf,
  setAttachedTransformControls,
} from "../gizmoTypes.ts";
import { syncTransformControlsVisibility } from "../transformControlsVisibility.ts";
import { useFrame } from "../../three/useFrame.ts";
import {
  type FactoryContext,
  type ObjectFactoryResult,
  readFactoryInteractionMutable,
  readFactoryViewportMutable,
} from "./factoryUtils.ts";

export interface GizmoViewerResources {
  camera: THREE.Camera;
  canvas: HTMLCanvasElement;
  scene: THREE.Scene;
  wrapper: THREE.Group;
}

export type GizmoHoverMutable = Pick<
  NonNullable<FactoryContext["viewer"]>["interaction"],
  "transformControlsHovered"
>;

export type GizmoCameraControl = NonNullable<
  FactoryContext["viewer"]
>["viewport"]["cameraControl"];

export function readGizmoViewerResources(
  viewer: NonNullable<FactoryContext["viewer"]>,
  container: THREE.Object3D,
): GizmoViewerResources | null {
  const viewport = readFactoryViewportMutable(viewer);
  const camera = viewport.camera;
  const canvas = viewport.canvas;
  const scene = viewport.scene;

  if (!camera || !canvas || !scene) {
    return null;
  }

  const wrapper = container.parent as THREE.Group | null;
  if (!wrapper) {
    return null;
  }

  return { camera, canvas, scene, wrapper };
}

export function sameGizmoViewerResources(
  left: GizmoViewerResources | null,
  right: GizmoViewerResources | null,
): boolean {
  return left?.camera === right?.camera &&
    left?.canvas === right?.canvas &&
    left?.scene === right?.scene &&
    left?.wrapper === right?.wrapper;
}

export function readGizmoCameraControl(
  viewer: NonNullable<FactoryContext["viewer"]>,
): GizmoCameraControl {
  return readFactoryViewportMutable(viewer).cameraControl;
}

export function readGizmoHoverMutable(
  viewer: NonNullable<FactoryContext["viewer"]>,
): GizmoHoverMutable {
  return readFactoryInteractionMutable(viewer);
}

export function createTransformControls(
  message: TransformControlsMessage,
  context: FactoryContext,
): ObjectFactoryResult {
  const viewer = context.viewer;

  return {
    makeObject: () => {
      const container = new THREE.Group();
      container.name = `transform_controls:${message.name}`;
      return container;
    },
    setupImperative: (
      container: THREE.Object3D,
      getProps: () => TransformControlsMessage["props"] | undefined,
    ) => {
      if (!viewer) return;
      let disposed = false;
      const sendMessage = context.sendMessage;
      const hoverMutable = readGizmoHoverMutable(viewer);
      const getCameraControl = () => readGizmoCameraControl(viewer);
      let controls: TransformControls | null = null;
      let boundResources: GizmoViewerResources | null = null;
      let cleanupHoverBridge: (() => void) | null = null;
      let dragHandlers:
        | ReturnType<typeof setupGizmoDragHandlers>
        | null = null;
      let warnedMissingResources = false;
      let handleMouseDown: () => void = () => {};
      let handleMouseUp: () => void = () => {};
      let handleChange: () => void = () => {};

      const throttledChange = createRafThrottledCallback(() => {
        const wrapper = boundResources?.wrapper;
        const props = getProps();
        if (!props || !wrapper) return;

        const { position, wxyz } = worldToViserCoords(wrapper, viewer);
        wrapper.updateMatrixWorld(true);
        const worldScale = new THREE.Vector3();
        wrapper.getWorldScale(worldScale);

        if (props.translation_limits) {
          const limits = props.translation_limits;
          position[0] = Math.max(
            limits[0][0],
            Math.min(limits[0][1], position[0]),
          );
          position[1] = Math.max(
            limits[1][0],
            Math.min(limits[1][1], position[1]),
          );
          position[2] = Math.max(
            limits[2][0],
            Math.min(limits[2][1], position[2]),
          );
        }

        viewer.sceneTreeStore.actions.updateNodeDomainState(
          message.name,
          { position, wxyz },
        );

        sendMessage({
          type: "TransformControlsUpdateMessage",
          name: message.name,
          wxyz,
          position,
          scale: worldScale.toArray() as [number, number, number],
        });
      });

      const syncControlsProps = () => {
        const activeControls = controls;
        const props = getProps();
        if (!activeControls || !props) return;

        const internal = asTransformControlsInternal(activeControls);
        internal.mode = props.mode;
        internal.space = props.space;
        internal.updateMatrixWorld(true);

        const gizmo = internal.gizmo;
        if (gizmo) {
          gizmo.mode = props.mode;
          gizmo.updateMatrixWorld(true);
        }

        activeControls.setSize(props.scale);
        internal.showX = props.active_axes[0];
        internal.showY = props.active_axes[1];
        internal.showZ = props.active_axes[2];
      };

      const syncControlsVisibility = () => {
        const activeControls = controls;
        if (!activeControls) return;

        const node = viewer.sceneTreeStore.domainState[message.name];
        const isVisible = node?.overrideVisibility ?? node?.visibility ?? true;
        syncTransformControlsVisibility(activeControls, isVisible);
      };

      const teardownControls = () => {
        throttledChange.cancel();
        hoverMutable.transformControlsHovered = false;
        dragHandlers?.cleanup();
        dragHandlers = null;
        cleanupHoverBridge?.();
        cleanupHoverBridge = null;

        const activeControls = controls;
        const resources = boundResources;
        if (activeControls) {
          const internal = asTransformControlsInternal(activeControls);
          internal.removeEventListener("mouseDown", handleMouseDown);
          internal.removeEventListener("mouseUp", handleMouseUp);
          internal.removeEventListener("change", handleChange);
          clearAttachedTransformControlsIf(container, activeControls);
          if (resources?.wrapper) {
            clearAttachedTransformControlsIf(resources.wrapper, activeControls);
          }
          if (resources) {
            cleanupGizmoControls(activeControls, resources.scene);
          } else {
            activeControls.detach();
            activeControls.dispose();
          }
        }

        controls = null;
        boundResources = null;
      };

      const syncControlsRuntime = () => {
        const resources = readGizmoViewerResources(viewer, container);
        if (!resources) {
          if (controls) {
            teardownControls();
          }
          if (!warnedMissingResources) {
            warnedMissingResources = true;
            console.warn(
              "[TransformControls] Camera, canvas, scene, or wrapper not available",
            );
          }
          return;
        }

        warnedMissingResources = false;
        if (controls && sameGizmoViewerResources(resources, boundResources)) {
          return;
        }

        if (controls) {
          teardownControls();
        }
        if (disposed) return;

        boundResources = resources;
        const nextControls = new TransformControls(
          resources.camera,
          resources.canvas,
        );
        nextControls.attach(resources.wrapper);
        resources.scene.add(nextControls);
        controls = nextControls;

        setAttachedTransformControls(container, nextControls);
        setAttachedTransformControls(resources.wrapper, nextControls);

        cleanupHoverBridge = installTransformControlsHoverBridge(
          resources.canvas,
          nextControls,
          hoverMutable,
        );

        handleMouseDown = () => {
          const cameraControl = getCameraControl();
          if (cameraControl?.enabled) {
            cameraControl.enabled = false;
          }
        };
        handleMouseUp = () => {
          const cameraControl = getCameraControl();
          if (cameraControl && cameraControl.enabled !== undefined) {
            cameraControl.enabled = true;
          }
        };

        dragHandlers = setupGizmoDragHandlers({
          controls: nextControls,
          getCameraControl,
          resetHoveredOnEnd: true,
          viewerMutable: hoverMutable,
          onDragStart: () => {
            sendMessage({
              type: "TransformControlsDragStartMessage",
              name: message.name,
            });
          },
          onDragEnd: () => {
            sendMessage({
              type: "TransformControlsDragEndMessage",
              name: message.name,
            });
          },
        });

        const nextInternal = asTransformControlsInternal(nextControls);

        handleChange = () => {
          if (!nextInternal.dragging) return;
          throttledChange.trigger();
        };

        nextInternal.addEventListener("mouseDown", handleMouseDown);
        nextInternal.addEventListener("mouseUp", handleMouseUp);
        nextInternal.addEventListener("change", handleChange);

        syncControlsProps();
        syncControlsVisibility();
      };

      syncControlsRuntime();
      useFrame(() => {
        syncControlsRuntime();
      });

      createEffect(
        on(
          () => {
            const props = getProps();
            if (!props) return "";
            return `${props.mode}|${props.scale}|${
              props.active_axes.join(",")
            }|${props.space}`;
          },
          (key) => {
            if (!key) return;
            untrack(syncControlsProps);
          },
          { defer: false },
        ),
      );

      createEffect(() => {
        viewer.sceneTreeStore.domainState[message.name];
        syncControlsVisibility();
      });

      onCleanup(() => {
        disposed = true;
        teardownControls();
      });
    },
  };
}

export function createPivotControls(
  message: PivotControlsMessage,
  context: FactoryContext,
): ObjectFactoryResult {
  const viewer = context.viewer;

  return {
    makeObject: () => {
      const container = new THREE.Group();
      container.name = `pivot_controls:${message.name}`;
      return container;
    },
    setupImperative: (
      container: THREE.Object3D,
      getProps: () => PivotControlsMessage["props"] | undefined,
    ) => {
      if (!viewer) return;
      let disposed = false;
      const sendMessage = context.sendMessage;
      const hoverMutable = readGizmoHoverMutable(viewer);
      const getCameraControl = () => readGizmoCameraControl(viewer);
      let controls: TransformControls | null = null;
      let boundResources: GizmoViewerResources | null = null;
      let cleanupHoverBridge: (() => void) | null = null;
      let dragHandlers:
        | ReturnType<typeof setupGizmoDragHandlers>
        | null = null;
      let warnedMissingResources = false;
      let handleChange: () => void = () => {};

      const throttledChange = createRafThrottledCallback(() => {
        const wrapper = boundResources?.wrapper;
        if (!wrapper) return;

        const { position, wxyz } = worldToViserCoords(wrapper, viewer);

        viewer.sceneTreeStore.actions.updateNodeDomainState(
          message.name,
          { position, wxyz },
        );

        sendMessage({
          type: "PivotControlsUpdateMessage",
          name: message.name,
          wxyz,
          position,
        });
      });

      const syncControlsProps = () => {
        const activeControls = controls;
        const props = getProps();
        if (!activeControls || !props) return;

        activeControls.setSize(props.scale);
      };

      const teardownControls = () => {
        throttledChange.cancel();
        dragHandlers?.cleanup();
        dragHandlers = null;
        cleanupHoverBridge?.();
        cleanupHoverBridge = null;

        const activeControls = controls;
        const resources = boundResources;
        if (activeControls) {
          asTransformControlsInternal(activeControls).removeEventListener(
            "change",
            handleChange,
          );
          if (resources) {
            cleanupGizmoControls(activeControls, resources.scene);
          } else {
            activeControls.detach();
            activeControls.dispose();
          }
        }

        controls = null;
        boundResources = null;
      };

      const syncControlsRuntime = () => {
        const resources = readGizmoViewerResources(viewer, container);
        if (!resources) {
          if (controls) {
            teardownControls();
          }
          if (!warnedMissingResources) {
            warnedMissingResources = true;
            console.warn(
              "[PivotControls] Camera, canvas, scene, or wrapper not available",
            );
          }
          return;
        }

        warnedMissingResources = false;
        if (controls && sameGizmoViewerResources(resources, boundResources)) {
          return;
        }

        if (controls) {
          teardownControls();
        }
        if (disposed) return;

        boundResources = resources;
        const nextControls = new TransformControls(
          resources.camera,
          resources.canvas,
        );
        nextControls.attach(resources.wrapper);
        const nextInternal = asTransformControlsInternal(nextControls);
        nextInternal.mode = "translate";
        nextInternal.space = "world";
        resources.scene.add(nextControls);
        controls = nextControls;

        cleanupHoverBridge = installTransformControlsHoverBridge(
          resources.canvas,
          nextControls,
          hoverMutable,
        );

        dragHandlers = setupGizmoDragHandlers({
          controls: nextControls,
          getCameraControl,
          resetHoveredOnEnd: true,
          viewerMutable: hoverMutable,
          onDragStart: () => {
            sendMessage({
              type: "PivotControlsDragStartMessage",
              name: message.name,
            });
          },
          onDragEnd: () => {
            sendMessage({
              type: "PivotControlsDragEndMessage",
              name: message.name,
            });
          },
        });

        handleChange = () => {
          if (!nextInternal.dragging) return;
          throttledChange.trigger();
        };
        nextInternal.addEventListener("change", handleChange);

        syncControlsProps();
      };

      syncControlsRuntime();
      useFrame(() => {
        syncControlsRuntime();
      });

      createEffect(
        on(
          () => {
            const props = getProps();
            return props
              ? `${props.scale}|${props.depth_test}|${props.opacity}`
              : "";
          },
          () => {
            syncControlsProps();
          },
        ),
      );

      onCleanup(() => {
        disposed = true;
        teardownControls();
      });
    },
  };
}
