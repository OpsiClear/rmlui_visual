import { type Component, createEffect, onCleanup } from "solid-js";
import * as THREE from "three";
import { TransformControls } from "three-stdlib";
import { useViewer } from "../context/ViewerContext.tsx";
import { useThree } from "../three/index.ts";
import {
  buildLayer1TransformInvoke,
  decomposeLocalTransform,
  type ProjectedDocumentObject,
  projectDocumentScene,
} from "./documentSceneProjection.ts";
import { asTransformControlsInternal } from "./gizmoTypes.ts";
import {
  cleanupGizmoControls,
  createRafThrottledCallback,
  installTransformControlsHoverBridge,
  setupGizmoDragHandlers,
} from "./gizmoUtils.ts";
import { syncTransformControlsVisibility } from "./transformControlsVisibility.ts";

const SELECTION_TINT = new THREE.Color("#72a4dc");
const DRAG_SLOP_PX = 3;

export const DocumentSceneLayer: Component = () => {
  const three = useThree();
  const viewer = useViewer();

  const group = new THREE.Group();
  group.name = "__rmlui_layer1_document_scene__";
  three.scene.add(group);

  const sharedBoxGeometry = new THREE.BoxGeometry(1, 1, 1);
  const meshEntries = new Map<
    string,
    { mesh: THREE.Mesh; material: THREE.MeshStandardMaterial }
  >();
  let projectedById = new Map<string, ProjectedDocumentObject>();

  const gizmoProxy = new THREE.Object3D();
  gizmoProxy.name = "__rmlui_layer1_gizmo_proxy__";
  three.scene.add(gizmoProxy);

  const controls = new TransformControls(three.camera, three.gl.domElement);
  three.scene.add(controls);
  syncTransformControlsVisibility(controls, false);

  let isDragging = false;
  let gestureCounter = 0;
  let activeGestureId = 0;
  let dragObjectId: string | null = null;
  let dragParentWorldMatrix: THREE.Matrix4 | null = null;

  function commitProxyTransform() {
    if (!dragObjectId || !viewer.layer1SessionActive()) return;
    gizmoProxy.updateMatrixWorld(true);
    const transform = decomposeLocalTransform(
      gizmoProxy.matrixWorld,
      dragParentWorldMatrix,
    );
    const timeFlicks =
      viewer.documentStore.timelineState()?.timeFlicks ??
      viewer.documentStore.evaluatedTimeFlicks();
    const cmd = buildLayer1TransformInvoke({
      objectId: dragObjectId,
      transform,
      gesture: activeGestureId,
      evaluatedValues: viewer.documentStore.evaluatedValues(),
      timeFlicks,
    });
    viewer.layer1Sender.invokeOperator(cmd.id, cmd.params);
  }

  const throttledCommit = createRafThrottledCallback(commitProxyTransform);

  const cleanupHoverBridge = installTransformControlsHoverBridge(
    three.gl.domElement,
    controls,
    viewer.mutable.interaction,
  );
  const dragHandlers = setupGizmoDragHandlers({
    controls,
    getCameraControl: () => viewer.mutable.viewport.cameraControl,
    resetHoveredOnEnd: true,
    viewerMutable: viewer.mutable.interaction,
    onDragStart: () => {
      const selectedId = viewer.documentStore.selectedObjectId();
      if (!selectedId) return;
      isDragging = true;
      activeGestureId = ++gestureCounter;
      dragObjectId = selectedId;
      dragParentWorldMatrix =
        projectedById.get(selectedId)?.parentWorldMatrix?.clone() ?? null;
    },
    onDragEnd: () => {
      throttledCommit.cancel();
      commitProxyTransform();
      isDragging = false;
      dragObjectId = null;
      dragParentWorldMatrix = null;
    },
  });

  const handleGizmoChange = () => {
    if (!dragHandlers.isDragging() || !dragObjectId) return;
    gizmoProxy.updateMatrixWorld(true);
    const entry = meshEntries.get(dragObjectId);
    if (entry) {
      entry.mesh.matrix.copy(gizmoProxy.matrixWorld);
      entry.mesh.matrixWorldNeedsUpdate = true;
    }
    throttledCommit.trigger();
  };
  const internalControls = asTransformControlsInternal(controls);
  internalControls.addEventListener("change", handleGizmoChange);

  function clearMeshes() {
    for (const entry of meshEntries.values()) {
      group.remove(entry.mesh);
      entry.material.dispose();
    }
    meshEntries.clear();
  }

  createEffect(() => {
    const active = viewer.layer1SessionActive();
    const mode = viewer.layer1GizmoMode();
    controls.setMode(mode);
    controls.setSpace(mode === "scale" ? "local" : "world");

    if (!active) {
      group.visible = false;
      projectedById = new Map();
      clearMeshes();
      controls.detach();
      syncTransformControlsVisibility(controls, false);
      return;
    }

    group.visible = true;
    const primaryId = viewer.documentStore.selectedObjectId();
    const projected = projectDocumentScene({
      roots: viewer.documentStore.roots(),
      objects: viewer.documentStore.objects(),
      evaluatedValues: viewer.documentStore.evaluatedValues(),
      selectedIds: new Set(viewer.documentStore.selectedObjectIds()),
      primaryId,
    });
    projectedById = new Map(projected.map((item) => [item.id, item]));

    const activeIds = new Set(projected.map((item) => item.id));
    for (const [id, entry] of meshEntries) {
      if (!activeIds.has(id)) {
        group.remove(entry.mesh);
        entry.material.dispose();
        meshEntries.delete(id);
      }
    }

    for (const item of projected) {
      let entry = meshEntries.get(item.id);
      if (!entry) {
        const material = new THREE.MeshStandardMaterial({
          roughness: 0.55,
          metalness: 0.08,
        });
        const mesh = new THREE.Mesh(sharedBoxGeometry, material);
        mesh.matrixAutoUpdate = false;
        mesh.castShadow = true;
        mesh.receiveShadow = true;
        mesh.userData.documentObjectId = item.id;
        group.add(mesh);
        entry = { mesh, material };
        meshEntries.set(item.id, entry);
      }

      if (!(isDragging && item.id === dragObjectId)) {
        entry.mesh.matrix.copy(item.worldMatrix);
        entry.mesh.matrixWorldNeedsUpdate = true;
      }

      const mat = entry.material;
      mat.color.set(item.color);
      if (item.selected) {
        mat.color.lerp(SELECTION_TINT, 0.35);
        mat.emissive.copy(SELECTION_TINT);
        mat.emissiveIntensity = item.primary ? 0.28 : 0.16;
      } else {
        mat.emissive.setHex(0x000000);
        mat.emissiveIntensity = 0;
      }
      mat.opacity = item.opacity;
      mat.transparent = item.opacity < 1;
      mat.needsUpdate = true;
    }

    const primaryItem = primaryId !== null
      ? projectedById.get(primaryId) ?? null
      : null;
    if (!primaryItem) {
      if (!isDragging) {
        controls.detach();
        syncTransformControlsVisibility(controls, false);
      }
      return;
    }

    if (!isDragging) {
      primaryItem.worldMatrix.decompose(
        gizmoProxy.position,
        gizmoProxy.quaternion,
        gizmoProxy.scale,
      );
      gizmoProxy.updateMatrixWorld(true);
      controls.attach(gizmoProxy);
      syncTransformControlsVisibility(controls, true);
    }
  });

  const domElement = three.gl.domElement;
  const raycaster = new THREE.Raycaster();
  const ndc = new THREE.Vector2();
  let pointerDownPos: { x: number; y: number } | null = null;

  const handlePointerDown = (event: PointerEvent) => {
    if (event.button === 0 && viewer.layer1SessionActive()) {
      pointerDownPos = { x: event.clientX, y: event.clientY };
    } else {
      pointerDownPos = null;
    }
  };

  const handlePointerUp = (event: PointerEvent) => {
    const start = pointerDownPos;
    pointerDownPos = null;
    if (!start || event.button !== 0 || !viewer.layer1SessionActive()) return;
    if (
      Math.hypot(event.clientX - start.x, event.clientY - start.y) >
        DRAG_SLOP_PX
    ) {
      return;
    }
    if (
      viewer.mutable.interaction.transformControlsHovered ||
      viewer.mutable.interaction.scenePointerInfo.enabled ||
      isDragging
    ) {
      return;
    }

    const rect = domElement.getBoundingClientRect();
    if (rect.width <= 0 || rect.height <= 0) return;
    ndc.x = ((event.clientX - rect.left) / rect.width) * 2 - 1;
    ndc.y = -((event.clientY - rect.top) / rect.height) * 2 + 1;

    group.updateWorldMatrix(true, true);
    three.camera.updateMatrixWorld();
    raycaster.setFromCamera(ndc, three.camera);
    const hits = raycaster.intersectObjects(group.children, false);
    const additive = event.ctrlKey || event.metaKey || event.shiftKey;

    if (hits.length > 0) {
      const hitId = hits[0].object.userData.documentObjectId;
      if (typeof hitId === "string" && hitId) {
        let nextIds: string[];
        let nextPrimary: string | null;
        if (additive) {
          const current = viewer.documentStore.selectedObjectIds();
          if (current.includes(hitId)) {
            nextIds = current.filter((id) => id !== hitId);
            nextPrimary = nextIds.at(-1) ?? null;
          } else {
            nextIds = [...current, hitId];
            nextPrimary = hitId;
          }
        } else {
          nextIds = [hitId];
          nextPrimary = hitId;
        }
        viewer.documentStore.setSelection(nextPrimary, nextIds);
        viewer.layer1Sender.updateSelection(nextPrimary ?? "", nextIds);
      }
      return;
    }

    if (
      !additive &&
      !viewer.mutable.interaction.hoveredNodeName &&
      viewer.documentStore.selectedObjectIds().length > 0
    ) {
      viewer.documentStore.setSelection(null, []);
      viewer.layer1Sender.updateSelection("", []);
    }
  };

  domElement.addEventListener("pointerdown", handlePointerDown);
  domElement.addEventListener("pointerup", handlePointerUp);

  onCleanup(() => {
    throttledCommit.cancel();
    dragHandlers.cleanup();
    cleanupHoverBridge();
    internalControls.removeEventListener("change", handleGizmoChange);
    cleanupGizmoControls(controls, three.scene);
    three.scene.remove(gizmoProxy);
    domElement.removeEventListener("pointerdown", handlePointerDown);
    domElement.removeEventListener("pointerup", handlePointerUp);
    clearMeshes();
    sharedBoxGeometry.dispose();
    three.scene.remove(group);
  });

  return null;
};
