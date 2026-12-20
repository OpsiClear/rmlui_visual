import {
  assertAlmostEquals,
  assertEquals,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
import * as THREE from "three";
import type { DocumentObjectJson } from "../../protocol/layer1Messages.ts";
import {
  buildLayer1TransformInvoke,
  decomposeLocalTransform,
  localTransformMatrix,
  projectDocumentScene,
  projectDocumentViewportSettings,
} from "./documentSceneProjection.ts";
import { projectDocumentGuiFields, projectDocumentGuiTree } from "./documentGuiProjection.ts";
import { parseDocumentColor } from "./documentValues.ts";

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
  assertEquals(item.parentWorldMatrix !== null, true);
});

Deno.test("decomposeLocalTransform recovers local TRS under a parent transform and clamps scale", () => {
  const parentWorld = localTransformMatrix({
    $type: "transform",
    translation: [10, 0, 0],
    rotation: [0, 0, 0],
    scale: [2, 2, 2],
  });
  const local = localTransformMatrix({
    $type: "transform",
    translation: [2, 3, -1],
    rotation: [15, -30, 45],
    scale: [1, 2, 0.5],
  });
  const world = parentWorld.clone().multiply(local);
  const decomposed = decomposeLocalTransform(world, parentWorld);
  assertAlmostEquals(decomposed.translation[0], 2, 1e-5);
  assertAlmostEquals(decomposed.translation[1], 3, 1e-5);
  assertAlmostEquals(decomposed.translation[2], -1, 1e-5);
  assertAlmostEquals(decomposed.rotation[0], 15, 1e-4);
  assertAlmostEquals(decomposed.rotation[1], -30, 1e-4);
  assertAlmostEquals(decomposed.rotation[2], 45, 1e-4);
  assertAlmostEquals(decomposed.scale[0], 1, 1e-5);
  assertAlmostEquals(decomposed.scale[1], 2, 1e-5);
  assertAlmostEquals(decomposed.scale[2], 0.5, 1e-5);

  const extreme = localTransformMatrix({
    $type: "transform",
    translation: [0, 0, 0],
    rotation: [0, 0, 0],
    scale: [1, 0.0001, 5000],
  });
  const clamped = decomposeLocalTransform(extreme, null);
  assertAlmostEquals(clamped.scale[0], 1, 1e-5);
  assertAlmostEquals(clamped.scale[1], 0.001, 1e-6);
  assertAlmostEquals(clamped.scale[2], 1000, 1e-5);
});

Deno.test("buildLayer1TransformInvoke chooses object.set_transform when stored and animation.set_transform when driven", () => {
  const transform = {
    translation: [1, 2, 3] as [number, number, number],
    rotation: [0, 0, 0] as [number, number, number],
    scale: [1, 1, 1] as [number, number, number],
  };
  const storedCmd = buildLayer1TransformInvoke({
    objectId: "cube-1",
    transform,
    gesture: 7,
    evaluatedValues: {},
    timeFlicks: 29_400_000,
  });
  assertEquals(storedCmd, {
    id: "object.set_transform",
    params: {
      object: "cube-1",
      transform: {
        $type: "transform",
        translation: [1, 2, 3],
        rotation: [0, 0, 0],
        scale: [1, 1, 1],
      },
      gesture: { $type: "int", value: 7 },
    },
  });

  const drivenCmd = buildLayer1TransformInvoke({
    objectId: "cube-1",
    transform,
    gesture: 8,
    evaluatedValues: {
      "cube-1": {
        transform: {
          $type: "transform",
          translation: [0, 0, 0],
          rotation: [0, 0, 0],
          scale: [1, 1, 1],
        },
      },
    },
    timeFlicks: 58_800_000,
  });
  assertEquals(drivenCmd, {
    id: "animation.set_transform",
    params: {
      object: "cube-1",
      transform: {
        $type: "transform",
        translation: [1, 2, 3],
        rotation: [0, 0, 0],
        scale: [1, 1, 1],
      },
      time: { $type: "time", flicks: 58_800_000 },
      gesture: { $type: "int", value: 8 },
    },
  });
});

Deno.test("projectDocumentScene resolves streamValues, hierarchical visibility, and spatial canonical types", () => {
  const projected = projectDocumentScene({
    roots: ["group", "hidden-group", "slider-1"],
    objects: {
      group: {
        id: "group",
        type: "group",
        parent: "",
        children: ["cloud-1"],
        properties: { visible: true },
      },
      "cloud-1": {
        id: "cloud-1",
        type: "point_cloud",
        parent: "group",
        children: [],
        properties: { name: "Cloud", visible: true },
      },
      "hidden-group": {
        id: "hidden-group",
        type: "group",
        parent: "",
        children: ["box-1"],
        properties: { visible: false },
      },
      "box-1": {
        id: "box-1",
        type: "box",
        parent: "hidden-group",
        children: [],
        properties: { visible: true },
      },
      "slider-1": {
        id: "slider-1",
        type: "gui_slider",
        parent: "",
        children: [],
        properties: { label: "Gain", value: 0.2 },
      },
    },
    evaluatedValues: {},
    streamValues: {
      "cloud-1": {
        transform: {
          $type: "transform",
          translation: [7, 8, 9],
          rotation: [0, 0, 0],
          scale: [1, 1, 1],
        },
      },
    },
    selectedIds: new Set(),
    primaryId: null,
  });

  assertEquals(projected.map((item) => item.id), ["cloud-1", "box-1"]);
  assertEquals(projected[0].visible, true);
  assertEquals(projected[1].visible, false);
  const pos = new THREE.Vector3().setFromMatrixPosition(projected[0].worldMatrix);
  assertAlmostEquals(pos.x, 7, 1e-6);
  assertAlmostEquals(pos.y, 8, 1e-6);
  assertAlmostEquals(pos.z, 9, 1e-6);
});

Deno.test("projectDocumentGuiFields projects visible typed GUI controls sorted by order", () => {
  const fields = projectDocumentGuiFields(
    {
      folder: {
        id: "folder",
        type: "gui_folder",
        parent: "",
        children: ["slider", "check"],
        properties: { label: "Panel", visible: true },
      },
      slider: {
        id: "slider",
        type: "gui_slider",
        parent: "folder",
        children: [],
        properties: { label: "Exposure", order: 2, value: 0.5, min: 0, max: 4 },
      },
      check: {
        id: "check",
        type: "gui_checkbox",
        parent: "folder",
        children: [],
        properties: { label: "Active", order: 1, value: true },
      },
      "hidden-folder": {
        id: "hidden-folder",
        type: "gui_folder",
        parent: "",
        children: ["text"],
        properties: { visible: false },
      },
      text: {
        id: "text",
        type: "gui_text",
        parent: "hidden-folder",
        children: [],
        properties: { label: "Hidden", value: "skip" },
      },
    },
    {},
    {
      slider: { value: 2.5 },
    },
  );

  assertEquals(fields.map((f) => f.id), ["check", "slider"]);
  assertEquals(fields[0], {
    id: "check",
    label: "Active",
    kind: "Boolean",
    value: true,
    draft: "true",
  });
  assertEquals(fields[1], {
    id: "slider",
    label: "Exposure",
    kind: "Real",
    value: 2.5,
    draft: "2.5",
    min: 0,
    max: 4,
  });
});

Deno.test("projectDocumentViewportSettings resolves environment, fog, postFx, activeCamera, and excludes camera from scene meshes", () => {
  const objects: Record<string, DocumentObjectJson> = {
    env: {
      id: "env",
      type: "scene_environment",
      parent: "",
      children: [],
      properties: {
        hdri: "studio",
        background: true,
        background_color: "#223344ff",
        enable_default_lights: false,
      },
    },
    fog: {
      id: "fog",
      type: "scene_fog",
      parent: "",
      children: [],
      properties: { enabled: true, color: "#112233ff", near: 2, far: 25 },
    },
    fx: {
      id: "fx",
      type: "viewport_post_fx",
      parent: "",
      children: [],
      properties: { exposure: 1.5, bloom_intensity: 0.4 },
    },
    cam: {
      id: "cam",
      type: "scene_camera",
      parent: "",
      children: [],
      properties: {
        active: true,
        target: [1, 2, 3],
        fov: 60,
        transform: {
          $type: "transform",
          translation: [4, 5, 6],
          rotation: [0, 0, 0],
          scale: [1, 1, 1],
        },
      },
    },
    sun: {
      id: "sun",
      type: "light_directional",
      parent: "",
      children: [],
      properties: { intensity: 2 },
    },
  };
  const roots = Object.keys(objects);
  assertEquals(
    projectDocumentScene({
      roots,
      objects,
      evaluatedValues: {},
      selectedIds: new Set(),
      primaryId: null,
    }).map((item) => item.id),
    ["sun"],
  );

  const settings = projectDocumentViewportSettings({
    roots,
    objects,
    evaluatedValues: {},
  });
  assertEquals(settings.hasSceneLights, true);
  assertEquals(settings.environment?.hdri, "studio");
  assertEquals(settings.environment?.enableDefaultLights, false);
  assertEquals(settings.fog, {
    enabled: true,
    color: "#112233",
    near: 2,
    far: 25,
  });
  assertEquals(settings.postFx, { exposure: 1.5, bloomIntensity: 0.4 });
  assertEquals(settings.activeCamera?.id, "cam");
  assertEquals(settings.activeCamera?.position, [4, 5, 6]);
  assertEquals(settings.activeCamera?.target, [1, 2, 3]);
  assertEquals(settings.activeCamera?.fov, 60);
});

Deno.test("projectDocumentGuiTree preserves folder nesting and filters hidden subtrees", () => {
  const tree = projectDocumentGuiTree(
    ["folder", "hidden-folder"],
    {
      folder: {
        id: "folder",
        type: "gui_folder",
        parent: "",
        children: ["btn", "slider"],
        properties: { label: "Controls", expand_by_default: true },
      },
      btn: {
        id: "btn",
        type: "gui_button",
        parent: "folder",
        children: [],
        properties: { label: "Step", order: 1, clicks: { $type: "int", value: 3 } },
      },
      slider: {
        id: "slider",
        type: "gui_slider",
        parent: "folder",
        children: [],
        properties: { label: "Gain", order: 2, value: 0.5 },
      },
      "hidden-folder": {
        id: "hidden-folder",
        type: "gui_folder",
        parent: "",
        children: ["secret"],
        properties: { visible: false },
      },
      secret: {
        id: "secret",
        type: "gui_text",
        parent: "hidden-folder",
        children: [],
        properties: { label: "Secret" },
      },
    },
  );
  assertEquals(tree.length, 1);
  assertEquals(tree[0].id, "folder");
  assertEquals(tree[0].children.map((c) => c.id), ["btn", "slider"]);
});
