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
import { TransformControls } from "three-stdlib";
import { createViewportStrokes } from "./viewportGuides.ts";
import { asTransformControlsInternal } from "./gizmoTypes.ts";
import type { ViewerInteractionMutable } from "../../session/viewerMutable.ts";
import { onEditorWindow } from "../../workbench/editorDocuments.ts";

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
  | "XYZX"
  | "XYZY"
  | "XYZZ"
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

// The native overlay draws all faces, then all strokes. Do not let Three's transparent
// depth sort reorder the centre grip and planes as the camera crosses an axis.
const handleOrder = ["XYZ", "XYZE", "E", "YZ", "XZ", "XY", "X", "XYZX", "Y", "XYZY", "Z", "XYZZ"];

function handleStroke(line: THREE.Line, helper: boolean) {
  const position = line.geometry.getAttribute("position");
  const vertices = new Float32Array((position.count - 1) * 14);
  let offset = 0;
  for (let end = 1; end < position.count; ++end) {
    for (let i = end - 1; i <= end; ++i) {
      vertices[offset] = position.getX(i);
      vertices[offset + 1] = position.getY(i);
      vertices[offset + 2] = position.getZ(i);
      vertices.fill(1, offset + 3, offset + 7);
      offset += 7;
    }
  }
  // Mirror the helper's negative endpoint rather than interpolating from 10^6 at the near plane.
  if (helper && line.name !== "DELTA") {
    for (let i = 0; i < 3; ++i) vertices[7 + i] = -vertices[i];
  }
  const material = line.material as THREE.LineBasicMaterial | THREE.MeshBasicMaterial;
  const stroke = createViewportStrokes(vertices, material.color);
  stroke.name = line.name;
  if (helper) Object.assign(stroke, { tag: "helper" });
  stroke.material.depthTest = false;
  stroke.material.opacity = material.opacity;
  return stroke;
}

export function createViewportTransformControls(camera: THREE.Camera, canvas: HTMLCanvasElement) {
  const controls = new TransformControls(camera, canvas);
  const { gizmo, helper } = asTransformControlsInternal(controls).gizmo;
  const viewport = { value: new THREE.Vector4() };
  const marker = new THREE.OctahedronGeometry(0.01);
  const updateViewport: THREE.Material["onBeforeRender"] = (renderer) => renderer.getCurrentViewport(viewport.value);
  const snapFace: THREE.Material["onBeforeCompile"] = (shader) => {
    shader.uniforms.handleViewport = viewport;
    shader.vertexShader = "uniform vec4 handleViewport;\n" +
      shader.vertexShader.replace("#include <project_vertex>", `
        #include <project_vertex>
        if (gl_Position.w > 0.0) {
          vec2 grid = handleViewport.zw * (0.5 * 16.0);
          gl_Position.xy = roundEven(gl_Position.xy / gl_Position.w * grid) / grid * gl_Position.w;
        }
      `);
  };
  const retiredGeometries = new Set<THREE.BufferGeometry>();
  const retiredMaterials = new Set<THREE.Material>();
  const retireMaterial = (mat: THREE.Material | THREE.Material[] | null | undefined) => {
    if (!mat) return;
    if (Array.isArray(mat)) {
      for (const m of mat) retiredMaterials.add(m);
    } else {
      retiredMaterials.add(mat);
    }
  };
  function prepare(group: THREE.Object3D, isHelper: boolean) {
    // Leave the pickers and drag plane intact: TransformControls still owns input and poses.
    for (let i = group.children.length - 1; i >= 0; --i) {
      const handle = group.children[i];
      const order = 4 + (isHelper ? handleOrder.length : handleOrder.indexOf(handle.name));
      if (handle instanceof THREE.Line) {
        retiredGeometries.add(handle.geometry);
        retireMaterial(handle.material);
        const stroke = handleStroke(handle, isHelper);
        stroke.renderOrder = order + handleOrder.length + 1;
        group.remove(handle);
        group.add(stroke);
      } else if (handle instanceof THREE.Mesh) {
        handle.renderOrder = order;
        if (isHelper) {
          retiredGeometries.add(handle.geometry);
          handle.geometry = marker;
        }
        const material = handle.material as THREE.Material;
        material.forceSinglePass = true;
        material.onBeforeRender = updateViewport;
        material.onBeforeCompile = snapFace;
      }
    }
  }
  for (const mode of ["translate", "rotate", "scale"] as const) {
    prepare(gizmo[mode], false);
    prepare(helper[mode], true);
  }
  controls.traverse((obj) => {
    if ("geometry" in obj && obj.geometry instanceof THREE.BufferGeometry) {
      retiredGeometries.delete(obj.geometry);
    }
    if ("material" in obj && obj.material) {
      const mat = obj.material as THREE.Material | THREE.Material[];
      if (Array.isArray(mat)) {
        for (const m of mat) retiredMaterials.delete(m);
      } else {
        retiredMaterials.delete(mat);
      }
    }
  });
  for (const geom of retiredGeometries) geom.dispose();
  for (const mat of retiredMaterials) mat.dispose();
  return controls;
}

/**
 * Create a RAF-throttled callback that skips if a previous frame is still pending.
 * Returns { trigger, cancel } where trigger() is called on every change event
 * and cancel() should be called in cleanup.
 */
export function createRafThrottledCallback(
  fn: () => void,
  surface: HTMLElement,
): { trigger: () => void; cancel: () => void } {
  let rafId: number | null = null;
  let view: Window;

  return {
    trigger: () => {
      if (rafId !== null) return;
      view = surface.ownerDocument.defaultView!;
      rafId = view.requestAnimationFrame(() => {
        rafId = null;
        fn();
      });
    },
    cancel: () => {
      if (rafId !== null) {
        view.cancelAnimationFrame(rafId);
        rafId = null;
      }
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
      internal.axis = null;
      viewerMutable.transformControlsHovered = false;
    }
  };

  canvas.addEventListener("pointermove", syncHovered);
  canvas.addEventListener("pointerdown", syncHovered, true);
  canvas.addEventListener("pointerleave", clearHovered);
  const detach = onEditorWindow(canvas, (view) => {
    const doc = view.document;
    // three-stdlib installs pointerup on the document once at connect time.
    doc.addEventListener("pointerup", internal.onPointerUp);
    // three-stdlib only ends a drag on pointerup; neither cancellation nor blur guarantees one.
    const interrupt = () => {
      doc.removeEventListener("pointermove", internal.onPointerMove);
      internal.dragging = false;
      clearHovered();
    };
    view.addEventListener("pointercancel", interrupt);
    view.addEventListener("blur", interrupt);
    return () => {
      doc.removeEventListener("pointerup", internal.onPointerUp);
      view.removeEventListener("pointercancel", interrupt);
      view.removeEventListener("blur", interrupt);
      interrupt();
    };
  });

  return () => {
    canvas.removeEventListener("pointermove", syncHovered);
    canvas.removeEventListener("pointerdown", syncHovered, true);
    canvas.removeEventListener("pointerleave", clearHovered);
    detach();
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
