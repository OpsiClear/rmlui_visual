import {
  assertAlmostEquals,
  assertEquals,
  assertExists,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
import * as THREE from "three";
import type { BlobCache } from "../../../protocol/blobCache.ts";
import type { ProjectedDocumentObject } from "../../scene/documentSceneProjection.ts";
import { createLayer1ObjectEntry } from "./renderers.ts";

const flushMicrotasks = () => new Promise((resolve) => setTimeout(resolve, 10));

function makeProjected(
  id: string,
  type: string,
  properties: ProjectedDocumentObject["properties"] = {},
): ProjectedDocumentObject {
  return {
    id,
    name: id,
    type,
    worldMatrix: new THREE.Matrix4(),
    parentWorldMatrix: null,
    color: "#c7c7c7",
    opacity: 1,
    visible: true,
    selected: false,
    primary: false,
    properties,
  };
}

function makeMockBlobCache(map: Map<string, Uint8Array>): BlobCache {
  return {
    getBytes(hash: string): Promise<Uint8Array> {
      const found = map.get(hash);
      return found
        ? Promise.resolve(found)
        : Promise.reject(new Error("Missing " + hash));
    },
    getTypedArray: () => Promise.reject(new Error("unused")),
    uploadBlob: () => Promise.reject(new Error("unused")),
    has: (hash) => map.has(hash),
    byteSize: () => 0,
    clear: () => {},
  };
}

Deno.test("createLayer1ObjectEntry builds and updates primitives, helpers, and lights", () => {
  const box = createLayer1ObjectEntry(
    makeProjected("box-1", "box", {
      dimensions: { $type: "vec3", value: [2, 3, 4] },
      wireframe: true,
    }),
    null,
  );
  assertEquals(box.object instanceof THREE.Mesh, true);
  assertEquals(box.object.userData.documentObjectId, "box-1");
  box.dispose();

  const frame = createLayer1ObjectEntry(
    makeProjected("frame-1", "frame", { show_axes: true, axes_length: 1.5 }),
    null,
  );
  assertEquals(frame.object.children.length, 2);
  frame.dispose();

  const grid = createLayer1ObjectEntry(
    makeProjected("grid-1", "grid", { width: 8, height: 8, plane: "xz" }),
    null,
  );
  assertEquals(grid.object.children.length, 1);
  grid.dispose();

  const frustum = createLayer1ObjectEntry(
    makeProjected("cam-1", "camera_frustum", { fov: 1.0, aspect: 1.5 }),
    null,
  );
  assertEquals(frustum.object instanceof THREE.Group, true);
  assertEquals(frustum.object.children[0] instanceof THREE.LineSegments, true);
  frustum.dispose();

  const light = createLayer1ObjectEntry(
    makeProjected("light-1", "light_directional", { intensity: 2.5 }),
    null,
  );
  assertEquals(light.object instanceof THREE.DirectionalLight, true);
  assertEquals((light.object as THREE.DirectionalLight).intensity, 2.5);
  light.dispose();
});

Deno.test("createLayer1ObjectEntry loads async mesh with UInt32 faces, point_cloud, spline, and splats", async () => {
  const hVerts = "1".repeat(64);
  const hFaces = "2".repeat(64);
  const hPoints = "3".repeat(64);
  const hColors = "4".repeat(64);
  const hOps = "5".repeat(64);
  const hCovs = "6".repeat(64);

  const verts = new Float32Array([0, 0, 0, 1, 0, 0, 0, 1, 0]);
  const faces = new Uint32Array([0, 1, 2]);
  const pts = new Float32Array([0, 0, 0, 2, 0, 0, 4, 1, 0]);
  const cols = new Uint8Array([255, 0, 0, 0, 255, 0, 0, 0, 255]);
  const ops = new Float32Array([0.8, 0.5, 0.9]);
  const covs = new Float32Array(18).fill(0.04);

  const cache = makeMockBlobCache(
    new Map([
      [hVerts, new Uint8Array(verts.buffer)],
      [hFaces, new Uint8Array(faces.buffer)],
      [hPoints, new Uint8Array(pts.buffer)],
      [hColors, cols],
      [hOps, new Uint8Array(ops.buffer)],
      [hCovs, new Uint8Array(covs.buffer)],
    ]),
  );

  const meshEntry = createLayer1ObjectEntry(
    makeProjected("mesh-1", "mesh", {
      vertices: {
        $type: "blob",
        hash: hVerts,
        dtype: "float32",
        shape: [3, 3],
        byteSize: verts.byteLength,
      },
      faces: {
        $type: "blob",
        hash: hFaces,
        dtype: "uint32",
        shape: [1, 3],
        byteSize: faces.byteLength,
      },
    }),
    cache,
  );

  const cloudEntry = createLayer1ObjectEntry(
    makeProjected("cloud-1", "point_cloud", {
      points: {
        $type: "blob",
        hash: hPoints,
        dtype: "float32",
        shape: [3, 3],
        byteSize: pts.byteLength,
      },
      colors: {
        $type: "blob",
        hash: hColors,
        dtype: "uint8",
        shape: [3, 3],
        byteSize: cols.byteLength,
      },
    }),
    cache,
  );

  const splineEntry = createLayer1ObjectEntry(
    makeProjected("spline-1", "spline_catmull_rom", {
      points: {
        $type: "blob",
        hash: hPoints,
        dtype: "float32",
        shape: [3, 3],
        byteSize: pts.byteLength,
      },
      segments: { $type: "int", value: 12 },
    }),
    cache,
  );

  const splatEntry = createLayer1ObjectEntry(
    makeProjected("splat-1", "gaussian_splats", {
      centers: {
        $type: "blob",
        hash: hPoints,
        dtype: "float32",
        shape: [3, 3],
        byteSize: pts.byteLength,
      },
      rgbs: {
        $type: "blob",
        hash: hColors,
        dtype: "uint8",
        shape: [3, 3],
        byteSize: cols.byteLength,
      },
      opacities: {
        $type: "blob",
        hash: hOps,
        dtype: "float32",
        shape: [3],
        byteSize: ops.byteLength,
      },
      covariances: {
        $type: "blob",
        hash: hCovs,
        dtype: "float32",
        shape: [3, 6],
        byteSize: covs.byteLength,
      },
    }),
    cache,
  );

  await flushMicrotasks();

  const builtMesh = meshEntry.object.children[0] as THREE.Mesh;
  assertExists(builtMesh);
  assertEquals(builtMesh instanceof THREE.Mesh, true);
  assertEquals(builtMesh.geometry.getIndex()?.array instanceof Uint32Array, true);
  assertEquals(builtMesh.userData.documentObjectId, "mesh-1");

  const builtCloud = cloudEntry.object.children[0] as THREE.Points;
  assertEquals(builtCloud instanceof THREE.Points, true);
  assertEquals(builtCloud.geometry.getAttribute("position").count, 3);

  const builtSpline = splineEntry.object.children[0] as THREE.Line;
  assertEquals(builtSpline instanceof THREE.Line, true);
  assertEquals(builtSpline.geometry.getAttribute("position").count, 13);

  const builtSplat = splatEntry.object.children[0] as THREE.Points;
  assertEquals(builtSplat instanceof THREE.Points, true);
  assertEquals(builtSplat.material instanceof THREE.ShaderMaterial, true);
  assertEquals(builtSplat.geometry.getAttribute("aOpacity").count, 3);
  assertEquals(builtSplat.geometry.getAttribute("aRadius").count, 3);
  assertAlmostEquals(builtSplat.geometry.getAttribute("aRadius").getX(0), 0.5, 1e-4);

  meshEntry.dispose();
  cloudEntry.dispose();
  splineEntry.dispose();
  splatEntry.dispose();
});
