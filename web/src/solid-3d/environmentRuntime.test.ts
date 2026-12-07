import {
  assert,
  assertEquals,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
import * as THREE from "three";

import {
  applyBackgroundImageFlags,
  applyEnvironmentMapState,
  eulerFromWxyz,
  replaceBackgroundTexture,
  resolveHdriAssetPath,
} from "./environmentRuntime.ts";

Deno.test("resolveHdriAssetPath maps documented presets to shipped assets", () => {
  assertEquals(resolveHdriAssetPath("city"), "/hdri/potsdamer_platz_1k.hdr");
  assertEquals(
    resolveHdriAssetPath("warehouse"),
    "/hdri/empty_warehouse_01_1k.hdr",
  );
  assertEquals(resolveHdriAssetPath(null), null);
});

Deno.test("eulerFromWxyz converts viser quaternions to Three.js Euler rotations", () => {
  const euler = eulerFromWxyz([0, 0, 0, 1]);
  assert(Math.abs(Math.abs(euler.z) - Math.PI) < 1e-6);
});

Deno.test("applyEnvironmentMapState applies environment and optional background", () => {
  const scene = new THREE.Scene();
  const texture = new THREE.Texture();

  applyEnvironmentMapState(
    scene,
    {
      type: "EnvironmentMapMessage",
      hdri: "city",
      background: true,
      background_blurriness: 0.35,
      background_intensity: 0.8,
      background_wxyz: [1, 0, 0, 0],
      environment_intensity: 0.5,
      environment_wxyz: [1, 0, 0, 0],
    },
    texture,
  );

  assertEquals(scene.environment, texture);
  assertEquals(scene.background, texture);
  assertEquals(scene.backgroundBlurriness, 0.35);
  assertEquals(scene.backgroundIntensity, 0.8);
  assertEquals(scene.environmentIntensity, 0.5);
});

Deno.test("applyEnvironmentMapState clears scene environment when no texture is provided", () => {
  const scene = new THREE.Scene();
  scene.environment = new THREE.Texture();
  scene.background = new THREE.Texture();

  applyEnvironmentMapState(
    scene,
    {
      type: "EnvironmentMapMessage",
      hdri: null,
      background: false,
      background_blurriness: 0,
      background_intensity: 1,
      background_wxyz: [1, 0, 0, 0],
      environment_intensity: 1,
      environment_wxyz: [1, 0, 0, 0],
    },
    null,
  );

  assertEquals(scene.environment, null);
  assertEquals(scene.background, null);
});

Deno.test("applyBackgroundImageFlags keeps pending background messages explicit", () => {
  const material = new THREE.ShaderMaterial({
    uniforms: {
      enabled: { value: false },
      hasDepth: { value: false },
      colorMap: { value: null },
      depthMap: { value: null },
    },
  });

  applyBackgroundImageFlags(material, {
    type: "BackgroundImageMessage",
    format: "png",
    rgb_data: new Uint8Array([1]),
    depth_data: new Uint8Array([2]),
  });
  assertEquals(material.uniforms.enabled.value, true);
  assertEquals(material.uniforms.hasDepth.value, true);

  applyBackgroundImageFlags(material, null);
  assertEquals(material.uniforms.enabled.value, false);
  assertEquals(material.uniforms.hasDepth.value, false);
});

Deno.test("replaceBackgroundTexture disposes superseded textures", () => {
  const material = new THREE.ShaderMaterial({
    uniforms: {
      enabled: { value: false },
      hasDepth: { value: false },
      colorMap: { value: null },
      depthMap: { value: null },
    },
  });

  let disposed = 0;
  const previousTexture = new THREE.Texture();
  previousTexture.dispose = () => {
    disposed += 1;
  };
  material.uniforms.colorMap.value = previousTexture;

  replaceBackgroundTexture(material, "colorMap", new THREE.Texture());

  assertEquals(disposed, 1);
});
