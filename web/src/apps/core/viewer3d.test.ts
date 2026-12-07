import {
  assertEquals,
  assertNotEquals,
} from "https://deno.land/std@0.224.0/assert/mod.ts";

import { createViewerSceneRuntime } from "../../context/viewerMutable.ts";
import { createModuleRegistry } from "../../modules/registry.ts";
import { createAppRegistry } from "../../apps/registry.ts";
import { createServerStateStore } from "../stores/index.ts";
import type { SceneNodeMessage } from "../../WebsocketMessages.ts";
import { createSceneManager } from "../../stores/sceneManagerStore.ts";
import {
  DEFAULT_VIEWPORT_POST_FX,
  Viewer3DApp,
  type Viewer3DServerState,
} from "./viewer3d.ts";

Deno.test("viewer3d sync toServer preserves legacy camera payload fields", () => {
  const sync = Viewer3DApp.composition.sync;
  if (!sync) {
    throw new Error("Viewer3DApp must define sync composition");
  }

  const message = sync.toServer(sync.initial, sync.initial);

  assertEquals(message.type, "ViewerCameraMessage");
  assertEquals(message.position, [0, 0, 5]);
  assertEquals(message.fov, 75 * Math.PI / 180);
  assertEquals(message.zoom, 1);
  assertEquals(message.near, 0.01);
  assertEquals(message.far, 1000);
  assertEquals(message.image_width, 0);
  assertEquals(message.image_height, 0);
});

Deno.test("viewer3d sync handlers update camera projection and pose state", () => {
  const sync = Viewer3DApp.composition.sync;
  if (!sync) {
    throw new Error("Viewer3DApp must define sync composition");
  }

  const state = structuredClone(sync.initial);

  sync.handlers.SetCameraPositionMessage?.(state, {
    position: [1, 2, 3],
  });
  sync.handlers.SetCameraLookAtMessage?.(state, {
    look_at: [4, 5, 6],
  });
  sync.handlers.SetCameraUpDirectionMessage?.(state, {
    up_direction: [0, 0, 1],
  });
  sync.handlers.SetCameraFovMessage?.(state, {
    fov: 0.5,
  });
  sync.handlers.SetCameraZoomMessage?.(state, {
    zoom: 1.5,
  });
  sync.handlers.SetCameraNearMessage?.(state, {
    near: 0.25,
  });
  sync.handlers.SetCameraFarMessage?.(state, {
    far: 250,
  });

  assertEquals(state.position, [1, 2, 3]);
  assertEquals(state.lookAt, [4, 5, 6]);
  assertEquals(state.up, [0, 0, 1]);
  assertEquals(state.fov, 0.5);
  assertEquals(state.zoom, 1.5);
  assertEquals(state.near, 0.25);
  assertEquals(state.far, 250);
});

// =============================================================================
// Environment server state tests
// =============================================================================

function createViewer3DServerStore() {
  return createServerStateStore<Viewer3DServerState & Record<string, unknown>>(
    Viewer3DApp.composition.server! as never,
  );
}

async function withMockLocalStorage(callback: () => void | Promise<void>) {
  const originalDescriptor = Object.getOwnPropertyDescriptor(
    globalThis,
    "localStorage",
  );
  const storage = new Map<string, string>();

  Object.defineProperty(globalThis, "localStorage", {
    configurable: true,
    value: {
      getItem(key: string) {
        return storage.get(key) ?? null;
      },
      setItem(key: string, value: string) {
        storage.set(key, value);
      },
      removeItem(key: string) {
        storage.delete(key);
      },
      clear() {
        storage.clear();
      },
    },
  });

  try {
    await callback();
  } finally {
    if (originalDescriptor) {
      Object.defineProperty(globalThis, "localStorage", originalDescriptor);
    } else {
      delete (globalThis as Record<string, unknown>).localStorage;
    }
  }
}

function makeFrameMessage(
  name: string,
  sceneId = "",
  props: Record<string, unknown> = {},
): SceneNodeMessage {
  return {
    type: "FrameMessage",
    name,
    scene_id: sceneId,
    props: {
      show_axes: false,
      axes_length: 0.5,
      axes_radius: 0.0125,
      origin_radius: 0.025,
      origin_color: [236, 236, 0],
      ...props,
    },
  } as SceneNodeMessage;
}

function seedLegacySceneState() {
  const sceneManager = createSceneManager();
  const sceneRuntime = createViewerSceneRuntime(sceneManager);
  const defaultScene = sceneManager.getScene("");
  if (!defaultScene) {
    throw new Error("Expected default scene");
  }

  defaultScene.store.actions.addSceneNode(
    makeFrameMessage("/persisted-default"),
  );
  sceneManager.createScene("scene-a", "Scene A");
  const extraScene = sceneManager.getScene("scene-a");
  if (!extraScene) {
    throw new Error("Expected secondary scene");
  }
  extraScene.store.actions.addSceneNode(
    makeFrameMessage("/persisted-extra", "scene-a"),
  );
  sceneManager.setActiveSceneId("scene-a");
  sceneManager.toggleVisibility("");

  return { sceneRuntime, sceneManager, defaultScene, extraScene };
}

Deno.test("viewer3d server state defaults have correct environment values", () => {
  const store = createViewer3DServerStore();
  assertEquals(store.state.enableDefaultLights, true);
  assertEquals(store.state.enableDefaultLightsShadows, true);
  assertEquals(store.state.environmentMap.hdri, "city");
  assertEquals(store.state.environmentMap.background, false);
  assertEquals(store.state.backgroundImage, null);
  assertEquals(store.state.fog, null);
  assertEquals(store.state.postFx, DEFAULT_VIEWPORT_POST_FX);
});

Deno.test("viewer3d EnvironmentMapMessage handler updates environment map", () => {
  const store = createViewer3DServerStore();

  store.applyMessage({
    type: "EnvironmentMapMessage",
    hdri: "sunset",
    background: true,
    background_blurriness: 0.5,
    background_intensity: 2.0,
    background_wxyz: [1, 0, 0, 0],
    environment_intensity: 1.5,
    environment_wxyz: [0, 1, 0, 0],
  } as never);

  assertEquals(store.state.environmentMap.hdri, "sunset");
  assertEquals(store.state.environmentMap.background, true);
  assertEquals(store.state.environmentMap.background_blurriness, 0.5);
  assertEquals(store.state.environmentMap.environment_intensity, 1.5);
});

Deno.test("viewer3d EnableLightsMessage handler updates light flags", () => {
  const store = createViewer3DServerStore();

  store.applyMessage({
    type: "EnableLightsMessage",
    enabled: false,
    cast_shadow: false,
  } as never);

  assertEquals(store.state.enableDefaultLights, false);
  assertEquals(store.state.enableDefaultLightsShadows, false);

  store.applyMessage({
    type: "EnableLightsMessage",
    enabled: true,
    cast_shadow: true,
  } as never);

  assertEquals(store.state.enableDefaultLights, true);
  assertEquals(store.state.enableDefaultLightsShadows, true);
});

Deno.test("viewer3d SceneFogMessage handler sets fog state", () => {
  const store = createViewer3DServerStore();

  assertEquals(store.state.fog, null);

  store.applyMessage({
    type: "SceneFogMessage",
    color: [128, 128, 128],
    near: 5.0,
    far: 50.0,
  } as never);

  assertNotEquals(store.state.fog, null);
  assertEquals(store.state.fog!.near, 5.0);
  assertEquals(store.state.fog!.far, 50.0);
});

Deno.test("viewer3d BackgroundImageMessage handler sets background", () => {
  const store = createViewer3DServerStore();

  assertEquals(store.state.backgroundImage, null);

  store.applyMessage({
    type: "BackgroundImageMessage",
    format: "jpeg",
    rgb_data: new Uint8Array([1, 2, 3]),
    depth_data: null,
  } as never);

  assertNotEquals(store.state.backgroundImage, null);
  assertEquals(store.state.backgroundImage!.format, "jpeg");
});

Deno.test("viewer3d ViewportPostFxMessage handler sets viewport post-fx", () => {
  const store = createViewer3DServerStore();

  store.applyMessage({
    type: "ViewportPostFxMessage",
    exposure: 1.5,
    bloom_intensity: 0.3,
  } as never);

  assertEquals(store.state.postFx, {
    type: "ViewportPostFxMessage",
    exposure: 1.5,
    bloom_intensity: 0.3,
  });
});

Deno.test("Viewer3DApp replay reconnect resets legacy scene state", async () => {
  await withMockLocalStorage(() => {
    const { sceneRuntime, sceneManager, defaultScene } = seedLegacySceneState();
    const registry = createAppRegistry(
      () => {},
      createModuleRegistry(() => {}),
      { getSceneRuntime: () => sceneRuntime },
    );
    registry.register(Viewer3DApp);

    assertEquals(sceneManager.scenes().map((scene) => scene.id), [
      "",
      "scene-a",
    ]);
    assertEquals(sceneManager.activeSceneId(), "scene-a");
    assertEquals(Array.from(sceneManager.hiddenIds()), [""]);
    assertNotEquals(
      defaultScene.store.domainState["/persisted-default"],
      undefined,
    );
    assertNotEquals(sceneManager.getScene("scene-a"), undefined);

    registry.handleConnectionChange(false, { preserveServerState: true });
    registry.handleConnectionChange(true, {
      replayBroadcast: true,
      broadcastGeneration: 9,
    });

    const resetDefaultScene = sceneManager.getScene("");
    if (!resetDefaultScene) {
      throw new Error("Expected default scene after replay reconnect");
    }

    assertEquals(sceneManager.scenes().map((scene) => scene.id), [""]);
    assertEquals(sceneManager.activeSceneId(), "");
    assertEquals(Array.from(sceneManager.hiddenIds()), []);
    assertEquals(
      Object.keys(resetDefaultScene.store.domainState).sort(),
      ["", "/WorldAxes"],
    );
    assertEquals(
      resetDefaultScene.store.domainState["/persisted-default"],
      undefined,
    );
    assertEquals(sceneManager.getScene("scene-a"), undefined);
  });
});

Deno.test("Viewer3DApp replay-skip reconnect preserves legacy scene state", async () => {
  await withMockLocalStorage(() => {
    const { sceneRuntime, sceneManager, defaultScene, extraScene } =
      seedLegacySceneState();
    const registry = createAppRegistry(
      () => {},
      createModuleRegistry(() => {}),
      { getSceneRuntime: () => sceneRuntime },
    );
    registry.register(Viewer3DApp);

    registry.handleConnectionChange(false, { preserveServerState: true });
    registry.handleConnectionChange(true, {
      replayBroadcast: false,
      broadcastGeneration: 10,
    });

    assertEquals(sceneManager.scenes().map((scene) => scene.id), [
      "",
      "scene-a",
    ]);
    assertEquals(sceneManager.activeSceneId(), "scene-a");
    assertEquals(Array.from(sceneManager.hiddenIds()), [""]);
    assertNotEquals(
      defaultScene.store.domainState["/persisted-default"],
      undefined,
    );
    assertNotEquals(
      extraScene.store.domainState["/persisted-extra"],
      undefined,
    );
    assertNotEquals(sceneManager.getScene("scene-a"), undefined);
  });
});
