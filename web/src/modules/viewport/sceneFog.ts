import * as THREE from "three";

export interface SceneFogConfig {
  enabled: boolean;
  color: [number, number, number];
  near: number;
  far: number;
}

export function applySceneFog(
  scene: THREE.Scene,
  fog: SceneFogConfig | null,
): void {
  if (!fog || !fog.enabled) {
    scene.fog = null;
    return;
  }

  if (scene.fog instanceof THREE.Fog) {
    scene.fog.color.setRGB(
      fog.color[0] / 255,
      fog.color[1] / 255,
      fog.color[2] / 255,
      THREE.SRGBColorSpace,
    );
    scene.fog.near = fog.near;
    scene.fog.far = fog.far;
    return;
  }

  scene.fog = new THREE.Fog(
    new THREE.Color().setRGB(
      fog.color[0] / 255,
      fog.color[1] / 255,
      fog.color[2] / 255,
      THREE.SRGBColorSpace,
    ),
    fog.near,
    fog.far,
  );
}
