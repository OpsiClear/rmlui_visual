/**
 * Typed metadata interfaces for the pivot/transform gizmo subsystem.
 *
 * The PivotControls and gizmoFactories modules previously decorated raw
 * `THREE.Group` / `THREE.Object3D` instances with ad-hoc properties via
 * `(obj as any).foo = bar`. This module replaces those casts with
 * subclassed groups, a typed accessor for the third-party TransformControls
 * private API, and a WeakMap for cases where we cannot control construction
 * (e.g. wrappers created upstream by SceneNodeThreeObject).
 *
 * Patterns used:
 * 1. Subclass `THREE.Group` for pivot control sub-elements (arrows, rotators,
 *    sliders) — fields are typed and visible to the IDE.
 * 2. `TransformControlsInternal` — a structural-typing helper that exposes
 *    the private fields/methods of `three-stdlib`'s `TransformControls` that
 *    we rely on. The library declares these as `private` even though they
 *    are runtime-public, so we widen them through this typed interface
 *    instead of `as any`.
 * 3. WeakMap-attached metadata for objects we did not construct (the
 *    container wrapper supplied by SceneNodeThreeObject).
 */

import * as THREE from "three";
import type { Line2, LineMaterial } from "three-stdlib";
import type { TransformControls } from "three-stdlib";

/** Marker used to identify which axis a gizmo sub-element belongs to. */
export type PivotAxis = 0 | 1 | 2;

/** Marker used to identify the role of a pivot gizmo sub-element. */
export type PivotComponentKind = "arrow" | "slider" | "rotator";

/**
 * Group used for the arrow translation handle along a single axis.
 * Each arrow has a cone mesh (the head), a fat line, and an invisible
 * cylinder hitbox.
 */
export class PivotArrowGroup extends THREE.Group {
  pivotAxis!: PivotAxis;
  pivotComponent: "arrow" = "arrow";
  coneMesh!: THREE.Mesh<THREE.ConeGeometry, THREE.MeshBasicMaterial>;
  lineMesh!: Line2;
  baseColor!: number;
}

/**
 * Group used for a quarter-arc rotation handle around a single axis.
 * Holds the visible arc (Line2) and an invisible tube hitbox.
 */
export class PivotRotatorGroup extends THREE.Group {
  pivotAxis!: PivotAxis;
  pivotComponent: "rotator" = "rotator";
  lineMesh!: Line2;
  baseColor!: number;
  dir1!: THREE.Vector3;
  dir2!: THREE.Vector3;
}

/**
 * Group used for a translation handle on a coordinate plane (XY, XZ, YZ).
 * Holds the plane mesh, an outline line, and the basis directions used
 * by the drag handler.
 */
export class PivotSliderGroup extends THREE.Group {
  pivotAxis!: PivotAxis;
  pivotComponent: "slider" = "slider";
  planeMesh!: THREE.Mesh<THREE.PlaneGeometry, THREE.MeshBasicMaterial>;
  lineMesh!: Line2;
  baseColor!: number;
  dir1!: THREE.Vector3;
  dir2!: THREE.Vector3;
}

/** Any of the three pivot sub-element group types. */
export type PivotComponentGroup =
  | PivotArrowGroup
  | PivotRotatorGroup
  | PivotSliderGroup;

/**
 * Type guard: returns true when `obj` is one of the pivot sub-element groups.
 * Useful when walking up the scene graph during raycasting hover/click.
 */
export function isPivotComponentGroup(
  obj: THREE.Object3D | null,
): obj is PivotComponentGroup {
  return (
    obj instanceof PivotArrowGroup ||
    obj instanceof PivotRotatorGroup ||
    obj instanceof PivotSliderGroup
  );
}

/**
 * Walk up the scene graph from `obj` to the first ancestor that is a pivot
 * component group, or `null` if no such ancestor exists. This mirrors the
 * previous `while (obj && !(obj as any).pivotComponent) obj = obj.parent`
 * loop but with type-safety.
 */
export function findPivotComponentAncestor(
  obj: THREE.Object3D | null,
): PivotComponentGroup | null {
  let cursor: THREE.Object3D | null = obj;
  while (cursor && !isPivotComponentGroup(cursor)) {
    cursor = cursor.parent;
  }
  return cursor;
}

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
  showX: boolean;
  showY: boolean;
  showZ: boolean;
  /** The inner `TransformControlsGizmo` Object3D. */
  gizmo: THREE.Object3D & {
    mode: "translate" | "rotate" | "scale";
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

/**
 * Metadata pinned to a wrapper `Object3D` that owns an active
 * TransformControls instance. We use a WeakMap because the wrapper is
 * constructed by SceneNodeThreeObject, not by us, so we cannot subclass it.
 */
const transformControlsByObject = new WeakMap<
  THREE.Object3D,
  TransformControls
>();

/** Pin the active TransformControls instance to a wrapper / container. */
export function setAttachedTransformControls(
  obj: THREE.Object3D,
  controls: TransformControls,
): void {
  transformControlsByObject.set(obj, controls);
}

/** Read back the active TransformControls instance for a wrapper, if any. */
export function getAttachedTransformControls(
  obj: THREE.Object3D,
): TransformControls | undefined {
  return transformControlsByObject.get(obj);
}

/**
 * Clear the pinned TransformControls only when `expected` is the currently
 * pinned instance. Mirrors the previous "only delete if it still points to
 * me" guard so a stale teardown does not wipe out a freshly-installed
 * controls instance.
 */
export function clearAttachedTransformControlsIf(
  obj: THREE.Object3D,
  expected: TransformControls,
): void {
  if (transformControlsByObject.get(obj) === expected) {
    transformControlsByObject.delete(obj);
  }
}

/**
 * Re-export the LineMaterial type so PivotControls can use it for color
 * updates without re-importing from three-stdlib at every site.
 */
export type { Line2, LineMaterial };
