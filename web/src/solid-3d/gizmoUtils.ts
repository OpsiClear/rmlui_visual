/**
 * Shared utilities for TransformControls gizmo setup/teardown patterns.
 *
 * These extract the common boilerplate that is duplicated across:
 * - TransformControlsMessage.setupImperative
 * - PivotControlsMessage.setupImperative
 * - SceneNodeThreeObject unified gizmo effect
 * - BatchedCameraFrustums instance gizmo
 *
 * Each gizmo composes these utilities with its own specific behavior.
 */

import * as THREE from "three";
import type { TransformControls } from "three-stdlib";
import {
  computeT_threeworld_world,
  type WorldTransformViewerContext,
} from "../SolidWorldTransformUtils.ts";
import type { ViewerInteractionMutable } from "../context/viewerMutable.ts";

/**
 * three-stdlib's `TransformControls` extends `Object3D` but exposes runtime
 * state (mode/space/dragging/axis) and an event-dispatcher API
 * (addEventListener/removeEventListener) that the `.d.ts` keeps `private` or
 * does not declare. We model the bits we touch as a structural view so the
 * call sites stay typed without falling back to `any`.
 */
export type TransformControlsMode = "translate" | "rotate" | "scale";
export type TransformControlsSpace = "world" | "local";
export type TransformControlsAxis =
  | "X"
  | "Y"
  | "Z"
  | "E"
  | "XY"
  | "YZ"
  | "XZ"
  | "XYZ"
  | "XYZE"
  | null;

export interface TransformControlsRuntime {
  mode: TransformControlsMode;
  space: TransformControlsSpace;
  dragging: boolean;
  axis: TransformControlsAxis;
  addEventListener<E extends { value: unknown } | object>(
    type: string,
    listener: (event: E) => void,
  ): void;
  removeEventListener<E extends { value: unknown } | object>(
    type: string,
    listener: (event: E) => void,
  ): void;
}

/**
 * Cast a `TransformControls` instance to its runtime view. Centralised here
 * so individual call sites do not need their own ad-hoc `as any` casts.
 */
export function asTransformControlsRuntime(
  controls: TransformControls,
): TransformControlsRuntime {
  return controls as unknown as TransformControlsRuntime;
}

// Re-usable temporaries for coordinate conversion (avoid per-frame allocation)
const _pos = new THREE.Vector3();
const _quat = new THREE.Quaternion();
const _invQuat = new THREE.Quaternion();

/**
 * Create a RAF-throttled callback that skips if a previous frame is still pending.
 * Returns { trigger, cancel } where trigger() is called on every change event
 * and cancel() should be called in cleanup.
 */
export function createRafThrottledCallback(
  fn: () => void,
): { trigger: () => void; cancel: () => void } {
  let rafId: number | null = null;
  let pending = false;

  return {
    trigger: () => {
      if (pending) return;
      pending = true;
      rafId = requestAnimationFrame(() => {
        pending = false;
        fn();
      });
    },
    cancel: () => {
      if (rafId !== null) {
        cancelAnimationFrame(rafId);
        rafId = null;
      }
      pending = false;
    },
  };
}

/**
 * Convert a Three.js world-space position and quaternion to viser coordinates.
 * This is the shared coordinate conversion pattern used by TransformControls,
 * PivotControls, and InstanceGizmo.
 *
 * @param obj - Object3D whose world transform to read (calls updateMatrixWorld)
 * @param viewer - The viewer context value (for computeT_threeworld_world)
 * @returns { position, wxyz } in viser coordinates
 */
export function worldToViserCoords(
  obj: THREE.Object3D,
  viewer: WorldTransformViewerContext,
): {
  position: [number, number, number];
  wxyz: [number, number, number, number];
} {
  obj.updateMatrixWorld(true);
  obj.getWorldPosition(_pos);
  obj.getWorldQuaternion(_quat);

  const T_threeworld_world = computeT_threeworld_world(viewer);
  const T_world_threeworld = T_threeworld_world.clone().invert();

  _pos.applyMatrix4(T_world_threeworld);
  _invQuat.setFromRotationMatrix(T_world_threeworld);
  _quat.premultiply(_invQuat);

  return {
    position: [_pos.x, _pos.y, _pos.z],
    wxyz: [_quat.w, _quat.x, _quat.y, _quat.z],
  };
}

/**
 * Options for setupGizmoDragHandlers.
 */
/**
 * Minimal shape of the camera-control object we touch in gizmo drag handlers.
 * We avoid pulling in the full `camera-controls` type here because not every
 * gizmo composer routes through the same controller.
 */
export interface GizmoCameraControl {
  enabled: boolean;
}

export interface GizmoDragHandlerOptions {
  controls: TransformControls;
  getCameraControl: () => GizmoCameraControl | null;
  onDragStart?: () => void;
  onDragEnd?: () => void;
  /** Reset transformControlsHovered on drag end (default: false) */
  resetHoveredOnEnd?: boolean;
  viewerMutable?: Pick<ViewerInteractionMutable, "transformControlsHovered">;
}

/**
 * Install the standard dragging-changed handler with transition guard.
 * Disables camera controls on drag start, re-enables on drag end.
 * Returns { isDragging, cleanup }.
 */
export function setupGizmoDragHandlers(opts: GizmoDragHandlerOptions): {
  isDragging: () => boolean;
  cleanup: () => void;
} {
  let dragging = false;

  const handleDraggingChanged = (event: { value: boolean }) => {
    const cameraControl = opts.getCameraControl();
    const wasDragging = dragging;
    dragging = event.value;

    if (event.value && !wasDragging) {
      if (cameraControl) cameraControl.enabled = false;
      opts.onDragStart?.();
    } else if (!event.value && wasDragging) {
      if (cameraControl) cameraControl.enabled = true;
      if (opts.resetHoveredOnEnd && opts.viewerMutable) {
        opts.viewerMutable.transformControlsHovered = false;
      }
      opts.onDragEnd?.();
    }
  };

  (opts.controls as any).addEventListener(
    "dragging-changed",
    handleDraggingChanged,
  );

  return {
    isDragging: () => dragging,
    cleanup: () => {
      if (dragging) {
        const cameraControl = opts.getCameraControl();
        if (cameraControl) cameraControl.enabled = true;
      }
      (opts.controls as any).removeEventListener(
        "dragging-changed",
        handleDraggingChanged,
      );
    },
  };
}

/**
 * Install pointer event listeners that track whether the TransformControls
 * gizmo is being hovered. This coordinates with CameraControls to prevent
 * camera orbit when the user is interacting with a gizmo.
 *
 * Returns a cleanup function that removes all listeners.
 */
export function installTransformControlsHoverBridge(
  canvas: HTMLCanvasElement,
  controls: TransformControls,
  viewerMutable: Pick<ViewerInteractionMutable, "transformControlsHovered">,
): () => void {
  const syncHovered = () => {
    viewerMutable.transformControlsHovered = (controls as any).axis !== null;
  };

  const clearHovered = () => {
    if (!(controls as any).dragging) {
      viewerMutable.transformControlsHovered = false;
    }
  };

  canvas.addEventListener("pointermove", syncHovered);
  canvas.addEventListener("pointerdown", syncHovered, true);
  canvas.addEventListener("pointerleave", clearHovered);
  globalThis.addEventListener("pointercancel", clearHovered);
  globalThis.addEventListener("blur", clearHovered);

  return () => {
    canvas.removeEventListener("pointermove", syncHovered);
    canvas.removeEventListener("pointerdown", syncHovered, true);
    canvas.removeEventListener("pointerleave", clearHovered);
    globalThis.removeEventListener("pointercancel", clearHovered);
    globalThis.removeEventListener("blur", clearHovered);
    viewerMutable.transformControlsHovered = false;
  };
}

/**
 * Standard TransformControls cleanup sequence.
 * Detaches, removes from scene, and disposes.
 */
export function cleanupGizmoControls(
  controls: TransformControls,
  scene: THREE.Scene,
): void {
  controls.detach();
  scene.remove(controls);
  controls.dispose();
}
