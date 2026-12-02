/**
 * Viewer3D App - Core 3D visualization hub.
 *
 * Hybrid execution: client prefs + server environment state + bidirectional camera sync.
 *
 * Owns:
 * - Camera sync (bidirectional with Python server)
 * - Environment state (fog, lights, HDRI, background image)
 * - Client preferences (showStats, showGrid, showAxes)
 *
 * @see ../index.ts for app system documentation
 */

import { defineApp } from "../types.ts";
import type {
  BackgroundImageMessage,
  EnableLightsMessage,
  EnvironmentMapMessage,
  SceneFogMessage,
  ViewportPostFxMessage,
} from "../../WebsocketMessages.ts";

// =============================================================================
// Types
// =============================================================================

export interface Viewer3DConfig {
  cameraControlsEnabled?: boolean;
  initialPosition?: [number, number, number];
  initialLookAt?: [number, number, number];
}

export interface Viewer3DClientState {
  showStats: boolean;
  showGrid: boolean;
  showAxes: boolean;
}

export interface Viewer3DServerState {
  enableDefaultLights: boolean;
  enableDefaultLightsShadows: boolean;
  environmentMap: EnvironmentMapMessage;
  backgroundImage: BackgroundImageMessage | null;
  fog: SceneFogMessage | null;
  postFx: ViewportPostFxMessage;
}

export const DEFAULT_VIEWPORT_POST_FX: ViewportPostFxMessage = {
  type: "ViewportPostFxMessage",
  exposure: 1.0,
  bloom_intensity: 0.0,
};

export interface CameraPoseState {
  position: [number, number, number];
  lookAt: [number, number, number];
  up: [number, number, number];
  /** Camera quaternion (w, x, y, z) for toServer message. */
  wxyz: [number, number, number, number];
  /** Canvas aspect ratio for toServer message. */
  aspect: number;
  /** Camera field of view in radians for toServer message. */
  fov: number;
  /** Perspective zoom factor for toServer message. */
  zoom: number;
  /** Camera clipping planes. */
  near: number;
  far: number;
  /** Canvas dimensions in CSS pixels for the outgoing camera message. */
  imageWidth: number;
  imageHeight: number;
}

// =============================================================================
// Composition Definition
// =============================================================================

const viewer3dComposition = {
  server: {
    fallback: {
      enableDefaultLights: true,
      enableDefaultLightsShadows: true,
      environmentMap: {
        type: "EnvironmentMapMessage",
        hdri: "city",
        background: false,
        background_blurriness: 0,
        background_intensity: 1.0,
        background_wxyz: [1, 0, 0, 0],
        environment_intensity: 1.0,
        environment_wxyz: [1, 0, 0, 0],
      },
      backgroundImage: null,
      fog: null,
      postFx: { ...DEFAULT_VIEWPORT_POST_FX },
    } as Viewer3DServerState,

    handlers: {
      EnvironmentMapMessage: (
        state: Viewer3DServerState,
        msg: EnvironmentMapMessage,
      ) => {
        state.environmentMap = msg;
      },
      EnableLightsMessage: (
        state: Viewer3DServerState,
        msg: EnableLightsMessage,
      ) => {
        state.enableDefaultLights = msg.enabled;
        state.enableDefaultLightsShadows = msg.cast_shadow;
      },
      SceneFogMessage: (
        state: Viewer3DServerState,
        msg: SceneFogMessage,
      ) => {
        state.fog = msg;
      },
      BackgroundImageMessage: (
        state: Viewer3DServerState,
        msg: BackgroundImageMessage,
      ) => {
        state.backgroundImage = msg;
      },
      ViewportPostFxMessage: (
        state: Viewer3DServerState,
        msg: ViewportPostFxMessage,
      ) => {
        state.postFx = msg;
      },
    },
  },

  client: {
    initial: {
      showStats: false,
      showGrid: true,
      showAxes: true,
    } as Viewer3DClientState,
    persist: true,
    persistKey: "viser-viewer3d-prefs",
  },
  sync: {
    initial: {
      position: [0, 0, 5],
      lookAt: [0, 0, 0],
      up: [0, 1, 0],
      wxyz: [1, 0, 0, 0],
      aspect: 1,
      fov: 75 * Math.PI / 180, // Default 75 degrees in radians
      zoom: 1,
      near: 0.01,
      far: 1000,
      imageWidth: 0,
      imageHeight: 0,
    } as CameraPoseState,
    toServer: (state: CameraPoseState, _prev: CameraPoseState) => ({
      type: "ViewerCameraMessage" as const,
      wxyz: state.wxyz,
      position: state.position,
      fov: state.fov,
      zoom: state.zoom,
      near: state.near,
      far: state.far,
      image_width: state.imageWidth,
      image_height: state.imageHeight,
    }),
    handlers: {
      SetCameraPositionMessage: (
        state: CameraPoseState,
        msg: { position: [number, number, number] },
      ) => {
        state.position = msg.position;
      },
      SetCameraLookAtMessage: (
        state: CameraPoseState,
        msg: { look_at: [number, number, number] },
      ) => {
        state.lookAt = msg.look_at;
      },
      SetCameraUpDirectionMessage: (
        state: CameraPoseState,
        msg: { up_direction: [number, number, number] },
      ) => {
        state.up = msg.up_direction;
      },
      SetCameraFovMessage: (state: CameraPoseState, msg: { fov: number }) => {
        state.fov = msg.fov;
      },
      SetCameraZoomMessage: (
        state: CameraPoseState,
        msg: { zoom: number },
      ) => {
        state.zoom = msg.zoom;
      },
      SetCameraNearMessage: (state: CameraPoseState, msg: { near: number }) => {
        state.near = msg.near;
      },
      SetCameraFarMessage: (state: CameraPoseState, msg: { far: number }) => {
        state.far = msg.far;
      },
      SetCameraStateMessage: (
        state: CameraPoseState,
        msg: {
          position: [number, number, number];
          look_at: [number, number, number];
          up_direction: [number, number, number];
          fov: number;
          zoom: number;
          near: number;
          far: number;
        },
      ) => {
        state.position = msg.position;
        state.lookAt = msg.look_at;
        state.up = msg.up_direction;
        state.fov = msg.fov;
        state.zoom = msg.zoom;
        state.near = msg.near;
        state.far = msg.far;
      },
    },
    throttleMs: 50,
    conflictStrategy: "server-wins" as const,
  },
};

// =============================================================================
// App Definition
// =============================================================================

export const Viewer3DApp = defineApp({
  id: "viewer3d",
  displayName: "3D Viewer",
  version: "1.0.0",
  composition: viewer3dComposition,
  onServerConnect: (context) => {
    if (context.connection?.replayBroadcast === false) {
      return;
    }

    // Reset the scene runtime before broadcast replay repopulates it.
    context.getSceneRuntime()?.reset();
  },
});

export type Viewer3DComposition = typeof viewer3dComposition;
