import type * as THREE from "three";
import type { TransformControls } from "three-stdlib";

/**
 * The TransformControls in three-stdlib declares almost every field as
 * `private` in its `.d.ts`, even though they are read/written at runtime
 * by upstream consumers (mode, space, dragging, the inner gizmo, showX/Y/Z,
 * and the inherited EventDispatcher methods).
 *
 * This shape exposes the slice of TransformControls we actually touch so
 * we can cast `controls as unknown as TransformControlsInternal` once at
 * the call site and remove dozens of `as any` accesses. The structural
 * `addEventListener`/`removeEventListener` is needed because three-stdlib
 * does not propagate the typed EventDispatcher event-map for these events.
 */
export interface TransformControlsInternal {
  mode: "translate" | "rotate" | "scale";
  space: "world" | "local";
  dragging: boolean;
  axis: string | null;
  worldPositionStart: THREE.Vector3;
  onPointerUp: (event: PointerEvent) => void;
  onPointerMove: (event: PointerEvent) => void;
  showX: boolean;
  showY: boolean;
  showZ: boolean;
  /** The inner `TransformControlsGizmo` Object3D. */
  gizmo: THREE.Object3D & {
    mode: "translate" | "rotate" | "scale";
    gizmo: Record<TransformControlsInternal["mode"], THREE.Object3D>;
    helper: Record<TransformControlsInternal["mode"], THREE.Object3D>;
    updateMatrixWorld: (force?: boolean) => void;
  };
  /** Inherited from Object3D / EventDispatcher; force a typed signature. */
  updateMatrixWorld: (force?: boolean) => void;
  addEventListener: (type: string, listener: (event: unknown) => void) => void;
  removeEventListener: (
    type: string,
    listener: (event: unknown) => void,
  ) => void;
}

/**
 * Typed accessor that widens a `TransformControls` instance to the
 * subset of its private surface we rely on. Equivalent to the old
 * `controls as any` pattern but with a single, documented cast.
 */
export function asTransformControlsInternal(
  controls: TransformControls,
): TransformControlsInternal {
  return controls as unknown as TransformControlsInternal;
}
