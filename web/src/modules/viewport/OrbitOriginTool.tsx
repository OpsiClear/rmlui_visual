/**
 * OrbitOriginTool - Full-featured orbit origin manipulation tool.
 *
 * Features:
 * - Pink/magenta grid at orbit origin
 * - TransformControls gizmo for dragging orbit origin
 * - Gray crosshair visible during camera interaction
 * - Bidirectional sync: gizmo <-> camera look-at
 */

import { createEffect, createSignal, onCleanup, onMount } from "solid-js";
import * as THREE from "three";
import { asTransformControlsInternal } from "./gizmoTypes.ts";
import {
  useViewer,
  useViewerInteractionMutable,
  useViewerViewportMutable,
} from "../../session/ViewerContext.tsx";
import type { ViewerMutable } from "../../session/viewerMutable.ts";
import type { ThreeState } from "./three/ThreeContext.tsx";
import { useThree } from "./three/useThree.ts";
import { useFrame } from "./three/useFrame.ts";
import { mountViewportGuide } from "./viewportGuides.ts";
import {
  cleanupGizmoControls,
  createViewportTransformControls,
  installTransformControlsHoverBridge,
  setupGizmoDragHandlers,
} from "./gizmoUtils.ts";

// Pre-allocated temporaries for frame-loop math (avoid GC pressure)
const _targetVec = new THREE.Vector3();
const _animLookAt = new THREE.Vector3();
const _camPos = new THREE.Vector3();
const _cameraTargetVec = new THREE.Vector3();

// Crosshair colors
const HORIZONTAL_COLOR = 0x777777;
const VERTICAL_COLOR = 0x999999;
const SPHERE_COLOR = 0x999999;
const CROSSHAIR_OPACITY = 0.625;

// Crosshair geometry
const ARM_LENGTH = 0.4;
const ARM_THICKNESS = 0.02;
const SPHERE_RADIUS = 0.04;

// Animation duration for camera look-at changes
const ANIMATION_DURATION = 0.5;

type OrbitOriginInteractionMutable = Pick<
  ViewerMutable["interaction"],
  "cameraInteracting" | "transformControlsHovered"
>;

type OrbitOriginCameraControl = ViewerMutable["viewport"]["cameraControl"];

interface OrbitOriginMountedRuntime {
  scene: THREE.Scene;
  camera: THREE.PerspectiveCamera;
  canvas: HTMLCanvasElement;
  interaction: OrbitOriginInteractionMutable;
  getCameraControl: () => OrbitOriginCameraControl;
}

function createOrbitOriginMountedRuntime(params: {
  three: Pick<ThreeState, "scene" | "camera" | "gl"> | null;
  interaction: OrbitOriginInteractionMutable;
  getCameraControl: () => OrbitOriginCameraControl;
}): OrbitOriginMountedRuntime | null {
  const three = params.three;
  if (!three?.scene || !three.camera || !three.gl) {
    return null;
  }

  return {
    scene: three.scene,
    camera: three.camera,
    canvas: three.gl.domElement,
    interaction: params.interaction,
    getCameraControl: params.getCameraControl,
  };
}

export function OrbitOriginTool() {
  const viewer = useViewer();
  const interaction = useViewerInteractionMutable();
  const viewport = useViewerViewportMutable();
  const three = useThree();
  const getCameraControl = () => viewport.cameraControl;

  // Object references
  let mainGroup: THREE.Group | undefined;
  let crosshairGroup: THREE.Group | undefined;
  let targetObject: THREE.Object3D | undefined; // Invisible object that TransformControls attaches to
  let runtime: OrbitOriginMountedRuntime | null = null;

  // Track if we're currently dragging the gizmo
  const [isDragging, setIsDragging] = createSignal(false);

  // Camera animation state
  interface CameraAnimation {
    startLookAt: THREE.Vector3;
    targetLookAt: THREE.Vector3;
    startTime: number;
    duration: number;
  }
  let cameraAnimation: CameraAnimation | null = null;

  // Visibility conditions
  const showOrbitOriginTool = () => viewer.showOrbitOriginTool() && !viewer.boxSelectArmed();
  const enableOrbitCrosshair = () =>
    viewer.devSettingsStore.state.enableOrbitCrosshair;

  // Create all visual elements
  onMount(() => {
    runtime = createOrbitOriginMountedRuntime({
      three,
      interaction,
      getCameraControl,
    });
    if (!runtime) return;

    const { scene, camera, canvas } = runtime;

    // Main group that holds grid and gizmo (visibility tied to showOrbitOriginTool)
    mainGroup = new THREE.Group();
    mainGroup.name = "OrbitOriginTool";

    createEffect(() => {
      if (showOrbitOriginTool()) onCleanup(mountViewportGuide(mainGroup!, "orbit"));
    });

    // ==================== CROSSHAIR (separate from mainGroup for independent visibility) ====================
    crosshairGroup = new THREE.Group();
    crosshairGroup.name = "OrbitCrosshair";

    const armGeometry = new THREE.BoxGeometry(
      ARM_LENGTH,
      ARM_THICKNESS,
      ARM_THICKNESS,
    );
    const horizontalMaterial = new THREE.MeshBasicMaterial({
      color: HORIZONTAL_COLOR,
      opacity: CROSSHAIR_OPACITY,
      transparent: true,
      depthTest: false,
    });
    const verticalMaterial = new THREE.MeshBasicMaterial({
      color: VERTICAL_COLOR,
      opacity: CROSSHAIR_OPACITY,
      transparent: true,
      depthTest: false,
    });

    // 6 arms forming a 3D cross
    const arms = [
      { pos: [0.5, 0, 0], rot: [0, 0, 0], mat: horizontalMaterial },
      { pos: [-0.5, 0, 0], rot: [0, 0, 0], mat: horizontalMaterial },
      { pos: [0, 0, 0.5], rot: [0, Math.PI / 2, 0], mat: horizontalMaterial },
      { pos: [0, 0, -0.5], rot: [0, Math.PI / 2, 0], mat: horizontalMaterial },
      { pos: [0, 0.5, 0], rot: [0, 0, Math.PI / 2], mat: verticalMaterial },
      { pos: [0, -0.5, 0], rot: [0, 0, Math.PI / 2], mat: verticalMaterial },
    ];

    arms.forEach(({ pos, rot, mat }) => {
      const arm = new THREE.Mesh(armGeometry, mat);
      arm.position.set(pos[0], pos[1], pos[2]);
      arm.rotation.set(rot[0], rot[1], rot[2]);
      arm.renderOrder = 999;
      crosshairGroup!.add(arm);
    });

    // Center sphere
    const sphereGeometry = new THREE.SphereGeometry(SPHERE_RADIUS, 8, 8);
    const sphereMaterial = new THREE.MeshBasicMaterial({
      color: SPHERE_COLOR,
      opacity: CROSSHAIR_OPACITY,
      transparent: true,
      depthTest: false,
    });
    const sphere = new THREE.Mesh(sphereGeometry, sphereMaterial);
    sphere.renderOrder = 999;
    crosshairGroup.add(sphere);

    // Add crosshair directly to scene (NOT mainGroup) for independent visibility
    scene.add(crosshairGroup);

    // ==================== TRANSFORM CONTROLS ====================
    // Create an invisible target object for TransformControls to attach to
    targetObject = new THREE.Object3D();
    targetObject.name = "OrbitOriginTarget";
    scene.add(targetObject);

    const target = targetObject;
    mainGroup.visible = false;
    createEffect(() => {
      if (!showOrbitOriginTool()) return;
      const controls = createViewportTransformControls(camera, canvas);
      controls.attach(target);
      controls.setMode("translate");
      controls.setSize(1.5);
      scene.add(controls);

      const dragHandlers = setupGizmoDragHandlers({
        controls,
        getCameraControl,
        resetHoveredOnEnd: true,
        viewerMutable: interaction,
        onDragStart: () => setIsDragging(true),
        onDragEnd: () => {
          setIsDragging(false);
          updateCameraLookAtFromGizmo();
        },
      });
      const handleChange = () => {
        if (dragHandlers.isDragging()) mainGroup!.position.copy(target.position);
      };
      const internal = asTransformControlsInternal(controls);
      internal.addEventListener("change", handleChange);
      const cleanupHoverBridge = installTransformControlsHoverBridge(canvas, controls, interaction);
      onCleanup(() => {
        dragHandlers.cleanup();
        internal.removeEventListener("change", handleChange);
        cleanupHoverBridge();
        cleanupGizmoControls(controls, scene);
        setIsDragging(false);
        cameraAnimation = null;
      });
    });

    scene.add(mainGroup);

    // Cleanup
    onCleanup(() => {
      runtime = null;
      cameraAnimation = null;

      if (mainGroup && scene) scene.remove(mainGroup);
      if (crosshairGroup && scene) scene.remove(crosshairGroup);
      if (targetObject && scene) scene.remove(targetObject);

      // Dispose geometries and materials
      armGeometry.dispose();
      sphereGeometry.dispose();
      horizontalMaterial.dispose();
      verticalMaterial.dispose();
      sphereMaterial.dispose();
    });
  });

  /**
   * Update camera look-at to match gizmo position (called on drag end)
   */
  const updateCameraLookAtFromGizmo = () => {
    const cameraControl = getCameraControl();
    if (!targetObject || !cameraControl) return;

    const currentLookAt = new THREE.Vector3();
    cameraControl.getTarget(currentLookAt);

    const newLookAt = targetObject.position.clone();

    // Start smooth animation
    cameraAnimation = {
      startLookAt: currentLookAt,
      targetLookAt: newLookAt,
      startTime: performance.now() / 1000,
      duration: ANIMATION_DURATION,
    };
  };

  /**
   * Update gizmo position to match camera look-at (called during orbit)
   */
  const updateGizmoFromCameraLookAt = () => {
    const cameraControl = getCameraControl();
    if (
      !targetObject || !mainGroup || !crosshairGroup ||
      !cameraControl || isDragging()
    ) return;

    cameraControl.getTarget(_targetVec);

    targetObject.position.copy(_targetVec);
    mainGroup.position.copy(_targetVec);
    crosshairGroup.position.copy(_targetVec);
  };

  // Frame update loop
  useFrame(() => {
    if (!runtime || !mainGroup || !crosshairGroup) {
      return;
    }

    const cameraControl = runtime.getCameraControl();
    if (!cameraControl) return;

    // Get camera look-at for crosshair positioning (always update, independent of tool visibility)
    cameraControl.getTarget(_cameraTargetVec);

    // ==================== CROSSHAIR (independent of orbit tool visibility) ====================
    // Crosshair shows during camera interaction when enabled, regardless of orbit tool state
    const cameraInteracting = runtime.interaction.cameraInteracting;
    crosshairGroup.visible = enableOrbitCrosshair() && cameraInteracting;

    // Update crosshair position to follow camera look-at
    crosshairGroup.position.copy(_cameraTargetVec);

    // Scale crosshair based on distance for consistent screen size
    const distance = runtime.camera.position.distanceTo(_cameraTargetVec);
    const fovScale = Math.tan((runtime.camera.fov * Math.PI) / 360);
    const scale = (distance / 20) * fovScale;
    crosshairGroup.scale.setScalar(scale);

    // ==================== ORBIT TOOL (grid + gizmo, controlled by showOrbitOriginTool) ====================
    const toolVisible = showOrbitOriginTool();
    mainGroup.visible = toolVisible;

    if (!toolVisible) return;

    // Sync gizmo position from camera (when not dragging)
    if (!isDragging() && !cameraAnimation) {
      updateGizmoFromCameraLookAt();
    }

    // Process camera animation (only when orbit tool is active)
    if (cameraAnimation) {
      const now = performance.now() / 1000;
      const elapsed = now - cameraAnimation.startTime;
      const progress = Math.min(elapsed / cameraAnimation.duration, 1);

      // Smooth step easing
      const t = progress * progress * (3 - 2 * progress);

      _animLookAt
        .copy(cameraAnimation.startLookAt)
        .lerp(cameraAnimation.targetLookAt, t);

      // Get current camera position
      cameraControl.getPosition(_camPos);

      // Set new look-at
      cameraControl.setLookAt(
        _camPos.x,
        _camPos.y,
        _camPos.z,
        _animLookAt.x,
        _animLookAt.y,
        _animLookAt.z,
        false,
      );

      // Update group positions during animation
      mainGroup.position.copy(_animLookAt);
      crosshairGroup.position.copy(_animLookAt);

      if (progress >= 1) {
        cameraAnimation = null;
      }
    }
  });

  return null;
}

export default OrbitOriginTool;
