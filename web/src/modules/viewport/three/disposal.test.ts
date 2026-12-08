import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";
import * as THREE from "three";

import { disposeObject3DResources } from "./disposal.ts";

Deno.test("disposeObject3DResources disposes non-mesh geometry/material owners", () => {
  const geometry = new THREE.BufferGeometry();
  const material = new THREE.LineBasicMaterial();
  const line = new THREE.LineSegments(geometry, material);
  const group = new THREE.Group();
  group.add(line);

  let geometryDisposeCount = 0;
  let materialDisposeCount = 0;
  const geometryDispose = geometry.dispose.bind(geometry);
  const materialDispose = material.dispose.bind(material);
  geometry.dispose = () => {
    geometryDisposeCount += 1;
    geometryDispose();
  };
  material.dispose = () => {
    materialDisposeCount += 1;
    materialDispose();
  };

  disposeObject3DResources(group);

  assertEquals(geometryDisposeCount, 1);
  assertEquals(materialDisposeCount, 1);
});

Deno.test("disposeObject3DResources calls Troika-style dispose hooks", () => {
  const group = new THREE.Group();
  const troikaLike = new THREE.Object3D() as THREE.Object3D & {
    isTroikaText: true;
    dispose: () => void;
  };
  let disposeCount = 0;
  troikaLike.isTroikaText = true;
  troikaLike.dispose = () => {
    disposeCount += 1;
  };
  group.add(troikaLike);

  disposeObject3DResources(group);

  assertEquals(disposeCount, 1);
});
