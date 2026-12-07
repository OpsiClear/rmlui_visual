/**
 * HoverDetection.tsx - Raycasting loop for hover detection
 *
 * This component runs raycasting on pointer move to detect which
 * clickable/hoverable scene nodes are under the cursor. It:
 * 1. Updates the mutable hover state in ViewerContext
 * 2. Sends SceneNodeHoverMessage on hover state CHANGES (enter/leave)
 */

import { onCleanup, onMount } from "solid-js";
import * as THREE from "three";
import { useFrame } from "../three/useFrame.ts";
import { useThree } from "../three/useThree.ts";
import {
  useMessageSender,
  useViewer,
  useViewerInteractionMutable,
  useViewerSceneGraphMutable,
} from "../context/ViewerContext.tsx";
import { rayToViserCoords } from "../utils/coordinateTransforms.ts";

// Throttle raycasting to avoid performance issues
const RAYCAST_INTERVAL_MS = 16; // ~60fps max

// Debounce hover message sending to avoid flooding websocket
const HOVER_MESSAGE_DEBOUNCE_MS = 50;

/**
 * Traverse up the parent chain to find if this object belongs
 * to a clickable or hoverable scene node.
 *
 * Uses two lookup strategies (both O(1) per parent):
 * 1. Container groups are named "node:{name}" by SceneTree.tsx
 * 2. Object refs are mapped via nodeNameFromRef WeakMap
 */
function findInteractiveAncestor(
  object: THREE.Object3D,
  nodeNameFromRef: WeakMap<THREE.Object3D, string>,
  sceneTreeState: Record<
    string,
    { clickable?: boolean; hoverable?: boolean } | undefined
  >,
): { nodeName: string; isHoverable: boolean } | null {
  let current: THREE.Object3D | null = object;
  const nodePrefix = "node:";

  while (current) {
    // Check container group name (set by SceneTree.tsx)
    if (current.name.startsWith(nodePrefix)) {
      const nodeName = current.name.slice(nodePrefix.length);
      const node = sceneTreeState[nodeName];
      if (node?.clickable || node?.hoverable) {
        return { nodeName, isHoverable: node?.hoverable ?? false };
      }
    }

    // Check reverse map for object refs (O(1) via WeakMap)
    const refName = nodeNameFromRef.get(current);
    if (refName !== undefined) {
      const node = sceneTreeState[refName];
      if (node?.clickable || node?.hoverable) {
        return { nodeName: refName, isHoverable: node?.hoverable ?? false };
      }
    }

    current = current.parent;
  }
  return null;
}

/**
 * HoverDetectionLoop component
 *
 * Runs raycasting on each frame when the mouse has moved,
 * finds clickable/hoverable scene nodes under the cursor, and updates
 * the mutable hover state. Sends hover messages to server when state changes.
 */
export function HoverDetectionLoop() {
  const viewer = useViewer();
  const three = useThree();
  const interaction = useViewerInteractionMutable();
  const sceneGraph = useViewerSceneGraphMutable();
  const sendMessage = useMessageSender();

  const raycaster = new THREE.Raycaster();
  const mouseNDC = new THREE.Vector2();

  let lastRaycastTime = 0;
  let hasMouseMoved = false;
  let canvasRef: HTMLCanvasElement | null = null;

  // Track last hover message time for debouncing
  let lastHoverMessageTime = 0;
  // Track if node is hoverable for the current hover state
  let currentNodeIsHoverable = false;

  // Convert NDC to OpenCV coordinates (0 to 1)
  const toOpencvCoords = (): [number, number] => {
    return [
      (mouseNDC.x + 1) / 2,
      (1 - mouseNDC.y) / 2,
    ];
  };

  const sendHoverMessage = (
    nodeName: string,
    instanceId: number | null,
    rayOrigin: [number, number, number],
    rayDirection: [number, number, number],
    screenPos: [number, number],
    isEntering: boolean,
  ) => {
    // Check if node is actually hoverable before sending
    const node = viewer.sceneTreeStore.domainState[nodeName];
    if (!node?.hoverable) return;

    const now = performance.now();

    // Debounce: skip if too soon after last message (except allow leave events)
    if (now - lastHoverMessageTime < HOVER_MESSAGE_DEBOUNCE_MS && isEntering) {
      return;
    }

    lastHoverMessageTime = now;

    sendMessage({
      type: "SceneNodeHoverMessage",
      name: nodeName,
      instance_index: instanceId,
      ray_origin: rayOrigin,
      ray_direction: rayDirection,
      screen_pos: screenPos,
      is_entering: isEntering,
    });
  };

  const handlePointerMove = (
    canvas: HTMLCanvasElement,
    e: PointerEvent,
  ) => {
    const rect = canvas.getBoundingClientRect();
    // Convert to NDC (-1 to 1)
    mouseNDC.x = ((e.clientX - rect.left) / canvas.clientWidth) * 2 - 1;
    mouseNDC.y = -((e.clientY - rect.top) / canvas.clientHeight) * 2 + 1;
    hasMouseMoved = true;
  };

  const handlePointerLeave = () => {
    const prevName = interaction.hoveredNodeName;
    const prevInstanceId = interaction.hoveredInstanceId;

    // Send hover leave if we were hovering something hoverable
    if (prevName !== null && currentNodeIsHoverable) {
      sendHoverMessage(
        prevName,
        prevInstanceId,
        [0, 0, 0], // Ray info not meaningful for leave
        [0, 0, 1],
        [0, 0],
        false, // is_entering = false
      );
    }

    // Clear hover state
    interaction.hoveredNodeName = null;
    interaction.hoveredInstanceId = null;
    currentNodeIsHoverable = false;
    viewer.setCanvasCursor("auto");
    hasMouseMoved = false;
  };

  onMount(() => {
    canvasRef = three.gl.domElement;
    if (canvasRef) {
      const canvas = canvasRef;
      const handleCanvasPointerMove = (event: PointerEvent) =>
        handlePointerMove(canvas, event);
      canvas.addEventListener("pointermove", handleCanvasPointerMove);
      canvasRef.addEventListener("pointerleave", handlePointerLeave);

      onCleanup(() => {
        canvas.removeEventListener("pointermove", handleCanvasPointerMove);
        canvas.removeEventListener("pointerleave", handlePointerLeave);
      });
    }
  });

  // Run raycasting in frame loop
  useFrame(() => {
    const now = performance.now();

    // Throttle raycasting
    if (now - lastRaycastTime < RAYCAST_INTERVAL_MS) return;
    if (!hasMouseMoved) return;

    hasMouseMoved = false;
    lastRaycastTime = now;

    const camera = three.camera;
    const scene = three.scene;
    if (!camera || !scene) return;

    // Don't raycast during scene pointer interactions (drag/select)
    if (interaction.scenePointerInfo.enabled) {
      return;
    }

    raycaster.setFromCamera(mouseNDC, camera);
    const intersects = raycaster.intersectObjects(scene.children, true);

    let hoveredName: string | null = null;
    let hoveredInstanceId: number | null = null;
    let isHoverable = false;

    for (const intersect of intersects) {
      // Skip invisible objects
      if (!intersect.object.visible) continue;

      const result = findInteractiveAncestor(
        intersect.object,
        sceneGraph.nodeNameFromRef,
        viewer.sceneTreeStore.domainState,
      );

      if (result) {
        hoveredName = result.nodeName;
        hoveredInstanceId = intersect.instanceId ?? null;
        isHoverable = result.isHoverable;
        break;
      }
    }

    // Check for hover state changes
    const prevName = interaction.hoveredNodeName;
    const prevInstanceId = interaction.hoveredInstanceId;

    // Update mutable state
    interaction.hoveredNodeName = hoveredName;
    interaction.hoveredInstanceId = hoveredInstanceId;

    // Update cursor if hover state changed
    if (prevName !== hoveredName) {
      viewer.setCanvasCursor(hoveredName ? "pointer" : "auto");
    }

    // Send hover messages on state change
    if (prevName !== hoveredName || prevInstanceId !== hoveredInstanceId) {
      // Convert ray from Three.js world coordinates to viser coordinates for the backend
      const viserRay = rayToViserCoords(raycaster.ray);
      const rayOrigin: [number, number, number] = [...viserRay.origin];
      const rayDirection: [number, number, number] = [...viserRay.direction];
      const screenPos = toOpencvCoords();

      // Send hover_leave for previous node (if it was hoverable)
      if (prevName !== null && currentNodeIsHoverable) {
        sendHoverMessage(
          prevName,
          prevInstanceId,
          rayOrigin,
          rayDirection,
          screenPos,
          false,
        );
      }

      // Update hoverable tracking
      currentNodeIsHoverable = isHoverable;

      // Send hover_enter for new node (if it's hoverable)
      if (hoveredName !== null && isHoverable) {
        sendHoverMessage(
          hoveredName,
          hoveredInstanceId,
          rayOrigin,
          rayDirection,
          screenPos,
          true,
        );
      }
    }
  });

  // This component renders nothing - it just runs the frame loop
  return null;
}
