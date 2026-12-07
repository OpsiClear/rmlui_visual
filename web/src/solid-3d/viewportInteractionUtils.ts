import * as THREE from "three";

import type { Message } from "../WebsocketMessages.ts";
import { rayToViserCoords } from "../utils/coordinateTransforms.ts";

export type ViewportMessageSender = (message: Message) => void;

export interface ViewportPointerMessageRuntime {
  viewport: {
    canvas: HTMLCanvasElement | null;
    camera: THREE.PerspectiveCamera | null;
  };
  interaction: {
    hoveredNodeName: string | null;
    hoveredInstanceId: number | null;
  };
  sceneTreeState: Record<
    string,
    { clickable?: boolean; hoverable?: boolean } | undefined
  >;
}

export interface ViewportOverlayRuntime {
  viewport: {
    canvas2d: HTMLCanvasElement | null;
  };
  interaction: {
    scenePointerInfo: {
      polygonMode: "discrete" | "continuous";
      canClose: boolean;
      currentMousePos: [number, number] | null;
      paintBrushColor: string;
    };
  };
}

export interface ScenePointerOverlayViewportMutable {
  canvas2d: HTMLCanvasElement | null;
  cameraControl: { enabled: boolean } | null;
}

export interface ScenePointerOverlayMutable {
  enabled:
    | false
    | "click"
    | "double_click"
    | "right_click"
    | "rect-select"
    | "polygon-select"
    | "paint-select";
  dragStart: [number, number];
  dragEnd: [number, number];
  isDragging: boolean;
  polygonVertices: [number, number][];
  paintPath: [number, number][];
  canClose: boolean;
  currentMousePos: [number, number] | null;
}

export function resetScenePointerOverlayState(
  scenePointerInfo: ScenePointerOverlayMutable,
  viewport: ScenePointerOverlayViewportMutable,
): void {
  scenePointerInfo.enabled = false;
  scenePointerInfo.dragStart = [0, 0];
  scenePointerInfo.dragEnd = [0, 0];
  scenePointerInfo.isDragging = false;
  scenePointerInfo.polygonVertices = [];
  scenePointerInfo.paintPath = [];
  scenePointerInfo.canClose = false;
  scenePointerInfo.currentMousePos = null;
  if (viewport.cameraControl) {
    viewport.cameraControl.enabled = true;
  }
  const ctx2d = viewport.canvas2d?.getContext("2d");
  if (ctx2d && ctx2d.canvas.width > 0 && ctx2d.canvas.height > 0) {
    ctx2d.clearRect(0, 0, ctx2d.canvas.width, ctx2d.canvas.height);
  }
}

/**
 * Turn a click event into a normalized device coordinate (NDC) vector.
 * Normalizes click coordinates to be between -1 and 1, with (0, 0) being the center of the screen.
 *
 * Returns null if input is not valid.
 */
export function ndcFromPointerXy(
  canvas: HTMLCanvasElement | null,
  xy: [number, number],
): THREE.Vector2 | null {
  if (!canvas) return null;

  const mouseVector = new THREE.Vector2();
  mouseVector.x = 2 * ((xy[0] + 0.5) / canvas.clientWidth) - 1;
  mouseVector.y = 1 - 2 * ((xy[1] + 0.5) / canvas.clientHeight);

  return mouseVector.x < 1 &&
      mouseVector.x > -1 &&
      mouseVector.y < 1 &&
      mouseVector.y > -1
    ? mouseVector
    : null;
}

/**
 * Turn a click event to normalized OpenCV coordinate (NDC) vector.
 * Normalizes click coordinates to be between (0, 0) as upper-left corner,
 * and (1, 1) as lower-right corner, with (0.5, 0.5) being the center of the screen.
 */
export function opencvXyFromPointerXy(
  canvas: HTMLCanvasElement | null,
  xy: [number, number],
): THREE.Vector2 {
  if (!canvas) return new THREE.Vector2(0, 0);

  const mouseVector = new THREE.Vector2();
  mouseVector.x = (xy[0] + 0.5) / canvas.clientWidth;
  mouseVector.y = (xy[1] + 0.5) / canvas.clientHeight;
  return mouseVector;
}

/**
 * Send SceneNodeClickMessage when clicking on a clickable scene node.
 * Uses the current hover state to determine which node was clicked.
 */
export function sendSceneNodeClickMessage(
  sendMessage: ViewportMessageSender,
  runtime: ViewportPointerMessageRuntime,
  pointerPos: [number, number],
): boolean {
  const hoveredNodeName = runtime.interaction.hoveredNodeName;
  if (!hoveredNodeName) return false;

  const node = runtime.sceneTreeState[hoveredNodeName];
  if (!node?.clickable) return false;

  const mouseVector = ndcFromPointerXy(runtime.viewport.canvas, pointerPos);
  const camera = runtime.viewport.camera;
  if (!mouseVector || !camera) return false;

  const raycaster = new THREE.Raycaster();
  raycaster.setFromCamera(mouseVector, camera);

  const viserRay = rayToViserCoords(raycaster.ray);
  const instanceId = runtime.interaction.hoveredInstanceId;
  const canvas = runtime.viewport.canvas;
  if (!canvas) return false;
  const opencvXy = opencvXyFromPointerXy(canvas, pointerPos);
  const screenPos: [number, number] = [opencvXy.x, opencvXy.y];

  sendMessage({
    type: "SceneNodeClickMessage",
    name: hoveredNodeName,
    instance_index: instanceId,
    ray_origin: [...viserRay.origin],
    ray_direction: [...viserRay.direction],
    screen_pos: screenPos,
  });

  return true;
}

export function sendClickMessage(
  sendMessage: ViewportMessageSender,
  runtime: ViewportPointerMessageRuntime,
  pointerPos: [number, number],
  event: PointerEvent | MouseEvent,
  cancelled: boolean = false,
  eventType: "click" | "double_click" | "right_click" = "click",
) {
  const raycaster = new THREE.Raycaster();
  const mouseVector = ndcFromPointerXy(runtime.viewport.canvas, pointerPos);
  const camera = runtime.viewport.camera;
  if (mouseVector === null || !camera) {
    if (cancelled) {
      sendMessage({
        type: "ScenePointerMessage",
        event_type: eventType,
        ray_origin: null,
        ray_direction: null,
        screen_pos: [],
        brush_size: null,
        ctrl_key: event.ctrlKey,
        shift_key: event.shiftKey,
        alt_key: event.altKey,
        meta_key: event.metaKey,
        cancelled: true,
      });
    }
    return;
  }

  raycaster.setFromCamera(mouseVector, camera);

  const viserRay = rayToViserCoords(raycaster.ray);
  const mouseVectorOpenCV = opencvXyFromPointerXy(
    runtime.viewport.canvas,
    pointerPos,
  );

  sendMessage({
    type: "ScenePointerMessage",
    event_type: eventType,
    ray_origin: [...viserRay.origin],
    ray_direction: [...viserRay.direction],
    screen_pos: [[mouseVectorOpenCV.x, mouseVectorOpenCV.y]],
    brush_size: null,
    ctrl_key: event.ctrlKey,
    shift_key: event.shiftKey,
    alt_key: event.altKey,
    meta_key: event.metaKey,
    cancelled,
  });
}

export function sendRectSelectMessage(
  sendMessage: ViewportMessageSender,
  runtime: ViewportPointerMessageRuntime,
  dragStart: [number, number],
  dragEnd: [number, number],
  event: PointerEvent,
  cancelled: boolean = false,
) {
  if (cancelled) {
    sendMessage({
      type: "ScenePointerMessage",
      event_type: "rect-select",
      ray_origin: null,
      ray_direction: null,
      screen_pos: [],
      brush_size: null,
      ctrl_key: event.ctrlKey,
      shift_key: event.shiftKey,
      alt_key: event.altKey,
      meta_key: event.metaKey,
      cancelled: true,
    });
    return;
  }

  const firstMouseVector = opencvXyFromPointerXy(
    runtime.viewport.canvas,
    dragStart,
  );
  const lastMouseVector = opencvXyFromPointerXy(
    runtime.viewport.canvas,
    dragEnd,
  );

  const x_min = Math.min(firstMouseVector.x, lastMouseVector.x);
  const x_max = Math.max(firstMouseVector.x, lastMouseVector.x);
  const y_min = Math.min(firstMouseVector.y, lastMouseVector.y);
  const y_max = Math.max(firstMouseVector.y, lastMouseVector.y);

  sendMessage({
    type: "ScenePointerMessage",
    event_type: "rect-select",
    ray_origin: null,
    ray_direction: null,
    screen_pos: [
      [x_min, y_min],
      [x_max, y_max],
    ],
    brush_size: null,
    ctrl_key: event.ctrlKey,
    shift_key: event.shiftKey,
    alt_key: event.altKey,
    meta_key: event.metaKey,
    cancelled: false,
  });
}

export function sendPolygonSelectMessage(
  sendMessage: ViewportMessageSender,
  runtime: ViewportPointerMessageRuntime,
  vertices: [number, number][],
  event: PointerEvent | KeyboardEvent,
  cancelled: boolean = false,
) {
  if (cancelled) {
    sendMessage({
      type: "ScenePointerMessage",
      event_type: "polygon-select",
      ray_origin: null,
      ray_direction: null,
      screen_pos: [],
      brush_size: null,
      ctrl_key: event.ctrlKey,
      shift_key: event.shiftKey,
      alt_key: event.altKey,
      meta_key: event.metaKey,
      cancelled: true,
    });
    return;
  }

  if (vertices.length < 3 || !runtime.viewport.canvas) return;

  const screenPos = vertices.map((vertex) => {
    const opencvXy = opencvXyFromPointerXy(runtime.viewport.canvas, vertex);
    return [opencvXy.x, opencvXy.y] as [number, number];
  });

  sendMessage({
    type: "ScenePointerMessage",
    event_type: "polygon-select",
    ray_origin: null,
    ray_direction: null,
    screen_pos: screenPos,
    brush_size: null,
    ctrl_key: event.ctrlKey,
    shift_key: event.shiftKey,
    alt_key: event.altKey,
    meta_key: event.metaKey,
    cancelled: false,
  });
}

export function sendPaintSelectMessage(
  sendMessage: ViewportMessageSender,
  runtime: ViewportPointerMessageRuntime,
  path: [number, number][],
  brushSize: number,
  event: PointerEvent,
  cancelled: boolean = false,
) {
  if (cancelled) {
    sendMessage({
      type: "ScenePointerMessage",
      event_type: "paint-select",
      ray_origin: null,
      ray_direction: null,
      screen_pos: [],
      brush_size: brushSize,
      ctrl_key: event.ctrlKey,
      shift_key: event.shiftKey,
      alt_key: event.altKey,
      meta_key: event.metaKey,
      cancelled: true,
    });
    return;
  }

  if (path.length < 1 || !runtime.viewport.canvas) return;

  const screenPos = path.map((point) => {
    const opencvXy = opencvXyFromPointerXy(runtime.viewport.canvas, point);
    return [opencvXy.x, opencvXy.y] as [number, number];
  });

  sendMessage({
    type: "ScenePointerMessage",
    event_type: "paint-select",
    ray_origin: null,
    ray_direction: null,
    screen_pos: screenPos,
    brush_size: brushSize,
    ctrl_key: event.ctrlKey,
    shift_key: event.shiftKey,
    alt_key: event.altKey,
    meta_key: event.metaKey,
    cancelled,
  });
}

/**
 * Draw polygon selection feedback on the 2D canvas.
 * Minimal, refined design consistent with viser's VS Code-inspired aesthetic.
 */
export function drawPolygonFeedback(
  runtime: ViewportOverlayRuntime,
  vertices: [number, number][],
) {
  const ctx = runtime.viewport.canvas2d?.getContext("2d");
  if (!ctx || ctx.canvas.width === 0 || ctx.canvas.height === 0) {
    return;
  }

  const pointerInfo = runtime.interaction.scenePointerInfo;
  const mousePos = pointerInfo.currentMousePos;
  const canClose = pointerInfo.canClose;
  const isDiscrete = pointerInfo.polygonMode === "discrete";
  const color = pointerInfo.paintBrushColor || "#228be6";

  const VERTEX_RADIUS = 3;
  const VERTEX_RADIUS_FIRST = 4;
  const LINE_WIDTH = 1.5;
  const FILL_OPACITY = 0.12;

  ctx.clearRect(0, 0, ctx.canvas.width, ctx.canvas.height);

  if (vertices.length === 0) return;

  if (vertices.length >= 3) {
    ctx.fillStyle = color;
    ctx.globalAlpha = FILL_OPACITY;
    ctx.beginPath();
    ctx.moveTo(vertices[0][0], vertices[0][1]);
    for (let i = 1; i < vertices.length; i++) {
      ctx.lineTo(vertices[i][0], vertices[i][1]);
    }
    ctx.closePath();
    ctx.fill();
    ctx.globalAlpha = 1.0;
  }

  if (vertices.length >= 2) {
    ctx.strokeStyle = color;
    ctx.lineWidth = LINE_WIDTH;
    ctx.lineCap = "round";
    ctx.lineJoin = "round";
    ctx.beginPath();
    ctx.moveTo(vertices[0][0], vertices[0][1]);
    for (let i = 1; i < vertices.length; i++) {
      ctx.lineTo(vertices[i][0], vertices[i][1]);
    }
    ctx.stroke();
  }

  if (isDiscrete && vertices.length > 0 && mousePos) {
    const lastVertex = vertices[vertices.length - 1];
    ctx.setLineDash([4, 3]);
    ctx.strokeStyle = color;
    ctx.globalAlpha = 0.5;
    ctx.lineWidth = LINE_WIDTH;
    ctx.lineCap = "round";
    ctx.beginPath();
    ctx.moveTo(lastVertex[0], lastVertex[1]);
    ctx.lineTo(mousePos[0], mousePos[1]);
    ctx.stroke();
    ctx.setLineDash([]);
    ctx.globalAlpha = 1.0;
  }

  for (let i = 0; i < vertices.length; i++) {
    const vertex = vertices[i];
    const isFirst = i === 0;

    if (isFirst) {
      if (canClose && isDiscrete) {
        ctx.strokeStyle = color;
        ctx.lineWidth = 1.5;
        ctx.globalAlpha = 0.8;
        ctx.beginPath();
        ctx.arc(vertex[0], vertex[1], VERTEX_RADIUS_FIRST + 3, 0, 2 * Math.PI);
        ctx.stroke();
        ctx.globalAlpha = 1.0;
      }
      ctx.fillStyle = color;
      ctx.beginPath();
      ctx.arc(vertex[0], vertex[1], VERTEX_RADIUS_FIRST, 0, 2 * Math.PI);
      ctx.fill();
    } else {
      ctx.fillStyle = color;
      ctx.beginPath();
      ctx.arc(vertex[0], vertex[1], VERTEX_RADIUS, 0, 2 * Math.PI);
      ctx.fill();
    }
  }
}

/**
 * Draw paint selection feedback on the 2D canvas.
 * Shows the paint path and a brush cursor at the current position.
 */
export function drawPaintFeedback(
  runtime: ViewportOverlayRuntime,
  path: [number, number][],
  brushSize: number,
  currentPos: [number, number],
  brushColor?: string,
) {
  const ctx = runtime.viewport.canvas2d?.getContext("2d");
  if (!ctx || ctx.canvas.width === 0 || ctx.canvas.height === 0) {
    return;
  }

  const color = brushColor || "#228be6";

  ctx.clearRect(0, 0, ctx.canvas.width, ctx.canvas.height);

  if (path.length >= 2) {
    ctx.beginPath();
    ctx.strokeStyle = color;
    ctx.lineWidth = brushSize;
    ctx.lineCap = "round";
    ctx.lineJoin = "round";
    ctx.globalAlpha = 0.3;
    ctx.moveTo(path[0][0], path[0][1]);
    for (let i = 1; i < path.length; i++) {
      ctx.lineTo(path[i][0], path[i][1]);
    }
    ctx.stroke();
    ctx.globalAlpha = 1.0;
  }

  ctx.beginPath();
  ctx.strokeStyle = color;
  ctx.lineWidth = 2;
  ctx.arc(currentPos[0], currentPos[1], brushSize / 2, 0, Math.PI * 2);
  ctx.stroke();
}
