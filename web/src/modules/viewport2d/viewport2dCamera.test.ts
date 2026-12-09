import {
  assert,
  assertAlmostEquals,
  assertEquals,
  assertRejects,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
import type { Viewport2DState } from "../../workbench/types.ts";
import { pointInPolygon, signedArea, triangulatePolygon } from "./polygon2d.ts";
import { planPyramidTiles, tileBounds, visitParents } from "./pyramidPlan.ts";
import { decodeTile, TileHttpSource } from "./tileHttp.ts";
import { vectorMesh } from "./vectorOverlay.ts";
import {
  fitBounds,
  pan,
  viewToWorld,
  worldToView,
  zoomAt,
} from "./viewport2dCamera.ts";
import { uploadTile, Viewport2DRenderer } from "./Viewport2DRenderer.ts";
import { tileFragmentShader } from "./viewport2dShaders.ts";

interface Fixture {
  state: Viewport2DState;
  viewDimensions: [number, number];
  expectedTiles: number[][];
  geometryArea: number;
}

const fixture = JSON.parse(
  Deno.readTextFileSync(
    new URL("../../../../tests/parity/viewport2d_cases.json", import.meta.url),
  ),
) as Fixture;
const { camera, layers, vectors } = fixture.state;
const [base] = layers;
const coords = (tiles: ReturnType<typeof planPyramidTiles>) =>
  tiles.map(({ level, tx, ty }) => [level, tx, ty]);

Deno.test("rotated shared viewport fixture plans the same tiles as native", () => {
  assertEquals(
    coords(planPyramidTiles(camera, base, ...fixture.viewDimensions)),
    fixture.expectedTiles,
  );
  const object = vectors[0].geometry;
  const result = triangulatePolygon(object.points, object.holes);
  assertEquals(
    result.reduce((area, ring) => area + signedArea(ring), 0),
    fixture.geometryArea,
  );
  assertEquals(
    pointInPolygon({ x: 1, y: 1 }, object.points, object.holes),
    false,
  );
});

Deno.test("camera round trips, pans and zooms at large coordinates with rotation", () => {
  const c = {
    ...camera,
    centerX: 1e12,
    centerY: -1e12,
    zoom: 2,
    rotationDeg: 540,
  };
  const view = { x: 81.5, y: 62.5 };
  const world = viewToWorld(c, view, 150, 90);
  const projected = worldToView(c, world, 150, 90);
  assertAlmostEquals(projected.x, view.x, 1e-4);
  assertAlmostEquals(projected.y, view.y, 1e-4);
  const zoomed = zoomAt(c, view, 150, 90, 4);
  assertEquals(viewToWorld(zoomed, view, 150, 90), world);
  const moved = worldToView(pan(c, 16, -20), world, 150, 90);
  assertAlmostEquals(moved.x, view.x + 16, 1e-4);
  assertAlmostEquals(moved.y, view.y - 20, 1e-4);
  assertEquals(zoomAt(c, view, 150, 90, Infinity), c);
  const fitted = fitBounds(
    { ...camera, rotationDeg: 90 },
    { minX: 10, minY: 20, maxX: 30, maxY: 70 },
    110,
    100,
    5,
  );
  assertEquals([fitted.centerX, fitted.centerY, fitted.zoom], [20, 45, 2]);
});

Deno.test("half-open seams, edge tiles and declared scales use native planner rules", () => {
  const c = { ...camera, centerX: 128, centerY: 64, zoom: 1, rotationDeg: 0 };
  const layer = { ...base, width: 300, height: 128, levelScales: [4, 1, 2, 1] };
  assertEquals(coords(planPyramidTiles(c, layer, 256, 128)), [[1, 0, 0], [
    1,
    1,
    0,
  ]]);
  assertEquals(
    coords(planPyramidTiles({ ...c, centerX: 278 }, layer, 44, 128)),
    [[1, 2, 0]],
  );
  assertEquals(tileBounds(layer, { level: 1, tx: 2, ty: 0 }), {
    minX: 256,
    minY: 0,
    maxX: 300,
    maxY: 128,
  });
  assertEquals(coords(planPyramidTiles({ ...c, zoom: 0.25 }, layer, 10, 10)), [[
    0,
    0,
    0,
  ]]);
  assertEquals(
    coords(planPyramidTiles({ ...c, zoom: 0.25 }, layer, 10, 10, 2)),
    [[2, 0, 0]],
  );
  assertEquals(planPyramidTiles(c, layer, 0, 128), []);
  assertEquals(planPyramidTiles(c, layer, 128, Infinity), []);
  assertEquals(planPyramidTiles({ ...c, zoom: 0 }, layer, 128, 128), []);
  assertEquals(
    planPyramidTiles(c, { ...layer, levelScales: [-1, 0, NaN] }, 128, 128),
    [],
  );
  assertEquals(
    planPyramidTiles(c, { ...layer, width: Infinity }, 128, 128),
    [],
  );
  const big = { ...layer, width: 1e12, tileSize: 256 };
  assertEquals(planPyramidTiles({ ...c, centerX: 1e12 }, big, 4, 4), []);
});

Deno.test("non-nested parent levels fill only uncovered child bounds", () => {
  const layer = { ...base, tileSize: 256, levelScales: [1, 1.5, 2] };
  const child = tileBounds(layer, { level: 0, tx: 1, ty: 0 });
  const coverage: unknown[] = [];
  assert(visitParents(layer, child, [1, 2], (parent, bounds) => {
    if (parent.level === 1 && parent.tx === 1) return false;
    coverage.push([parent.level, bounds]);
    return true;
  }));
  assertEquals(coverage, [
    [1, { minX: 256, minY: 0, maxX: 384, maxY: 256 }],
    [2, { minX: 384, minY: 0, maxX: 512, maxY: 256 }],
  ]);
});

function headers(format = "R16UInt") {
  return new Headers({
    "X-Tile-Width": "13",
    "X-Tile-Height": "2",
    "X-Tile-Format": format,
    "X-Tile-Stride-Bytes": "29",
    "X-Tile-Revision": "1",
    ETag: '"tile"',
  });
}

Deno.test("tile decoding preserves odd-width rows and WebGL binds integer formats without filtering", () => {
  const raw = new ArrayBuffer(55);
  new DataView(raw).setUint16(29, 65535, true);
  const tile = decodeTile(headers(), raw);
  assertEquals(tile.pixels[13], 65535);
  const calls: unknown[][] = [];
  const gl = {
    R16UI: 1,
    RED_INTEGER: 2,
    UNSIGNED_SHORT: 3,
    NEAREST: 4,
    LINEAR: 5,
    UNPACK_ALIGNMENT: 6,
    TEXTURE_MIN_FILTER: 7,
    createTexture: () => ({}),
    getParameter: () => 8,
    activeTexture: () => {},
    bindTexture: () => {},
    texParameteri: (...args: unknown[]) => calls.push(args),
    pixelStorei: (...args: unknown[]) => calls.push(args),
    texImage2D: (...args: unknown[]) => calls.push(args),
  };
  uploadTile(gl as unknown as WebGL2RenderingContext, tile);
  assert(
    calls.some((args) => args[0] === gl.UNPACK_ALIGNMENT && args[1] === 1),
  );
  assert(
    calls.some((args) =>
      args[1] === gl.TEXTURE_MIN_FILTER && args[2] === gl.NEAREST
    ),
  );
  assertEquals(calls.at(-2)?.slice(2, 8), [1, 13, 2, 0, 2, 3]);
  assertEquals(calls.at(-1), [gl.UNPACK_ALIGNMENT, 8]);
  assert(tileFragmentShader("R32F").includes("mix(scalarAt("));
  assert(tileFragmentShader("R16UInt").includes("usampler2D"));
  assert(tileFragmentShader("R8UInt").includes("id >> 8u"));
  assert(tileFragmentShader("RGBA8").includes("texture(tile, uv)"));
});

Deno.test("HTTP tiles use the session origin, Bearer auth, plane coordinates, and ETag", async () => {
  const requests: Request[] = [];
  const fake: typeof fetch = (url, options) => {
    requests.push(new Request(url, options));
    if (requests.length === 1) {
      return Promise.resolve(
        new Response(new ArrayBuffer(55), { headers: headers() }),
      );
    }
    return Promise.resolve(new Response(null, { status: 304 }));
  };
  const source = new TileHttpSource(
    "wss://example.invalid/ws?token=demo",
    fake,
  );
  const coord = { level: 1, tx: 2, ty: 0 };
  const signal = new AbortController().signal;
  const first = await source.get(base, coord, camera, signal);
  const second = await source.get(base, coord, camera, signal);
  assert(first);
  assertEquals(first, second);
  assertEquals(
    requests[0].url,
    "https://example.invalid/tiles/base/1/2/0?z=3&t=4&rev=1",
  );
  assertEquals(requests[0].headers.get("Authorization"), "Bearer demo");
  assertEquals(requests[1].headers.get("If-None-Match"), '"tile"');
  await assertRejects(() =>
    source.get(
      { ...base, tileUrlTemplate: "https://other.invalid/x" },
      coord,
      camera,
      signal,
    )
  );
  assertEquals(requests.length, 2);
  const third = await source.get({ ...base, revision: 2 }, coord, camera, signal);
  assert(third);
  assertEquals(third.revision, 2);
  assertEquals(third.pixels, first.pixels);
  assertEquals(requests[2].headers.get("If-None-Match"), '"tile"');
});

Deno.test("vector mesh keeps holes and culls offscreen instances", () => {
  const state = {
    ...fixture.state,
    camera: { ...camera, centerX: 4, centerY: 4, zoom: 1, rotationDeg: 0 },
    vectors: [{
      ...vectors[0],
      fill: [0, 255, 0, 255] as [number, number, number, number],
      strokePx: 0,
    }, {
      ...vectors[0],
      id: "markers",
      geometry: {
        kind: "points" as const,
        label: "",
        holes: [],
        points: [
          { x: 6, y: 6 },
          ...Array.from({ length: 100000 }, (_, x) => ({ x: x + 10000, y: 5 })),
        ],
      },
    }],
  };
  const mesh = vectorMesh(state, 16, 16);
  assertEquals(mesh.markers.length, 9);
  assertEquals(mesh.draws[1], { markers: true, first: 0, count: 1 });
});

Deno.test("zoomed-out plans fit the budget and start at center in both runtimes", () => {
  const large = { ...base, width: 1_000_000, height: 1_000_000, tileSize: 256,
    maxLevel: 0, levelScales: [], pixelSize: 1 };
  const fitted = fitBounds({ ...camera, rotationDeg: 0 },
    { minX: 0, minY: 0, maxX: large.width, maxY: large.height }, 1000, 1000);
  const tiles = planPyramidTiles(fitted, large, 1000, 1000);
  assertEquals(tiles.length, 4096);
  assertEquals(coords(tiles)[0], [0, 1953, 1953]);
  const medium = planPyramidTiles({ ...fitted, zoom: 1 },
    { ...large, tileSize: 1, levelScales: [1, 2, 128, 64] }, 1000, 1000);
  assert(medium.length <= 4096);
  assertEquals(medium[0].level, 3);
  const coarse = planPyramidTiles({ ...fitted, zoom: 1 },
    { ...large, tileSize: 1, levelScales: [1, 2, 128, 64] }, 4200, 4200);
  assert(coarse.length <= 4096);
  assertEquals(coarse[0].level, 2);
  const implicit = planPyramidTiles({ ...fitted, zoom: 1 },
    { ...large, tileSize: 1, maxLevel: 8, levelScales: [] }, 100, 100);
  assertEquals(implicit.length, 2500);
  assertEquals(implicit[0].level, 1);
});

Deno.test("overflow at tiny zoom leaves the last finite camera intact", () => {
  const tiny = { ...camera, centerX: 10, centerY: 20, rotationDeg: 0, zoom: 1e-308 };
  assertEquals(pan(tiny, 32, 0), tiny);
  assertEquals(zoomAt(tiny, { x: 0, y: 0 }, 100, 100, 2), tiny);
});

Deno.test("collinear hole bridges preserve the polygon fill area", () => {
  const box = (x: number, y: number, right: number, bottom: number) =>
    [{ x, y }, { x: right, y }, { x: right, y: bottom }, { x, y: bottom }];
  const triangles = triangulatePolygon(box(0, 0, 100, 100), [
    box(50, 35, 57, 39), box(61, 39, 67, 44),
  ]);
  assertEquals(triangles.reduce((area, triangle) => area + signedArea(triangle), 0), 9942);
});

Deno.test("WebGL restores unpack alignment after failure and releases partial construction", () => {
  const releases: unknown[] = [];
  const tileTexture = {};
  let alignment = 8;
  const gl = {
    createTexture: () => tileTexture,
    activeTexture: () => {},
    bindTexture: () => {},
    texParameteri: () => {},
    getParameter: () => alignment,
    pixelStorei: (_name: unknown, value: number) => { alignment = value; },
    texImage2D: () => { throw new Error("test upload failure"); },
    deleteTexture: (texture: unknown) => { if (texture) releases.push(texture); },
  };
  try {
    uploadTile(gl as unknown as WebGL2RenderingContext, decodeTile(headers(), new ArrayBuffer(55)));
    throw new Error("expected upload to fail");
  } catch (error) {
    assertEquals((error as Error).message, "test upload failure");
  }
  assertEquals(alignment, 8);
  assertEquals(releases, [tileTexture]);

  const program = {}, vertex = {}, fragment = {}, buffer = {};
  let nextShader = 0, nextBuffer = 0;
  const partial = {
    getParameter: () => 4096,
    createProgram: () => program,
    createShader: () => nextShader++ === 0 ? vertex : fragment,
    shaderSource: () => {}, compileShader: () => {},
    attachShader: () => {}, linkProgram: () => {},
    getShaderParameter: () => true, getProgramParameter: () => true,
    deleteShader: (value: unknown) => releases.push(value),
    deleteProgram: (value: unknown) => releases.push(value),
    createBuffer: () => nextBuffer++ === 0 ? buffer : null,
    deleteBuffer: (value: unknown) => { if (value) releases.push(value); },
    deleteTexture: () => {}, deleteVertexArray: () => {}, deleteFramebuffer: () => {},
  };
  try {
    new Viewport2DRenderer({ getContext: () => partial } as unknown as HTMLCanvasElement,
      new TileHttpSource("https://tiles.example"), () => {});
    throw new Error("expected constructor to fail");
  } catch (error) {
    assertEquals((error as Error).message, "WebGL2 resource allocation failed");
  }
  assertEquals(releases, [tileTexture, vertex, fragment, program, buffer]);
});
