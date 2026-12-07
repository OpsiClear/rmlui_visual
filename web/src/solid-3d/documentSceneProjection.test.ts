import {
  assertAlmostEquals,
  assertEquals,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
import * as THREE from "three";
import {
  localTransformMatrix,
  parseDocumentColor,
  projectDocumentScene,
} from "./documentSceneProjection.ts";

Deno.test("parseDocumentColor defaults to #c7c7c7 and parses 6-digit and 8-digit hex colors", () => {
  assertEquals(parseDocumentColor(undefined), { color: "#c7c7c7", opacity: 1 });
  assertEquals(parseDocumentColor({ $type: "color", value: "#AA5500" }), {
    color: "#aa5500",
    opacity: 1,
  });
  const half = parseDocumentColor({ $type: "color", value: "#11223380" });
  assertEquals(half.color, "#112233");
  assertAlmostEquals(half.opacity, 128 / 255, 1e-6);
});

Deno.test("localTransformMatrix applies scale, ZYX euler rotation, and translation", () => {
  const mat = localTransformMatrix({
    $type: "transform",
    translation: [3, 4, 5],
    rotation: [0, 0, 90],
    scale: [2, 1, 1],
  });
  const pt = new THREE.Vector3(1, 0, 0).applyMatrix4(mat);
  // Scaled X=2, rotated +90 deg around Z -> (0, 2, 0), translated -> (3, 6, 5).
  assertAlmostEquals(pt.x, 3, 1e-6);
  assertAlmostEquals(pt.y, 6, 1e-6);
  assertAlmostEquals(pt.z, 5, 1e-6);
});

Deno.test("projectDocumentScene skips animation nodes, composes hierarchy, and prefers evaluatedValues", () => {
  const projected = projectDocumentScene({
    roots: ["group", "seq"],
    objects: {
      group: {
        id: "group",
        type: "group",
        parent: "",
        children: ["cube-1"],
        properties: {
          transform: {
            $type: "transform",
            translation: [10, 0, 0],
            rotation: [0, 0, 0],
            scale: [1, 1, 1],
          },
        },
      },
      "cube-1": {
        id: "cube-1",
        type: "cube",
        parent: "group",
        children: [],
        properties: {
          name: "Box",
          transform: {
            $type: "transform",
            translation: [1, 0, 0],
            rotation: [0, 0, 0],
            scale: [1, 1, 1],
          },
          color: { $type: "color", value: "#ff0000" },
        },
      },
      seq: {
        id: "seq",
        type: "sequence",
        parent: "",
        children: ["track"],
        properties: {},
      },
      track: {
        id: "track",
        type: "track",
        parent: "seq",
        children: [],
        properties: {},
      },
    },
    evaluatedValues: {
      "cube-1": {
        transform: {
          $type: "transform",
          translation: [5, 2, 0],
          rotation: [0, 0, 0],
          scale: [1, 1, 1],
        },
        color: { $type: "color", value: "#00ff00cc" },
      },
    },
    selectedIds: new Set(["cube-1"]),
    primaryId: "cube-1",
  });

  assertEquals(projected.length, 1);
  const item = projected[0];
  assertEquals(item.id, "cube-1");
  assertEquals(item.name, "Box");
  assertEquals(item.color, "#00ff00");
  assertAlmostEquals(item.opacity, 0xcc / 255, 1e-6);
  assertEquals(item.selected, true);
  assertEquals(item.primary, true);

  const worldPos = new THREE.Vector3().setFromMatrixPosition(item.worldMatrix);
  assertAlmostEquals(worldPos.x, 15, 1e-6);
  assertAlmostEquals(worldPos.y, 2, 1e-6);
  assertAlmostEquals(worldPos.z, 0, 1e-6);
});
