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
} from "../../session/ViewerContext.tsx";
import { parseThemeColor, useTheme } from "../../theme/index.ts";
import { type ThreeState, useThree } from "./three/index.ts";
import type { BlobCache } from "../../protocol/blobCache.ts";
import type { ProjectedViewportSettings } from "../scene/documentSceneProjection.ts";
import { createDefaultLighting } from "./layer1/lighting.ts";
import {
  applyBackgroundImageFlags,
  applyEnvironmentMapState,
  type HdriPreset,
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
  settings: ProjectedViewportSettings;
  setRenderFrame: (
    callback: ((state: ThreeState) => boolean) | undefined,
  ) => void;
}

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
  const rgb = parseInt(hex.slice(1), 16);
  return [rgb >> 16, (rgb >> 8) & 255, rgb & 255];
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
  const theme = useTheme();

  // Blend against the same editor clear as Studio, not a second quantized CSS composite.
  // Explicit scene backgrounds still take precedence over the renderer's clear color.
  createEffect(() => {
    const color = parseThemeColor(theme.resolveThemeColor("editor.background") ?? "");
    if (color?.a !== 1) return;
    const previous = three.gl.getClearColor(new THREE.Color());
    const alpha = three.gl.getClearAlpha();
    three.gl.setClearColor((color.r << 16) | (color.g << 8) | color.b, 1);
    onCleanup(() => three.gl.setClearColor(previous, alpha));
  });

  const blobCache = viewer.blobCache;

  const lighting = createDefaultLighting(three.scene);
  createEffect(() => lighting.update(props.settings));

  createEffect(() => {
    const fog = props.settings.fog;
    if (!fog) {
      applySceneFog(three.scene, null);
      return;
    }
    applySceneFog(three.scene, {
      enabled: fog.enabled,
      color: hexToRgb255(fog.color),
      near: fog.near,
      far: fog.far,
    });
  });

  // HDRI environment + solid background color sync
  const hdriPreset = createMemo(() => asHdriPreset(props.settings.environment?.hdri ?? ""));
  const [loadedHdri, setLoadedHdri] = createSignal<THREE.Texture | null>(null);

  createEffect(() => {
    const preset = hdriPreset();
    setLoadedHdri(null);
    if (!preset) return;
    let stale = false;
    let current: THREE.Texture | null = null;
    onCleanup(() => {
      stale = true;
      current?.dispose();
    });
    void loadEnvironmentMapTexture(preset).then((texture) => {
      if (stale) {
        texture.dispose();
        return;
      }
      current = texture;
      setLoadedHdri(texture);
    }).catch((error) => {
      if (!stale) console.warn("[Layer1Renderer] Failed loading environment:", error);
    });
  });

  const solidBgColor = new THREE.Color();

  createEffect(() => {
    const env = props.settings.environment;
    if (!env) {
      three.scene.environment = null;
      three.scene.background = null;
      return;
    }
    const preset = hdriPreset();

    applyEnvironmentMapState(
      three.scene,
      {
        environment_intensity: env.environmentIntensity,
        environment_wxyz: [1, 0, 0, 0],
        background: env.background,
        background_blurriness: env.backgroundBlurriness,
        background_intensity: env.backgroundIntensity,
        background_wxyz: [1, 0, 0, 0],
        hdri: preset,
      },
      loadedHdri(),
    );

    if (env.background && !preset && !env.backgroundImage) {
      solidBgColor.set(env.backgroundColor);
      three.scene.background = solidBgColor;
    }
  });

  // Background image blob sync
  let bgImageSeq = 0;
  let lastBgHash: string | null = null;
  let lastBgCache: BlobCache | null = null;
  const textureLoader = new THREE.TextureLoader();

  createEffect(() => {
    const imgBlob = props.settings.environment?.backgroundImage;
    const material = viewport.backgroundMaterial;
    const cache = blobCache();

    if (!imgBlob || !cache || !material) {
      bgImageSeq++;
      lastBgHash = null;
      lastBgCache = null;
      if (material) {
        replaceBackgroundTexture(material, "colorMap", null);
        replaceBackgroundTexture(material, "depthMap", null);
        applyBackgroundImageFlags(material, null);
      }
      return;
    }

    if (imgBlob.hash === lastBgHash && cache === lastBgCache) return;
    lastBgHash = imgBlob.hash;
    lastBgCache = cache;
    const seq = ++bgImageSeq;

    void cache
      .getBytes(imgBlob.hash)
      .then(async (bytes) => {
        if (seq !== bgImageSeq) return;
        const blobPart = bytes.buffer instanceof ArrayBuffer
          ? new Uint8Array(bytes.buffer, bytes.byteOffset, bytes.byteLength)
          : bytes.slice();
        const objectUrl = URL.createObjectURL(new Blob([blobPart]));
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
          lastBgHash = null;
          lastBgCache = null;
          applyBackgroundImageFlags(material, null);
        }
      });
  });

  // PostFX composer sync (updates on every frame including viewport resizes)
  let postFxHandle: ViewportPostFxComposer | null = null;
  let currentPostFx: { exposure: number; bloomIntensity: number } | null = null;

  createEffect(() => {
    currentPostFx = props.settings.postFx;
  });

  const disposePostFx = () => {
    postFxHandle?.dispose();
    postFxHandle = null;
  };

  onMount(() => {
    props.setRenderFrame((state) => {
      const postFx = currentPostFx;
      if (!viewer.layer1SessionActive() || !postFx) {
        disposePostFx();
        return false;
      }
      const msg = {
        exposure: postFx.exposure,
        bloom_intensity: postFx.bloomIntensity,
      };
      if (!isViewportPostFxActive(msg)) {
        disposePostFx();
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
        state.gl.getPixelRatio(),
      );
      if (!active) return false;
      postFxHandle.composer.render();
      return true;
    });
  });

  onCleanup(() => {
    bgImageSeq++;
    disposePostFx();
    lighting.dispose();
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
