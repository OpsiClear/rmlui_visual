import { createEffect, on, onCleanup } from "solid-js";
import * as THREE from "three";
import { TransformControls } from "three-stdlib";
import { asTransformControlsInternal } from "../gizmoTypes.ts";

import { computeT_threeworld_world } from "../../SolidWorldTransformUtils.ts";
import type {
  BatchedCameraFrustumsMessage,
  CameraFrustumMessage,
} from "../../WebsocketMessages.ts";
import {
  readInstancePosition,
  readInstanceQuaternion,
  transformToWorldSpace,
} from "../../utils/batchedTransforms.ts";
import { useFrame } from "../../three/useFrame.ts";
import {
  cleanupGizmoControls,
  installTransformControlsHoverBridge,
} from "../gizmoUtils.ts";
import {
  type FactoryContext,
  type ObjectFactoryResult,
  readFactoryInteractionMutable,
  readFactoryViewportMutable,
  rgbToInt,
} from "./factoryUtils.ts";

let sharedFallbackRenderer: THREE.WebGLRenderer | null = null;
let sharedFallbackRefCount = 0;

function acquireFallbackRenderer(): THREE.WebGLRenderer {
  if (!sharedFallbackRenderer) {
    const canvas = document.createElement("canvas");
    sharedFallbackRenderer = new THREE.WebGLRenderer({ canvas });
  }
  sharedFallbackRefCount++;
  return sharedFallbackRenderer;
}

function releaseFallbackRenderer(): void {
  sharedFallbackRefCount = Math.max(0, sharedFallbackRefCount - 1);
  if (sharedFallbackRefCount === 0 && sharedFallbackRenderer) {
    sharedFallbackRenderer.dispose();
    sharedFallbackRenderer = null;
  }
}

export interface BatchedFrustumViewportResources {
  camera: THREE.Camera;
  canvas: HTMLCanvasElement;
  scene: THREE.Scene;
}

export type BatchedFrustumHoverMutable = Pick<
  NonNullable<FactoryContext["viewer"]>["interaction"],
  "transformControlsHovered" | "hoveredNodeName" | "hoveredInstanceId"
>;

export type BatchedFrustumCameraControl = NonNullable<
  FactoryContext["viewer"]
>["viewport"]["cameraControl"];

export function readBatchedFrustumViewportResources(
  viewer: NonNullable<FactoryContext["viewer"]>,
): BatchedFrustumViewportResources | null {
  const viewport = readFactoryViewportMutable(viewer);
  const camera = viewport.camera;
  const canvas = viewport.canvas;
  const scene = viewport.scene;

  if (!camera || !canvas || !scene) {
    return null;
  }

  return { camera, canvas, scene };
}

export function sameBatchedFrustumViewportResources(
  left: BatchedFrustumViewportResources | null,
  right: BatchedFrustumViewportResources | null,
): boolean {
  return left?.camera === right?.camera &&
    left?.canvas === right?.canvas &&
    left?.scene === right?.scene;
}

export function readBatchedFrustumPreferredRenderer(
  viewer: NonNullable<FactoryContext["viewer"]>,
  contextRenderer?: THREE.WebGLRenderer,
): THREE.WebGLRenderer | null {
  return readFactoryViewportMutable(viewer).gl ?? contextRenderer ?? null;
}

export function readBatchedFrustumCameraControl(
  viewer: NonNullable<FactoryContext["viewer"]>,
): BatchedFrustumCameraControl {
  return readFactoryViewportMutable(viewer).cameraControl;
}

export function readBatchedFrustumHoverMutable(
  viewer: NonNullable<FactoryContext["viewer"]>,
): BatchedFrustumHoverMutable {
  return readFactoryInteractionMutable(viewer);
}

export function shouldRebuildBatchedFrustumsForRenderer(params: {
  currentRenderer: THREE.WebGLRenderer | null;
  desiredRenderer: THREE.WebGLRenderer | null;
  usingFallbackRenderer: boolean;
}): boolean {
  if (!params.desiredRenderer) {
    return false;
  }
  return params.currentRenderer !== params.desiredRenderer ||
    params.usingFallbackRenderer;
}

export function createCameraFrustum(
  _message: CameraFrustumMessage,
): ObjectFactoryResult {
  const group = new THREE.Group();

  return {
    makeObject: () => group,
    setupImperative: (
      _container: THREE.Object3D,
      getProps: () => CameraFrustumMessage["props"] | undefined,
    ) => {
      let cancelled = false;
      let lines: THREE.LineSegments | null = null;
      let lineGeometry: THREE.BufferGeometry | null = null;
      let lineMaterial: THREE.LineBasicMaterial | null = null;
      let imageTexture: THREE.Texture | null = null;
      let imagePlane: THREE.Mesh | null = null;
      let planeGeometry: THREE.PlaneGeometry | null = null;
      let planeMaterial: THREE.MeshBasicMaterial | null = null;

      function buildFrustum(props: CameraFrustumMessage["props"]) {
        if (lines) group.remove(lines);
        lineGeometry?.dispose();
        lineMaterial?.dispose();
        if (imagePlane) group.remove(imagePlane);
        imageTexture?.dispose();
        planeGeometry?.dispose();
        planeMaterial?.dispose();
        imageTexture = null;
        imagePlane = null;
        planeGeometry = null;
        planeMaterial = null;

        let y = Math.tan(props.fov / 2.0);
        let x = y * props.aspect;
        let z = 1.0;

        const volumeScale = Math.cbrt((x * y * z) / 3.0);
        x = (x / volumeScale) * props.scale;
        y = (y / volumeScale) * props.scale;
        z = (z / volumeScale) * props.scale;

        const hasImage = props._image_data !== null;
        const imageAtFar = props.image_position === "far";
        const upIndicatorEnd = hasImage && imageAtFar ? -y : -0.9 * y;

        const positions = new Float32Array([
          -x,
          -y,
          z,
          x,
          -y,
          z,
          x,
          -y,
          z,
          x,
          y,
          z,
          x,
          y,
          z,
          -x,
          y,
          z,
          -x,
          y,
          z,
          -x,
          -y,
          z,
          -x,
          -y,
          z,
          0,
          0,
          0,
          x,
          -y,
          z,
          0,
          0,
          0,
          -x,
          y,
          z,
          0,
          0,
          0,
          x,
          y,
          z,
          0,
          0,
          0,
          0,
          -1.2 * y,
          z,
          0,
          upIndicatorEnd,
          z,
        ]);

        lineGeometry = new THREE.BufferGeometry();
        lineGeometry.setAttribute(
          "position",
          new THREE.BufferAttribute(positions, 3),
        );
        lineMaterial = new THREE.LineBasicMaterial({
          color: rgbToInt(props.color),
          linewidth: props.line_width,
        });
        lines = new THREE.LineSegments(lineGeometry, lineMaterial);
        group.add(lines);

        if (props._image_data !== null) {
          const imageUrl = URL.createObjectURL(
            new Blob([props._image_data], {
              type: "image/" + props._format,
            }),
          );

          const loader = new THREE.TextureLoader();
          loader.load(
            imageUrl,
            (texture) => {
              URL.revokeObjectURL(imageUrl);
              if (cancelled) {
                texture.dispose();
                return;
              }

              imageTexture = texture;
              planeGeometry = new THREE.PlaneGeometry(2 * x, 2 * y);
              planeMaterial = new THREE.MeshBasicMaterial({
                map: texture,
                side: THREE.FrontSide,
                transparent: props._format === "png",
              });

              imagePlane = new THREE.Mesh(planeGeometry, planeMaterial);
              if (props.image_position === "far") {
                imagePlane.position.set(0, 0, z);
              } else {
                imagePlane.position.set(0, 0, 0);
              }
              imagePlane.rotation.set(Math.PI, 0, 0);
              group.add(imagePlane);
            },
            undefined,
            (error) => {
              console.error("[SceneTree] Failed to load frustum image:", error);
              URL.revokeObjectURL(imageUrl);
            },
          );
        }
      }

      createEffect(() => {
        const props = getProps();
        if (!props) return;
        buildFrustum(props);
      });

      onCleanup(() => {
        cancelled = true;
        lineGeometry?.dispose();
        lineMaterial?.dispose();
        imageTexture?.dispose();
        planeGeometry?.dispose();
        planeMaterial?.dispose();
      });
    },
  };
}

export function createBatchedCameraFrustums(
  message: BatchedCameraFrustumsMessage,
  context: FactoryContext,
): ObjectFactoryResult {
  const viewer = context.viewer;

  return {
    makeObject: () => {
      const container = new THREE.Group();
      container.name = "batched_camera_frustums_container";
      return container;
    },
    setupImperative: (
      container: THREE.Object3D,
      getProps: () => BatchedCameraFrustumsMessage["props"] | undefined,
    ) => {
      if (!viewer) return;
      let disposed = false;
      const sendMessage = context.sendMessage;
      const hoverMutable = readBatchedFrustumHoverMutable(viewer);
      let moduleRef: typeof import("../BatchedCameraFrustums.tsx") | null =
        null;
      let currentResult: {
        group: THREE.Group;
        cleanup: () => void;
        hitMesh: import("@three.ez/instanced-mesh").InstancedMesh2 | null;
        instanceMapping: Map<
          number,
          import("../BatchedCameraFrustums.tsx").FrustumInstanceMapping
        >;
      } | null = null;
      let usingFallbackRenderer = false;
      let currentFrustumRenderer: THREE.WebGLRenderer | null = null;

      let instanceControls: InstanceType<typeof TransformControls> | null =
        null;
      let instanceProxy: THREE.Group | null = null;
      let currentGizmoUuid: string | null = null;
      let gizmoPendingUpdate = false;
      let gizmoRafId: number | null = null;
      let currentGizmoInstanceIndex: number | null = null;
      let instanceDragging = false;
      let cleanupInstanceHoverBridge: (() => void) | null = null;
      let instanceDraggingChanged: (event: unknown) => void = () => {};
      let instanceChange: () => void = () => {};
      let desiredGizmoState: {
        instanceIndex: number;
        gizmoScale: number;
        depthTest: boolean;
        opacity: number;
        mode: "translate" | "rotate" | "scale";
        space: "world" | "local";
        gizmoUuid: string;
      } | null = null;
      let boundGizmoResources: BatchedFrustumViewportResources | null = null;
      let warnedMissingGizmoResources = false;

      let lastHighlightedInstanceIndex: number | null = null;
      let originalHighlightColor: [number, number, number] | null = null;
      const HIGHLIGHT_COLOR: [number, number, number] = [1.0, 1.0, 0.0];

      let gizmoSelectedInstanceIndex: number | null = null;
      let gizmoOriginalColor: [number, number, number] | null = null;
      const GIZMO_SELECTED_COLOR: [number, number, number] = [0.3, 1.0, 0.3];

      const getCameraControl = () => readBatchedFrustumCameraControl(viewer);

      const teardownInstanceGizmo = (restoreCameraControl: boolean) => {
        const resources = boundGizmoResources;
        if (gizmoRafId !== null) {
          cancelAnimationFrame(gizmoRafId);
          gizmoRafId = null;
          gizmoPendingUpdate = false;
        }

        if (restoreCameraControl) {
          const cameraControl = getCameraControl();
          if (cameraControl) cameraControl.enabled = true;
        }

        if (cleanupInstanceHoverBridge) {
          cleanupInstanceHoverBridge();
          cleanupInstanceHoverBridge = null;
        } else {
          hoverMutable.transformControlsHovered = false;
        }

        if (instanceControls) {
          const internal = asTransformControlsInternal(instanceControls);
          internal.removeEventListener(
            "dragging-changed",
            instanceDraggingChanged,
          );
          internal.removeEventListener(
            "change",
            instanceChange,
          );
          if (resources) {
            cleanupGizmoControls(instanceControls, resources.scene);
          } else {
            instanceControls.detach();
            instanceControls.dispose();
          }
          if (instanceProxy && resources) {
            resources.scene.remove(instanceProxy);
          }
          instanceControls = null;
          instanceProxy = null;
        }

        instanceDragging = false;
        boundGizmoResources = null;
      };

      const getInstancePosition = (index: number): THREE.Vector3 | null => {
        const props = getProps();
        if (!props) return null;
        return readInstancePosition(props.batched_positions, index);
      };

      const getInstanceQuaternion = (
        index: number,
      ): THREE.Quaternion | null => {
        const props = getProps();
        if (!props) return null;
        return readInstanceQuaternion(props.batched_wxyzs, index);
      };

      const setupInstanceGizmo = (
        instanceIndex: number,
        gizmoScale: number,
        _depthTest: boolean,
        _opacity: number,
        mode: "translate" | "rotate" | "scale",
        space: "world" | "local",
        gizmoUuid: string,
      ) => {
        const resources = readBatchedFrustumViewportResources(viewer);
        if (!resources) {
          if (!warnedMissingGizmoResources) {
            warnedMissingGizmoResources = true;
            console.warn(
              "[BatchedFrustums] Cannot create gizmo: missing camera/canvas/scene",
            );
          }
          return;
        }
        warnedMissingGizmoResources = false;

        const resourcesChanged = !sameBatchedFrustumViewportResources(
          resources,
          boundGizmoResources,
        );

        if (
          instanceControls &&
          (currentGizmoInstanceIndex !== instanceIndex || resourcesChanged)
        ) {
          teardownInstanceGizmo(instanceDragging);
        }

        const { camera, canvas, scene } = resources;

        if (disposed) return;

        const viserPosition = getInstancePosition(instanceIndex);
        const viserQuaternion = getInstanceQuaternion(instanceIndex);
        if (!viserPosition || !viserQuaternion) {
          console.warn(
            "[BatchedFrustums] Cannot get instance transform:",
            instanceIndex,
          );
          return;
        }

        const { worldPosition, worldQuaternion } = transformToWorldSpace(
          container,
          viserPosition,
          viserQuaternion,
        );

        if (!instanceControls) {
          boundGizmoResources = resources;
          instanceProxy = new THREE.Group();
          instanceProxy.position.copy(worldPosition);
          instanceProxy.quaternion.copy(worldQuaternion);
          scene.add(instanceProxy);

          const controls = new TransformControls(camera, canvas);
          controls.attach(instanceProxy);
          controls.setSize(gizmoScale);
          const internal = asTransformControlsInternal(controls);
          internal.mode = mode;
          internal.space = mode === "scale" ? "local" : space;
          scene.add(controls);
          instanceControls = controls;
          cleanupInstanceHoverBridge = installTransformControlsHoverBridge(
            canvas,
            controls,
            hoverMutable,
          );

          instanceDraggingChanged = (event: unknown) => {
            const { value } = event as { value: boolean };
            const cameraControl = getCameraControl();
            const wasDragging = instanceDragging;
            instanceDragging = value;

            if (value && !wasDragging) {
              if (cameraControl) cameraControl.enabled = false;
              if (currentGizmoUuid && currentGizmoInstanceIndex !== null) {
                sendMessage({
                  type: "InstanceGizmoDragStartMessage",
                  name: message.name,
                  gizmo_uuid: currentGizmoUuid,
                  instance_index: currentGizmoInstanceIndex,
                });
              }
            } else if (!value && wasDragging) {
              if (cameraControl) {
                cameraControl.enabled = true;
              }
              hoverMutable.transformControlsHovered = false;
              if (gizmoRafId !== null) {
                cancelAnimationFrame(gizmoRafId);
                gizmoRafId = null;
                gizmoPendingUpdate = false;
              }
              if (currentGizmoUuid && currentGizmoInstanceIndex !== null) {
                sendMessage({
                  type: "InstanceGizmoDragEndMessage",
                  name: message.name,
                  gizmo_uuid: currentGizmoUuid,
                  instance_index: currentGizmoInstanceIndex,
                  final_scale: [1, 1, 1] as [number, number, number],
                });
              }
            }
          };

          instanceChange = () => {
            if (!internal.dragging || !instanceProxy) return;
            if (!currentGizmoUuid) return;

            instanceProxy.updateMatrixWorld(true);
            const threePos = new THREE.Vector3();
            const threeQuat = new THREE.Quaternion();
            instanceProxy.getWorldPosition(threePos);
            instanceProxy.getWorldQuaternion(threeQuat);

            const T_threeworld_world = computeT_threeworld_world(viewer);
            const T_world_threeworld = T_threeworld_world.clone().invert();
            const viserPos = threePos.applyMatrix4(T_world_threeworld);
            const invRootQuat = new THREE.Quaternion()
              .setFromRotationMatrix(T_world_threeworld);
            const viserQuat = threeQuat.premultiply(invRootQuat);

            if (
              currentResult?.instanceMapping &&
              moduleRef &&
              currentGizmoInstanceIndex !== null
            ) {
              moduleRef.updateSingleInstanceTransform(
                currentResult.instanceMapping,
                currentGizmoInstanceIndex,
                viserPos.toArray() as [number, number, number],
                [viserQuat.w, viserQuat.x, viserQuat.y, viserQuat.z] as [
                  number,
                  number,
                  number,
                  number,
                ],
              );
            }

            if (gizmoPendingUpdate) return;
            gizmoPendingUpdate = true;
            const gizmoUuid = currentGizmoUuid;
            const gizmoInstanceIndex = currentGizmoInstanceIndex ??
              instanceIndex;
            gizmoRafId = requestAnimationFrame(() => {
              gizmoPendingUpdate = false;
              sendMessage({
                type: "InstanceGizmoUpdateMessage",
                name: message.name,
                gizmo_uuid: gizmoUuid,
                instance_index: gizmoInstanceIndex,
                wxyz: [
                  viserQuat.w,
                  viserQuat.x,
                  viserQuat.y,
                  viserQuat.z,
                ] as [number, number, number, number],
                position: viserPos.toArray() as [number, number, number],
                scale: [1, 1, 1] as [number, number, number],
              });
            });
          };

          internal.addEventListener(
            "dragging-changed",
            instanceDraggingChanged,
          );
          internal.addEventListener("change", instanceChange);
        } else {
          boundGizmoResources = resources;
          if (instanceProxy) {
            instanceProxy.position.copy(worldPosition);
            instanceProxy.quaternion.copy(worldQuaternion);
          }
          const internal = asTransformControlsInternal(instanceControls);
          internal.mode = mode;
          internal.space = mode === "scale" ? "local" : space;
          instanceControls.setSize(gizmoScale);
        }

        currentGizmoUuid = gizmoUuid;
        currentGizmoInstanceIndex = instanceIndex;

        if (currentResult?.instanceMapping && moduleRef) {
          if (
            gizmoSelectedInstanceIndex !== null &&
            gizmoSelectedInstanceIndex !== instanceIndex &&
            gizmoOriginalColor !== null
          ) {
            moduleRef.updateSingleInstanceColor(
              currentResult.instanceMapping,
              gizmoSelectedInstanceIndex,
              gizmoOriginalColor,
            );
          }

          if (
            lastHighlightedInstanceIndex !== null &&
            originalHighlightColor !== null
          ) {
            moduleRef.updateSingleInstanceColor(
              currentResult.instanceMapping,
              lastHighlightedInstanceIndex,
              originalHighlightColor,
            );
            lastHighlightedInstanceIndex = null;
            originalHighlightColor = null;
          }

          if (gizmoSelectedInstanceIndex !== instanceIndex) {
            gizmoOriginalColor = moduleRef.updateSingleInstanceColor(
              currentResult.instanceMapping,
              instanceIndex,
              GIZMO_SELECTED_COLOR,
            );
            gizmoSelectedInstanceIndex = instanceIndex;
          }
        }
      };

      const hideInstanceGizmo = () => {
        teardownInstanceGizmo(instanceDragging);

        if (
          currentResult?.instanceMapping &&
          moduleRef &&
          gizmoSelectedInstanceIndex !== null
        ) {
          if (gizmoOriginalColor !== null) {
            moduleRef.updateSingleInstanceColor(
              currentResult.instanceMapping,
              gizmoSelectedInstanceIndex,
              gizmoOriginalColor,
            );
          }
          gizmoSelectedInstanceIndex = null;
          gizmoOriginalColor = null;
        }

        currentGizmoUuid = null;
        currentGizmoInstanceIndex = null;
      };

      import("../BatchedCameraFrustums.tsx").then((module) => {
        if (disposed) return;
        moduleRef = module;
        const props = getProps();
        if (props) {
          createFrustums(props);
        }
      });

      const getRenderer = () => {
        const preferredRenderer = readBatchedFrustumPreferredRenderer(
          viewer,
          context.gl,
        );
        if (preferredRenderer) {
          if (usingFallbackRenderer) {
            releaseFallbackRenderer();
            usingFallbackRenderer = false;
          }
          return preferredRenderer;
        }
        if (!usingFallbackRenderer) {
          usingFallbackRenderer = true;
          acquireFallbackRenderer();
        }
        return sharedFallbackRenderer!;
      };

      const createFrustums = (props: BatchedCameraFrustumsMessage["props"]) => {
        if (!moduleRef || disposed) return;

        if (currentResult) {
          container.remove(currentResult.group);
          currentResult.cleanup();
          currentResult = null;
        }

        lastHighlightedInstanceIndex = null;
        originalHighlightColor = null;

        const result = moduleRef.createBatchedCameraFrustums(
          props,
          getRenderer(),
        );
        container.add(result.group);
        currentResult = result;
        currentFrustumRenderer = readBatchedFrustumPreferredRenderer(
          viewer,
          context.gl,
        ) ?? sharedFallbackRenderer;

        if (
          gizmoSelectedInstanceIndex !== null &&
          currentGizmoInstanceIndex !== null
        ) {
          gizmoOriginalColor = moduleRef.updateSingleInstanceColor(
            result.instanceMapping,
            currentGizmoInstanceIndex,
            GIZMO_SELECTED_COLOR,
          );
          gizmoSelectedInstanceIndex = currentGizmoInstanceIndex;
        }
      };

      const getMessageVersion = () =>
        viewer.sceneTreeStore.runtimeState[message.name]?.messageVersion ?? 0;
      createEffect(
        on(getMessageVersion, () => {
          const props = getProps();
          if (!props || !moduleRef) return;

          if (currentResult?.hitMesh) {
            moduleRef.updateHitMeshPositions(
              currentResult.hitMesh,
              props.batched_positions,
            );
          }

          if (instanceDragging) return;
          createFrustums(props);
        }),
      );

      createEffect(() => {
        const node = viewer.sceneTreeStore.domainState[message.name];
        const gizmoState = node?.instanceGizmo;

        if (gizmoState?.enabled) {
          desiredGizmoState = {
            instanceIndex: gizmoState.instanceIndex,
            gizmoScale: gizmoState.scale,
            depthTest: gizmoState.depthTest,
            opacity: gizmoState.opacity,
            mode: gizmoState.mode,
            space: gizmoState.space,
            gizmoUuid: gizmoState.gizmoUuid,
          };
          setupInstanceGizmo(
            desiredGizmoState.instanceIndex,
            desiredGizmoState.gizmoScale,
            desiredGizmoState.depthTest,
            desiredGizmoState.opacity,
            desiredGizmoState.mode,
            desiredGizmoState.space,
            desiredGizmoState.gizmoUuid,
          );
        } else {
          desiredGizmoState = null;
          hideInstanceGizmo();
        }
      });

      useFrame(() => {
        if (desiredGizmoState) {
          const resources = readBatchedFrustumViewportResources(viewer);
          if (!resources) {
            if (instanceControls) {
              teardownInstanceGizmo(instanceDragging);
            }
          } else if (
            !instanceControls ||
            !sameBatchedFrustumViewportResources(resources, boundGizmoResources)
          ) {
            setupInstanceGizmo(
              desiredGizmoState.instanceIndex,
              desiredGizmoState.gizmoScale,
              desiredGizmoState.depthTest,
              desiredGizmoState.opacity,
              desiredGizmoState.mode,
              desiredGizmoState.space,
              desiredGizmoState.gizmoUuid,
            );
          }
        }

        const desiredRenderer = readBatchedFrustumPreferredRenderer(
          viewer,
          context.gl,
        );
        if (
          currentResult &&
          moduleRef &&
          !instanceDragging &&
          shouldRebuildBatchedFrustumsForRenderer({
            currentRenderer: currentFrustumRenderer,
            desiredRenderer,
            usingFallbackRenderer,
          })
        ) {
          const props = getProps();
          if (props) {
            createFrustums(props);
          }
        }

        if (!currentResult?.instanceMapping || !moduleRef) return;

        if (
          !hoverMutable.hoveredNodeName &&
          lastHighlightedInstanceIndex === null
        ) return;
        const isHovered = hoverMutable.hoveredNodeName === message.name;
        const hoveredInstanceId = hoverMutable.hoveredInstanceId;

        const shouldHighlight = isHovered &&
          hoveredInstanceId !== null &&
          hoveredInstanceId !== undefined &&
          hoveredInstanceId >= 0 &&
          hoveredInstanceId !== gizmoSelectedInstanceIndex;

        if (
          lastHighlightedInstanceIndex !== null &&
          (lastHighlightedInstanceIndex !== hoveredInstanceId ||
            !shouldHighlight)
        ) {
          if (originalHighlightColor) {
            moduleRef.updateSingleInstanceColor(
              currentResult.instanceMapping,
              lastHighlightedInstanceIndex,
              originalHighlightColor,
            );
          }
          lastHighlightedInstanceIndex = null;
          originalHighlightColor = null;
        }

        if (
          shouldHighlight &&
          hoveredInstanceId !== lastHighlightedInstanceIndex
        ) {
          originalHighlightColor = moduleRef.updateSingleInstanceColor(
            currentResult.instanceMapping,
            hoveredInstanceId,
            HIGHLIGHT_COLOR,
          );
          lastHighlightedInstanceIndex = hoveredInstanceId;
        }
      });

      onCleanup(() => {
        disposed = true;
        desiredGizmoState = null;

        if (currentResult) {
          currentResult.cleanup();
          currentResult = null;
        }
        currentFrustumRenderer = null;
        if (usingFallbackRenderer) {
          releaseFallbackRenderer();
          usingFallbackRenderer = false;
        }
        teardownInstanceGizmo(instanceDragging);
      });
    },
    cleanup: () => {
      // Main cleanup happens inside setupImperative.
    },
    computeClickInstanceIndexFromInstanceId: (instanceId) => instanceId ?? null,
  };
}
