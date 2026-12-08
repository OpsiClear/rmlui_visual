/**
 * Viewer3DViewport - Extracted 3D viewport components from SolidApp.tsx
 *
 * Contains the main 3D canvas, 2D overlay canvas, background image,
 * scene sync helpers, fog/environment/lights, and all pointer-event
 * message senders that are used exclusively by the viewport.
 */

import {
  type Component,
  createEffect,
  createMemo,
  createSignal,
  type JSX,
  onCleanup,
  onMount,
  Show,
} from "solid-js";
import * as THREE from "three";

// Context
import {
  useMessageSender,
  useViewer,
  useViewerInteractionMutable,
  useViewerViewportMutable,
} from "../context/ViewerContext.tsx";

// Three.js canvas wrapper
import { Canvas, type ThreeState, useFrame, useThree } from "../three/index.ts";
import {
  bindThreeStateToViewerMutable,
  clearThreeStateFromViewerMutable,
} from "../three/viewerMutableBindings.ts";

// 3D sub-components
import { SceneTree } from "./SceneTree.tsx";
import { DocumentSceneLayer } from "./DocumentSceneLayer.tsx";
import { SynchronizedCameraControls } from "./CameraControls.tsx";
import { DocumentViewportSettingsSync } from "./DocumentViewportSettingsSync.tsx";
import { OrbitOriginTool } from "./OrbitOriginTool.tsx";
import { SparkSplatManager } from "./splatting/SparkSplatRenderer.tsx";
import SceneGuiContainers from "./SceneGuiContainers.tsx";
import { WebGLStats } from "./WebGLStats.tsx";
import { ViewerHelpers, ViewerToolbar } from "./ViewerToolbar.tsx";
import { TimelineBar } from "./timeline/index.ts";
import { SceneTabBar } from "./SceneTabBar.tsx";
import { HoverDetectionLoop } from "./HoverDetection.tsx";
import { EmptyStateHint } from "./EmptyStateHint.tsx";
import { applySceneFog } from "./sceneFog.ts";
import {
  applyBackgroundImageFlags,
  applyEnvironmentMapState,
  disposeTextureValue,
  loadEnvironmentMapTexture,
  loadImageTexture,
  replaceBackgroundTexture,
} from "./environmentRuntime.ts";
import {
  applyViewportPostFxState,
  createViewportPostFxComposer,
  isViewportPostFxActive,
} from "./viewportPostFxRuntime.ts";

// App hooks
import { useViewer3DEnvironmentState } from "../apps/hooks/index.ts";

// Utilities
import { shouldIgnoreKeyboardTargets } from "../utils/keyboardEventUtils.ts";
import { LogCategory, logger } from "../utils/logger.ts";
import {
  drawPaintFeedback,
  drawPolygonFeedback,
  ndcFromPointerXy,
  sendClickMessage,
  sendPaintSelectMessage,
  sendPolygonSelectMessage,
  sendRectSelectMessage,
  sendSceneNodeClickMessage,
  type ViewportOverlayRuntime,
  type ViewportPointerMessageRuntime,
} from "./viewportInteractionUtils.ts";

// UI
import HoverTooltip from "../solid-components/HoverTooltip.tsx";
import { useUiDebugLabel } from "../solid-components/uiDebugLabel.ts";

// ======= Components =======

/**
 * Main 3D canvas component.
 */
const ViewerCanvas: Component<{ children?: JSX.Element }> = (props) => {
  const viewer = useViewer();
  const viewport = useViewerViewportMutable();
  const interaction = useViewerInteractionMutable();
  const sendMessage = useMessageSender();
  const debug = useUiDebugLabel();
  const pointerRuntime: ViewportPointerMessageRuntime = {
    viewport,
    interaction,
    sceneTreeState: viewer.sceneTreeStore.domainState,
  };
  const overlayRuntime: ViewportOverlayRuntime = {
    viewport,
    interaction,
  };
  let canvasContainerRef: HTMLDivElement | undefined;
  let currentThreeState: Pick<ThreeState, "camera" | "gl" | "scene"> | null =
    null;
  const [renderFrame, setRenderFrame] = createSignal<
    ((state: ThreeState) => boolean) | undefined
  >(undefined);
  const setRenderFrameOverride = (
    callback: ((state: ThreeState) => boolean) | undefined,
  ) => {
    setRenderFrame(() => callback);
  };

  const getPointerInfo = () => interaction.scenePointerInfo;
  const isDragging = () => getPointerInfo().isDragging;
  const setIsDragging = (value: boolean) => {
    getPointerInfo().isDragging = value;
  };
  const dragStart = () => getPointerInfo().dragStart;
  const setDragStart = (value: [number, number]) => {
    getPointerInfo().dragStart = value;
  };
  const dragEnd = () => getPointerInfo().dragEnd;
  const setDragEnd = (value: [number, number]) => {
    getPointerInfo().dragEnd = value;
  };

  // Canvas focus/hover state for keyboard event handling
  // Keyboard events are ONLY sent to backend when canvas is focused or hovered
  const [canvasFocused, setCanvasFocused] = createSignal(false);
  const [canvasHovered, setCanvasHovered] = createSignal(false);

  // Polygon and paint state now stored in interaction.scenePointerInfo
  // - polygonVertices: [number, number][]
  // - paintPath: [number, number][]

  // Keyboard event handling - WHITELIST approach
  // Only process keyboard events when canvas area is active (focused or hovered)
  // This prevents keyboard capture when typing in sidebar inputs
  createEffect(() => {
    const handleKeyDown = (e: KeyboardEvent) => {
      const pointerInfo = interaction.scenePointerInfo;

      // Handle Escape to cancel ANY selection mode
      // This works globally when any selection mode is active
      if (e.key === "Escape" && pointerInfo.enabled) {
        e.preventDefault();

        // Create a synthetic PointerEvent for the cancel message
        const syntheticEvent = {
          ctrlKey: e.ctrlKey,
          shiftKey: e.shiftKey,
          altKey: e.altKey,
          metaKey: e.metaKey,
          button: 0,
        } as PointerEvent;

        // Send cancel message based on mode type
        if (pointerInfo.enabled === "paint-select") {
          sendPaintSelectMessage(
            sendMessage,
            pointerRuntime,
            [],
            pointerInfo.paintBrushSize,
            syntheticEvent,
            true,
          );
          pointerInfo.paintPath = [];
        } else if (pointerInfo.enabled === "click") {
          sendClickMessage(
            sendMessage,
            pointerRuntime,
            [0, 0],
            syntheticEvent,
            true,
          );
        } else if (pointerInfo.enabled === "rect-select") {
          sendRectSelectMessage(
            sendMessage,
            pointerRuntime,
            [0, 0],
            [0, 0],
            syntheticEvent,
            true,
          );
        } else if (pointerInfo.enabled === "polygon-select") {
          sendPolygonSelectMessage(sendMessage, pointerRuntime, [], e, true);
          pointerInfo.polygonVertices = [];
        }

        // Clear all state
        pointerInfo.canClose = false;
        pointerInfo.currentMousePos = null;

        // Clear canvas
        const ctx = viewport.canvas2d?.getContext("2d");
        if (ctx) {
          ctx.clearRect(0, 0, ctx.canvas.width, ctx.canvas.height);
        }

        // Re-enable camera
        if (viewport.cameraControl) {
          viewport.cameraControl.enabled = true;
        }

        // Reset dragging state
        setDragStart([0, 0]);
        setDragEnd([0, 0]);
        setIsDragging(false);
        return;
      }

      // Handle polygon selection keyboard controls (Enter to finalize, Backspace to undo)
      // These work globally when polygon mode is active
      if (
        pointerInfo.enabled === "polygon-select" &&
        pointerInfo.polygonMode === "discrete"
      ) {
        if (e.key === "Enter") {
          e.preventDefault();
          const vertices = pointerInfo.polygonVertices;
          if (vertices.length >= 3) {
            sendPolygonSelectMessage(
              sendMessage,
              pointerRuntime,
              vertices,
              e,
            );
          }
          // Clear polygon state and canvas
          pointerInfo.polygonVertices = [];
          pointerInfo.canClose = false;
          pointerInfo.currentMousePos = null;
          const ctx = viewport.canvas2d?.getContext("2d");
          if (ctx) {
            ctx.clearRect(0, 0, ctx.canvas.width, ctx.canvas.height);
          }
          // Re-enable camera
          if (viewport.cameraControl) {
            viewport.cameraControl.enabled = true;
          }
          return;
        } else if (e.key === "Backspace" || e.key === "Delete") {
          e.preventDefault();
          // Undo last vertex
          const vertices = pointerInfo.polygonVertices;
          if (vertices.length > 0) {
            vertices.pop();
            pointerInfo.canClose = false; // Reset can-close state
            // Redraw or clear canvas
            const ctx = viewport.canvas2d?.getContext("2d");
            if (vertices.length > 0) {
              drawPolygonFeedback(overlayRuntime, vertices);
            } else if (ctx) {
              ctx.clearRect(0, 0, ctx.canvas.width, ctx.canvas.height);
            }
          }
          return;
        }
      }

      const keyboardInfo = interaction.keyboardInfo;

      // Handle custom keyboard events
      if (keyboardInfo.enabled) {
        // Two-layer check for keyboard event handling:
        // 1. WHITELIST: Canvas must be active (focused or hovered)
        // 2. BLACKLIST: No editable element should be focused (e.g., text input in sidebar)

        // Layer 1: Canvas must be active
        if (!canvasFocused() && !canvasHovered()) {
          return;
        }

        // Layer 2: Don't capture if user is in an editable element
        // Uses industry-standard pattern from Mousetrap/hotkeys-js
        if (
          shouldIgnoreKeyboardTargets({
            activeElement: document.activeElement as HTMLElement | null,
            target: e.target as HTMLElement | null,
          })
        ) {
          return;
        }

        // Check if key matches filter (if filter is set)
        if (
          keyboardInfo.keyFilter !== null && e.key !== keyboardInfo.keyFilter
        ) {
          return;
        }

        // Send keyboard event to backend
        sendMessage({
          type: "KeyboardEventMessage",
          key: e.key,
          code: e.code,
          ctrl_key: e.ctrlKey,
          shift_key: e.shiftKey,
          alt_key: e.altKey,
          meta_key: e.metaKey,
          repeat: e.repeat,
        });
      }
    };

    globalThis.addEventListener("keydown", handleKeyDown);
    onCleanup(() => globalThis.removeEventListener("keydown", handleKeyDown));
  });

  // Apply canvas cursor reactively when the signal changes
  createEffect(() => {
    const cursor = viewer.canvasCursor();
    const canvas = viewport.canvas;
    if (canvas) {
      canvas.style.cursor = cursor;
    }
  });

  const handlePointerDown = (e: PointerEvent) => {
    // If TransformControls is active, let it handle the event
    // Note: Main camera lock is in CameraControls.tsx (checks transformControlsHovered flag)
    // This is a backup that prevents selection mode from interfering
    if (interaction.transformControlsHovered) {
      return;
    }

    const pointerInfo = interaction.scenePointerInfo;
    // Only handle selection mode when explicitly enabled
    // When false or undefined, let camera controls handle the pointer events
    if (!pointerInfo.enabled) return;

    // Double-click and right-click modes are handled by their own event handlers
    // Don't interfere with drag state for these modes
    if (
      pointerInfo.enabled === "double_click" ||
      pointerInfo.enabled === "right_click"
    ) {
      return;
    }

    const canvas = viewport.canvas;
    if (!canvas) return;

    const canvasBbox = canvas.getBoundingClientRect();
    const pointerXy: [number, number] = [
      e.clientX - canvasBbox.left,
      e.clientY - canvasBbox.top,
    ];

    if (ndcFromPointerXy(viewport.canvas, pointerXy) === null) return;

    // Handle polygon discrete mode: click to add vertices
    if (
      pointerInfo.enabled === "polygon-select" &&
      pointerInfo.polygonMode === "discrete"
    ) {
      // WCAG 2.5.8: Touch targets should be 24-44px
      const isMobile = "ontouchstart" in window;
      const CLOSE_THRESHOLD = isMobile ? 24 : 15; // pixels
      const vertices = pointerInfo.polygonVertices;

      // Check if clicking near first vertex to close polygon
      if (vertices.length >= 3) {
        const first = vertices[0];
        const dist = Math.hypot(
          pointerXy[0] - first[0],
          pointerXy[1] - first[1],
        );

        if (dist < CLOSE_THRESHOLD) {
          // Complete polygon!
          sendPolygonSelectMessage(
            sendMessage,
            pointerRuntime,
            vertices,
            e,
          );
          // Clean up state
          pointerInfo.polygonVertices = [];
          pointerInfo.canClose = false;
          pointerInfo.currentMousePos = null;
          const ctx = viewport.canvas2d?.getContext("2d");
          if (ctx) {
            ctx.clearRect(0, 0, ctx.canvas.width, ctx.canvas.height);
          }
          // Re-enable camera
          if (viewport.cameraControl) {
            viewport.cameraControl.enabled = true;
          }
          return;
        }
      }

      // Disable camera on first vertex placement
      if (vertices.length === 0 && viewport.cameraControl) {
        viewport.cameraControl.enabled = false;
      }

      // Add vertex to polygon and draw feedback
      vertices.push(pointerXy);
      drawPolygonFeedback(overlayRuntime, vertices);
      return; // Don't start drag for discrete polygon mode
    }

    // Only process left-click (button 0) for selection modes
    // Right-click (button 2) will be handled in pointerUp to cancel/exit
    if (e.button !== 0) return;

    setDragStart(pointerXy);
    setDragEnd(pointerXy);

    if (isDragging()) return;

    setIsDragging(true);

    // Capture pointer so move/up events fire even when pointer leaves the canvas.
    // Without this, releasing the mouse outside the canvas leaves the system in
    // a stuck state (isDragging stays true, camera stays disabled).
    canvas.setPointerCapture(e.pointerId);

    // Initialize paint path with first point
    if (pointerInfo.enabled === "paint-select") {
      pointerInfo.paintPath = [pointerXy];
    }

    // Initialize continuous polygon path
    if (
      pointerInfo.enabled === "polygon-select" &&
      pointerInfo.polygonMode === "continuous"
    ) {
      pointerInfo.polygonVertices = [pointerXy];
    }

    // Disable camera controls during drag
    const cameraControl = viewport.cameraControl;
    if (cameraControl) {
      cameraControl.enabled = false;
    }

    // Clear 2D canvas (but not for discrete polygon mode which accumulates)
    const ctx = viewport.canvas2d?.getContext("2d");
    const isDiscretePolygon = pointerInfo.enabled === "polygon-select" &&
      pointerInfo.polygonMode === "discrete";
    if (ctx && !isDiscretePolygon) {
      ctx.clearRect(0, 0, ctx.canvas.width, ctx.canvas.height);
    }
  };

  const handlePointerMove = (e: PointerEvent) => {
    const pointerInfo = interaction.scenePointerInfo;
    if (!pointerInfo.enabled) return;

    const canvas = viewport.canvas;
    if (!canvas) return;

    const canvasBbox = canvas.getBoundingClientRect();
    const pointerXy: [number, number] = [
      e.clientX - canvasBbox.left,
      e.clientY - canvasBbox.top,
    ];

    // During a captured drag, clamp coordinates to canvas bounds so the
    // selection continues smoothly even when the pointer leaves the canvas.
    // Outside a drag, discard out-of-bounds events.
    if (ndcFromPointerXy(viewport.canvas, pointerXy) === null) {
      if (!isDragging()) return;
      pointerXy[0] = Math.max(0, Math.min(pointerXy[0], canvas.clientWidth));
      pointerXy[1] = Math.max(0, Math.min(pointerXy[1], canvas.clientHeight));
    }

    // Handle discrete polygon mode: track mouse for preview line (no drag required)
    if (
      pointerInfo.enabled === "polygon-select" &&
      pointerInfo.polygonMode === "discrete"
    ) {
      // WCAG 2.5.8: Touch targets should be 24-44px
      const isMobile = "ontouchstart" in window;
      const CLOSE_THRESHOLD = isMobile ? 24 : 15;
      const vertices = pointerInfo.polygonVertices;

      // Store current mouse position for dashed preview line
      pointerInfo.currentMousePos = pointerXy;

      // Check proximity to first vertex (for can-close highlight)
      if (vertices.length >= 3) {
        const first = vertices[0];
        const dist = Math.hypot(
          pointerXy[0] - first[0],
          pointerXy[1] - first[1],
        );
        pointerInfo.canClose = dist < CLOSE_THRESHOLD;
      } else {
        pointerInfo.canClose = false;
      }

      // Redraw feedback with updated mouse position
      if (vertices.length > 0) {
        drawPolygonFeedback(overlayRuntime, vertices);
      }
      return; // Discrete polygon handles its own feedback
    }

    // Handle paint-select mode: show brush cursor on hover (no drag required)
    if (pointerInfo.enabled === "paint-select" && !isDragging()) {
      // Store current mouse position for redraw after resize
      pointerInfo.currentMousePos = pointerXy;
      // Show brush cursor immediately when paint mode is enabled
      drawPaintFeedback(
        overlayRuntime,
        [],
        pointerInfo.paintBrushSize,
        pointerXy,
        pointerInfo.paintBrushColor,
      );
      return;
    }

    // For other modes, require dragging
    if (!isDragging()) return;

    setDragEnd(pointerXy);

    // Draw selection rectangle if in rect-select mode
    if (pointerInfo.enabled === "rect-select") {
      const ctx = viewport.canvas2d?.getContext("2d");
      if (!ctx) return;

      if (ctx.canvas.width === 0 || ctx.canvas.height === 0) {
        return;
      }

      const color = pointerInfo.paintBrushColor || "#228be6";
      ctx.clearRect(0, 0, ctx.canvas.width, ctx.canvas.height);
      ctx.beginPath();
      ctx.fillStyle = color;
      ctx.strokeStyle = color;
      ctx.globalAlpha = 0.2;
      ctx.fillRect(
        dragStart()[0],
        dragStart()[1],
        dragEnd()[0] - dragStart()[0],
        dragEnd()[1] - dragStart()[1],
      );
      ctx.globalAlpha = 1.0;
      ctx.stroke();
    }

    // Handle polygon continuous mode: collect path during drag
    if (
      pointerInfo.enabled === "polygon-select" &&
      pointerInfo.polygonMode === "continuous"
    ) {
      // Sample points along the drag path (limit density to avoid too many points)
      const vertices = pointerInfo.polygonVertices;
      if (vertices.length > 0) {
        const lastVertex = vertices[vertices.length - 1];
        const dx = pointerXy[0] - lastVertex[0];
        const dy = pointerXy[1] - lastVertex[1];
        const dist = Math.sqrt(dx * dx + dy * dy);
        if (dist > 5) { // Only add point if moved at least 5 pixels
          vertices.push(pointerXy);
        }
      }
      drawPolygonFeedback(overlayRuntime, vertices);
    }

    // Handle paint-select mode: collect path and draw brush preview during drag
    // (hover case is handled earlier, before isDragging() check)
    if (pointerInfo.enabled === "paint-select") {
      const path = pointerInfo.paintPath;
      if (path.length > 0) {
        const lastPoint = path[path.length - 1];
        const dx = pointerXy[0] - lastPoint[0];
        const dy = pointerXy[1] - lastPoint[1];
        const dist = Math.sqrt(dx * dx + dy * dy);
        if (dist > 3) { // Finer sampling for paint
          path.push(pointerXy);
        }
      }
      drawPaintFeedback(
        overlayRuntime,
        path,
        pointerInfo.paintBrushSize,
        pointerXy,
        pointerInfo.paintBrushColor,
      );
    }
  };

  const handleDoubleClick = (e: MouseEvent) => {
    const pointerInfo = interaction.scenePointerInfo;
    // Handle double-click when in click mode or double_click mode
    if (
      pointerInfo.enabled !== "click" && pointerInfo.enabled !== "double_click"
    ) return;

    const canvas = viewport.canvas;
    if (!canvas) return;

    const canvasBbox = canvas.getBoundingClientRect();
    const pointerXy: [number, number] = [
      e.clientX - canvasBbox.left,
      e.clientY - canvasBbox.top,
    ];

    if (ndcFromPointerXy(viewport.canvas, pointerXy) === null) return;

    // Send double-click message
    sendClickMessage(
      sendMessage,
      pointerRuntime,
      pointerXy,
      e,
      false,
      "double_click",
    );
  };

  const handleContextMenu = (e: MouseEvent) => {
    const pointerInfo = interaction.scenePointerInfo;

    // When any selection mode is active, suppress the context menu entirely.
    // Right-click cancellation is handled by handlePointerUp; opening a context
    // menu on top of that would block the user from clicking buttons immediately.
    if (
      pointerInfo.enabled &&
      pointerInfo.enabled !== "click" &&
      pointerInfo.enabled !== "right_click"
    ) {
      e.preventDefault();
      e.stopPropagation();
      return;
    }

    // Handle right-click when in click mode or right_click mode
    if (
      pointerInfo.enabled !== "click" && pointerInfo.enabled !== "right_click"
    ) return;

    // Prevent default context menu
    e.preventDefault();

    const canvas = viewport.canvas;
    if (!canvas) return;

    const canvasBbox = canvas.getBoundingClientRect();
    const pointerXy: [number, number] = [
      e.clientX - canvasBbox.left,
      e.clientY - canvasBbox.top,
    ];

    if (ndcFromPointerXy(viewport.canvas, pointerXy) === null) return;

    // Send right-click message
    sendClickMessage(
      sendMessage,
      pointerRuntime,
      pointerXy,
      e,
      false,
      "right_click",
    );
  };

  /**
   * Handle click events for scene node click detection.
   * This fires for all clicks on the canvas and sends SceneNodeClickMessage
   * when a clickable scene node is under the cursor.
   */
  const handleClick = (e: MouseEvent) => {
    // Don't handle scene node clicks if selection mode is active
    const pointerInfo = interaction.scenePointerInfo;
    if (pointerInfo.enabled) return;

    // Only handle left clicks
    if (e.button !== 0) return;

    const canvas = viewport.canvas;
    if (!canvas) return;

    const canvasBbox = canvas.getBoundingClientRect();
    const pointerXy: [number, number] = [
      e.clientX - canvasBbox.left,
      e.clientY - canvasBbox.top,
    ];

    // Try to send scene node click message
    sendSceneNodeClickMessage(sendMessage, pointerRuntime, pointerXy);
  };

  const handlePointerUp = (e: PointerEvent) => {
    const pointerInfo = interaction.scenePointerInfo;

    // Re-enable camera, but NOT if we're in discrete polygon mode with
    // vertices already placed — the camera should stay disabled between
    // vertex clicks until the polygon is completed or cancelled.
    const inDiscretePolygonDraw = pointerInfo.enabled === "polygon-select" &&
      pointerInfo.polygonMode === "discrete" &&
      pointerInfo.polygonVertices.length > 0;
    const cameraControl = viewport.cameraControl;
    if (cameraControl && !inDiscretePolygonDraw) {
      cameraControl.enabled = true;
    }
    if (!pointerInfo.enabled) return;

    // Handle right-click (button 2) to cancel/exit selection mode (except click mode which uses contextmenu)
    if (e.button === 2) {
      // In click mode, right-click is handled by contextmenu event
      if (pointerInfo.enabled === "click") {
        setDragStart([0, 0]);
        setDragEnd([0, 0]);
        setIsDragging(false);
        return;
      }

      // For other modes, send cancel message
      if (pointerInfo.enabled === "paint-select") {
        sendPaintSelectMessage(
          sendMessage,
          pointerRuntime,
          [],
          pointerInfo.paintBrushSize,
          e,
          true,
        );
        pointerInfo.paintPath = [];
      } else if (pointerInfo.enabled === "rect-select") {
        sendRectSelectMessage(
          sendMessage,
          pointerRuntime,
          [0, 0],
          [0, 0],
          e,
          true,
        );
      } else if (pointerInfo.enabled === "polygon-select") {
        sendPolygonSelectMessage(sendMessage, pointerRuntime, [], e, true);
        pointerInfo.polygonVertices = [];
      }
      // Clear canvas
      const ctx = viewport.canvas2d?.getContext("2d");
      if (ctx && ctx.canvas.width !== 0 && ctx.canvas.height !== 0) {
        ctx.clearRect(0, 0, ctx.canvas.width, ctx.canvas.height);
      }
      setDragStart([0, 0]);
      setDragEnd([0, 0]);
      setIsDragging(false);
      return;
    }

    // Left-click requires drag to have started
    if (!isDragging()) return;

    const ctx = viewport.canvas2d?.getContext("2d");
    if (ctx && ctx.canvas.width !== 0 && ctx.canvas.height !== 0) {
      ctx.clearRect(0, 0, ctx.canvas.width, ctx.canvas.height);
    }

    // Handle different selection modes
    if (pointerInfo.enabled === "click") {
      sendClickMessage(sendMessage, pointerRuntime, dragEnd(), e);
    } else if (pointerInfo.enabled === "rect-select") {
      sendRectSelectMessage(
        sendMessage,
        pointerRuntime,
        dragStart(),
        dragEnd(),
        e,
      );
    } else if (
      pointerInfo.enabled === "polygon-select" &&
      pointerInfo.polygonMode === "continuous"
    ) {
      // For continuous polygon: send on mouse up
      const vertices = pointerInfo.polygonVertices;
      if (vertices.length >= 3) {
        sendPolygonSelectMessage(
          sendMessage,
          pointerRuntime,
          vertices,
          e,
        );
      }
      pointerInfo.polygonVertices = [];
    } else if (pointerInfo.enabled === "paint-select") {
      // Send paint path on mouse up (single click works with 1 point)
      const path = pointerInfo.paintPath;
      if (path.length >= 1) {
        sendPaintSelectMessage(
          sendMessage,
          pointerRuntime,
          path,
          pointerInfo.paintBrushSize,
          e,
        );
      }
      pointerInfo.paintPath = [];
    }

    setDragStart([0, 0]);
    setDragEnd([0, 0]);
    setIsDragging(false);
  };

  // Emergency cleanup when the browser cancels the pointer (e.g., alt-tab,
  // system dialog, touch cancelled). Without this, isDragging stays true
  // and the camera stays disabled.
  const handlePointerCancel = (_e: PointerEvent) => {
    // Full cleanup: clear all drawing/interaction state
    const pointerInfo = interaction.scenePointerInfo;
    pointerInfo.paintPath = [];
    pointerInfo.polygonVertices = [];
    pointerInfo.canClose = false;
    pointerInfo.currentMousePos = null;

    // Clear the 2D canvas
    const ctx = viewport.canvas2d?.getContext("2d");
    if (ctx && ctx.canvas.width !== 0 && ctx.canvas.height !== 0) {
      ctx.clearRect(0, 0, ctx.canvas.width, ctx.canvas.height);
    }

    if (isDragging()) {
      setDragStart([0, 0]);
      setDragEnd([0, 0]);
      setIsDragging(false);
    }
    const cameraControl = viewport.cameraControl;
    if (cameraControl) {
      cameraControl.enabled = true;
    }
  };

  const handleCanvasCreated = (state: ThreeState) => {
    currentThreeState = state;
    bindThreeStateToViewerMutable({ viewport }, state);
  };

  onCleanup(() => {
    if (!currentThreeState) return;
    clearThreeStateFromViewerMutable({ viewport }, currentThreeState);
    currentThreeState = null;
  });

  return (
    <HoverTooltip text={debug.appendClientSuffix("3D Viewport")}>
      <div
        ref={canvasContainerRef}
        tabindex={0}
        style={{
          position: "relative",
          "z-index": "0",
          width: "100%",
          height: "100%",
          "box-sizing": "border-box",
          "padding-bottom": "var(--viser-timeline-safe-area, 0px)",
          outline: "none", // Remove focus outline (canvas has its own visual feedback)
        }}
        onMouseEnter={() => setCanvasHovered(true)}
        onMouseLeave={() => setCanvasHovered(false)}
        onFocus={() => setCanvasFocused(true)}
        onBlur={() => setCanvasFocused(false)}
      >
        <Canvas
          camera={{ position: [-3.0, 3.0, -3.0], near: 0.01, far: 1000.0 }}
          gl={{ preserveDrawingBuffer: true }}
          style={{ width: "100%", height: "100%" }}
          renderFrame={(state) => renderFrame()?.(state) ?? false}
          onPointerDown={handlePointerDown}
          onPointerMove={handlePointerMove}
          onPointerUp={handlePointerUp}
          onPointerCancel={handlePointerCancel}
          onClick={handleClick}
          onDblClick={handleDoubleClick}
          onContextMenu={handleContextMenu}
          shadows
          onCreated={handleCanvasCreated}
        >
          <BackgroundImage />
          <Show when={!viewer.layer1SessionActive()}>
            <BackgroundImageSync />
          </Show>
          <SceneContextSetter />
          <SynchronizedCameraControls />
          <OrbitOriginTool />
          <SparkSplatManager />
          {props.children}
          <SceneTree />
          <DocumentSceneLayer />
          <HoverDetectionLoop />
          <SceneGuiContainers mount={canvasContainerRef} />
          <Show when={!viewer.layer1SessionActive()}>
            <EnvironmentMapSync />
            <SceneFogSync />
            <DefaultLights />
            <ViewportPostFxSync setRenderFrame={setRenderFrameOverride} />
          </Show>
          <Show when={viewer.layer1SessionActive()}>
            <DocumentViewportSettingsSync
              setRenderFrame={setRenderFrameOverride}
            />
          </Show>
          <ViewerHelpers />
        </Canvas>
        <WebGLStats />
        <ViewerToolbar />
      </div>
    </HoverTooltip>
  );
};

/**
 * 2D canvas overlay for drawing selection rectangles.
 */
const Viewer2DCanvas: Component = () => {
  const viewport = useViewerViewportMutable();
  const interaction = useViewerInteractionMutable();
  const overlayRuntime: ViewportOverlayRuntime = {
    viewport,
    interaction,
  };
  let canvasRef: HTMLCanvasElement | undefined;

  onMount(() => {
    if (!canvasRef) return;

    // Set initial dimensions from parent element FIRST (fallback for ResizeObserver delay)
    const parent = canvasRef.parentElement;
    if (parent) {
      const rect = parent.getBoundingClientRect();
      const width = Math.floor(rect.width);
      const height = Math.floor(rect.height);
      if (width > 0 && height > 0) {
        canvasRef.width = width;
        canvasRef.height = height;
      }
    }

    // THEN assign to the viewport overlay canvas to ensure no drawing happens on zero-dimension canvas
    viewport.canvas2d = canvasRef;

    // Create a resize observer to update canvas dimensions
    const resizeObserver = new ResizeObserver((entries) => {
      const entry = entries[0];
      if (!entry) return;
      const width = Math.floor(entry.contentRect.width);
      const height = Math.floor(entry.contentRect.height);
      if (!canvasRef || width === 0 || height === 0) return;

      // Only update if dimensions actually changed (avoids constant clearing)
      if (canvasRef.width === width && canvasRef.height === height) return;

      // Setting width/height clears the canvas, so we need to redraw after
      canvasRef.width = width;
      canvasRef.height = height;

      // Redraw active feedback after resize
      const pointerInfo = interaction.scenePointerInfo;
      if (
        pointerInfo.enabled === "polygon-select" &&
        pointerInfo.polygonVertices.length > 0
      ) {
        drawPolygonFeedback(overlayRuntime, pointerInfo.polygonVertices);
      } else if (pointerInfo.enabled === "paint-select") {
        if (pointerInfo.paintPath.length > 0) {
          drawPaintFeedback(
            overlayRuntime,
            pointerInfo.paintPath,
            pointerInfo.paintBrushSize,
            pointerInfo.paintPath[pointerInfo.paintPath.length - 1],
            pointerInfo.paintBrushColor,
          );
        } else if (pointerInfo.currentMousePos) {
          drawPaintFeedback(
            overlayRuntime,
            [],
            pointerInfo.paintBrushSize,
            pointerInfo.currentMousePos,
            pointerInfo.paintBrushColor,
          );
        }
      }

      // Trigger camera update after resize
      if (viewport.sendCamera) {
        viewport.sendCamera();
      }
    });

    resizeObserver.observe(canvasRef);
    onCleanup(() => {
      resizeObserver.disconnect();
      if (viewport.canvas2d === canvasRef) {
        viewport.canvas2d = null;
      }
    });
  });

  return (
    <canvas
      ref={canvasRef}
      style={{
        position: "absolute",
        top: "0",
        left: "0",
        "z-index": "10", // High enough to be above Three.js canvas
        width: "100%",
        height: "100%",
        "pointer-events": "none",
      }}
    />
  );
};

/**
 * Background image component with depth support.
 */
const BackgroundImage: Component = () => {
  const viewport = useViewerViewportMutable();
  const three = useThree();
  let meshRef: THREE.Mesh | undefined;

  // Shader for background image with depth
  const shaders = createMemo(() => ({
    vert: `
      varying vec2 vUv;
      void main() {
        vUv = uv;
        gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.0);
      }
    `,
    frag: `
      #include <packing>
      precision highp float;
      precision highp int;

      varying vec2 vUv;
      uniform sampler2D colorMap;
      uniform sampler2D depthMap;
      uniform float cameraNear;
      uniform float cameraFar;
      uniform bool enabled;
      uniform bool hasDepth;

      float readDepth(sampler2D depthMap, vec2 coord) {
        vec4 rgbPacked = texture(depthMap, coord);
        float depth = rgbPacked.b * 0.00255 + rgbPacked.g * 0.6528 + rgbPacked.r * 167.1168;
        return depth;
      }

      void main() {
        if (!enabled) {
          discard;
        }
        vec4 color = texture(colorMap, vUv);
        gl_FragColor = vec4(color.rgb, 1.0);

        float bufDepth;
        if(hasDepth){
          float depth = readDepth(depthMap, vUv);
          bufDepth = viewZToPerspectiveDepth(-depth, cameraNear, cameraFar);
        } else {
          bufDepth = 1.0;
        }
        gl_FragDepth = bufDepth;
      }
    `,
  }));

  const backgroundMaterial = createMemo(() => {
    const shader = shaders();
    return new THREE.ShaderMaterial({
      fragmentShader: shader.frag,
      vertexShader: shader.vert,
      uniforms: {
        enabled: { value: false },
        depthMap: { value: null },
        colorMap: { value: null },
        cameraNear: { value: null },
        cameraFar: { value: null },
        hasDepth: { value: false },
      },
    });
  });

  createEffect(() => {
    viewport.backgroundMaterial = backgroundMaterial();
  });

  // Update position and rotation in render loop
  useFrame(() => {
    const camera = viewport.camera;
    if (!camera || !(camera instanceof THREE.PerspectiveCamera) || !meshRef) {
      return;
    }

    // Position behind camera
    const lookdir = camera.getWorldDirection(new THREE.Vector3());
    meshRef.position.copy(camera.position).addScaledVector(lookdir, 1.0);
    meshRef.quaternion.copy(camera.quaternion);

    // Size based on camera parameters
    const f = camera.getFocalLength();
    meshRef.scale.set(
      camera.getFilmWidth() / f,
      camera.getFilmHeight() / f,
      1.0,
    );

    // Update shader uniforms
    const material = backgroundMaterial();
    material.uniforms.cameraNear.value = camera.near;
    material.uniforms.cameraFar.value = camera.far;
  });

  onMount(() => {
    if (!three?.scene) return;

    // Create mesh imperatively (SolidJS doesn't have a Three.js reconciler like R3F)
    const geometry = new THREE.PlaneGeometry(1, 1);
    meshRef = new THREE.Mesh(geometry, backgroundMaterial());
    three.scene.add(meshRef);

    onCleanup(() => {
      if (viewport.backgroundMaterial === backgroundMaterial()) {
        viewport.backgroundMaterial = null;
      }
      disposeTextureValue(backgroundMaterial().uniforms.colorMap.value);
      disposeTextureValue(backgroundMaterial().uniforms.depthMap.value);
      if (meshRef && three.scene) {
        three.scene.remove(meshRef);
        geometry.dispose();
      }
    });
  });

  return null;
};

/**
 * BackgroundImageSync component - applies queued background image messages
 * once the background material exists.
 */
const BackgroundImageSync: Component = () => {
  const viewport = useViewerViewportMutable();
  const env = useViewer3DEnvironmentState();
  const backgroundImageState = env.backgroundImage;
  const textureLoader = new THREE.TextureLoader();
  let loadGeneration = 0;

  createEffect(() => {
    const material = viewport.backgroundMaterial;
    const message = backgroundImageState();
    if (!material) {
      return;
    }

    const generation = ++loadGeneration;
    applyBackgroundImageFlags(material, message);

    if (!message || message.rgb_data === null) {
      replaceBackgroundTexture(material, "colorMap", null);
      replaceBackgroundTexture(material, "depthMap", null);
      return;
    }

    void Promise.all([
      loadImageTexture(textureLoader, message.rgb_data, message.format, {
        colorSpace: THREE.SRGBColorSpace,
      }),
      loadImageTexture(textureLoader, message.depth_data, message.format),
    ]).then(([colorTexture, depthTexture]) => {
      if (
        generation !== loadGeneration ||
        viewport.backgroundMaterial !== material
      ) {
        disposeTextureValue(colorTexture);
        disposeTextureValue(depthTexture);
        return;
      }

      replaceBackgroundTexture(material, "colorMap", colorTexture);
      replaceBackgroundTexture(material, "depthMap", depthTexture);
      applyBackgroundImageFlags(material, message);
    }).catch((error) => {
      logger.error(
        LogCategory.THREE,
        "Failed to apply background image message:",
        error,
      );
    });
  });

  onCleanup(() => {
    loadGeneration += 1;
    const material = viewport.backgroundMaterial;
    if (!material) {
      return;
    }
    replaceBackgroundTexture(material, "colorMap", null);
    replaceBackgroundTexture(material, "depthMap", null);
    applyBackgroundImageFlags(material, null);
  });

  return null;
};

/**
 * Helper component to sync scene and camera state.
 */
const SceneContextSetter: Component = () => {
  const viewport = useViewerViewportMutable();
  const three = useThree();

  createEffect(() => {
    if (three) {
      viewport.scene = three.scene;
      viewport.camera = three.camera;
    }
  });

  return null;
};

/**
 * SceneFogSync component - applies scene fog from the Viewer3D server state.
 */
const SceneFogSync: Component = () => {
  const three = useThree();
  const env = useViewer3DEnvironmentState();
  const fogState = env.fog;

  createEffect(() => {
    if (!three?.scene) return;
    applySceneFog(three.scene, fogState());
  });

  onCleanup(() => {
    if (three?.scene) {
      three.scene.fog = null;
    }
  });

  return null;
};

/**
 * EnvironmentMapSync component - loads and applies documented HDRI presets.
 */
const EnvironmentMapSync: Component = () => {
  const viewport = useViewerViewportMutable();
  const three = useThree();
  const env = useViewer3DEnvironmentState();
  const environmentMapState = env.environmentMap;
  let loadGeneration = 0;

  createEffect(() => {
    const scene = three?.scene;
    const renderer = viewport.gl;
    const environmentMap = environmentMapState();
    if (!scene || !renderer || !environmentMap) {
      return;
    }

    const generation = ++loadGeneration;
    void loadEnvironmentMapTexture(renderer, environmentMap.hdri).then(
      (texture) => {
        if (generation !== loadGeneration || !three?.scene) {
          return;
        }
        applyEnvironmentMapState(scene, environmentMap, texture);
      },
    ).catch((error) => {
      logger.error(
        LogCategory.THREE,
        "Failed to load environment map:",
        error,
      );
      applyEnvironmentMapState(scene, environmentMap, null);
    });
  });

  onCleanup(() => {
    loadGeneration += 1;
    const envMap = environmentMapState();
    if (three?.scene && envMap) {
      applyEnvironmentMapState(three.scene, envMap, null);
    }
  });

  return null;
};

/**
 * DefaultLights component - handles environment map and lights.
 */
const DefaultLights: Component = () => {
  const three = useThree();
  const env = useViewer3DEnvironmentState();

  const enableDefaultLights = env.enableDefaultLights;
  const enableDefaultLightsShadows = env.enableDefaultLightsShadows;

  // Store light references
  let mainLight: THREE.DirectionalLight | undefined;
  let fillLight: THREE.DirectionalLight | undefined;

  // Create lights imperatively (SolidJS doesn't have a Three.js reconciler)
  onMount(() => {
    if (!three?.scene) return;

    mainLight = new THREE.DirectionalLight(0xffffff, 3.0);
    mainLight.position.set(-0.2, 1.0, -0.2);
    mainLight.castShadow = enableDefaultLightsShadows();

    fillLight = new THREE.DirectionalLight(0xffffff, 0.4);
    fillLight.position.set(0, -1, 0);
    fillLight.castShadow = false;

    // Add lights immediately if enabled
    if (enableDefaultLights()) {
      three.scene.add(mainLight);
      three.scene.add(fillLight);
    }

    onCleanup(() => {
      if (mainLight && three.scene) three.scene.remove(mainLight);
      if (fillLight && three.scene) three.scene.remove(fillLight);
    });
  });

  // Reactively add/remove lights based on enableDefaultLights changes
  createEffect(() => {
    if (!three?.scene || !mainLight || !fillLight) return;

    if (enableDefaultLights()) {
      // Only add if not already in scene
      if (!mainLight.parent) three.scene.add(mainLight);
      if (!fillLight.parent) three.scene.add(fillLight);
    } else {
      three.scene.remove(mainLight);
      three.scene.remove(fillLight);
    }
  });

  // Update shadow casting reactively
  createEffect(() => {
    if (mainLight) {
      mainLight.castShadow = enableDefaultLightsShadows();
    }
  });

  return null; // No DOM output
};

const ViewportPostFxSync: Component<{
  setRenderFrame: (
    callback: ((state: ThreeState) => boolean) | undefined,
  ) => void;
}> = (props) => {
  const three = useThree();
  const env = useViewer3DEnvironmentState();
  const postFxState = env.postFx;
  let currentPostFx = postFxState();

  createEffect(() => {
    currentPostFx = postFxState();
  });

  onMount(() => {
    const composer = createViewportPostFxComposer(
      three.gl,
      three.scene,
      three.camera,
    );

    props.setRenderFrame((state) => {
      if (!isViewportPostFxActive(currentPostFx)) {
        return false;
      }

      applyViewportPostFxState(
        composer,
        state.scene,
        state.camera,
        currentPostFx,
        state.size.width,
        state.size.height,
      );
      composer.composer.render();
      return true;
    });

    onCleanup(() => {
      props.setRenderFrame(undefined);
      composer.dispose();
    });
  });

  return null;
};

// ======= Public export =======

/**
 * Viewer3DViewport - the complete 3D viewport.
 *
 * Composes the Three.js canvas (ViewerCanvas) with the 2D overlay canvas
 * (Viewer2DCanvas) used for selection feedback. Children are forwarded into
 * the Three.js scene so callers can inject per-frame handlers such as
 * FrameSynchronizedMessageHandler.
 *
 * When multiple scenes exist, a VSCode-style tab bar appears above the canvas.
 */
export const Viewer3DViewport: Component<{ children?: JSX.Element }> = (
  props,
) => {
  const viewer = useViewer();
  // Single predicate shared by the safe-area CSS variable and the mount
  // `<Show>` below — keeping these in sync avoids reserving canvas space
  // for a timeline that won't render (e.g. controller.visible()=true while
  // controller.duration()=0 at startup or on an empty scene).
  const timelineOverlayOpen = () => {
    const controller = viewer.timelineOverlayController();
    return controller !== null &&
      controller.visible() &&
      controller.duration() > 0 &&
      viewer.timelinePanelOpen();
  };
  const timelineSafeArea = () =>
    timelineOverlayOpen() ? "clamp(8rem, 32vh, 16rem)" : "0px";

  return (
    <div
      style={{
        display: "flex",
        "flex-direction": "column",
        width: "100%",
        height: "100%",
      }}
    >
      <SceneTabBar />
      <div
        style={{
          flex: "1",
          position: "relative",
          // `min-width: 0` is the keystone of the canvas/left-panel layout:
          // without it, the flex item defaults to `min-width: auto`, which
          // refuses to shrink below its content's intrinsic width. Anything
          // inside (Three.js canvas, the timeline editor with its grid
          // columns and minimum-width playhead badge, lane segments, …)
          // can then push this flex item wider than the canvas grid cell.
          // Once that happens, the children's positioning context — the
          // ViewerCanvas / TimelineBar — resolves `left: 0` against an
          // oversized box that extends under the left panel, and content
          // visually "leaks" into the adjacent panel even with
          // `overflow: hidden` lower down. Bounding the flex item to its
          // grid cell width here is the single structural fix that keeps
          // every descendant inside the canvas area.
          "min-width": "0",
          "min-height": "0",
          "--viser-timeline-safe-area": timelineSafeArea(),
        }}
      >
        <Viewer2DCanvas />
        <ViewerCanvas>{props.children}</ViewerCanvas>
        <Show
          when={viewer.messageSource !== "standalone" &&
            !viewer.layer1SessionActive()}
        >
          <EmptyStateHint />
        </Show>
        <Show when={timelineOverlayOpen()}>
          <TimelineBar {...viewer.timelineOverlayController()!} />
        </Show>
      </div>
    </div>
  );
};
