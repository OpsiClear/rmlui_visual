import {
  assert,
  assertAlmostEquals,
  assertEquals,
  assertRejects,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
import type { Viewport2DState } from "../../workbench/types.ts";
import { needsOverview, overviewBox, overviewCenter, overviewFrame } from "./overviewGeometry.ts";
import { pointInPolygon, signedArea, triangulatePolygon } from "./polygon2d.ts";
import { planOverview, planPyramidTiles, tileBounds, visitParents } from "./pyramidPlan.ts";
import { decodeTile, TileHttpSource } from "./tileHttp.ts";
import { planVectorLabels, sameOverlay, vectorMesh } from "./vectorOverlay.ts";
import {
  fitBounds,
  pan,
  viewportScale,
  viewToWorld,
  worldToView,
  zoomAt,
} from "./viewport2dCamera.ts";
import { prepareOverview, uploadTile, Viewport2DRenderer, visibleRegion } from "./Viewport2DRenderer.ts";
import { tileFragmentShader } from "./viewport2dShaders.ts";
import { isLayer1ViewMessage } from "../../protocol/layer1Messages.ts";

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

const largePyramid = {
  ...base, width: 48000, height: 32000, tileSize: 256, levelScales: [1, 4, 16],
};

Deno.test("a larger navigator budget admits the coarse pyramid level without bypassing GPU or tile limits", () => {
  const maxBytes = 128 * 1024 * 1024;
  assertEquals(planOverview(largePyramid, 4096, maxBytes), undefined);
  const layer = { ...largePyramid, overviewSourcePixelLimit: 8 * 1024 * 1024 };
  const plan = planOverview(layer, 4096, maxBytes);
  assert(plan);
  assertEquals([plan.level, plan.sourceWidth, plan.sourceHeight], [2, 3000, 2000]);
  assertEquals(planOverview(layer, 2999, maxBytes), undefined);
  assertEquals(planOverview(layer, 4096, 4 * 3000 * 2000 - 1), undefined);
  assertEquals(planOverview({ ...layer, tileSize: 128 }, 4096, maxBytes), undefined);
  for (const overviewSourcePixelLimit of [5_999_999, 6_000_000.5, NaN, 64 * 1024 * 1024 + 1]) {
    assertEquals(planOverview({ ...layer, overviewSourcePixelLimit }, 4096, maxBytes), undefined);
  }
});

Deno.test("fit plans whole coverage even below the navigator target, without increasing source limits", () => {
  const layer = {
    ...base, width: 513, height: 323, tileSize: 64, levelScales: [4.5, 1, 2],
    overviewSourcePixelLimit: 114 * 72,
  };
  const box = overviewBox(800, 600, 1, 1)!;
  const bounds = { minX: 0, minY: 0, maxX: layer.width, maxY: layer.height };
  const fitted = fitBounds(camera, bounds, 800, 600);
  assert(!needsOverview(box, fitted, layer.width, layer.height));
  const bytes = 114 * 72 * 4;
  const preview = prepareOverview([layer], fitted, 4096, bytes, undefined, box);
  assert(preview && "level" in preview.plan);
  assertEquals(preview.plan, { level: 0, bounds, sourceWidth: 114, sourceHeight: 72, width: 114, height: 72 });
  assertEquals(preview.tiles.map(({ key }) => [key.level, key.tx, key.ty]),
    [[0, 0, 0], [0, 1, 0], [0, 0, 1], [0, 1, 1]]);
  assertEquals(prepareOverview([layer], fitted, 4096, bytes - 1), undefined);
  assertEquals(prepareOverview([{ ...layer, overviewSourcePixelLimit: 114 * 72 - 1 }], fitted, 4096, bytes), undefined);
  const supplied = prepareOverview([{ ...layer, overviewTileUrlTemplate: "/first" }], fitted, 4096, bytes, preview, box);
  assertEquals(supplied?.tiles[0].key.overview?.url, "/first");
});

Deno.test("fractional world spacing cannot invent an extra column and stall a complete mosaic", () => {
  const layer = { ...base, width: 1536, height: 512, tileSize: 256, pixelSize: .1, levelScales: [1, 2] };
  const fitted = { ...camera, centerX: 76.8, centerY: 25.6, zoom: 5, rotationDeg: 0 };
  const mosaic = prepareOverview([layer], fitted, 4096, 4 * 768 * 256)!;
  const expected = [[1, 0, 0], [1, 1, 0], [1, 2, 0]];
  assertEquals(mosaic.tiles.map(({ key }) => [key.level, key.tx, key.ty]), expected);
  const detail = planPyramidTiles(fitted, layer, 800, 300);
  assertEquals(coords(detail).sort((a, b) => a[1] - b[1]), expected);
});

Deno.test("lowering only the layer budget retires a cached navigator without a revision bump", () => {
  const layer = { ...largePyramid, overviewSourcePixelLimit: 6_000_000 };
  const maxBytes = 128 * 1024 * 1024;
  const cached = prepareOverview([layer], camera, 4096, maxBytes);
  assert(cached);
  assertEquals(cached.tiles.length, 96);
  assertEquals(prepareOverview([largePyramid], camera, 4096, maxBytes, cached), undefined);
  layer.overviewSourcePixelLimit--;
  assertEquals(prepareOverview([layer], camera, 4096, maxBytes, cached), undefined);
});

Deno.test("supplied navigators replace mosaics without sharing their tile IDs or bypassing budgets", () => {
  const layer = { ...largePyramid, overviewSourcePixelLimit: 6_000_000, overviewTileUrlTemplate: "" };
  const bytes = 24_000_000;
  const mosaic = prepareOverview([layer], camera, 4096, bytes)!;
  layer.overviewTileUrlTemplate = "/tiles/preview/0/0/0";
  const first = prepareOverview([layer], camera, 4096, bytes, mosaic)!;
  const tile = first.tiles[0];
  assert(tile.key.overview);
  assert(!mosaic.tiles.some(({ id }) => id === tile.id));
  assertEquals(tile.key.overview.bounds, mosaic.plan.bounds);
  const image = { format: "RGBA8" as const, width: 200, height: 150 };
  assert(tile.key.overview.accepts(image));
  assert(!tile.key.overview.accepts({ ...image, format: "R16Label" }));
  assert(!tile.key.overview.accepts({ ...image, width: 4097 }));
  assert(!tile.key.overview.accepts({ ...image, width: 3000, height: 2001 }));
  const otherPlane = prepareOverview([layer], { ...camera, planeZ: camera.planeZ + 1 }, 4096, bytes, first)!;
  assert(otherPlane.tiles[0].id !== tile.id);
  layer.revision++;
  const updated = prepareOverview([layer], camera, 4096, bytes, first)!;
  assert(updated.tiles[0].id !== tile.id);
  layer.overviewSourcePixelLimit = 29_999;
  const smaller = prepareOverview([layer], camera, 4096, bytes, updated)!;
  assert(!smaller.tiles[0].key.overview!.accepts(image));
  layer.overviewSourcePixelLimit++;
  const exact = prepareOverview([layer], camera, 4096, bytes, smaller)!;
  assert(exact.tiles[0].key.overview!.accepts(image));
  const detailBytes = 4 * layer.tileSize ** 2;
  const capped = prepareOverview([layer], camera, 4096, detailBytes + 119_999, exact)!;
  assert(!capped.tiles[0].key.overview!.accepts(image));
  assertEquals(prepareOverview([layer], camera, 4096, detailBytes, capped), undefined);
  layer.overviewTileUrlTemplate = "";
  assertEquals(prepareOverview([layer], camera, 4096, bytes, capped), undefined);
});

Deno.test("display changes reuse a supplied preview, but cannot carry it into a different slide", () => {
  const layer = { ...base, overviewTileUrlTemplate: "/preview" };
  const initial = prepareOverview([layer], camera, 4096, 1_000_000)!;
  const translucent = { ...layer, opacity: .4 };
  const next = prepareOverview([translucent], camera, 4096, 1_000_000, initial);
  assert(next === initial);
  assertEquals(next.layer.opacity, .4);
  const other = { ...translucent, tileUrlTemplate: "/other/{level}/{x}/{y}" };
  assert(prepareOverview([other], camera, 4096, 1_000_000, next) !== next);
});

Deno.test("only regions containing framebuffer pixel centres count toward visible coverage", () => {
  const region = { minX: 255.9, maxX: 512, minY: 0, maxY: 256 };
  for (const rotationDeg of [0, 90, -180]) {
    const visible = visibleRegion({ ...camera, centerX: 128, centerY: 128, zoom: .8, rotationDeg }, 256, 256, 1.25);
    assert(!visible(region));
    assert(visible({ ...region, minX: 255.5 }));
    assert(!visible({ ...region, minX: 12.6, maxX: 13.5 }));
  }
  const rotated = visibleRegion({ ...camera, centerX: 0, centerY: 0, zoom: 1, rotationDeg: 45 }, 256, 256, 1);
  assert(!rotated({ minX: -.1, maxX: .1, minY: -.1, maxY: .1 }));
  assert(rotated({ minX: .6, maxX: .8, minY: -.1, maxY: .1 }));
});

Deno.test("physical distances and horizontal scale use both axes, independently of display density", () => {
  const fallback = { unitName: "px", unitsPerWorld: 1 };
  assertEquals(viewportScale(fallback).distance(3, 4), "5 px");
  const scale = viewportScale({ ...fallback, micronsPerWorld: { x: .25, y: .5 } });
  assertEquals(scale.distance(12, 0), "3 µm");
  assertEquals(scale.distance(0, 8), "4 µm");
  assertEquals(scale.distance(12, 8), "5 µm");
  assertEquals(scale.distance(0, 6000), "3 mm");
  assertEquals(scale.pixelSize(1), "0.25 × 0.5 µm/px");
  assertEquals(scale.ruler(500, 1.25, 0, 2), { label: "20 µm (X)", pixels: 100, coverage: 1 });
  assertEquals(scale.ruler(500, 1.25, 90, 1), { label: "40 µm (Y)", pixels: 100, coverage: 1 });
  const { label, pixels, coverage } = scale.ruler(500, 1.25, 45, 1.5)!;
  assertEquals(label, "30 µm");
  assertAlmostEquals(pixels - (1 - coverage) / 1.5, 30 * 1.25 / Math.sqrt(.15625));
  const whole = viewportScale({ unitName: "um", unitsPerWorld: .499 }).ruler(717, 717 / 46000, 0, 1)!;
  assertEquals(whole.label, "3 mm");
  assertAlmostEquals(whole.pixels - 1 + whole.coverage, 3000 * 717 / 46000 / .499);
});

Deno.test("fitted slides do not request an inset, including rotated and restored cameras", () => {
  const box = overviewBox(1200, 900, 1.5, 1)!;
  const bounds = { minX: 0, minY: 0, maxX: 1024, maxY: 768 };
  for (const rotationDeg of [0, -90, 37]) {
    const fitted = fitBounds({ ...camera, rotationDeg }, bounds, 800, 600);
    assert(!needsOverview(box, fitted, 1024, 768));
    assert(!needsOverview(box, pan(fitted, .1, .1), 1024, 768));
    assert(needsOverview(box, pan(fitted, 5, 5), 1024, 768));
    assert(needsOverview(box, { ...fitted, zoom: fitted.zoom * 1.1 }, 1024, 768));
  }
});

Deno.test("the overview uses a single physical inset and stays usable as panels open", () => {
  const atScale = overviewBox(787, 432, 1, 1.5)!;
  assertEquals([atScale.width, atScale.height, atScale.offset, atScale.padding], [220, 132, 30, 12]);
  const fractional = overviewBox(1500, 900, 1.25, 1.1)!;
  assertEquals([fractional.width, fractional.height, fractional.offset, fractional.padding], [248, 149, 28, 11]);
  const shallow = overviewBox(870, 152, 1, 1.5)!;
  assertEquals(shallow.height + 2 * shallow.offset, 152);
  assertEquals(overviewBox(625, 94, 1, 1.5), undefined);
  assertEquals(overviewBox(100, 600, 1, 1.1), undefined);
});

Deno.test("the navigator frames the visible intersection, not missing edges of an oversized camera", () => {
  const box = overviewBox(864, 720, 1, 1)!;
  const bounds = { minX: 0, minY: 0, maxX: 1024, maxY: 768 };
  const main = fitBounds({ ...camera, rotationDeg: 0 }, bounds, 864, 720);
  const map = { box, bounds, camera: fitBounds(main, bounds, box.width, box.height) };
  assertEquals(overviewFrame(map, main), [[19, 1], [161, 1], [161, 107], [19, 107]]);
  const wide = { ...map, box: overviewBox(1200, 500, 1, 1)! };
  const fitted = fitBounds(main, bounds, 1200, 500);
  const full = [[1, 1], [179, 1], [179, 107], [1, 107]];
  assertEquals(overviewFrame(wide, fitted), full);
  assertEquals(overviewFrame(map, { ...main, rotationDeg: 37, zoom: 0.01 }), full);
  assertEquals(overviewFrame(map, { ...main, centerX: -5000 }), []);
  const tiny = overviewFrame(map, { ...main, zoom: 10000 });
  assert(tiny[1][0] > tiny[0][0] && tiny[2][1] > tiny[1][1]);
  const rotated = overviewFrame(map, { ...main, rotationDeg: 45 });
  assert(rotated.length > 4);
  for (const [x, y] of rotated) assert(x >= 1 && x <= 179 && y >= 1 && y <= 107);
});

Deno.test("overview click and drag use the same fractional viewBox as the image for both aspect ratios", () => {
  const box = overviewBox(1613, 987, 1.25, 1.1)!;
  const rect = { left: 117.2, top: 19.5, width: 198.375, height: 119.125 };
  for (const [maxX, maxY] of [[4000, 800], [800, 4000]]) {
    const bounds = { minX: 0, minY: 0, maxX, maxY };
    const fitted = fitBounds({ ...camera, rotationDeg: 0 }, bounds, box.width, box.height);
    const map = { box, bounds, camera: fitted };
    const p = worldToView(fitted, { x: maxX * 0.35, y: maxY * 0.75 }, box.width, box.height);
    const next = overviewCenter(map, camera, rect,
      rect.left + p.x * rect.width / box.width, rect.top + p.y * rect.height / box.height);
    assertAlmostEquals(next.centerX, maxX * 0.35);
    assertAlmostEquals(next.centerY, maxY * 0.75);
    assertEquals(overviewCenter(map, camera, rect, 0, 500), { ...camera, centerX: 0, centerY: maxY });
  }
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

Deno.test("a preview receives only the remaining fractional parent gaps, including a coarsest tile", () => {
  const layer = { ...base, tileSize: 100, pixelSize: .5, levelScales: [1, 1.25, 1.75] };
  const child = tileBounds(layer, { level: 0, tx: 1, ty: 1 });
  const gaps: typeof child[] = [];
  const used = visitParents(layer, child, [1, 2], (parent) =>
    parent.level === 1 ? parent.tx === 0 : parent.ty === 0, (part) => gaps.push(part));
  assert(used);
  assertEquals(gaps, [{ minX: 62.5, minY: 87.5, maxX: 100, maxY: 100 }]);
  gaps.length = 0;
  assert(!visitParents(layer, child, [], () => true, (part) => gaps.push(part)));
  assertEquals(gaps, [child]);
  gaps.length = 0;
  assert(visitParents(layer, child, [1], () => true, (part) => gaps.push(part)));
  assertEquals(gaps, []);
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

Deno.test("HTTP cancels previews that would crowd out detail before reading their bodies", async () => {
  const layer = { ...base, overviewTileUrlTemplate: "/preview" };
  const bytes = 4 * layer.tileSize ** 2;
  const preview = prepareOverview([layer], camera, 4096, bytes * 2 - 1)!.tiles[0].key;
  let reads = 0, cancelled = false;
  const source = new TileHttpSource("https://tiles.invalid", (input) => {
    const meta = headers("RGBA8");
    meta.set("X-Tile-Width", "128");
    meta.set("X-Tile-Height", "128");
    meta.set("X-Tile-Stride-Bytes", "512");
    const body = String(input).includes("/preview")
      ? new ReadableStream<Uint8Array>({
        pull(controller) { reads++; controller.close(); },
        cancel() { cancelled = true; },
      }, { highWaterMark: 0 })
      : new Uint8Array(bytes);
    return Promise.resolve(new Response(body, { headers: meta }));
  });
  const signal = new AbortController().signal;
  const thumbnail = { ...layer, tileUrlTemplate: preview.overview!.url };
  assertEquals(await source.get(thumbnail, preview, camera, signal, preview.overview!.accepts), null);
  assert(cancelled);
  assertEquals(reads, 0);
  const detail = await source.get(layer, { level: 0, tx: 0, ty: 0 }, camera, signal);
  assertEquals(detail?.pixels.byteLength, bytes);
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

Deno.test("vector caption anchors are optional finite world points on the wire", () => {
  const message = (labelAnchor: unknown) => ({
    ...fixture.state, vectors: [{ ...vectors[0], labelAnchor }],
  });
  assert(isLayer1ViewMessage(fixture.state));
  assert(isLayer1ViewMessage(message({ x: -3.5, y: 0 })));
  for (const invalid of [null, {}, { x: 1 }, { x: "3", y: 1 }, { x: 0, y: Infinity }]) {
    assert(!isLayer1ViewMessage(message(invalid)));
  }
});

Deno.test("visible opted-in captions reserve space in selection and then vector order", () => {
  const item = {
    ...vectors[0], labelAnchor: { x: 10.25, y: 48.25 }, selected: true, hitTestable: false,
    geometry: { ...vectors[0].geometry, label: "Geometry metadata" },
  };
  const literal = "<b>β & $(add)</b>";
  const state = {
    ...fixture.state,
    camera: { ...camera, centerX: 250, centerY: 80, rotationDeg: 0, zoom: 1 },
    layers: [{ ...base, opacity: 0.5 }, { ...base, id: "hidden", visible: false }, { ...base, id: "clear", opacity: 0 }],
    vectors: [
      { ...vectors[0], id: "metadata", selected: true, geometry: item.geometry },
      { ...item, id: "empty", label: "" },
      { ...item, id: "hidden", layerId: "hidden" },
      { ...item, id: "transparent", layerId: "clear" },
      { ...item, id: "earlier", selected: false },
      { ...item, id: "winner", label: literal },
      { ...item, id: "tie" },
      { ...item, id: "too-close", selected: false, labelAnchor: { x: 174, y: 48.25 } },
      { ...item, id: "next", selected: false, labelAnchor: { x: 174.25, y: 48.25 } },
    ],
  };
  assertEquals(planVectorLabels(state, 500, 160, 16, 2), [
    { label: literal, x: 10.5, y: 24.5, width: 160, height: 20, stroke: item.selectedStroke, opacity: 0.5 },
    { label: item.label, x: 174.5, y: 24.5, width: 160, height: 20, stroke: item.stroke, opacity: 0.5 },
  ]);
  assertEquals(planVectorLabels({ ...state, camera: pan(state.camera, -500, 0) }, 500, 160, 16, 2), []);
});

Deno.test("caption projection clips half-open bounds and fits only above or below the anchor", () => {
  const place = (x: number, y: number, width = 180, height = 80) => planVectorLabels({
    ...fixture.state,
    camera: { ...camera, centerX: width / 2, centerY: height / 2, rotationDeg: 0, zoom: 1 },
    vectors: [{ ...vectors[0], labelAnchor: { x, y } }],
  }, width, height, 16);
  for (const [x, y] of [[-0.1, 10], [180, 10], [1, -0.1], [1, 80], [NaN, 5], [1, Infinity]]) {
    assertEquals(place(x, y), []);
  }
  assertEquals(place(0, 0, 31, 60), []);
  assertEquals(place(0, 0, 32, 23), []);
  assertEquals(place(5, 15, 80, 30), []);
  const style = { label: vectors[0].label, stroke: vectors[0].stroke, opacity: 1 };
  assertEquals(place(0, 0, 32, 24), [{ ...style, x: 0, y: 4, width: 32, height: 20 }]);
  assertEquals(place(179.8, 24), [{ ...style, x: 20, y: 0, width: 160, height: 20 }]);

  const rotated = {
    ...fixture.state, camera: { ...camera, centerX: 0, centerY: 0, rotationDeg: 90, zoom: 2 },
    vectors: [{ ...vectors[0], labelAnchor: { x: 5, y: -25 } }],
  };
  assertEquals(planVectorLabels(rotated, 300, 140, 18, 1.25), [
    { ...style, x: 120, y: 52.8, width: 180, height: 22.4 },
  ]);
});

Deno.test("the caption limit admits a late selection ahead of dense unselected rows", () => {
  const rows = Array.from({ length: 129 }, (_, i) => ({
    ...vectors[0], id: String(i), label: `Row ${i}`, selected: i === 128,
    labelAnchor: { x: 0, y: (i + 1) * 24 },
  }));
  const state = {
    ...fixture.state, vectors: rows,
    camera: { ...camera, centerX: 80, centerY: 1560, rotationDeg: 0, zoom: 1 },
  };
  const labels = planVectorLabels(state, 160, 3120, 16, 1.25);
  assertEquals(labels.map((box) => box.label), ["Row 128", ...rows.slice(0, 127).map((row) => row.label)]);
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
  let previewArea = 0;
  const tiles = planPyramidTiles(fitted, large, 1000, 1000, 1, (box) => {
    previewArea += (box.maxX - box.minX) * (box.maxY - box.minY);
  });
  assertEquals(tiles.length, 4096);
  assertEquals(coords(tiles)[0], [0, 1953, 1953]);
  assertEquals(previewArea + tiles.length * large.tileSize ** 2, large.width * large.height);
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

Deno.test("vectorMesh renders vertex handles in vertexEdit mode for non-rect/ellipse shapes and tracks activeTool in sameOverlay", () => {
  const polyItem = {
    ...vectors[0],
    id: "poly",
    hitTestable: true,
    geometry: {
      kind: "polygon" as const,
      label: "",
      holes: [],
      points: [{ x: 2, y: 2 }, { x: 6, y: 2 }, { x: 6, y: 6 }],
    },
  };
  const rectItem = {
    ...vectors[0],
    id: "rect",
    hitTestable: true,
    geometry: {
      kind: "rect" as const,
      label: "",
      holes: [],
      points: [{ x: 1, y: 1 }, { x: 3, y: 3 }],
    },
  };
  const state: Viewport2DState = {
    ...fixture.state,
    activeTool: "vertexEdit",
    camera: { ...camera, centerX: 4, centerY: 4, zoom: 1, rotationDeg: 0 },
    vectors: [polyItem, rectItem],
  };
  assertEquals(sameOverlay(state, { ...state, activeTool: "select" }), false);
  assertEquals(sameOverlay(state, { ...state }), true);
  const mesh = vectorMesh(state, 16, 16);
  // Only the 3 vertices of polyItem become handle markers; rectItem is skipped.
  assertEquals(mesh.markers.length, 3 * 9);
  assert(mesh.draws.some((d) => d.markers && d.count === 3));
});
