import type * as THREE from "three";

/**
 * Viewport-bound mutable state: DOM, renderer, scene, and camera-control
 * bindings that are updated imperatively by the 3D runtime.
 */
export interface ViewerViewportMutable {
  canvas: HTMLCanvasElement | null;
  scene: THREE.Scene | null;
  camera: THREE.PerspectiveCamera | null;
  gl: THREE.WebGLRenderer | null;
  backgroundMaterial: THREE.ShaderMaterial | null;
  // deno-lint-ignore no-explicit-any
  cameraControl: any;
  resetCameraView: (() => void) | null;
}

/**
 * Pointer/hover arbitration flags shared between CameraControls and TransformControls.
 */
export interface ViewerInteractionMutable {
  scenePointerInfo: {
    enabled: boolean;
  };
  transformControlsHovered: boolean;
  cameraInteracting: boolean;
}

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

export interface ViewerMutable {
  viewport: ViewerViewportMutable;
  interaction: ViewerInteractionMutable;
  notifications: ViewerNotificationsMutable;
}

export function createViewerMutable(): ViewerMutable {
  return {
    viewport: {
      canvas: null,
      scene: null,
      camera: null,
      gl: null,
      backgroundMaterial: null,
      cameraControl: null,
      resetCameraView: null,
    },
    interaction: {
      scenePointerInfo: {
        enabled: false,
      },
      transformControlsHovered: false,
      cameraInteracting: false,
    },
    notifications: {
      store: null,
    },
  };
}
