import {
  assertEquals,
  assertInstanceOf,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
import * as THREE from "three";

import { Line, LineSegments } from "./Line.tsx";
import { Outlines, OutlinesMaterial } from "./Outlines.tsx";

Deno.test("solid-3d wrapper modules load on the Deno runtime path", () => {
  assertEquals(typeof Line, "function");
  assertEquals(typeof LineSegments, "function");
  assertEquals(typeof Outlines, "function");
});

Deno.test("OutlinesMaterial initializes shader uniforms without touching Material.opacity during construction", () => {
  const material = new OutlinesMaterial({
    side: THREE.BackSide,
  });

  assertInstanceOf(material.uniforms.color.value, THREE.Color);
  assertEquals(material.uniforms.opacity.value, 1);
  assertEquals(material.uniforms.thickness.value, 0.05);
  assertEquals(material.uniforms.screenspace.value, false);

  material.thickness = 10;
  material.color = 0xfbff00;
  material.size = new THREE.Vector2(640, 480);
  material.screenspace = true;
  material.uniforms.opacity.value = 0.8;

  assertEquals(material.uniforms.thickness.value, 10);
  assertEquals((material.uniforms.color.value as THREE.Color).getHex(), 0xfbff00);
  assertEquals(material.uniforms.size.value.x, 640);
  assertEquals(material.uniforms.size.value.y, 480);
  assertEquals(material.uniforms.screenspace.value, true);
  assertEquals(material.uniforms.opacity.value, 0.8);

  material.dispose();
});
