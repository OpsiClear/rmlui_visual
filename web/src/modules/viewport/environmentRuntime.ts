import * as THREE from "three";
import { RGBELoader } from "three/addons/loaders/RGBELoader.js";

import { quaternionFromWxyz } from "../../utils/coordinateTransforms.ts";

export type HdriPreset =
  | "apartment"
  | "city"
  | "dawn"
  | "forest"
  | "lobby"
  | "night"
  | "park"
  | "studio"
  | "sunset"
  | "warehouse";

export interface EnvironmentMapConfig {
  environment_intensity: number;
  environment_wxyz: [number, number, number, number];
  background: boolean;
  background_blurriness: number;
  background_intensity: number;
  background_wxyz: [number, number, number, number];
  hdri: HdriPreset | null;
}

export interface BackgroundImageInput {
  rgb_data: Uint8Array | null;
  depth_data: Uint8Array | null;
}

const HDRI_ASSET_PATHS: Record<HdriPreset, string> = {
  apartment: "/hdri/lebombo_1k.hdr",
  city: "/hdri/potsdamer_platz_1k.hdr",
  dawn: "/hdri/kiara_1_dawn_1k.hdr",
  forest: "/hdri/forest_slope_1k.hdr",
  lobby: "/hdri/st_fagans_interior_1k.hdr",
  night: "/hdri/dikhololo_night_1k.hdr",
  park: "/hdri/rooitou_park_1k.hdr",
  studio: "/hdri/studio_small_03_1k.hdr",
  sunset: "/hdri/venice_sunset_1k.hdr",
  warehouse: "/hdri/empty_warehouse_01_1k.hdr",
};

const environmentTextureCache = new Map<string, Promise<THREE.Texture>>();

function isTextureLike(
  value: unknown,
): value is THREE.Texture {
  return (
    value !== null &&
    value !== undefined &&
    typeof value === "object" &&
    "isTexture" in value
  );
}

export function resolveHdriAssetPath(
  hdri: HdriPreset | null,
): string | null {
  if (hdri === null) {
    return null;
  }
  return HDRI_ASSET_PATHS[hdri];
}

export function eulerFromWxyz(
  wxyz: [number, number, number, number],
): THREE.Euler {
  return new THREE.Euler().setFromQuaternion(quaternionFromWxyz(wxyz));
}

export function applyEnvironmentMapState(
  scene: THREE.Scene,
  environmentMap: EnvironmentMapConfig,
  texture: THREE.Texture | null,
): void {
  if (texture === null) {
    scene.environment = null;
    scene.background = null;
    scene.environmentIntensity = 1.0;
    scene.backgroundIntensity = 1.0;
    scene.backgroundBlurriness = 0.0;
    scene.environmentRotation.set(0, 0, 0);
    scene.backgroundRotation.set(0, 0, 0);
    return;
  }

  scene.environment = texture;
  scene.environmentIntensity = environmentMap.environment_intensity;
  scene.environmentRotation.copy(
    eulerFromWxyz(environmentMap.environment_wxyz),
  );

  if (environmentMap.background) {
    scene.background = texture;
    scene.backgroundBlurriness = environmentMap.background_blurriness;
    scene.backgroundIntensity = environmentMap.background_intensity;
    scene.backgroundRotation.copy(
      eulerFromWxyz(environmentMap.background_wxyz),
    );
  } else if (scene.background === texture) {
    scene.background = null;
    scene.backgroundBlurriness = 0.0;
    scene.backgroundIntensity = 1.0;
    scene.backgroundRotation.set(0, 0, 0);
  }
}

export function loadEnvironmentMapTexture(
  renderer: THREE.WebGLRenderer,
  hdri: HdriPreset | null,
): Promise<THREE.Texture | null> {
  const assetPath = resolveHdriAssetPath(hdri);
  if (assetPath === null) {
    return Promise.resolve(null);
  }

  const cached = environmentTextureCache.get(assetPath);
  if (cached) {
    return cached;
  }

  const loadPromise = new RGBELoader().loadAsync(assetPath).then((texture) => {
    texture.mapping = THREE.EquirectangularReflectionMapping;

    const pmremGenerator = new THREE.PMREMGenerator(renderer);
    pmremGenerator.compileEquirectangularShader();

    try {
      const envTexture = pmremGenerator.fromEquirectangular(texture).texture;
      texture.dispose();
      return envTexture;
    } finally {
      pmremGenerator.dispose();
    }
  });

  environmentTextureCache.set(assetPath, loadPromise);
  return loadPromise;
}

export function disposeTextureValue(textureValue: unknown): void {
  if (isTextureLike(textureValue)) {
    textureValue.dispose();
  }
}

export function applyBackgroundImageFlags(
  material: THREE.ShaderMaterial,
  message: BackgroundImageInput | null,
): void {
  const hasColor = message?.rgb_data !== null && message !== null;
  const hasDepth = message?.depth_data !== null && message !== null;
  material.uniforms.enabled.value = hasColor;
  material.uniforms.hasDepth.value = hasDepth;
}

export function replaceBackgroundTexture(
  material: THREE.ShaderMaterial,
  uniformKey: "colorMap" | "depthMap",
  texture: THREE.Texture | null,
): void {
  const previousTexture = material.uniforms[uniformKey].value;
  material.uniforms[uniformKey].value = texture;
  if (previousTexture !== texture) {
    disposeTextureValue(previousTexture);
  }
}

export async function loadImageTexture(
  loader: TextureLoaderLike,
  data: Uint8Array<ArrayBuffer> | null,
  format: string,
  options: {
    colorSpace?: THREE.ColorSpace;
  } = {},
): Promise<THREE.Texture | null> {
  if (data === null) {
    return null;
  }

  const url = URL.createObjectURL(
    new Blob([data as BlobPart], { type: `image/${format}` }),
  );

  try {
    const texture = await loader.loadAsync(url);
    if (options.colorSpace) {
      texture.colorSpace = options.colorSpace;
    }
    return texture;
  } finally {
    URL.revokeObjectURL(url);
  }
}

export interface TextureLoaderLike {
  loadAsync(url: string): Promise<THREE.Texture>;
}
