import {
  type Component,
  createEffect,
  createMemo,
  createSignal,
  onCleanup,
  onMount,
} from "solid-js";
import * as THREE from "three";
import {
  useViewer,
  useViewerViewportMutable,
} from "../context/ViewerContext.tsx";
import { type ThreeState, useThree } from "../three/index.ts";
import {
  type BlobCache,
  createBlobCache,
} from "../workbench/protocol/blobCache.ts";
import type { EnvironmentMapMessage } from "../WebsocketMessages.ts";
import {
  projectDocumentViewportSettings,
} from "./documentSceneProjection.ts";
import {
  applyBackgroundImageFlags,
  applyEnvironmentMapState,
  loadEnvironmentMapTexture,
  replaceBackgroundTexture,
} from "./environmentRuntime.ts";
import { applySceneFog } from "./sceneFog.ts";
import {
  applyViewportPostFxState,
  createViewportPostFxComposer,
  isViewportPostFxActive,
  type ViewportPostFxComposer,
} from "./viewportPostFxRuntime.ts";

export interface DocumentViewportSettingsSyncProps {
  setRenderFrame: (
    callback: ((state: ThreeState) => boolean) | undefined,
  ) => void;
}

type HdriPreset = NonNullable<EnvironmentMapMessage["hdri"]>;

const HDRI_PRESETS: ReadonlySet<string> = new Set<HdriPreset>([
  "apartment",
  "city",
  "dawn",
  "forest",
  "lobby",
  "night",
  "park",
  "studio",
  "sunset",
  "warehouse",
]);

function hexToRgb255(hex: string): [number, number, number] {
  const color = new THREE.Color(hex);
  return [
    Math.round(color.r * 255),
    Math.round(color.g * 255),
    Math.round(color.b * 255),
  ];
}

function asHdriPreset(value: string): HdriPreset | null {
  return HDRI_PRESETS.has(value) ? (value as HdriPreset) : null;
}

export const DocumentViewportSettingsSync: Component<
  DocumentViewportSettingsSyncProps
> = (props) => {
  const three = useThree();
  const viewer = useViewer();
  const viewport = useViewerViewportMutable();

  const blobCache = createMemo<BlobCache | null>((prev) => {
    prev?.clear();
    const raw = viewer.serverUrl();
    if (!raw) return null;
    try {
      const url = new URL(
        raw,
        globalThis.location?.href ?? "http://localhost",
      );
      if (url.protocol === "ws:") url.protocol = "http:";
      else if (url.protocol === "wss:") url.protocol = "https:";
      const token = url.searchParams.get("token") ?? undefined;
      return createBlobCache({ baseUrl: url.origin, token });
    } catch {
      return null;
    }
  });

  onCleanup(() => {
    blobCache()?.clear();
  });

  const settings = createMemo(() =>
    projectDocumentViewportSettings({
      roots: viewer.documentStore.roots(),
      objects: viewer.documentStore.objects(),
      evaluatedValues: viewer.documentStore.evaluatedValues(),
      streamValues: viewer.documentStore.streamValues(),
    })
  );

  // Default lights matching the Viewer3D three-point studio preset when no explicit scene lights exist.
  const defaultLightsGroup = new THREE.Group();
  defaultLightsGroup.name = "__rmlui_layer1_default_lights__";
  const ambientLight = new THREE.AmbientLight(0xffffff, 0.4);
  const keyLight = new THREE.DirectionalLight(0xffffff, 0.85);
  keyLight.position.set(30, 50, 30);
  const fillLight = new THREE.DirectionalLight(0xffffff, 0.35);
  fillLight.position.set(-30, -20, -30);
  defaultLightsGroup.add(ambientLight, keyLight, fillLight);
  let defaultLightsAttached = false;

  const setDefaultLightsEnabled = (enabled: boolean) => {
    if (enabled && !defaultLightsAttached) {
      three.scene.add(defaultLightsGroup);
      defaultLightsAttached = true;
    } else if (!enabled && defaultLightsAttached) {
      three.scene.remove(defaultLightsGroup);
      defaultLightsAttached = false;
    }
  };

  createEffect(() => {
    if (!viewer.layer1SessionActive()) {
      setDefaultLightsEnabled(false);
      return;
    }
    const s = settings();
    const wantDefaults = !s.hasSceneLights &&
      (s.environment?.enableDefaultLights ?? true);
    setDefaultLightsEnabled(wantDefaults);
  });

  // Scene fog sync
  createEffect(() => {
    if (!viewer.layer1SessionActive()) {
      applySceneFog(three.scene, null);
      return;
    }
    const fog = settings().fog;
    if (!fog) {
      applySceneFog(three.scene, null);
      return;
    }
    applySceneFog(three.scene, {
      type: "SceneFogMessage",
      enabled: fog.enabled,
      color: hexToRgb255(fog.color),
      near: fog.near,
      far: fog.far,
    });
  });

  // HDRI environment + solid background color sync
  const [loadedHdri, setLoadedHdri] = createSignal<{
    preset: HdriPreset;
    texture: THREE.Texture | null;
  } | null>(null);
  let hdriRequestSeq = 0;

  createEffect(() => {
    const active = viewer.layer1SessionActive();
    const env = active ? settings().environment : null;
    const preset = env ? asHdriPreset(env.hdri) : null;
    if (!preset) {
      hdriRequestSeq++;
      setLoadedHdri(null);
      return;
    }
    const existing = loadedHdri();
    if (existing && existing.preset === preset) return;
    const seq = ++hdriRequestSeq;
    void loadEnvironmentMapTexture(three.gl, preset)
      .then((texture) => {
        if (seq !== hdriRequestSeq) return;
        setLoadedHdri({ preset, texture });
      })
      .catch(() => {
        if (seq !== hdriRequestSeq) return;
        setLoadedHdri({ preset, texture: null });
      });
  });

  createEffect(() => {
    if (!viewer.layer1SessionActive()) {
      three.scene.environment = null;
      three.scene.background = null;
      return;
    }
    const env = settings().environment;
    if (!env) {
      three.scene.environment = null;
      three.scene.background = null;
      return;
    }
    const preset = asHdriPreset(env.hdri);
    const hdriState = loadedHdri();
    const texture = preset && hdriState?.preset === preset
      ? hdriState.texture
      : null;

    applyEnvironmentMapState(
      three.scene,
      {
        type: "EnvironmentMapMessage",
        environment_intensity: env.environmentIntensity,
        environment_wxyz: [1, 0, 0, 0],
        background: env.background,
        background_blurriness: env.backgroundBlurriness,
        background_intensity: env.backgroundIntensity,
        background_wxyz: [1, 0, 0, 0],
        hdri: preset,
      },
      texture,
    );

    if (env.background && !preset && !env.backgroundImage) {
      three.scene.background = new THREE.Color(env.backgroundColor);
    }
  });

  // Background image blob sync
  let bgImageSeq = 0;
  let lastBgHash: string | null = null;
  const textureLoader = new THREE.TextureLoader();

  createEffect(() => {
    const active = viewer.layer1SessionActive();
    const imgBlob = active ? settings().environment?.backgroundImage ?? null : null;
    const material = viewport.backgroundMaterial;
    const cache = blobCache();

    if (!imgBlob || !cache || !material) {
      bgImageSeq++;
      lastBgHash = null;
      if (material) {
        replaceBackgroundTexture(material, "colorMap", null);
        replaceBackgroundTexture(material, "depthMap", null);
        applyBackgroundImageFlags(material, null);
      }
      return;
    }

    if (imgBlob.hash === lastBgHash) return;
    lastBgHash = imgBlob.hash;
    const seq = ++bgImageSeq;

    void cache
      .getBytes(imgBlob.hash)
      .then(async (bytes) => {
        if (seq !== bgImageSeq) return;
        const copy = new Uint8Array(bytes.byteLength);
        copy.set(bytes);
        const objectUrl = URL.createObjectURL(new Blob([copy.buffer]));
        try {
          const texture = await textureLoader.loadAsync(objectUrl);
          texture.colorSpace = THREE.SRGBColorSpace;
          texture.needsUpdate = true;
          if (seq !== bgImageSeq || viewport.backgroundMaterial !== material) {
            texture.dispose();
            return;
          }
          replaceBackgroundTexture(material, "colorMap", texture);
          replaceBackgroundTexture(material, "depthMap", null);
          material.uniforms.enabled.value = true;
          material.uniforms.hasDepth.value = false;
        } finally {
          URL.revokeObjectURL(objectUrl);
        }
      })
      .catch(() => {
        if (seq === bgImageSeq && viewport.backgroundMaterial === material) {
          applyBackgroundImageFlags(material, null);
        }
      });
  });

  // PostFX composer sync (updates on every frame including viewport resizes)
  let postFxHandle: ViewportPostFxComposer | null = null;
  let currentPostFx: { exposure: number; bloomIntensity: number } | null = null;

  createEffect(() => {
    currentPostFx = viewer.layer1SessionActive() ? settings().postFx : null;
  });

  onMount(() => {
    props.setRenderFrame((state) => {
      const postFx = currentPostFx;
      if (!viewer.layer1SessionActive() || !postFx) {
        return false;
      }
      const msg = {
        type: "ViewportPostFxMessage" as const,
        exposure: postFx.exposure,
        bloom_intensity: postFx.bloomIntensity,
      };
      if (!isViewportPostFxActive(msg)) {
        return false;
      }
      if (!postFxHandle) {
        postFxHandle = createViewportPostFxComposer(
          state.gl,
          state.scene,
          state.camera,
        );
      }
      const active = applyViewportPostFxState(
        postFxHandle,
        state.scene,
        state.camera,
        msg,
        Math.max(state.size.width, 1),
        Math.max(state.size.height, 1),
      );
      if (!active) return false;
      postFxHandle.composer.render();
      return true;
    });
  });

  // Active scene camera sync (deduplicated so user orbit still works freely afterwards)
  let lastCameraSignature = "";

  createEffect(() => {
    if (!viewer.layer1SessionActive()) {
      lastCameraSignature = "";
      return;
    }
    const cam = settings().activeCamera;
    if (!cam) {
      lastCameraSignature = "";
      return;
    }
    const signature = JSON.stringify([
      cam.id,
      cam.position,
      cam.target,
      cam.fov,
      cam.near,
      cam.far,
    ]);
    if (signature === lastCameraSignature) return;
    lastCameraSignature = signature;

    if (three.camera instanceof THREE.PerspectiveCamera) {
      three.camera.fov = cam.fov;
      three.camera.near = cam.near;
      three.camera.far = cam.far;
      three.camera.updateProjectionMatrix();
    }

    const control = viewport.cameraControl;
    const target = cam.target ?? (() => {
      if (control?.getTarget) {
        const current = new THREE.Vector3();
        control.getTarget(current);
        return [current.x, current.y, current.z] as [number, number, number];
      }
      return [0, 0, 0] as [number, number, number];
    })();

    if (control?.setLookAt) {
      control.setLookAt(
        cam.position[0],
        cam.position[1],
        cam.position[2],
        target[0],
        target[1],
        target[2],
        false,
      );
      control.update?.(0);
    } else {
      three.camera.position.set(
        cam.position[0],
        cam.position[1],
        cam.position[2],
      );
      three.camera.lookAt(target[0], target[1], target[2]);
    }
  });

  onCleanup(() => {
    hdriRequestSeq++;
    bgImageSeq++;
    setDefaultLightsEnabled(false);
    applySceneFog(three.scene, null);
    three.scene.environment = null;
    three.scene.background = null;
    const material = viewport.backgroundMaterial;
    if (material) {
      replaceBackgroundTexture(material, "colorMap", null);
      replaceBackgroundTexture(material, "depthMap", null);
      applyBackgroundImageFlags(material, null);
    }
    props.setRenderFrame(undefined);
    postFxHandle?.dispose();
    postFxHandle = null;
  });

  return null;
};
