import { createEffect, onCleanup, onMount } from "solid-js";
import CameraControls from "camera-controls";
import * as THREE from "three";
import { onEditorWindow } from "../../workbench/editorDocuments.ts";
import {
  useViewer,
  useViewerInteractionMutable,
  useViewerViewportMutable,
} from "../../session/ViewerContext.tsx";
import type { ViewerInteractionMutable } from "../../session/viewerMutable.ts";
import type { ProjectedViewportCamera } from "../scene/documentSceneProjection.ts";
import { useThree } from "./three/useThree.ts";
import { useFrame } from "./three/useFrame.ts";
import { useKeyboardControls } from "./useKeyboardControls.ts";
import {
  bindCameraControlToViewerMutable,
  clearCameraControlFromViewerMutable,
} from "./three/viewerMutableBindings.ts";
import {
  createViewportCamera,
  viewportWorldPerPixel,
  zoomViewport,
} from "./viewportCamera.ts";

const ORBIT_PER_PIXEL = THREE.MathUtils.degToRad(0.4);
const ROLL_SPEED = 0.0025;
const DRAG_SLOP_PX = 3;

function installCameraPointerHandlers(
  canvas: HTMLCanvasElement,
  camera: THREE.PerspectiveCamera,
  controls: CameraControls,
  interaction: ViewerInteractionMutable,
) {
  let drag: {
    id: number;
    mode: "orbit" | "pan" | "roll";
    x: number;
    y: number;
    engaged: boolean;
  } | null = null;
  let suppressContextMenu = false;
  const eye = new THREE.Vector3();
  const target = new THREE.Vector3();
  const axis = new THREE.Vector3();

  const handlePointerDown = (event: PointerEvent) => {
    if (event.button === 2) suppressContextMenu = false;
    if (
      drag || event.defaultPrevented || event.pointerType === "touch" ||
      !controls.enabled || interaction.scenePointerInfo.enabled ||
      interaction.transformControlsHovered || event.button > 2 ||
      (event.button === 0 && (event.ctrlKey || event.metaKey))
    ) return;
    drag = {
      id: event.pointerId,
      mode: event.button === 1
        ? "roll"
        : event.button === 2 || event.shiftKey
        ? "pan"
        : "orbit",
      x: event.clientX,
      y: event.clientY,
      engaged: false,
    };
  };

  const endDrag = () => {
    if (drag && canvas.hasPointerCapture(drag.id)) {
      canvas.releasePointerCapture(drag.id);
    }
    drag = null;
    interaction.cameraInteracting = false;
  };
  const cancelDrag = (event: PointerEvent) => {
    if (drag?.id === event.pointerId) endDrag();
  };
  const move = (event: PointerEvent) => {
    if (!drag || drag.id !== event.pointerId) return;
    if (
      !controls.enabled || interaction.scenePointerInfo.enabled ||
      (event.type === "pointermove" && !event.buttons)
    ) {
      endDrag();
      return;
    }
    const dx = event.clientX - drag.x;
    const dy = event.clientY - drag.y;
    if (dx === 0 && dy === 0) return;
    if (!drag.engaged) {
      // Count the entire motion from the press, but leave small clicks stationary.
      if (Math.hypot(dx, dy) <= DRAG_SLOP_PX) return;
      if (event.type === "pointermove") canvas.setPointerCapture(drag.id);
      if (drag.mode === "pan") suppressContextMenu = true;
      interaction.cameraInteracting = true;
      drag.engaged = true;
    }
    drag.x = event.clientX;
    drag.y = event.clientY;
    if (drag.mode === "orbit") {
      controls.rotate(-dx * ORBIT_PER_PIXEL, -dy * ORBIT_PER_PIXEL, false);
    } else if (drag.mode === "pan") {
      const scale = viewportWorldPerPixel(camera, controls.distance, canvas.clientHeight);
      controls.truck(-dx * scale, -dy * scale, false);
    } else if (dx !== 0) {
      controls.getPosition(eye);
      controls.getTarget(target);
      axis.subVectors(target, eye).normalize();
      camera.up.applyAxisAngle(axis, -dx * ROLL_SPEED).normalize();
      controls.updateCameraUp();
      controls.setLookAt(eye.x, eye.y, eye.z, target.x, target.y, target.z, false);
    }
  };
  const handlePointerUp = (event: PointerEvent) => {
    move(event);
    cancelDrag(event);
  };
  const wheel = (event: WheelEvent) => {
    if (!controls.enabled || event.defaultPrevented || !event.deltaY) return;
    // A conventional wheel detent is three lines or 100 CSS pixels. Preserve
    // fractional trackpad deltas instead of rounding every event to a step.
    const perStep = event.deltaMode === 1 ? 3 : event.deltaMode === 2 ? 1 : 100;
    zoomViewport(controls, -event.deltaY / perStep);
    event.preventDefault();
    event.stopPropagation();
  };
  const handleContextMenu = (event: Event) => {
    if (!suppressContextMenu) return;
    suppressContextMenu = false;
    event.preventDefault();
  };

  canvas.addEventListener("pointerdown", handlePointerDown);
  canvas.addEventListener("lostpointercapture", cancelDrag);
  canvas.addEventListener("contextmenu", handleContextMenu);
  canvas.addEventListener("wheel", wheel, { passive: false });
  const detach = onEditorWindow(canvas, (view) => {
    const doc = view.document;
    doc.addEventListener("pointermove", move);
    doc.addEventListener("pointerup", handlePointerUp);
    doc.addEventListener("pointercancel", cancelDrag);
    view.addEventListener("blur", endDrag);
    return () => {
      doc.removeEventListener("pointermove", move);
      doc.removeEventListener("pointerup", handlePointerUp);
      doc.removeEventListener("pointercancel", cancelDrag);
      view.removeEventListener("blur", endDrag);
      endDrag();
    };
  });

  return () => {
    detach();
    canvas.removeEventListener("pointerdown", handlePointerDown);
    canvas.removeEventListener("lostpointercapture", cancelDrag);
    canvas.removeEventListener("contextmenu", handleContextMenu);
    canvas.removeEventListener("wheel", wheel);
  };
}

export function SynchronizedCameraControls(props: {
  activeCamera: ProjectedViewportCamera | null;
}) {
  const viewer = useViewer();
  const viewport = useViewerViewportMutable();
  const interaction = useViewerInteractionMutable();
  const { camera, gl } = useThree();
  let cameraControls: CameraControls | null = null;

  useKeyboardControls(() => cameraControls?.enabled ? cameraControls : null);
  useFrame((_, delta) => cameraControls?.update(delta));

  onMount(() => {
    const { controls, reset, sync } = createViewportCamera(camera);
    cameraControls = controls;
    controls.connect(gl.domElement);
    createEffect(() => sync(props.activeCamera));
    const bindings = { cameraControl: controls, resetCameraView: reset };
    bindCameraControlToViewerMutable({ viewport }, bindings);

    controls.addEventListener("update", () => {
      if (viewer.devSettingsStore.state.logCamera) {
        console.log("Camera:", {
          position: camera.position.toArray(),
          lookAt: controls.getTarget(new THREE.Vector3()).toArray(),
          fov: THREE.MathUtils.degToRad(camera.fov),
        });
      }
    });
    controls.addEventListener("control", () => {
      if (controls.currentAction !== CameraControls.ACTION.NONE) {
        interaction.cameraInteracting = true;
      }
    });
    controls.addEventListener("controlend", () => {
      interaction.cameraInteracting = false;
    });
    const detach = installCameraPointerHandlers(gl.domElement, camera, controls, interaction);
    onCleanup(() => {
      detach();
      clearCameraControlFromViewerMutable({ viewport }, bindings);
      controls.dispose();
      cameraControls = null;
      interaction.cameraInteracting = false;
    });
  });

  return null;
}
