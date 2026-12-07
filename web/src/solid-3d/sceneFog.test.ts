import {
  assert,
  assertEquals,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
import * as THREE from "three";

import { applySceneFog } from "./sceneFog.ts";

Deno.test("applySceneFog installs linear fog with the requested color and range", () => {
  const scene = new THREE.Scene();

  applySceneFog(scene, {
    type: "SceneFogMessage",
    enabled: true,
    color: [64, 128, 255],
    near: 3,
    far: 18,
  });

  assert(scene.fog instanceof THREE.Fog);
  assertEquals(scene.fog.near, 3);
  assertEquals(scene.fog.far, 18);
  assertEquals(scene.fog.color.getHexString(), "4080ff");
});

Deno.test("applySceneFog clears fog when disabled", () => {
  const scene = new THREE.Scene();

  scene.fog = new THREE.Fog(new THREE.Color("#ffffff"), 1, 10);

  applySceneFog(scene, {
    type: "SceneFogMessage",
    enabled: false,
    color: [255, 255, 255],
    near: 1,
    far: 10,
  });

  assertEquals(scene.fog, null);
});
