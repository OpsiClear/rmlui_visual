import * as THREE from "three";
import type { SceneFogMessage } from "../WebsocketMessages.ts";

export function applySceneFog(
  scene: THREE.Scene,
  fog: SceneFogMessage | null,
): void {
  if (!fog || !fog.enabled) {
    scene.fog = null;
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
