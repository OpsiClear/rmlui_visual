import { TileHttpSource } from "../src/modules/viewport2d/tileHttp.ts";
import { Viewport2DRenderer } from "../src/modules/viewport2d/Viewport2DRenderer.ts";
import type { Viewport2DLayerSpec, Viewport2DState } from "../src/workbench/types.ts";

const width = 360, height = 216, dpr = 1.25;
const image = { width: 720, height: 432, pixelSize: 1.25, tileSize: 80 };
const fit = { centerX: 450, centerY: 270, zoom: 0.32, rotationDeg: 0, planeZ: 0, planeT: 0 };
const layer: Viewport2DLayerSpec = {
  ...image, id: "slide", label: "Slide", kind: "pyramid", visible: true,
  opacity: 1, blend: "normal", maxLevel: 0, levelScales: [1], revision: 1,
  channels: [], palette: [], outlineWidthPx: 0,
  tileUrlTemplate: "/tiles/{layerId}/{level}/{x}/{y}",
  overviewTileUrlTemplate: "/tiles/preview/0/0/0",
  overviewSourcePixelLimit: 120 * 72,
};
const columns = Math.ceil(image.width / image.tileSize);
const tileCount = columns * Math.ceil(image.height / image.tileSize);
const coarseScale = 2.4;
const scales = { preview: 6, coarse: coarseScale, parent: 1.5, detail: 1 };
type Kind = keyof typeof scales;
interface HeldTile {
  kind: Kind;
  tx: number;
  ty: number;
  epoch: number;
  url: URL;
  signal: AbortSignal;
  send: (response: Response) => void;
}

// Observe the real decode promises without changing their fulfillment or the
// renderer's handlers. Each request has its own transport signal.
class ObservedTileSource extends TileHttpSource {
  readonly decoding = new WeakMap<AbortSignal, Promise<unknown>>();

  override get(...args: Parameters<TileHttpSource["get"]>) {
    const result = super.get(...args);
    this.decoding.set(args[3], result);
    return result;
  }
}

// R/G encode slide coordinates. B identifies the source and generation, even
// when changing views reuses the same server URL, revision and plane.
function blue(kind: Kind, epoch: number) {
  if (kind === "detail") return 120 - epoch * 2;
  if (kind === "coarse") return 88;
  if (kind === "parent") return 72;
  return 12 + epoch * 8;
}

function response({ kind, tx, ty, epoch, url }: HeldTile) {
  const scale = scales[kind];
  const side = kind === "preview" ? image.width : image.tileSize;
  const left = tx * side, top = ty * side;
  const w = Math.min(side, image.width / scale - left);
  const h = Math.min(side, image.height / scale - top);
  const bytes = new Uint8Array(w * h * 4);
  const b = 2 * blue(kind, epoch);
  let i = 0;
  for (let y = 0; y < h; ++y) {
    for (let x = 0; x < w; ++x) {
      bytes[i++] = Math.round(255 * (left + x + 0.5) * scale / image.width);
      bytes[i++] = Math.round(255 * (top + y + 0.5) * scale / image.height);
      bytes[i++] = b;
      bytes[i++] = 128;
    }
  }
  return new Response(bytes, {
    headers: {
      "X-Tile-Format": "RGBA8", "X-Tile-Width": String(w), "X-Tile-Height": String(h),
      "X-Tile-Revision": url.searchParams.get("rev")!,
    },
  });
}

export async function runCoverage() {
  const canvas = document.createElement("canvas");
  canvas.width = width;
  canvas.height = height;
  let state: Viewport2DState = {
    viewId: "first", revision: 1, activeTool: "select", camera: fit,
    layers: [layer], vectors: [], unitName: "px", unitsPerWorld: 1,
  };
  let epoch = 0, frames = 0, wake = false;
  const pending = new Set<HeldTile>();
  const decoded = new Set<number>();
  const details = new Set<number>();
  const parents = new Set<number>();
  const source = new ObservedTileSource("https://tiles.invalid", (input, init) => {
    const url = new URL(input instanceof Request ? input.url : input);
    const [, , id, level, x, y] = url.pathname.split("/");
    const kind = id === "preview" ? "preview" :
      level === "2" ? "coarse" : level === "1" ? "parent" : "detail";
    const reply = Promise.withResolvers<Response>();
    pending.add({
      kind, tx: Number(x), ty: Number(y), epoch, url,
      signal: init!.signal!, send: reply.resolve,
    });
    return reply.promise;
  });
  const renderer = new Viewport2DRenderer(canvas, source, () => { wake = true; });
  const gl = canvas.getContext("webgl2")!;
  const pixels = new Uint8Array(width * height * 4);

  async function deliver(kind: Kind, limit = 1, { from = epoch, missing = false } = {}) {
    const batch: Promise<unknown>[] = [];
    wake = false;
    for (const tile of pending) {
      if (tile.kind !== kind || tile.epoch !== from) continue;
      // A retired transport can still complete despite cancellation.
      if (from === epoch) {
        if (tile.signal.aborted) continue;
        const q = tile.url.searchParams;
        if (q.get("rev") !== String(state.layers[0].revision) ||
            q.get("z") !== String(state.camera.planeZ) ||
            q.get("t") !== String(state.camera.planeT)) {
          throw new Error(`Wrong generation requested: ${tile.url}`);
        }
        if (!missing && kind === "detail") decoded.add(tile.ty * columns + tile.tx);
        if (!missing && kind === "parent") parents.add(tile.ty * columns + tile.tx);
      }
      const done = source.decoding.get(tile.signal);
      if (!done) throw new Error(`Missing decode for ${tile.url}`);
      batch.push(done);
      pending.delete(tile);
      tile.send(missing ? new Response(null, { status: 404 }) : response(tile));
      if (batch.length === limit) break;
    }
    if (!batch.length) throw new Error(`Frame ${frames}: no pending ${kind} for epoch ${from}`);
    await Promise.all(batch);
    if (from === epoch && !wake) throw new Error(`No redraw after ${kind} delivery`);
    return batch.length;
  }

  function frame(
    label: string,
    expect: "blank" | "covered" | "first" | "detail-only" | "parent-only" = "covered",
    inset = false,
  ) {
    wake = false;
    ++frames;
    renderer.render(state, {}, width, height, dpr, 1, null, undefined, inset);
    gl.readPixels(0, 0, width, height, gl.RGBA, gl.UNSIGNED_BYTE, pixels);
    const error = gl.getError();
    if (error !== gl.NO_ERROR) throw new Error(`${label}: GL error ${error}`);
    const blank = expect === "blank" || (expect === "first" && pixels[3] === 0);
    const camera = state.camera;
    const radians = camera.rotationDeg * Math.PI / 180;
    const scale = camera.zoom * dpr * image.pixelSize;
    const cos = Math.cos(radians) / scale, sin = Math.sin(radians) / scale;
    const { overviewTileUrlTemplate, opacity } = state.layers[0];
    const base = blue(overviewTileUrlTemplate ? "preview" : "coarse", epoch) * opacity;
    const fine = blue("detail", epoch) * opacity;
    const intermediate = blue("parent", epoch) * opacity;
    const parentSpan = image.tileSize * scales.parent;
    if (!blank && decoded.size) {
      // At fit every tile is visible. Discover which decoded tiles became
      // resident from one interior sample, then verify every pixel below.
      const ready = decoded.size;
      for (const id of decoded) {
        if (camera === fit) {
          const x = (id % columns) * image.tileSize * width / image.width;
          const y = Math.floor(id / columns) * image.tileSize * height / image.height;
          if (Math.abs(pixels[((height - y - 1) * width + x) * 4 + 2] - fine) > 1) continue;
        }
        decoded.delete(id);
        details.add(id);
      }
      const uploaded = ready - decoded.size;
      if (uploaded > 8) throw new Error(`${label}: ${uploaded} new detail tiles in one frame`);
      if (decoded.size && !wake) throw new Error(`${label}: no redraw for queued uploads`);
    }
    let refined = 0;
    for (let y = 0; y < height; ++y) {
      const dy = y + 0.5 - height / 2;
      for (let x = 0; x < width; ++x) {
        const i = ((height - y - 1) * width + x) * 4;
        const dx = x + 0.5 - width / 2;
        const u = camera.centerX / image.pixelSize + dx * cos + dy * sin;
        const v = camera.centerY / image.pixelSize + dy * cos - dx * sin;
        // Outside the slide, a negative column can alias a tile in the preceding row.
        const inside = u >= 0 && v >= 0 && u < image.width && v < image.height;
        const tile = Math.floor(v / image.tileSize) * columns + Math.floor(u / image.tileSize);
        const detail = inside && details.has(tile);
        const parent = inside && parents.has(Math.floor(v / parentSpan) * columns + Math.floor(u / parentSpan));
        const ready = expect === "parent-only" ? parent : detail;
        if (ready) ++refined;
        // Premultiplied half alpha catches both a one-pixel gap and a fallback
        // painted underneath a detail tile. Zoomed-out margins stay transparent.
        const empty = blank || !inside || ((expect === "detail-only" || expect === "parent-only") && !ready);
        const a = empty ? 0 : 128 * opacity;
        const r = a * u / image.width;
        const g = a * v / image.height;
        const b = empty ? 0 : detail ? fine : parent ? intermediate : base;
        if (Math.abs(pixels[i] - r) > 2 || Math.abs(pixels[i + 1] - g) > 2 ||
            Math.abs(pixels[i + 2] - b) > 1 || pixels[i + 3] !== a) {
          throw new Error(`${label}, frame ${frames} at ${x},${y}: ` +
            `expected ${[r, g, b, a]}, got ${pixels.subarray(i, i + 4)}`);
        }
      }
    }
    return blank ? -1 : refined;
  }

  function replace(label: string, next: Viewport2DState) {
    state = next;
    ++epoch;
    decoded.clear();
    details.clear();
    parents.clear();
    frame(label, "blank");
  }

  try {
    frame("cold fit", "blank");
    await deliver("preview");
    frame("supplied preview with navigator off");
    state.layers = [{ ...layer, opacity: 0.5 }];
    frame("opacity change while detail is withheld");
    state.layers = [layer];
    frame("navigator suppressed at fit", "covered", true);
    await deliver("detail");
    const first = frame("first detail");
    if (first <= 0 || first >= width * height) throw new Error("No incremental replacement");
    state.camera = { ...fit, zoom: 0.8 };
    frame("zoom");
    state.camera = { ...state.camera, centerX: 610, centerY: 320 };
    frame("pan");
    const diagonal = { ...state.camera, rotationDeg: Math.atan2(3, 4) * 180 / Math.PI };
    state.camera = diagonal;
    frame("rotation");
    state.camera = fit;
    let refined = frame("back to fit");
    let burst = false;
    for (let n = 0; n < tileCount && refined < width * height; ++n) {
      if (!decoded.size) await deliver("detail", 16);
      if (decoded.size > 8) burst = true;
      refined = frame("refining");
    }
    if (!burst) throw new Error("Never queued more than eight decoded tiles");
    if (refined !== width * height) throw new Error("Did not converge to full detail");

    replace("revision", { ...state, revision: 2, layers: [{ ...layer, revision: 2 }] });
    await deliver("preview");
    frame("new revision");
    replace("Z", { ...state, camera: { ...fit, planeZ: 1 } });
    await deliver("preview");
    frame("new Z");
    replace("T", { ...state, camera: { ...state.camera, planeT: 1 } });
    for (const tile of pending) {
      if (tile.epoch !== epoch || tile.kind !== "detail" || tile.signal.aborted) continue;
      await deliver("detail");
      frame("early detail must not expose a partial slide", "blank");
      break;
    }
    replace("next T", { ...state, camera: { ...state.camera, planeT: 2 } });
    await deliver("preview", 1, { from: epoch - 1 });
    frame("late preview for previous T", "blank");
    await deliver("preview");
    frame("new T");
    replace("view identity", { ...state, viewId: "second" });
    await deliver("preview");
    frame("new view");

    const w = image.width / coarseScale, h = image.height / coarseScale;
    const count = Math.ceil(w / image.tileSize) * Math.ceil(h / image.tileSize);
    replace("cold mosaic", {
      ...state, viewId: "mosaic", camera: fit,
      layers: [{
        ...layer, maxLevel: 2, levelScales: [1, scales.parent, coarseScale],
        overviewTileUrlTemplate: undefined, overviewSourcePixelLimit: w * h,
      }],
    });
    let delivered = 0, complete = false;
    for (let step = 0; step < count + 2; ++step) {
      const batch = delivered < count
        ? await deliver("coarse", delivered ? count - delivered : 1) : 0;
      delivered += batch;
      const waiting = delivered < count || batch > 8;
      if (frame("assembling mosaic", waiting ? "blank" : "first") === 0) {
        complete = true;
        break;
      }
      if (delivered === count && !wake) throw new Error("Mosaic stalled after upload");
    }
    if (!complete) throw new Error("No complete mosaic with detail withheld");
    await deliver("parent");
    frame("intermediate level replacing mosaic");
    // Fit selects 1.5x. Zoom past its threshold with the other intermediate
    // tiles and all 1x tiles still withheld, then refine on the new level.
    state.camera = { ...fit, zoom: 0.8 };
    frame("level transition before fine delivery");
    await deliver("detail");
    if (frame("fine detail replacing parent or mosaic") <= 0) {
      throw new Error("Zoom did not refine to the 1x level");
    }
    state.camera = diagonal;
    frame("panned and rotated mixed levels");

    // Fit selects the entire 1.5x level, but even that coarsest level exceeds
    // the overview cap. Only the ordinary display tiles can cover the slide.
    const levelWidth = image.width / scales.parent, levelHeight = image.height / scales.parent;
    const visibleCount = Math.ceil(levelWidth / image.tileSize) * Math.ceil(levelHeight / image.tileSize);
    const unpreviewed: Viewport2DState = {
      ...state, viewId: "unpreviewed", camera: fit,
      layers: [{
        ...layer, maxLevel: 1, levelScales: [1, scales.parent],
        overviewTileUrlTemplate: undefined, overviewSourcePixelLimit: levelWidth * levelHeight - 1,
      }],
    };
    const partialFrame = (label: string) => {
      const shown = frame(label, "parent-only");
      if (shown <= 0 || shown >= width * height || renderer.loading || renderer.refining) {
        throw new Error(`${label}: expected immediate partial display without a preview`);
      }
    };

    replace("cold fit without an overview", unpreviewed);
    let remaining = visibleCount;
    while (remaining) {
      if (!renderer.loading || renderer.refining) {
        throw new Error(`Fit with ${remaining} missing tiles should be loading without a preview`);
      }
      // Stay within one upload batch and hold back the last tile on its own.
      remaining -= await deliver("parent", remaining === 1 ? 1 : Math.min(6, remaining - 1));
      frame("fit without an overview", remaining ? "blank" : "covered");
    }
    if (parents.size !== visibleCount || renderer.loading || renderer.refining) {
      throw new Error("Complete fit did not settle on its display tiles");
    }

    // Only the top-left tile is dirty. The other 23 were already presented.
    const dirtyLayer = { ...unpreviewed.layers[0], revision: layer.revision + 1 };
    state = { ...unpreviewed, layers: [dirtyLayer] };
    renderer.invalidateLayer(dirtyLayer.id, dirtyLayer.revision, { minX: 1, minY: 1, maxX: 2, maxY: 2 });
    parents.delete(0);
    partialFrame("clean tiles during partial invalidation");
    await deliver("parent");
    frame("dirty tile replaced");
    if (parents.size !== visibleCount || renderer.loading || renderer.refining) {
      throw new Error("Dirty tile did not restore the presented fit");
    }

    replace("cold fit before navigation", { ...unpreviewed, viewId: "navigate" });
    await deliver("parent", 6);
    frame("partial fit before navigation", "blank");
    // Crop the slide without changing pyramid levels or delivering another tile.
    state.camera = { ...fit, centerX: 370, centerY: 220, zoom: 0.4 };
    partialFrame("navigation away from fit");

    replace("cold fit before zoom-out", { ...unpreviewed, viewId: "zoom-out" });
    await deliver("parent", 6);
    frame("partial fit before zoom-out", "blank");
    // The whole slide is still in frame, now with margins on every side.
    state.camera = { ...fit, zoom: 0.24 };
    partialFrame("zoom-out during first fit");

    replace("cold fit before hiding a pane", { ...unpreviewed, viewId: "hidden" });
    await deliver("parent");
    const failed = [...pending].find((t) => t.epoch === epoch && t.kind === "parent" && !t.signal.aborted)!;
    pending.delete(failed);
    failed.send(new Response(null, { status: 503 }));
    await Promise.allSettled([source.decoding.get(failed.signal)!]);
    renderer.suspend();
    partialFrame("fit resumed with a failed tile");
    if (![...pending].some((t) => t.epoch === epoch && !t.signal.aborted && t.url.href === failed.url.href)) {
      throw new Error("Resuming the pane did not retry the failed tile");
    }

    replace("cold fit with a missing tile", { ...unpreviewed, viewId: "missing" });
    await deliver("parent");
    frame("before missing tile response", "blank");
    await deliver("parent", 1, { missing: true });
    partialFrame("permanently missing tile releases fit");
    remaining = visibleCount - 2;
    while (remaining) {
      remaining -= await deliver("parent", Math.min(6, remaining));
      partialFrame("refining around a missing tile");
    }
    if (parents.size !== visibleCount - 1) throw new Error("Incomplete display around missing tile");

    // Centre the viewport on the boundary of two detail tiles. After rejecting
    // an oversized preview, neither half should have to wait for the other.
    replace("tiny preview budget", {
      ...state, viewId: "oversize",
      camera: { ...fit, centerX: 200, centerY: 150, zoom: 2.5 },
      layers: [{ ...layer, overviewSourcePixelLimit: 1 }],
    });
    await deliver("preview");
    frame("over-budget preview rejected", "blank");
    await deliver("detail");
    const partial = frame("first tile without preview", "detail-only");
    if (partial !== width * height / 2 || renderer.loading || renderer.refining) {
      throw new Error("Rejected preview blocked ordinary detail or left loading active");
    }
    await deliver("detail");
    if (frame("both tiles without preview") !== width * height || renderer.loading || renderer.refining) {
      throw new Error("Detail stalled after preview rejection");
    }
    return frames;
  } finally {
    renderer.dispose();
  }
}
