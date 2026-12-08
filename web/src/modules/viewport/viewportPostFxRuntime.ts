import * as THREE from "three";
import { EffectComposer } from "three/addons/postprocessing/EffectComposer.js";
import { RenderPass } from "three/addons/postprocessing/RenderPass.js";
import { ShaderPass } from "three/addons/postprocessing/ShaderPass.js";
import { UnrealBloomPass } from "three/addons/postprocessing/UnrealBloomPass.js";

export interface ViewportPostFxConfig {
  exposure: number;
  bloom_intensity: number;
}

const EXPOSURE_SHADER = {
  uniforms: {
    tDiffuse: { value: null as THREE.Texture | null },
    exposure: { value: 1.0 },
  },
  vertexShader: `
    varying vec2 vUv;
    void main() {
      vUv = uv;
      gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.0);
    }
  `,
  fragmentShader: `
    uniform sampler2D tDiffuse;
    uniform float exposure;
    varying vec2 vUv;

    void main() {
      vec4 color = texture2D(tDiffuse, vUv);
      gl_FragColor = vec4(color.rgb * exposure, color.a);
    }
  `,
};

export interface ViewportPostFxComposer {
  composer: EffectComposer;
  renderPass: RenderPass;
  bloomPass: UnrealBloomPass;
  exposurePass: ShaderPass;
  dispose: () => void;
}

export function isViewportPostFxActive(
  postFx: ViewportPostFxConfig,
): boolean {
  return Math.abs(postFx.exposure - 1.0) > 1e-6 ||
    postFx.bloom_intensity > 1e-6;
}

export function createViewportPostFxComposer(
  renderer: THREE.WebGLRenderer,
  scene: THREE.Scene,
  camera: THREE.Camera,
): ViewportPostFxComposer {
  const composer = new EffectComposer(renderer);
  const renderPass = new RenderPass(scene, camera);
  const bloomPass = new UnrealBloomPass(
    new THREE.Vector2(1, 1),
    0.0,
    0.35,
    0.85,
  );
  bloomPass.enabled = false;

  const exposurePass = new ShaderPass(EXPOSURE_SHADER);

  composer.addPass(renderPass);
  composer.addPass(bloomPass);
  composer.addPass(exposurePass);

  return {
    composer,
    renderPass,
    bloomPass,
    exposurePass,
    dispose: () => {
      bloomPass.dispose();
      composer.renderTarget1.dispose();
      composer.renderTarget2.dispose();
    },
  };
}

export function applyViewportPostFxState(
  handle: ViewportPostFxComposer,
  scene: THREE.Scene,
  camera: THREE.Camera,
  postFx: ViewportPostFxConfig,
  width: number,
  height: number,
): boolean {
  handle.renderPass.scene = scene;
  handle.renderPass.camera = camera;
  handle.bloomPass.strength = Math.max(postFx.bloom_intensity, 0.0);
  handle.bloomPass.enabled = postFx.bloom_intensity > 1e-6;
  handle.exposurePass.uniforms.exposure.value = Math.max(postFx.exposure, 0.0);
  handle.composer.setSize(width, height);
  return isViewportPostFxActive(postFx);
}
