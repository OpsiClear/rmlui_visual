import { type Accessor, createSignal } from "solid-js";
import * as THREE from "three";

import type { CameraPoseState } from "../apps/core/viewer3d.ts";
import { createSceneTreeStore, type SceneTreeStore } from "./sceneTreeStore.ts";

/** A single scene instance (immutable identity — signals handle mutable state). */
export interface SceneInfo {
  readonly id: string;
  readonly label: string;
  readonly store: SceneTreeStore;
  readonly nodeRefFromName: Record<string, THREE.Object3D | undefined>;
  readonly rootGroup: THREE.Group;
  cameraPose: CameraPoseState;
}

const DEFAULT_CAMERA: CameraPoseState = {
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

function makeScene(id: string, label: string): SceneInfo {
  const nodeRefFromName: Record<string, THREE.Object3D | undefined> = {};
  return {
    id,
    label,
    store: createSceneTreeStore(nodeRefFromName),
    nodeRefFromName,
    rootGroup: new THREE.Group(),
    cameraPose: { ...DEFAULT_CAMERA },
  };
}

export interface SceneManager {
  /** All scenes (signal). */
  scenes: Accessor<readonly SceneInfo[]>;
  /** Active scene id (signal). */
  activeSceneId: Accessor<string>;
  /** Set of hidden scene ids (signal). Scenes exist but are hidden from tabs. */
  hiddenIds: Accessor<ReadonlySet<string>>;

  setActiveSceneId(id: string): void;
  createScene(id: string, label: string): void;
  removeScene(id: string): void;
  toggleVisibility(id: string): void;
  isVisible(id: string): boolean;

  getScene(id: string): SceneInfo | undefined;
  getActiveStore(): SceneTreeStore;
  reset(): void;
}

export function createSceneManager(): SceneManager {
  const defaultScene = makeScene("", "Default");
  const [scenes, setScenes] = createSignal<readonly SceneInfo[]>([
    defaultScene,
  ]);
  const [activeSceneId, setActiveRaw] = createSignal("");
  const [hiddenIds, setHiddenIds] = createSignal<ReadonlySet<string>>(
    new Set(),
  );

  function getScene(id: string) {
    return scenes().find((s) => s.id === id);
  }

  function setActiveSceneId(id: string) {
    if (getScene(id)) setActiveRaw(id);
  }

  function createScene(id: string, label: string) {
    if (getScene(id)) return;
    setScenes((prev) => [...prev, makeScene(id, label)]);
  }

  function removeScene(id: string) {
    const remaining = scenes().filter((s) => s.id !== id);
    if (remaining.length === 0) return; // Keep at least one.
    if (activeSceneId() === id) setActiveRaw(remaining[0].id);
    setScenes(remaining);
    // Also unhide if it was hidden.
    if (hiddenIds().has(id)) {
      const next = new Set(hiddenIds());
      next.delete(id);
      setHiddenIds(next);
    }
  }

  function toggleVisibility(id: string) {
    const next = new Set(hiddenIds());
    if (next.has(id)) {
      next.delete(id);
    } else {
      // Don't allow hiding the last visible scene.
      const visibleCount = scenes().filter((s) => !next.has(s.id)).length;
      if (visibleCount <= 1) return;
      next.add(id);
      // If hiding the active scene, switch to first visible.
      if (activeSceneId() === id) {
        const first = scenes().find((s) => !next.has(s.id));
        if (first) setActiveRaw(first.id);
      }
    }
    setHiddenIds(next);
  }

  function isVisible(id: string) {
    return !hiddenIds().has(id);
  }

  function getActiveStore(): SceneTreeStore {
    return (getScene(activeSceneId()) ?? defaultScene).store;
  }

  function reset() {
    setScenes([defaultScene]);
    setActiveRaw("");
    setHiddenIds(new Set<string>());
    defaultScene.store.actions.resetScene();
    defaultScene.cameraPose = { ...DEFAULT_CAMERA };
  }

  return {
    scenes,
    activeSceneId,
    hiddenIds,
    setActiveSceneId,
    createScene,
    removeScene,
    toggleVisibility,
    isVisible,
    getScene,
    getActiveStore,
    reset,
  };
}
