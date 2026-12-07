import * as THREE from "three";

import type { SceneManager } from "../stores/sceneManagerStore.ts";
import type { SceneTreeStore } from "../stores/index.ts";
import type { GetRenderRequestMessage, Message } from "../WebsocketMessages.ts";

/**
 * Viewport-bound mutable state: DOM, renderer, scene, and camera-control
 * bindings that are updated imperatively by the 3D runtime.
 */
export interface ViewerViewportMutable {
  canvas: HTMLCanvasElement | null;
  canvas2d: HTMLCanvasElement | null;
  scene: THREE.Scene | null;
  camera: THREE.PerspectiveCamera | null;
  gl: THREE.WebGLRenderer | null;
  backgroundMaterial: THREE.ShaderMaterial | null;
  // deno-lint-ignore no-explicit-any
  cameraControl: any;
  sendCamera: (() => void) | null;
  resetCameraView: (() => void) | null;
}

/**
 * Scene graph reference tables that are shared across imperative Three.js code.
 */
export interface ViewerSceneGraphMutable {
  nodeRefFromName: Record<string, THREE.Object3D | undefined>;
  nodeNameFromRef: WeakMap<THREE.Object3D, string>;
}

/**
 * Pointer/keyboard/hover coordination flags shared by controls and gizmos.
 */
export interface ViewerInteractionMutable {
  scenePointerInfo: {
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
    polygonMode: "discrete" | "continuous";
    paintPath: [number, number][];
    paintBrushSize: number;
    paintBrushColor: string;
    canClose: boolean;
    currentMousePos: [number, number] | null;
  };
  keyboardInfo: {
    enabled: boolean;
    keyFilter: string | null;
  };
  hoveredElementsCount: number;
  transformControlsHovered: boolean;
  hoveredNodeName: string | null;
  hoveredInstanceId: number | null;
  cameraInteracting: boolean;
}

/**
 * Outbound sender surface. The websocket producer swaps this implementation on
 * connect/disconnect while the rest of the client reads it through a stable
 * object reference.
 */
export interface ViewerMessageSenderMutable {
  sendMessage: (message: Message) => void;
}

/**
 * Inbound queue/render-capture/runtime transport state used by websocket
 * handling and render capture.
 */
export interface ViewerTransportRuntimeMutable {
  messageQueue: Message[];
  getRenderRequestState: "ready" | "triggered" | "pause" | "in_progress";
  getRenderRequest: GetRenderRequestMessage | null;
}

/**
 * Legacy compatibility overlay for callers that still expect shared state on
 * the transport bag. Active runtime ownership lives in sharedStateStore.
 */
export interface ViewerSharedStateCompatMutable {
  // deno-lint-ignore no-explicit-any
  sharedStates: Record<string, Record<string, any>>;
}

/**
 * Legacy compatibility overlay for callers that still expect
 * `transport.sendMessage`.
 */
export type ViewerTransportMutable =
  & ViewerTransportRuntimeMutable
  & ViewerMessageSenderMutable
  & ViewerSharedStateCompatMutable;

/**
 * Imperative animation caches used by skinned meshes and related runtime code.
 */
export interface ViewerAnimationMutable {
  skinnedMeshState: Record<
    string,
    {
      initialized: boolean;
      dirty: boolean;
      poses: {
        wxyz: [number, number, number, number];
        position: [number, number, number];
      }[];
    }
  >;
}

/**
 * Notification action surface used by non-component callers (message
 * handlers). The full SolidJS-aware contract lives on the
 * `NotificationContextValue`; this surface only exposes the imperative
 * methods that handlers actually need (show / update / hide / clear)
 * and avoids leaking the reactive `notifications` accessor.
 *
 * The `store` slot is populated by `NotificationProvider` on mount and
 * cleared on unmount, so callers must null-check before dereferencing.
 * Each `ViewerProvider` owns its own slot — there is no module-level
 * singleton — which means multiple viewers in the same JS instance no
 * longer clobber each other's notification streams (R2-W7.8).
 */
export interface ViewerNotificationStoreLike {
  show: (notification: ViewerNotificationPayload) => void;
  update: (notification: ViewerNotificationPayload) => void;
  hide: (id: string) => void;
  clear: () => void;
}

export interface ViewerNotificationPayload {
  id: string;
  title: string;
  message: string;
  withCloseButton: boolean;
  loading: boolean;
  autoClose: number | false;
  // deno-lint-ignore no-explicit-any
  [k: string]: any;
}

export interface ViewerNotificationsMutable {
  store: ViewerNotificationStoreLike | null;
}

/**
 * Explicit scene runtime bridge for lifecycle flows that need scene reset
 * semantics without reaching into the general mutable bag.
 */
export interface ViewerSceneRuntime {
  sceneTreeStore: SceneTreeStore;
  sceneManager: SceneManager;
  reset: () => void;
}

/**
 * Grouped mutable subsystems. New code should prefer these namespaces rather
 * than the legacy flat fields on `ViewerMutable`.
 */
export interface ViewerMutableSubsystems {
  viewport: ViewerViewportMutable;
  sceneGraph: ViewerSceneGraphMutable;
  interaction: ViewerInteractionMutable;
  sender: ViewerMessageSenderMutable;
  transport: ViewerTransportMutable;
  animation: ViewerAnimationMutable;
  notifications: ViewerNotificationsMutable;
}

export type ViewerMutable = ViewerMutableSubsystems;

export function createViewerSceneRuntime(
  sceneManager: SceneManager,
): ViewerSceneRuntime {
  const defaultScene = sceneManager.getScene("");
  if (!defaultScene) {
    throw new Error("Scene manager must expose a default scene");
  }

  return {
    sceneTreeStore: defaultScene.store,
    sceneManager,
    reset: () => {
      sceneManager.reset();
    },
  };
}

export function createViewerMutable(): ViewerMutable {
  const viewport: ViewerViewportMutable = {
    canvas: null,
    canvas2d: null,
    scene: null,
    camera: null,
    gl: null,
    backgroundMaterial: null,
    cameraControl: null,
    sendCamera: null,
    resetCameraView: null,
  };

  const sceneGraph: ViewerSceneGraphMutable = {
    nodeRefFromName: {},
    nodeNameFromRef: new WeakMap(),
  };

  const interaction: ViewerInteractionMutable = {
    scenePointerInfo: {
      enabled: false,
      dragStart: [0, 0],
      dragEnd: [0, 0],
      isDragging: false,
      polygonVertices: [],
      polygonMode: "discrete",
      paintPath: [],
      paintBrushSize: 20,
      paintBrushColor: "#228be6",
      canClose: false,
      currentMousePos: null,
    },
    keyboardInfo: {
      enabled: false,
      keyFilter: null,
    },
    hoveredElementsCount: 0,
    transformControlsHovered: false,
    hoveredNodeName: null,
    hoveredInstanceId: null,
    cameraInteracting: false,
  };

  const sender: ViewerMessageSenderMutable = {
    sendMessage: () => {
      console.warn("WebSocket not connected");
    },
  };

  const transportRuntime: ViewerTransportRuntimeMutable = {
    messageQueue: [],
    getRenderRequestState: "ready",
    getRenderRequest: null,
  };
  const transport = transportRuntime as ViewerTransportMutable;
  transport.sharedStates = {};
  Object.defineProperty(transport, "sendMessage", {
    configurable: true,
    enumerable: true,
    get: () => sender.sendMessage,
    set: (nextSendMessage: ViewerMessageSenderMutable["sendMessage"]) => {
      sender.sendMessage = nextSendMessage;
    },
  });

  const animation: ViewerAnimationMutable = {
    skinnedMeshState: {},
  };

  const notifications: ViewerNotificationsMutable = {
    store: null,
  };

  return {
    viewport,
    sceneGraph,
    interaction,
    sender,
    transport,
    animation,
    notifications,
  };
}
