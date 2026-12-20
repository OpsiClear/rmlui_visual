import { type Component, createEffect, createMemo, createSignal, onCleanup } from "solid-js";
import * as THREE from "three";
import type { BlobCache } from "../../protocol/blobCache.ts";
import { useViewer } from "../../session/ViewerContext.tsx";
import { useThree } from "./three/index.ts";
import {
  buildLayer1TransformInvoke,
  decomposeLocalTransform,
  type DocumentTransformValue,
  type ProjectedDocumentObject,
  projectDocumentScene,
} from "../scene/documentSceneProjection.ts";
import { createLayer1ObjectEntry, type Layer1ObjectEntry } from "./layer1/renderers.ts";
import { asTransformControlsInternal } from "./gizmoTypes.ts";
import {
  cleanupGizmoControls,
  createRafThrottledCallback,
  createViewportTransformControls,
  installTransformControlsHoverBridge,
  setupGizmoDragHandlers,
} from "./gizmoUtils.ts";
import { syncTransformControlsVisibility } from "./transformControlsVisibility.ts";
import { bindViewportSelection } from "./viewportSelection.ts";

export const DocumentSceneLayer: Component = () => {
  const { camera, scene, gl } = useThree();
  const canvas = gl.domElement;
  const viewer = useViewer();
  const { documentStore: store, mutable: { interaction, viewport } } = viewer;
  const group = new THREE.Group();
  group.name = "__rmlui_layer1_document_scene__";
  scene.add(group);

  const blobCache = viewer.blobCache;

  const entries = new Map<string, Layer1ObjectEntry>();
  const renderedState = new Map<string, { item: ProjectedDocumentObject; cache: BlobCache | null }>();
  // Native drags count up from one. Keep browser IDs negative, exact in JS, and separate across clients.
  const [seed] = crypto.getRandomValues(new BigUint64Array(1));
  let gestureCounter = -(2 ** 51 + Number(seed >> 13n));
  let dragObjectId: string | undefined;
  const [moving, setMoving] = createSignal(false);
  const projection = createMemo(() => {
    const items = new Map<string, ProjectedDocumentObject>();
    if (!viewer.layer1SessionActive()) return items;
    for (const item of projectDocumentScene({
      roots: store.roots(),
      objects: store.objects(),
      evaluatedValues: store.evaluatedValues(),
      streamValues: store.streamValues(),
      selectedIds: new Set(store.selectedObjectIds()),
      primaryId: store.selectedObjectId(),
    })) items.set(item.id, item);
    return items;
  });

  function commit(objectId: string, transform: DocumentTransformValue, gesture: number) {
    const cmd = buildLayer1TransformInvoke({
      objectId, transform, gesture,
      evaluatedValues: store.evaluatedValues(),
      timeFlicks: store.timelineState()?.timeFlicks ?? store.evaluatedTimeFlicks(),
    });
    viewer.layer1Sender.invokeOperator(cmd.id, cmd.params);
  }
  const selection = bindViewportSelection({
    viewer, canvas, camera, group, projection, entries, setMoving, nextGesture: () => ++gestureCounter, commit,
  });
  createEffect(() => {
    canvas.classList.toggle("box-select", viewer.boxSelectArmed());
  });
  createEffect(() => {
    const items = projection();
    const cache = blobCache();
    for (const [id, entry] of entries) {
      if (items.get(id)?.type === entry.type) continue;
      group.remove(entry.object);
      entry.dispose();
      entries.delete(id);
      renderedState.delete(id);
    }
    for (const item of items.values()) {
      let entry = entries.get(item.id);
      if (!entry) {
        entry = createLayer1ObjectEntry(item, cache);
        group.add(entry.object);
        entries.set(item.id, entry);
        renderedState.set(item.id, { item, cache });
      } else {
        const prev = renderedState.get(item.id);
        if (!prev || prev.item !== item || prev.cache !== cache) {
          entry.update(item, cache);
          renderedState.set(item.id, { item, cache });
        }
      }
      entry.object.visible = item.visible;
      if (item.id !== dragObjectId && !entry.object.matrix.equals(item.worldMatrix)) {
        entry.object.matrix.copy(item.worldMatrix);
        entry.object.matrixWorldNeedsUpdate = true;
      }
    }
    selection.refresh();
  });

  // TransformControls raycasts even when invisible. In Select, the canvas must not have a gizmo listener.
  const manipulating = createMemo(() => viewer.layer1SessionActive() && viewer.layer1GizmoMode() !== "select" &&
    !viewer.showOrbitOriginTool() && !viewer.boxSelectArmed() && !moving());
  createEffect(() => {
    if (!manipulating()) return;
    const proxy = new THREE.Object3D();
    proxy.name = "__rmlui_layer1_gizmo_proxy__";
    const controls = createViewportTransformControls(camera, canvas);
    const internal = asTransformControlsInternal(controls);
    scene.add(proxy, controls);
    let gesture = 0;
    let parent: THREE.Matrix4 | null = null;
    let changed = false;
    function commitProxy() {
      if (!dragObjectId || !changed || !viewer.layer1SessionActive()) return;
      changed = false;
      commit(dragObjectId, decomposeLocalTransform(proxy.matrixWorld, parent), gesture);
    }
    const throttled = createRafThrottledCallback(commitProxy, canvas);
    const stopHover = installTransformControlsHoverBridge(canvas, controls, interaction);
    const handlers = setupGizmoDragHandlers({
      controls,
      getCameraControl: () => viewport.cameraControl,
      resetHoveredOnEnd: true,
      viewerMutable: interaction,
      onDragStart() {
        dragObjectId = store.selectedObjectId() ?? undefined;
        if (!dragObjectId) return;
        gesture = ++gestureCounter;
        parent = projection().get(dragObjectId)?.parentWorldMatrix ?? null;
      },
      onDragEnd() {
        throttled.cancel();
        commitProxy();
        internal.worldPositionStart.copy(proxy.position);
        dragObjectId = undefined;
        parent = null;
      },
    });
    function change() {
      if (!dragObjectId) return;
      proxy.updateMatrixWorld(true);
      const entry = entries.get(dragObjectId);
      if (entry) {
        entry.object.matrix.copy(proxy.matrixWorld);
        entry.object.matrixWorldNeedsUpdate = true;
      }
      changed = true;
      throttled.trigger();
    }
    internal.addEventListener("objectChange", change);
    let attached: string | undefined;
    createEffect(() => {
      const mode = viewer.layer1GizmoMode();
      const primary = store.selectedObjectId();
      const item = primary && projection().get(primary);
      if (mode === "select") return;
      if (handlers.isDragging()) {
        if (item && item.visible && item.id === dragObjectId) return;
        changed = false;
        internal.dragging = false;
      }
      if (!item || !item.visible) {
        controls.detach();
        syncTransformControlsVisibility(controls, false);
        interaction.transformControlsHovered = false;
        attached = undefined;
        return;
      }
      if (attached !== item.id || controls.getMode() !== mode) {
        internal.axis = null;
        interaction.transformControlsHovered = false;
        controls.setMode(mode);
        controls.setSpace(mode === "scale" ? "local" : "world");
        controls.attach(proxy);
        syncTransformControlsVisibility(controls, true);
        attached = item.id;
      }
      item.worldMatrix.decompose(proxy.position, proxy.quaternion, proxy.scale);
      // Three uses the last drag's origin for the rotation-axis helper even on hover.
      internal.worldPositionStart.copy(proxy.position);
      proxy.updateMatrixWorld(true);
    });
    onCleanup(() => {
      throttled.cancel();
      dragObjectId = undefined;
      handlers.cleanup();
      stopHover();
      internal.removeEventListener("objectChange", change);
      cleanupGizmoControls(controls, scene);
      scene.remove(proxy);
    });
  });

  onCleanup(() => {
    selection.dispose();
    canvas.classList.remove("box-select");
    for (const entry of entries.values()) entry.dispose();
    scene.remove(group);
  });
  return null;
};
