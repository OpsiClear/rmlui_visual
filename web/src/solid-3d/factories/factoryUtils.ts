/**
 * Shared utilities and types for scene node factories.
 */
import * as THREE from "three";
import type { ViewerMutable } from "../../context/viewerMutable.ts";
import type { Message } from "../../WebsocketMessages.ts";
import type {
  InstanceGizmoState,
  SceneNodeDomainStatePatch,
} from "../../stores/sceneTreeStore.ts";

export type FactoryViewerMutable = Pick<
  ViewerMutable,
  "viewport" | "interaction" | "animation"
>;

export type FactoryViewportMutable = FactoryViewerMutable["viewport"];
export type FactoryInteractionMutable = FactoryViewerMutable["interaction"];
export type FactoryAnimationMutable = FactoryViewerMutable["animation"];

export interface FactorySceneNodeDomainState {
  clickable?: boolean;
  instanceGizmo?: InstanceGizmoState | null;
  overrideVisibility?: boolean;
  position?: [number, number, number];
  visibility?: boolean;
  wxyz?: [number, number, number, number];
}

export interface FactorySceneNodeRuntimeState {
  messageVersion?: number;
}

export interface FactoryViewerContext {
  viewport: FactoryViewportMutable;
  interaction: FactoryInteractionMutable;
  animation: FactoryAnimationMutable;
  sceneTreeStore: {
    domainState: Record<string, FactorySceneNodeDomainState | undefined>;
    runtimeState: Record<string, FactorySceneNodeRuntimeState | undefined>;
    actions: {
      updateNodeDomainState: (
        name: string,
        attributes: SceneNodeDomainStatePatch,
      ) => void;
    };
  };
}

/**
 * Context captured by extracted factories that need viewer or renderer access.
 */
export interface FactoryContext {
  viewer?: FactoryViewerContext;
  gl?: THREE.WebGLRenderer;
  sendMessage: (message: Message) => void;
}

export function createFactoryViewerContext(params: {
  mutable: FactoryViewerMutable;
  sceneTreeStore: FactoryViewerContext["sceneTreeStore"];
}): FactoryViewerContext {
  const { mutable, sceneTreeStore } = params;
  return {
    viewport: mutable.viewport,
    interaction: mutable.interaction,
    animation: mutable.animation,
    sceneTreeStore,
  };
}

export function readFactoryViewportMutable(
  viewer: NonNullable<FactoryContext["viewer"]>,
): FactoryViewportMutable {
  return viewer.viewport;
}

export function readFactoryInteractionMutable(
  viewer: NonNullable<FactoryContext["viewer"]>,
): FactoryInteractionMutable {
  return viewer.interaction;
}

export function readFactoryAnimationMutable(
  viewer: NonNullable<FactoryContext["viewer"]>,
): FactoryAnimationMutable {
  return viewer.animation;
}

/**
 * Result of a factory function - describes how to create and manage a Three.js object.
 */
export interface ObjectFactoryResult {
  makeObject: () => THREE.Object3D;
  unmountWhenInvisible?: boolean;
  computeClickInstanceIndexFromInstanceId?: (
    instanceId: number | undefined,
  ) => number | null;
  setupImperative?: (
    container: THREE.Object3D,
    // Keep `any` here so inline SceneTree imperative handlers can narrow to
    // their specific message prop shapes without contravariance issues.
    // deno-lint-ignore no-explicit-any
    getProps: () => any,
  ) => void;
  cleanup?: () => void;
}

/** Convert [R, G, B] (0-255) to a single integer for Three.js color. */
export function rgbToInt(rgb: [number, number, number]): number {
  return (rgb[0] << 16) | (rgb[1] << 8) | rgb[2];
}

/** Parse a flat Float32 Uint8Array into an array of [x, y, z] triplets. */
export function tripletListFromFloat32Buffer(
  data: Uint8Array<ArrayBufferLike>,
): [number, number, number][] {
  const arrayView = new DataView(data.buffer, data.byteOffset, data.byteLength);
  const triplets: [number, number, number][] = [];
  for (let i = 0; i < arrayView.byteLength; i += 12) {
    triplets.push([
      arrayView.getFloat32(i, true),
      arrayView.getFloat32(i + 4, true),
      arrayView.getFloat32(i + 8, true),
    ]);
  }
  return triplets;
}
