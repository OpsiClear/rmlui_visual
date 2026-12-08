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
import { asTransformControlsInternal } from "./gizmoTypes.ts";
import type { ViewerInteractionMutable } from "../../session/viewerMutable.ts";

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
  const internal = asTransformControlsInternal(opts.controls);
  let dragging = false;

  const handleDraggingChanged = (event: unknown) => {
    const { value } = event as { value: boolean };
    const cameraControl = opts.getCameraControl();
    const wasDragging = dragging;
    dragging = value;

    if (value && !wasDragging) {
      if (cameraControl) cameraControl.enabled = false;
      opts.onDragStart?.();
    } else if (!value && wasDragging) {
      if (cameraControl) cameraControl.enabled = true;
      if (opts.resetHoveredOnEnd && opts.viewerMutable) {
        opts.viewerMutable.transformControlsHovered = false;
      }
      opts.onDragEnd?.();
    }
  };

  internal.addEventListener(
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
      internal.removeEventListener(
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
  const internal = asTransformControlsInternal(controls);
  const syncHovered = () => {
    viewerMutable.transformControlsHovered = internal.axis !== null;
  };

  const clearHovered = () => {
    if (!internal.dragging) {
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
