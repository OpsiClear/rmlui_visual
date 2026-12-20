import * as THREE from "three";
import { SPATIAL_SCENE_TYPES } from "../../protocol/generated/sceneTypes.ts";
import type { DocumentStore } from "../../protocol/documentStore.ts";
import type { ViewerContextValue } from "../../session/ViewerContext.tsx";
import { hasOpenKeyboardDialog } from "../../utils/keyboardEventUtils.ts";
import { onEditorWindow } from "../../workbench/editorDocuments.ts";
import {
  type DocumentTransformValue,
  localTransformMatrix,
  type ProjectedDocumentObject,
} from "../scene/documentSceneProjection.ts";
import type { Layer1ObjectEntry } from "./layer1/renderers.ts";
import { viewportWorldPerPixel } from "./viewportCamera.ts";

const DRAG_SLOP_PX = 3;

type Projection = ReadonlyMap<string, ProjectedDocumentObject>;
type SelectionViewer = Pick<ViewerContextValue,
  "documentStore" | "workbenchStore" | "layer1Sender" | "layer1SessionActive" |
  "mutable" | "boxSelectArmed" | "setBoxSelectArmed">;

interface SelectionSurface {
  viewer: SelectionViewer;
  canvas: HTMLCanvasElement;
  camera: THREE.PerspectiveCamera;
  group: THREE.Group;
  projection: () => Projection;
  entries: ReadonlyMap<string, Layer1ObjectEntry>;
  setMoving: (active: boolean) => void;
  nextGesture: () => number;
  commit: (id: string, transform: DocumentTransformValue, gesture: number) => void;
}

function select(viewer: SelectionViewer, hits: string[], mode: "replace" | "add" | "toggle") {
  const store = viewer.documentStore;
  const current = store.selectedObjectIds();
  const primary = store.selectedObjectId();
  let ids = hits;
  let next = hits.at(-1) ?? null;
  if (mode !== "replace") {
    if (!hits.length) return;
    // Like Selection::add_all, keep untouched members first and make the last hit primary.
    const picked = new Set(hits);
    ids = current.filter((id) => !picked.has(id));
    if (mode === "toggle" && current.includes(hits[0])) {
      next = primary === hits[0] ? ids.at(-1) ?? null : primary;
    } else {
      for (const id of hits) ids.push(id);
    }
  }
  if (next === primary && current.length === ids.length && current.every((id, i) => id === ids[i])) return;
  store.setSelection(next, ids);
  viewer.layer1Sender.updateSelection(next ?? "", ids);
}

function inBox(
  items: Projection,
  camera: THREE.PerspectiveCamera,
  rect: DOMRect,
  left: number,
  top: number,
  width: number,
  height: number,
) {
  const hits: string[] = [];
  const point = new THREE.Vector3();
  camera.updateMatrixWorld();
  for (const item of items.values()) {
    if (!item.visible || item.type.startsWith("light_")) continue;
    point.setFromMatrixPosition(item.worldMatrix).applyMatrix4(camera.matrixWorldInverse);
    if (-point.z < camera.near || -point.z > camera.far) continue;
    point.applyMatrix4(camera.projectionMatrix);
    const x = (1 + point.x) * rect.width / 2;
    const y = (1 - point.y) * rect.height / 2;
    if (x >= left && x < left + width && y >= top && y < top + height) hits.push(item.id);
  }
  return hits;
}

// Groups have a transform but no renderer entry. Reuse the projected parent whenever possible.
function parentWorld(store: DocumentStore, items: Projection, id: string): THREE.Matrix4 | null {
  const item = items.get(id);
  if (item) return item.parentWorldMatrix;
  const parent = store.objects()[id].parent;
  if (!parent) return null;
  const projected = items.get(parent);
  if (projected) return projected.worldMatrix;
  const local = localTransformMatrix(store.evaluatedProperty(parent, "transform"));
  const world = parentWorld(store, items, parent);
  return world ? local.premultiply(world) : local;
}

interface SelectionMove {
  valid(): boolean;
  preview(): void;
  move(dx: number, dy: number): void;
  finish(commit: boolean): void;
}

function beginMove(surface: SelectionSurface, height: number): SelectionMove | undefined {
  const { camera, projection, entries, viewer: { documentStore: store } } = surface;
  const objects = store.objects();
  const selected = store.selectedObjectIds();
  const primary = store.selectedObjectId();
  const spatial = new Set<string>();
  let reference: string | undefined;
  for (const id of selected) {
    if (!SPATIAL_SCENE_TYPES.has(objects[id]?.type)) continue;
    spatial.add(id);
    reference = id;
  }
  if (primary && spatial.has(primary)) reference = primary;
  if (!reference || height <= 0) return;
  const frame = projection();
  const origin = frame.get(reference)?.worldMatrix ?? localTransformMatrix(
    store.evaluatedProperty(reference, "transform"),
  );
  const point = new THREE.Vector3().setFromMatrixPosition(origin);
  if (!frame.has(reference)) {
    const parent = parentWorld(store, frame, reference);
    if (parent) point.applyMatrix4(parent);
  }
  camera.updateMatrixWorld();
  const depth = Math.max(camera.near, -point.applyMatrix4(camera.matrixWorldInverse).z);
  const units = viewportWorldPerPixel(camera, depth, height);
  const right = new THREE.Vector3().setFromMatrixColumn(camera.matrixWorld, 0).multiplyScalar(units);
  const down = new THREE.Vector3().setFromMatrixColumn(camera.matrixWorld, 1).multiplyScalar(-units);
  const roots: string[] = [];
  const affected: string[] = [];
  function include(id: string) {
    if (entries.has(id)) affected.push(id);
    for (const child of objects[id].children) include(child);
  }
  // The renderer is flat, so descendants preview the same world delta, but only their ancestor commits it.
  for (const id of spatial) {
    let parent = objects[id].parent;
    while (parent && !spatial.has(parent)) parent = objects[parent].parent;
    if (parent) continue;
    const basis = parentWorld(store, frame, id);
    if (basis && Math.abs(basis.determinant()) <= 1e-12) continue;
    roots.push(id);
    include(id);
  }
  if (!roots.length) return;
  const delta = new THREE.Vector3();
  function preview() {
    const items = projection();
    for (const id of affected) {
      const item = items.get(id);
      const entry = entries.get(id);
      if (!item || !entry) continue;
      const matrix = entry.object.matrix.copy(item.worldMatrix);
      matrix.elements[12] += delta.x;
      matrix.elements[13] += delta.y;
      matrix.elements[14] += delta.z;
      entry.object.matrixWorldNeedsUpdate = true;
    }
  }
  function valid() {
    const current = store.selectedObjectIds();
    return store.objects() === objects && primary === store.selectedObjectId() &&
      current.length === selected.length && selected.every((id, index) => current[index] === id);
  }
  return {
    valid,
    preview,
    move(dx: number, dy: number) {
      delta.copy(right).multiplyScalar(dx).addScaledVector(down, dy);
      preview();
    },
    finish(commit: boolean) {
      if (commit && valid() && delta.lengthSq()) {
        const gesture = surface.nextGesture();
        const items = projection();
        for (const id of roots) {
          // Animation can advance during a drag. Use the displayed pose and parent basis at release.
          const value = store.evaluatedProperty(id, "transform");
          if (value !== undefined && (!value || typeof value !== "object" || Array.isArray(value) || value.$type !== "transform")) continue;
          const local = delta.clone();
          const basis = parentWorld(store, items, id);
          if (basis) {
            const linear = new THREE.Matrix3().setFromMatrix4(basis);
            if (Math.abs(linear.determinant()) <= 1e-12) continue;
            local.applyMatrix3(linear.invert());
          }
          if (value) {
            local.x += value.translation[0];
            local.y += value.translation[1];
            local.z += value.translation[2];
          }
          surface.commit(id, {
            translation: [local.x, local.y, local.z],
            rotation: value?.rotation ?? [0, 0, 0],
            scale: value?.scale ?? [1, 1, 1],
          }, gesture);
        }
      }
      delta.set(0, 0, 0);
      preview();
    },
  };
}

export function bindViewportSelection(surface: SelectionSurface) {
  const { viewer, canvas, group, camera, projection } = surface;
  const { interaction, viewport } = viewer.mutable;
  const container = canvas.parentElement!;
  const raycaster = new THREE.Raycaster();
  const ndc = new THREE.Vector2();
  let press: {
    pointer: number; x: number; y: number; ctrl: boolean; shift: boolean; box: boolean; dragged: boolean;
  } | undefined;
  let marquee: HTMLDivElement | undefined;
  let move: SelectionMove | undefined;

  function finish(commit: boolean) {
    const start = press;
    press = undefined;
    if (start && (start.box || start.ctrl)) {
      if (canvas.hasPointerCapture?.(start.pointer)) canvas.releasePointerCapture(start.pointer);
      interaction.scenePointerInfo.enabled = false;
    }
    marquee?.remove();
    marquee = undefined;
    if (move) {
      move.finish(commit);
      move = undefined;
      surface.setMoving(false);
    }
  }
  function cancel() {
    finish(false);
    viewer.setBoxSelectArmed(false);
  }
  function interrupted(event: PointerEvent) {
    if (press?.pointer === event.pointerId) cancel();
  }
  function escape(event: KeyboardEvent) {
    if (event.key !== "Escape" || event.defaultPrevented || event.isComposing ||
      (!viewer.boxSelectArmed() && !press?.ctrl) || viewer.workbenchStore.quickPick() ||
      viewer.workbenchStore.dialog()?.open || hasOpenKeyboardDialog(canvas.ownerDocument)) return;
    event.preventDefault();
    event.stopPropagation();
    cancel();
  }
  function down(event: PointerEvent) {
    if (event.button !== 0 || press || !viewer.layer1SessionActive() || event.defaultPrevented ||
      interaction.scenePointerInfo.enabled || viewport.cameraControl?.enabled === false) return;
    const ctrl = event.ctrlKey || event.metaKey;
    const box = viewer.boxSelectArmed();
    press = {
      pointer: event.pointerId, x: event.clientX, y: event.clientY, ctrl, shift: event.shiftKey, box, dragged: false,
    };
    if (!box && !ctrl) return;
    // Three's pointer handlers do not check defaultPrevented. Only these two gestures own the press.
    event.preventDefault();
    event.stopImmediatePropagation();
    container.focus({ preventScroll: true });
    interaction.scenePointerInfo.enabled = true;
    canvas.setPointerCapture?.(event.pointerId);
  }
  function drag(event: PointerEvent, ending: boolean) {
    const start = press;
    if (!start || start.pointer !== event.pointerId) return;
    const dx = event.clientX - start.x;
    const dy = event.clientY - start.y;
    if (!start.dragged) {
      if (Math.hypot(dx, dy) <= DRAG_SLOP_PX) return;
      start.dragged = true;
      if (start.box) {
        marquee = canvas.ownerDocument.createElement("div");
        marquee.className = "viewport-marquee";
        marquee.setAttribute("aria-hidden", "true");
        container.append(marquee);
      } else if (start.ctrl) {
        move = beginMove(surface, canvas.getBoundingClientRect().height);
        if (move) surface.setMoving(true);
      }
    }
    if (marquee) {
      const rect = canvas.getBoundingClientRect();
      const left = Math.min(start.x, event.clientX) - rect.left;
      const top = Math.min(start.y, event.clientY) - rect.top;
      const width = Math.abs(dx) + 1;
      const height = Math.abs(dy) + 1;
      if (ending) {
        select(viewer, inBox(projection(), camera, rect, left, top, width, height), start.shift ? "add" : "replace");
        viewer.setBoxSelectArmed(false);
      } else {
        marquee.style.left = `${left}px`;
        marquee.style.top = `${top}px`;
        marquee.style.width = `${width}px`;
        marquee.style.height = `${height}px`;
      }
    } else {
      move?.move(dx, dy);
    }
  }
  function motion(event: PointerEvent) {
    drag(event, false);
  }
  function up(event: PointerEvent) {
    const start = press;
    if (!start || start.pointer !== event.pointerId || event.button !== 0) return;
    if (!viewer.layer1SessionActive()) return cancel();
    drag(event, true);
    finish(true);
    if (start.dragged || interaction.cameraInteracting || viewport.cameraControl?.enabled === false ||
      (!start.ctrl && !start.box && interaction.transformControlsHovered)) return;
    const rect = canvas.getBoundingClientRect();
    if (!rect.width || !rect.height || event.clientX < rect.left || event.clientX >= rect.right ||
      event.clientY < rect.top || event.clientY >= rect.bottom) return;
    ndc.x = 2 * (start.x - rect.left) / rect.width - 1;
    ndc.y = 1 - 2 * (start.y - rect.top) / rect.height;
    group.updateWorldMatrix(true, true);
    camera.updateMatrixWorld();
    raycaster.setFromCamera(ndc, camera);
    const hit = raycaster.intersectObjects(group.children, true).find(({ object }) => {
      for (let node: THREE.Object3D | null = object; node && node !== group; node = node.parent) {
        if (!node.visible) return false;
      }
      return true;
    });
    const id = hit?.object.userData.documentObjectId;
    select(viewer, id ? [id] : [], start.ctrl ? "toggle" : start.shift ? "add" : "replace");
  }

  canvas.addEventListener("pointerdown", down, true);
  canvas.addEventListener("pointermove", motion);
  canvas.addEventListener("pointerup", up);
  canvas.addEventListener("pointercancel", interrupted);
  canvas.addEventListener("lostpointercapture", interrupted);
  container.addEventListener("keydown", escape);
  container.addEventListener("blur", cancel);
  const detach = onEditorWindow(canvas, (view) => {
    // A pending click that ends off the surface never reaches its pointerup handler.
    view.addEventListener("pointerup", interrupted);
    view.addEventListener("pointercancel", interrupted);
    view.addEventListener("blur", cancel);
    return () => {
      view.removeEventListener("pointerup", interrupted);
      view.removeEventListener("pointercancel", interrupted);
      view.removeEventListener("blur", cancel);
      cancel();
    };
  });
  return {
    refresh() {
      if (!viewer.layer1SessionActive() || (move && !move.valid())) cancel();
      else move?.preview();
    },
    dispose() {
      detach();
      canvas.removeEventListener("pointerdown", down, true);
      canvas.removeEventListener("pointermove", motion);
      canvas.removeEventListener("pointerup", up);
      canvas.removeEventListener("pointercancel", interrupted);
      canvas.removeEventListener("lostpointercapture", interrupted);
      container.removeEventListener("keydown", escape);
      container.removeEventListener("blur", cancel);
    },
  };
}
