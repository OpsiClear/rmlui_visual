/**
 * SynchronizedCameraControls for SolidJS
 *
 * Trackball rotation (left-drag), pan/truck (right-drag / shift+left-drag),
 * roll (middle-drag), and wheel dolly via camera-controls.
 */

import { onCleanup, onMount } from "solid-js";
import {
  useViewer,
  useViewerInteractionMutable,
  useViewerViewportMutable,
} from "../../session/ViewerContext.tsx";
import CameraControlsLib from "camera-controls";
import { useThree } from "./three/useThree.ts";
import { useFrame } from "./three/useFrame.ts";
import { PerspectiveCamera } from "three";
import * as THREE from "three";
import type { ViewerMutable } from "../../session/viewerMutable.ts";
import { useKeyboardControls } from "./useKeyboardControls.ts";
import {
  bindCameraControlToViewerMutable,
  clearCameraControlFromViewerMutable,
  type ViewerCameraControlBindings,
} from "./three/viewerMutableBindings.ts";

CameraControlsLib.install({ THREE });

const ROTATE_SPEED = 0.002;
const ROLL_SPEED = 0.0025;
const POINTER_LOCK_THRESHOLD = 5;

type CameraControlsInteractionMutable = Pick<
  ViewerMutable["interaction"],
  "scenePointerInfo" | "transformControlsHovered" | "cameraInteracting"
>;

type CameraControlsBindingMutable = {
  viewport: Pick<
    ViewerMutable["viewport"],
    "cameraControl" | "resetCameraView"
  >;
};

function installCameraPointerHandlers(params: {
  canvas: HTMLElement;
  interaction: CameraControlsInteractionMutable;
  getControls: () => CameraControlsLib | null;
  setInteractionActive: (active: boolean) => void;
  applyTrackballRotation: (movementX: number, movementY: number) => void;
  applyTruck: (
    movementX: number,
    movementY: number,
    canvas: HTMLElement,
  ) => void;
  applyRoll: (movementX: number) => void;
}) {
  let dragStart: { x: number; y: number } | null = null;

  const handlePointerDown = (event: PointerEvent) => {
    const pointerInfo = params.interaction.scenePointerInfo;
    if (pointerInfo?.enabled) return;
    if (params.interaction.transformControlsHovered) return;
    if (event.button !== 0 && event.button !== 1 && event.button !== 2) {
      return;
    }
    dragStart = { x: event.clientX, y: event.clientY };
  };

  const handlePointerMove = (event: PointerEvent) => {
    const controls = params.getControls();
    if (!controls || !controls.enabled) return;

    const { movementX, movementY } = event;
    const isLeft = (event.buttons & 1) !== 0;
    const isMiddle = (event.buttons & 4) !== 0;
    const isRight = (event.buttons & 2) !== 0;

    const applyMovement = () => {
      if (movementX === 0 && movementY === 0) return;

      if (isRight || (isLeft && event.shiftKey)) {
        params.applyTruck(movementX, movementY, params.canvas);
      } else if (isMiddle) {
        params.applyRoll(movementX);
      } else if (isLeft) {
        params.applyTrackballRotation(movementX, movementY);
      }
    };

    if (document.pointerLockElement === params.canvas) {
      applyMovement();
      return;
    }

    if (params.interaction.transformControlsHovered) return;

    if (dragStart) {
      applyMovement();

      const dist = Math.sqrt(
        Math.pow(event.clientX - dragStart.x, 2) +
          Math.pow(event.clientY - dragStart.y, 2),
      );
      if (dist > POINTER_LOCK_THRESHOLD) {
        try {
          params.canvas.requestPointerLock();
          params.setInteractionActive(true);
          dragStart = null;
        } catch {
          dragStart = null;
        }
      }
    }
  };

  const handlePointerUp = () => {
    dragStart = null;
    if (document.pointerLockElement === params.canvas) {
      document.exitPointerLock();
      params.setInteractionActive(false);
    }
  };

  const handleContextMenu = (event: Event) => event.preventDefault();

  params.canvas.addEventListener("pointerdown", handlePointerDown);
  document.addEventListener("pointermove", handlePointerMove);
  document.addEventListener("pointerup", handlePointerUp);
  params.canvas.addEventListener("contextmenu", handleContextMenu);

  return () => {
    params.canvas.removeEventListener("pointerdown", handlePointerDown);
    document.removeEventListener("pointermove", handlePointerMove);
    document.removeEventListener("pointerup", handlePointerUp);
    params.canvas.removeEventListener("contextmenu", handleContextMenu);
  };
}

export function SynchronizedCameraControls() {
  const viewer = useViewer();
  const viewport = useViewerViewportMutable();
  const interaction = useViewerInteractionMutable();
  const three = useThree();

  let cameraControlsRef: CameraControlsLib | null = null;
  let initialCameraRef:
    | { camera: PerspectiveCamera; lookAt: THREE.Vector3 }
    | undefined;

  useKeyboardControls(() => cameraControlsRef);

  let canvasElement: HTMLElement | null = null;
  let installedBindings: ViewerCameraControlBindings | null = null;
  let cleanupControlsRuntime: (() => void) | null = null;

  const bindingMutable: CameraControlsBindingMutable = {
    viewport,
  };

  const logCameraIfEnabled = () => {
    const camera = three.camera;
    const controls = cameraControlsRef;
    if (!controls || !initialCameraRef) {
      if (controls) {
        initialCameraRef = {
          camera: camera.clone() as PerspectiveCamera,
          lookAt: controls.getTarget(new THREE.Vector3()),
        };
      }
      return;
    }
    if (viewer.devSettingsStore.state.logCamera) {
      const lookAt = controls.getTarget(new THREE.Vector3());
      console.log("Camera:", {
        position: camera.position.toArray(),
        lookAt: lookAt.toArray(),
        fov: (camera.fov * Math.PI) / 180.0,
      });
    }
  };

  const resetCameraView = () => {
    if (!initialCameraRef || !cameraControlsRef) return;
    three.camera.up.copy(initialCameraRef.camera.up);
    cameraControlsRef.updateCameraUp();
    cameraControlsRef.setLookAt(
      initialCameraRef.camera.position.x,
      initialCameraRef.camera.position.y,
      initialCameraRef.camera.position.z,
      initialCameraRef.lookAt.x,
      initialCameraRef.lookAt.y,
      initialCameraRef.lookAt.z,
      true,
    );
  };

  const applyTrackballRotation = (movementX: number, movementY: number) => {
    if (!cameraControlsRef || (movementX === 0 && movementY === 0)) return;

    const cam = cameraControlsRef.camera as PerspectiveCamera;
    const target = new THREE.Vector3();
    cameraControlsRef.getTarget(target);
    const cameraPos = new THREE.Vector3();
    cameraControlsRef.getPosition(cameraPos);

    const forward = new THREE.Vector3();
    cam.getWorldDirection(forward);
    const up = cam.up.clone();
    const right = new THREE.Vector3().crossVectors(forward, up).normalize();

    const rotX = new THREE.Quaternion().setFromAxisAngle(
      up.normalize(),
      -movementX * ROTATE_SPEED,
    );
    const rotY = new THREE.Quaternion().setFromAxisAngle(
      right,
      -movementY * ROTATE_SPEED,
    );
    const rotation = rotX.multiply(rotY);

    const offset = cameraPos.clone().sub(target);
    offset.applyQuaternion(rotation);
    const newPos = target.clone().add(offset);

    const newForward = target.clone().sub(newPos).normalize();
    const newRight = new THREE.Vector3().crossVectors(newForward, up)
      .normalize();
    const newUp = new THREE.Vector3().crossVectors(newRight, newForward)
      .normalize();

    cam.up.copy(newUp);
    cameraControlsRef.setPosition(newPos.x, newPos.y, newPos.z, true);
    cameraControlsRef.setLookAt(
      newPos.x,
      newPos.y,
      newPos.z,
      target.x,
      target.y,
      target.z,
      true,
    );
  };

  const applyTruck = (
    movementX: number,
    movementY: number,
    canvas: HTMLElement,
  ) => {
    if (!cameraControlsRef || (movementX === 0 && movementY === 0)) return;

    const cam = cameraControlsRef.camera as PerspectiveCamera;
    const target = new THREE.Vector3();
    cameraControlsRef.getTarget(target);
    const dist = cam.position.distanceTo(target);

    const fovRad = THREE.MathUtils.DEG2RAD * cam.getEffectiveFOV();
    const visibleHeight = 2 * dist * Math.tan(fovRad / 2);
    const worldPerPixel = visibleHeight / Math.max(canvas.clientHeight, 1);

    cameraControlsRef.truck(
      -movementX * worldPerPixel,
      -movementY * worldPerPixel,
      true,
    );
  };

  const applyRoll = (movementX: number) => {
    if (!cameraControlsRef || movementX === 0) return;

    const cam = cameraControlsRef.camera as PerspectiveCamera;
    const target = new THREE.Vector3();
    cameraControlsRef.getTarget(target);
    const cameraPos = new THREE.Vector3();
    cameraControlsRef.getPosition(cameraPos);

    const forward = target.clone().sub(cameraPos).normalize();
    const rollQuat = new THREE.Quaternion().setFromAxisAngle(
      forward,
      -movementX * ROLL_SPEED,
    );

    cam.applyQuaternion(rollQuat);
    cam.up.applyQuaternion(rollQuat).normalize();
    cameraControlsRef.updateCameraUp();
    cameraControlsRef.setLookAt(
      cameraPos.x,
      cameraPos.y,
      cameraPos.z,
      target.x,
      target.y,
      target.z,
      true,
    );
  };

  onMount(() => {
    const { camera, gl } = three;
    if (!camera || !gl) {
      console.error("[CameraControls] Camera or renderer not available");
      return;
    }

    const controls = new CameraControlsLib(camera);
    controls.minDistance = 0.01;
    controls.dollySpeed = 0.3;
    controls.smoothTime = 0.05;
    controls.draggingSmoothTime = 0.0;
    controls.minPolarAngle = -Infinity;
    controls.maxPolarAngle = Infinity;
    controls.azimuthRotateSpeed = -0.5;
    controls.polarRotateSpeed = -0.5;

    if ("restrictToUpAxis" in controls) {
      controls.restrictToUpAxis = false;
    }

    controls.mouseButtons.left = CameraControlsLib.ACTION.NONE;
    controls.mouseButtons.right = CameraControlsLib.ACTION.NONE;
    controls.mouseButtons.middle = CameraControlsLib.ACTION.NONE;
    controls.mouseButtons.wheel = CameraControlsLib.ACTION.DOLLY;

    cameraControlsRef = controls;
    controls.connect(gl.domElement);
    initialCameraRef = {
      camera: camera.clone() as PerspectiveCamera,
      lookAt: controls.getTarget(new THREE.Vector3()),
    };

    const setInteractionActive = (active: boolean) => {
      interaction.cameraInteracting = active;
    };
    const handleControlStart = () => {
      setInteractionActive(true);
    };
    const handleControlEnd = () => {
      setInteractionActive(false);
    };

    controls.addEventListener("update", logCameraIfEnabled);
    controls.addEventListener("controlstart", handleControlStart);
    controls.addEventListener("controlend", handleControlEnd);

    const canvas = gl.domElement;
    canvasElement = canvas;
    const cleanupPointerHandlers = installCameraPointerHandlers({
      canvas,
      interaction,
      getControls: () => cameraControlsRef,
      setInteractionActive,
      applyTrackballRotation,
      applyTruck,
      applyRoll,
    });

    cleanupControlsRuntime = () => {
      controls.removeEventListener("update", logCameraIfEnabled);
      controls.removeEventListener("controlstart", handleControlStart);
      controls.removeEventListener("controlend", handleControlEnd);
      cleanupPointerHandlers();
    };

    installedBindings = {
      cameraControl: controls,
      resetCameraView,
    };
    bindCameraControlToViewerMutable(bindingMutable, installedBindings);
  });

  onCleanup(() => {
    if (document.pointerLockElement === canvasElement) {
      document.exitPointerLock();
    }
    if (cleanupControlsRuntime) {
      cleanupControlsRuntime();
      cleanupControlsRuntime = null;
    }
    if (cameraControlsRef) {
      cameraControlsRef.disconnect();
      cameraControlsRef.dispose();
      cameraControlsRef = null;
    }
    if (installedBindings) {
      clearCameraControlFromViewerMutable(bindingMutable, installedBindings);
      installedBindings = null;
    }
    interaction.cameraInteracting = false;
  });

  useFrame((_, delta) => {
    if (cameraControlsRef) {
      cameraControlsRef.update(delta);
    }
  });

  return null;
}
