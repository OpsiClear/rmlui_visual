/**
 * SynchronizedCameraControls for SolidJS
 *
 * This module provides camera orbit controls that match the behavior of the
 * working React version (commit 8db45c33). It uses the camera-controls library
 * for utility functions but implements custom trackball rotation to avoid
 * conflicts and provide consistent behavior.
 *
 * ## Architecture
 *
 * The camera-controls library is used for:
 * - Wheel zoom (dolly)
 * - Utility methods: truck(), setLookAt(), getTarget(), getPosition(), updateCameraUp()
 * - Frame update loop via update(delta)
 *
 * Custom handlers implement:
 * - Left-drag: Trackball rotation (quaternion-based, no gimbal lock)
 * - Right-drag / Shift+Left-drag: Pan (truck)
 * - Middle-drag: Roll (rotation around camera forward axis)
 * - Pointer lock for infinite drag after 5px threshold
 *
 * ## Why Custom Rotation?
 *
 * The library's built-in ROTATE action uses polar/azimuth angles which can
 * conflict with custom handlers and cause inconsistent behavior. By disabling
 * library rotation and handling it ourselves, we get:
 * - Consistent trackball-style rotation
 * - No gimbal lock at poles
 * - No conflicts between library and custom handlers
 *
 * ## Key Implementation Details
 *
 * 1. Constructor called WITHOUT domElement (matches @react-three/drei pattern)
 * 2. connect() called explicitly after configuration
 * 3. disconnect() called in cleanup before dispose()
 * 4. useFrame receives (state, delta) - delta used directly for update()
 * 5. movementX/Y used for rotation (works before and during pointer lock)
 */

import {
  createEffect,
  createMemo,
  createSignal,
  on,
  onCleanup,
  onMount,
} from "solid-js";
import {
  useViewer,
  useViewerInteractionMutable,
  useViewerViewportMutable,
} from "../context/ViewerContext.tsx";
import CameraControlsLib from "camera-controls";
import { useThree } from "../three/useThree.ts";
import { useFrame } from "../three/useFrame.ts";
import { PerspectiveCamera } from "three";
import * as THREE from "three";
import type { ViewerMutable } from "../context/viewerMutable.ts";
import { computeT_threeworld_world } from "../SolidWorldTransformUtils.ts";
import { useKeyboardControls } from "./useKeyboardControls.ts";
import {
  bindCameraControlToViewerMutable,
  clearCameraControlFromViewerMutable,
  type ViewerCameraControlBindings,
} from "../three/viewerMutableBindings.ts";
import { useComposedApp } from "../apps/hooks/useAppState.ts";
import type {
  CameraPoseState,
  Viewer3DComposition,
} from "../apps/core/viewer3d.ts";

const DEFAULT_CAMERA_POSE: CameraPoseState = {
  position: [3, 3, 3],
  lookAt: [0, 0, 0],
  up: [0, 0, 1],
  wxyz: [1, 0, 0, 0],
  aspect: 1,
  fov: 0.75,
  zoom: 1,
  near: 0.01,
  far: 1000,
  imageWidth: 800,
  imageHeight: 600,
};
// Cast to any to work around Deno type issues - runtime works correctly
const CameraControlsImpl = CameraControlsLib as any;

// Install camera-controls subsets of THREE.js
CameraControlsImpl.install({ THREE });

// Rotation sensitivity factors
const ROTATE_SPEED = 0.002;
const ROLL_SPEED = 0.0025;

// Drag threshold for pointer lock (pixels)
const POINTER_LOCK_THRESHOLD = 5;

type CameraControlsInteractionMutable = Pick<
  ViewerMutable["interaction"],
  "scenePointerInfo" | "transformControlsHovered" | "cameraInteracting"
>;

type CameraControlsBindingMutable = {
  viewport: Pick<
    ViewerMutable["viewport"],
    "cameraControl" | "sendCamera" | "resetCameraView" | "canvas"
  >;
};

function installCameraPointerHandlers(params: {
  canvas: HTMLElement;
  interaction: CameraControlsInteractionMutable;
  getControls: () => any;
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
  const viewer3dApp = useComposedApp<Viewer3DComposition>("viewer3d");
  const viewer3dSyncStore = createMemo(() => viewer3dApp()?.syncState);

  // Camera controls instance and initial state
  let cameraControlsRef: any = null;
  let initialCameraRef:
    | { camera: PerspectiveCamera; lookAt: THREE.Vector3 }
    | undefined;
  let suppressSyncApplicationCount = 0;
  let suppressCameraPublishCount = 0;

  // Interaction state
  const [pointerInteractionActive, setPointerInteractionActive] = createSignal(
    false,
  );
  const [controlsReady, setControlsReady] = createSignal(false);

  // Keyboard controls (WASD + Arrow keys)
  useKeyboardControls(() => cameraControlsRef);

  let canvasElement: HTMLElement | null = null;
  let installedBindings: ViewerCameraControlBindings | null = null;
  let cleanupControlsRuntime: (() => void) | null = null;

  // Animation state
  interface CameraAnimation {
    startUp: THREE.Vector3;
    targetUp: THREE.Vector3;
    startLookAt: THREE.Vector3;
    targetLookAt: THREE.Vector3;
    startTime: number;
    duration: number;
  }
  const [cameraAnimation, setCameraAnimation] = createSignal<
    CameraAnimation | null
  >(null);
  const ANIMATION_DURATION = 0.5;

  const bindingMutable: CameraControlsBindingMutable = {
    viewport,
  };

  // Preallocated objects to minimize garbage collection
  const R_threecam_cam = new THREE.Quaternion().setFromEuler(
    new THREE.Euler(Math.PI, 0.0, 0.0),
  );
  const R_world_threeworld = new THREE.Quaternion();
  const tmpMatrix4 = new THREE.Matrix4();
  const lookAtVec = new THREE.Vector3();
  const R_world_camera = new THREE.Quaternion();
  const t_world_camera = new THREE.Vector3();
  const scaleVec = new THREE.Vector3();
  const remoteTarget = new THREE.Vector3();
  const remotePosition = new THREE.Vector3();
  const remoteUp = new THREE.Vector3();
  const remoteRotation = new THREE.Quaternion();
  const animUp = new THREE.Vector3();
  const animLookAt = new THREE.Vector3();
  const animPos = new THREE.Vector3();

  /**
   * Send camera state to the server.
   * Converts from Three.js coordinate system to OpenCV convention.
   */
  const sendCamera = () => {
    if (suppressCameraPublishCount > 0) {
      suppressCameraPublishCount -= 1;
      return;
    }

    const camera = three.camera;
    const controls = cameraControlsRef;
    const canvas = canvasElement;

    if (!controls || !canvas) {
      return;
    }

    if (canvas.clientWidth === 0 || canvas.clientHeight === 0) {
      return;
    }

    // Transform to world coordinates (Z-up, OpenCV convention)
    const T_world_threeworld = computeT_threeworld_world(viewer).invert();
    const T_world_camera = T_world_threeworld.clone()
      .multiply(
        tmpMatrix4.makeRotationFromQuaternion(camera.quaternion).setPosition(
          camera.position,
        ),
      )
      .multiply(tmpMatrix4.makeRotationFromQuaternion(R_threecam_cam));
    R_world_threeworld.setFromRotationMatrix(T_world_threeworld);

    controls.getTarget(lookAtVec).applyQuaternion(R_world_threeworld);
    const up = camera.up.clone().applyQuaternion(R_world_threeworld);

    // Store initial camera state for reset functionality
    if (!initialCameraRef) {
      initialCameraRef = {
        camera: camera.clone() as PerspectiveCamera,
        lookAt: controls.getTarget(new THREE.Vector3()),
      };
    }

    T_world_camera.decompose(t_world_camera, R_world_camera, scaleVec);

    // Use CSS dimensions (clientWidth/clientHeight) not buffer dimensions (canvas.width/height)
    // The buffer is scaled by devicePixelRatio, but pointer events use CSS coordinates
    const cameraData = {
      type: "ViewerCameraMessage" as const,
      wxyz: [
        R_world_camera.w,
        R_world_camera.x,
        R_world_camera.y,
        R_world_camera.z,
      ] as [number, number, number, number],
      position: t_world_camera.toArray() as [number, number, number],
      image_height: canvas.clientHeight,
      image_width: canvas.clientWidth,
      fov: (camera.fov * Math.PI) / 180.0,
      zoom: camera.zoom,
      near: camera.near,
      far: camera.far,
    };

    // Log camera when dev setting is enabled (works even when disconnected)
    if (viewer.devSettingsStore.state.logCamera) {
      console.log("Camera:", {
        position: cameraData.position,
        wxyz: cameraData.wxyz,
        fov: cameraData.fov,
        zoom: cameraData.zoom,
        lookAt: lookAtVec.toArray(),
        up: up.toArray(),
      });
    }

    // Only send to server if connected
    if (!viewer.websocketConnected()) {
      return;
    }

    const syncStore = viewer3dSyncStore();
    if (!syncStore) {
      return;
    }

    suppressSyncApplicationCount += 1;
    syncStore.setFromClient({
      wxyz: cameraData.wxyz,
      position: cameraData.position,
      lookAt: lookAtVec.toArray() as [number, number, number],
      up: up.toArray() as [number, number, number],
      aspect: camera.aspect,
      fov: cameraData.fov,
      zoom: cameraData.zoom,
      near: cameraData.near,
      far: cameraData.far,
      imageWidth: cameraData.image_width,
      imageHeight: cameraData.image_height,
    });
  };

  // Ensure the server registers the client as soon as the websocket connects.
  createEffect(() => {
    if (!viewer.websocketConnected() || !controlsReady()) return;
    requestAnimationFrame(sendCamera);
  });

  createEffect((previousRemoteSignature: string | undefined) => {
    const syncState = viewer3dSyncStore()?.state;
    const controls = cameraControlsRef;
    const camera = three.camera as PerspectiveCamera | undefined;

    if (!controlsReady() || !syncState || !controls || !camera) {
      return "";
    }

    const nextRemoteSignature = [
      ...syncState.position,
      ...syncState.lookAt,
      ...syncState.up,
      syncState.fov,
      syncState.zoom,
      syncState.near,
      syncState.far,
    ].join("|");

    if (
      previousRemoteSignature === undefined ||
      nextRemoteSignature === previousRemoteSignature
    ) {
      return nextRemoteSignature;
    }

    if (suppressSyncApplicationCount > 0) {
      suppressSyncApplicationCount -= 1;
      return nextRemoteSignature;
    }

    if (pointerInteractionActive()) {
      return nextRemoteSignature;
    }

    const T_threeworld_world = computeT_threeworld_world(viewer);
    remotePosition.set(
      syncState.position[0],
      syncState.position[1],
      syncState.position[2],
    ).applyMatrix4(T_threeworld_world);
    remoteTarget.set(
      syncState.lookAt[0],
      syncState.lookAt[1],
      syncState.lookAt[2],
    ).applyMatrix4(T_threeworld_world);
    remoteRotation.setFromRotationMatrix(T_threeworld_world);
    remoteUp.set(
      syncState.up[0],
      syncState.up[1],
      syncState.up[2],
    ).normalize().applyQuaternion(remoteRotation);

    camera.up.copy(remoteUp);
    camera.near = syncState.near;
    camera.far = syncState.far;
    camera.fov = syncState.fov * (180.0 / Math.PI);
    camera.zoom = syncState.zoom;
    camera.updateProjectionMatrix();

    suppressCameraPublishCount += 1;
    controls.updateCameraUp();
    controls.setLookAt(
      remotePosition.x,
      remotePosition.y,
      remotePosition.z,
      remoteTarget.x,
      remoteTarget.y,
      remoteTarget.z,
      false,
    );

    return nextRemoteSignature;
  });

  /**
   * Reset camera to initial position and orientation.
   */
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

  /**
   * Apply trackball-style rotation using quaternions.
   * This avoids gimbal lock and provides intuitive rotation in all directions.
   */
  const applyTrackballRotation = (movementX: number, movementY: number) => {
    if (!cameraControlsRef || (movementX === 0 && movementY === 0)) return;

    const cam = cameraControlsRef.camera as PerspectiveCamera;
    const target = new THREE.Vector3();
    cameraControlsRef.getTarget(target);
    const cameraPos = new THREE.Vector3();
    cameraControlsRef.getPosition(cameraPos);

    // Get camera orientation vectors
    const forward = new THREE.Vector3();
    cam.getWorldDirection(forward);
    const up = cam.up.clone();
    const right = new THREE.Vector3().crossVectors(forward, up).normalize();

    // Create rotation quaternions from mouse movement
    const rotX = new THREE.Quaternion().setFromAxisAngle(
      up.normalize(),
      -movementX * ROTATE_SPEED,
    );
    const rotY = new THREE.Quaternion().setFromAxisAngle(
      right,
      -movementY * ROTATE_SPEED,
    );
    const rotation = rotX.multiply(rotY);

    // Apply rotation to camera position around target
    const offset = cameraPos.clone().sub(target);
    offset.applyQuaternion(rotation);
    const newPos = target.clone().add(offset);

    // Update camera up vector to maintain proper orientation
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

  /**
   * Apply pan (truck) movement.
   */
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

    // Calculate world units per pixel
    const fovRad = THREE.MathUtils.DEG2RAD * cam.getEffectiveFOV();
    const visibleHeight = 2 * dist * Math.tan(fovRad / 2);
    const worldPerPixel = visibleHeight / canvas.clientHeight;

    cameraControlsRef.truck(
      -movementX * worldPerPixel,
      -movementY * worldPerPixel,
      true,
    );
  };

  /**
   * Apply roll rotation around camera forward axis.
   */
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

  // Initialize camera controls
  onMount(() => {
    const { camera, gl } = three;
    if (!camera || !gl) {
      console.error("[CameraControls] Camera or renderer not available");
      return;
    }

    // Create controls WITHOUT domElement (matches @react-three/drei pattern)
    const controls = new CameraControlsImpl(camera);

    // Configure controls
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

    // Disable library rotation/truck - custom handlers do everything
    controls.mouseButtons.left = CameraControlsImpl.ACTION.NONE;
    controls.mouseButtons.right = CameraControlsImpl.ACTION.NONE;
    controls.mouseButtons.middle = CameraControlsImpl.ACTION.NONE;
    controls.mouseButtons.wheel = CameraControlsImpl.ACTION.DOLLY;

    // Store reference and connect
    cameraControlsRef = controls;
    controls.connect(gl.domElement);

    const setInteractionActive = (active: boolean) => {
      setPointerInteractionActive(active);
      interaction.cameraInteracting = active;
    };
    const handleControlStart = () => {
      setInteractionActive(true);
    };
    const handleControlEnd = () => {
      setInteractionActive(false);
    };

    controls.addEventListener("update", sendCamera);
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
      controls.removeEventListener("update", sendCamera);
      controls.removeEventListener("controlstart", handleControlStart);
      controls.removeEventListener("controlend", handleControlEnd);
      cleanupPointerHandlers();
    };

    installedBindings = {
      cameraControl: controls,
      sendCamera,
      resetCameraView,
    };
    bindCameraControlToViewerMutable(bindingMutable, installedBindings);
    setControlsReady(true);
  });

  // Cleanup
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
    setPointerInteractionActive(false);
    setControlsReady(false);
  });

  // Save/restore camera state on scene tab switch.
  createEffect(
    on(
      () => viewer.sceneManager.activeSceneId(),
      (newSceneId, oldSceneId) => {
        if (!cameraControlsRef || oldSceneId === undefined) return;
        if (newSceneId === oldSceneId) return;

        const camera = three.camera as PerspectiveCamera | undefined;
        if (!camera) return;

        // Save outgoing scene's camera state.
        const T_world_threeworld = computeT_threeworld_world(viewer).invert();
        const upWorld = camera.up.clone().applyQuaternion(
          new THREE.Quaternion().setFromRotationMatrix(T_world_threeworld),
        );
        const targetWorld = new THREE.Vector3();
        cameraControlsRef.getTarget(targetWorld);
        targetWorld.applyQuaternion(
          new THREE.Quaternion().setFromRotationMatrix(T_world_threeworld),
        );
        const posWorld = new THREE.Vector3();
        const T_world_camera = T_world_threeworld.clone()
          .multiply(
            new THREE.Matrix4()
              .makeRotationFromQuaternion(camera.quaternion)
              .setPosition(camera.position),
          )
          .multiply(
            new THREE.Matrix4().makeRotationFromQuaternion(R_threecam_cam),
          );
        const q = new THREE.Quaternion();
        const s = new THREE.Vector3();
        T_world_camera.decompose(posWorld, q, s);

        const oldScene = viewer.sceneManager.getScene(oldSceneId);
        if (oldScene) {
          oldScene.cameraPose = {
            wxyz: [q.w, q.x, q.y, q.z],
            position: posWorld.toArray() as [number, number, number],
            lookAt: targetWorld.toArray() as [number, number, number],
            up: upWorld.toArray() as [number, number, number],
            aspect: camera.aspect,
            fov: (camera.fov * Math.PI) / 180.0,
            zoom: camera.zoom,
            near: camera.near,
            far: camera.far,
            imageWidth: viewport.canvas?.clientWidth ?? 800,
            imageHeight: viewport.canvas?.clientHeight ?? 600,
          };
        }

        // Restore incoming scene's camera state.
        {
          const newScene = viewer.sceneManager.getScene(newSceneId);
          const pose = newScene?.cameraPose ?? DEFAULT_CAMERA_POSE;
          const T_threeworld_world = computeT_threeworld_world(viewer);
          const rPos = new THREE.Vector3(...pose.position).applyMatrix4(
            T_threeworld_world,
          );
          const rTarget = new THREE.Vector3(...pose.lookAt).applyMatrix4(
            T_threeworld_world,
          );
          const rRot = new THREE.Quaternion().setFromRotationMatrix(
            T_threeworld_world,
          );
          const rUp = new THREE.Vector3(...pose.up).normalize().applyQuaternion(
            rRot,
          );

          camera.up.copy(rUp);
          camera.near = pose.near;
          camera.far = pose.far;
          camera.fov = pose.fov * (180.0 / Math.PI);
          camera.zoom = pose.zoom;
          camera.updateProjectionMatrix();

          suppressCameraPublishCount += 1;
          cameraControlsRef.updateCameraUp();
          cameraControlsRef.setLookAt(
            rPos.x,
            rPos.y,
            rPos.z,
            rTarget.x,
            rTarget.y,
            rTarget.z,
            false,
          );
        }
      },
    ),
  );

  // Frame update loop
  useFrame((state, delta) => {
    if (cameraControlsRef) {
      cameraControlsRef.update(delta);
    }

    // Handle smooth camera animation
    const anim = cameraAnimation();
    if (anim && cameraControlsRef) {
      const elapsed = state.clock.getElapsedTime() - anim.startTime;
      const progress = Math.min(elapsed / anim.duration, 1);
      const t = progress * progress * (3 - 2 * progress); // Smooth step

      animUp.copy(anim.startUp).lerp(anim.targetUp, t).normalize();
      animLookAt.copy(anim.startLookAt).lerp(anim.targetLookAt, t);

      const cam = cameraControlsRef.camera;
      cam.up.copy(animUp);

      cameraControlsRef.getPosition(animPos);
      cameraControlsRef.updateCameraUp();
      cameraControlsRef.setPosition(animPos.x, animPos.y, animPos.z, false);
      cameraControlsRef.setLookAt(
        animPos.x,
        animPos.y,
        animPos.z,
        animLookAt.x,
        animLookAt.y,
        animLookAt.z,
        false,
      );

      if (progress >= 1) {
        setCameraAnimation(null);
      }
    }
  });

  return null;
}
