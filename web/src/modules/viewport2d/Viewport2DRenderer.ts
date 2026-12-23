import type {
  PendingViewport2DInvalidation,
  Rgba8,
  Viewport2DCamera,
  Viewport2DGeometry,
  Viewport2DLayerSpec,
  Viewport2DState,
} from "../../workbench/types.ts";
import { message } from "../../workbench/locale.ts";
import type { ThemeRgba } from "../../theme/colorResolver.ts";
import { needsOverview, type OverviewBox, overviewBox, type OverviewLayout } from "./overviewGeometry.ts";
import {
  coordsIn,
  intersect,
  nonempty,
  parentLevels,
  planOverview,
  planPyramidTiles,
  tileBounds,
  type TileCoord,
  visitParents,
  type OverviewPlan,
  overviewSource,
} from "./pyramidPlan.ts";
import {
  elementSizes,
  type TileFilter,
  type TileFormat,
  TileHttpSource,
  type TilePixels,
} from "./tileHttp.ts";
import { sameOverlay, vectorMesh } from "./vectorOverlay.ts";
import { fitBounds, positive, type WorldBounds, worldToView } from "./viewport2dCamera.ts";
import {
  type Sampling,
  tileFragmentShader,
  tileVertexShader,
  vectorFragmentShader,
  vectorVertexShader,
} from "./viewport2dShaders.ts";

interface SuppliedOverview {
  url: string;
  revision: number;
  bounds: WorldBounds;
  accepts: TileFilter;
}

interface TileKey extends TileCoord {
  layer: string;
  z: number;
  t: number;
  overview?: SuppliedOverview;
}

interface CachedTile {
  texture: WebGLTexture;
  format: TileFormat;
  width: number;
  height: number;
  bytes: number;
  key: TileKey;
  bounds: WorldBounds;
}

type Mosaic = Pick<CachedTile, "texture" | "bounds" | "width" | "height"> & { format: "overview" };

interface TileProgram {
  handle: WebGLProgram;
  uniform(name: string): WebGLUniformLocation | null;
  targetHeight?: number;
  rotated?: boolean;
}

interface Request {
  key: TileKey;
  controller: AbortController;
  ready?: TilePixels | null;
  deadline?: ReturnType<typeof setTimeout>;
}

interface PlannedTile {
  coord: TileCoord;
  key: TileKey;
  id: string;
  bounds: WorldBounds;
}

interface DisplayPlan {
  layer: Viewport2DLayerSpec;
  tiles: PlannedTile[];
  parents: number[];
  unplanned: WorldBounds[];
}

interface InitialFit {
  centerX: number;
  centerY: number;
  zoom: number;
  rotationDeg: number;
  pixelWidth: number;
  pixelHeight: number;
  dpr: number;
  until: number;
  timer?: ReturnType<typeof setTimeout>;
}

interface Slide {
  id: string;
  z: number;
  t: number;
  shown: boolean;
  fit?: InitialFit;
}

const coverageTimeoutMs = 10_000;

interface Overview {
  layer: Viewport2DLayerSpec;
  sourcePixelLimit: number | undefined;
  maxBytes: number;
  maxSide: number;
  z: number;
  t: number;
  plan: OverviewPlan | SuppliedOverview;
  tiles: { id: string; key: TileKey }[];
  ids: Set<string>;
  image?: CachedTile | Mosaic;
  fallback?: Overview;
  navigator?: boolean;
  layout?: OverviewLayout & { quad: Float32Array };
}

const fullQuad = new Float32Array([-1, 1, 0, 1, 1, 1, 1, 1, -1, -1, 0, 0, 1, -1, 1, 0]);

// Rasterizers have different subpixel grids. Assign each pixel centre to
// [lo, hi) using the same float edges as the sampler, without snapping its UVs.
function pixelEdge(world: number, center: number, scale: number, span: number) {
  return Math.ceil(Math.fround((world - center) * scale + span / 2) - 0.5);
}

function textureQuad(
  bounds: WorldBounds, camera: Viewport2DCamera, width: number, height: number, dpr: number,
  source?: WorldBounds, out: Float32Array = new Float32Array(16),
) {
  const scale = camera.zoom * dpr;
  const x0 = pixelEdge(bounds.minX, camera.centerX, scale, width), x1 = pixelEdge(bounds.maxX, camera.centerX, scale, width);
  const y0 = pixelEdge(bounds.minY, camera.centerY, scale, height), y1 = pixelEdge(bounds.maxY, camera.centerY, scale, height);
  const left = 2 * x0 / width - 1, right = 2 * x1 / width - 1;
  const top = 1 - 2 * y0 / height, bottom = 1 - 2 * y1 / height;
  let u0 = 0, u1 = 1, v0 = 0, v1 = 1;
  if (source) {
    const x = (source.minX - camera.centerX) * scale + width / 2;
    const y = (source.minY - camera.centerY) * scale + height / 2;
    const w = (source.maxX - source.minX) * scale, h = (source.maxY - source.minY) * scale;
    u0 = (x0 - x) / w;
    u1 = (x1 - x) / w;
    v0 = (y0 - y) / h;
    v1 = (y1 - y) / h;
  }
  out[0] = left; out[1] = top; out[2] = u0; out[3] = v0;
  out[4] = right; out[5] = top; out[6] = u1; out[7] = v0;
  out[8] = left; out[9] = bottom; out[10] = u0; out[11] = v1;
  out[12] = right; out[13] = bottom; out[14] = u1; out[15] = v1;
  return out;
}

export function visibleRegion(camera: Viewport2DCamera, width: number, height: number, dpr: number) {
  const scale = camera.zoom * dpr;
  if (camera.rotationDeg % 90 === 0) {
    const w = camera.rotationDeg % 180 ? height : width;
    const h = camera.rotationDeg % 180 ? width : height;
    return (box: WorldBounds) =>
      Math.max(0, pixelEdge(box.minX, camera.centerX, scale, w)) < Math.min(w, pixelEdge(box.maxX, camera.centerX, scale, w)) &&
      Math.max(0, pixelEdge(box.minY, camera.centerY, scale, h)) < Math.min(h, pixelEdge(box.maxY, camera.centerY, scale, h));
  }
  // Intersect each pixel-centre row with the same two half-open intervals
  // tested by the rotated fragment shader. Usually the first row suffices.
  const angle = camera.rotationDeg % 360 * Math.PI / 180;
  const c = Math.fround(Math.cos(angle)), s = Math.fround(Math.sin(angle));
  const left = .5 - width / 2, top = .5 - height / 2;
  return (box: WorldBounds) => {
    const x0 = Math.fround((box.minX - camera.centerX) * scale), x1 = Math.fround((box.maxX - camera.centerX) * scale);
    const y0 = Math.fround((box.minY - camera.centerY) * scale), y1 = Math.fround((box.maxY - camera.centerY) * scale);
    if (Math.min(c * x0, c * x1) - Math.max(s * y0, s * y1) > -left ||
        Math.max(c * x0, c * x1) - Math.min(s * y0, s * y1) < left) return false;
    const first = Math.floor(Math.min(s * x0, s * x1) + Math.min(c * y0, c * y1) - top);
    const last = Math.ceil(Math.max(s * x0, s * x1) + Math.max(c * y0, c * y1) - top);
    for (let row = Math.max(0, first); row <= last && row < height; row++) {
      const y = row + top;
      const a = (x0 - s * y) / c, b = (x1 - s * y) / c;
      const d = (c * y - y0) / s, e = (c * y - y1) / s;
      const lo = Math.max(left, Math.min(a, b), Math.min(d, e));
      const hi = Math.min(-left, Math.max(a, b), Math.max(d, e));
      if (hi < lo) continue;
      if (hi - lo > 1) return true;
      for (let x = Math.ceil(lo - left) + left; x <= hi; x++) {
        const u = Math.fround(c * x + s * y), v = Math.fround(c * y - s * x);
        if (u >= x0 && u < x1 && v >= y0 && v < y1) return true;
      }
    }
    return false;
  };
}

const labelOffsets = [[-1, 0], [1, 0], [0, -1], [0, 1]] as const;
const labelSides = ["west", "east", "north", "south"] as const;
const tileKeyId = (layerId: string, level: number, tx: number, ty: number, z: number, t: number) =>
  `T:${layerId.length}:${layerId}:${level}:${tx}:${ty}:${z}:${t}`;

const keyOf = (key: TileKey) => key.overview
  ? `O:${key.layer.length}:${key.layer}:${key.overview.url.length}:${key.overview.url}:${key.overview.revision}:${key.z}:${key.t}`
  : tileKeyId(key.layer, key.level, key.tx, key.ty, key.z, key.t);
const idHasLayer = (id: string, layerId: string) =>
  id.startsWith(`T:${layerId.length}:${layerId}:`) || id.startsWith(`O:${layerId.length}:${layerId}:`);
const clamp = (n: number) => n > 0 ? Math.min(1, n) : 0;

function required<T>(value: T | null): T {
  if (value === null) throw new Error(message("WebGL2 resource allocation failed"));
  return value;
}

function samePalette(a: readonly Rgba8[] | undefined, b: readonly Rgba8[]) {
  if (!a || a.length !== b.length) return false;
  for (let i = 0; i < a.length; i++) {
    const left = a[i], right = b[i];
    if (
      left[0] !== right[0] || left[1] !== right[1] ||
      left[2] !== right[2] || left[3] !== right[3]
    ) return false;
  }
  return true;
}

function sameTileSource(a: Viewport2DLayerSpec, b: Viewport2DLayerSpec) {
  return a === b || (
    a.id === b.id && a.kind === b.kind && a.tileUrlTemplate === b.tileUrlTemplate &&
    a.width === b.width && a.height === b.height && a.pixelSize === b.pixelSize &&
    a.tileSize === b.tileSize && a.maxLevel === b.maxLevel &&
    a.levelScales.length === b.levelScales.length &&
    a.levelScales.every((scale, i) => scale === b.levelScales[i])
  );
}

function sameOverviewLayer(a: Viewport2DLayerSpec, b: Viewport2DLayerSpec) {
  return a === b || (
    a.opacity === b.opacity && a.blend === b.blend &&
    a.outlineWidthPx === b.outlineWidthPx && (a.palette === b.palette || samePalette(a.palette, b.palette)) &&
    a.channels.length === b.channels.length && a.channels.every((c, i) => {
      const d = b.channels[i];
      return c.visible === d.visible && c.opacity === d.opacity && c.gamma === d.gamma &&
        c.minVal === d.minVal && c.maxVal === d.maxVal && c.tint.every((v, j) => v === d.tint[j]);
    })
  );
}

export function prepareOverview(
  layers: Iterable<Viewport2DLayerSpec>,
  camera: Viewport2DCamera,
  maxSide: number,
  maxBytes: number,
  current?: Overview,
  box?: OverviewBox,
): Overview | undefined {
  for (const layer of layers) {
    if (layer.kind !== "pyramid" || !layer.visible || !layer.tileUrlTemplate || !positive(layer.opacity)) continue;
    const { planeZ: z, planeT: t } = camera;
    const sourcePixelLimit = layer.overviewSourcePixelLimit;
    const url = layer.overviewTileUrlTemplate || undefined;
    const supplied = current && "url" in current.plan ? current.plan : undefined;
    const compatible = current && current.z === z && current.t === t &&
      current.maxBytes === maxBytes && current.maxSide === maxSide &&
      (!supplied || supplied.revision === layer.revision) &&
      current.sourcePixelLimit === sourcePixelLimit && current.layer.revision === layer.revision &&
      sameTileSource(current.layer, layer);
    const samePaint = compatible && current && sameOverviewLayer(current.layer, layer);
    // A host may replace the thumbnail without changing the slide. Only
    // mosaics bake in display settings; a supplied image still has raw pixels.
    const prior = compatible && current ? current.image ? current : current.fallback : undefined;
    const fallback = prior?.image?.format === "overview" ? (samePaint ? prior : undefined) : url ? prior : undefined;
    if (fallback) fallback.layer = layer;
    const inset = box && needsOverview(box, camera, layer.width * layer.pixelSize, layer.height * layer.pixelSize);
    if (current && compatible && supplied?.url === url &&
        (url || (samePaint && (!inset || current.navigator || !current.image)))) {
      if (!current.image) current.fallback = fallback;
      current.layer = layer;
      return current;
    }
    if (url) {
      if (fallback && "url" in fallback.plan && fallback.plan.url === url) return fallback;
      // A pinned thumbnail must leave space for at least one full detail tile.
      const detailPixels = Math.min(layer.width, layer.tileSize) * Math.min(layer.height, layer.tileSize);
      const source = overviewSource(layer, maxBytes - 4 * detailPixels);
      if (!source) return fallback;
      const plan: SuppliedOverview = {
        url, revision: layer.revision, bounds: source.bounds,
        accepts: ({ format, width, height, stride = width * 4 }) => format === "RGBA8" &&
          width <= maxSide && height <= maxSide && stride * height <= source.maxPixels * 4,
      };
      const key = { layer: layer.id, level: 0, tx: 0, ty: 0, z, t, overview: plan };
      const id = keyOf(key);
      return { layer, sourcePixelLimit, maxBytes, maxSide, z, t, plan, tiles: [{ key, id }], ids: new Set([id]), fallback };
    }
    if (fallback && (!inset || fallback.navigator)) return fallback;
    const plan = planOverview(layer, maxSide, maxBytes, !fallback);
    if (fallback && (!plan || ("level" in fallback.plan && plan.level === fallback.plan.level))) {
      fallback.navigator = true;
      return fallback;
    }
    if (!plan) return;
    const tiles = Array.from(coordsIn(layer, plan.bounds, plan.level), (coord) => {
      const key = { ...coord, layer: layer.id, z, t };
      return { id: keyOf(key), key };
    });
    return {
      layer, sourcePixelLimit, maxBytes, maxSide, z, t, plan, tiles, fallback,
      ids: new Set(tiles.map(({ id }) => id)), navigator: !!fallback,
    };
  }
}

function program(gl: WebGL2RenderingContext, vertex: string, fragment: string) {
  const out = required(gl.createProgram());
  try {
    for (
      const [type, source] of [[gl.VERTEX_SHADER, vertex], [
        gl.FRAGMENT_SHADER,
        fragment,
      ]] as const
    ) {
      const shader = required(gl.createShader(type));
      try {
        gl.shaderSource(shader, source);
        gl.compileShader(shader);
        if (!gl.getShaderParameter(shader, gl.COMPILE_STATUS)) {
          throw new Error(
            gl.getShaderInfoLog(shader) ?? message("Shader compile failed"),
          );
        }
        gl.attachShader(out, shader);
      } finally {
        gl.deleteShader(shader);
      }
    }
    gl.linkProgram(out);
    if (!gl.getProgramParameter(out, gl.LINK_STATUS)) {
      throw new Error(gl.getProgramInfoLog(out) ?? message("Shader link failed"));
    }
    return out;
  } catch (error) {
    gl.deleteProgram(out);
    throw error;
  }
}

export function uploadTile(gl: WebGL2RenderingContext, tile: TilePixels) {
  const formats = {
    RGBA8: [gl.RGBA8, gl.RGBA, gl.UNSIGNED_BYTE],
    R8: [gl.R8, gl.RED, gl.UNSIGNED_BYTE],
    R16UInt: [gl.R16UI, gl.RED_INTEGER, gl.UNSIGNED_SHORT],
    R32F: [gl.R32F, gl.RED, gl.FLOAT],
    R8UInt: [gl.R8UI, gl.RED_INTEGER, gl.UNSIGNED_BYTE],
    R16Label: [gl.R16UI, gl.RED_INTEGER, gl.UNSIGNED_SHORT],
  };
  const [internal, format, type] = formats[tile.format];
  const alignment = gl.getParameter(gl.UNPACK_ALIGNMENT);
  const texture = required(gl.createTexture());
  try {
    gl.activeTexture(gl.TEXTURE0);
    gl.bindTexture(gl.TEXTURE_2D, texture);
    textureParameters(gl, tile.format === "RGBA8" || tile.format === "R8");
    gl.pixelStorei(gl.UNPACK_ALIGNMENT, 1);
    gl.texImage2D(
      gl.TEXTURE_2D, 0, internal, tile.width, tile.height, 0, format, type, tile.pixels,
    );
    return texture;
  } catch (error) {
    gl.deleteTexture(texture);
    throw error;
  } finally {
    gl.pixelStorei(gl.UNPACK_ALIGNMENT, alignment);
  }
}

function textureParameters(gl: WebGL2RenderingContext, linear: boolean) {
  gl.texParameteri(
    gl.TEXTURE_2D,
    gl.TEXTURE_MIN_FILTER,
    linear ? gl.LINEAR : gl.NEAREST,
  );
  gl.texParameteri(
    gl.TEXTURE_2D,
    gl.TEXTURE_MAG_FILTER,
    linear ? gl.LINEAR : gl.NEAREST,
  );
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);
}

export class Viewport2DRenderer {
  private readonly gl: WebGL2RenderingContext;
  private readonly tiles = new Map<string, CachedTile>();
  private readonly pending = new Map<string, Request>();
  private readonly missing = new Set<string>();
  private readonly blocked = new Set<string>();
  private wanted = new Set<string>();
  private readonly revisions = new Map<string, number>();
  private readonly retries = new Map<
    string,
    { attempt: number; at: number; timer?: ReturnType<typeof setTimeout> }
  >();
  private readonly programs = new Map<Sampling, TileProgram>();
  private readonly vectorProgram: WebGLProgram;
  private markerUniform: WebGLUniformLocation | null | undefined;
  private readonly tileBuffer: WebGLBuffer;
  private readonly quadArray: WebGLVertexArrayObject;
  private readonly vectorBuffer: WebGLBuffer;
  private readonly vectorArray: WebGLVertexArrayObject;
  private readonly markerBuffer: WebGLBuffer;
  private readonly markerArray: WebGLVertexArrayObject;
  private readonly overlayTexture: WebGLTexture;
  private readonly overlayFramebuffer: WebGLFramebuffer;
  private readonly overviewTexture: WebGLTexture;
  private overview?: Overview;
  private readonly palettes = new Map<
    string,
    { texture: WebGLTexture; data: Uint8Array; count: number; ref: readonly Rgba8[] | undefined }
  >();
  private readonly quadScratch = new Float32Array(16);
  private readonly tintScratch: [number, number, number, number] = [1, 1, 1, 1];
  private readonly whiteTint: [number, number, number, number] = [1, 1, 1, 1];
  private readonly borderScratch = new Int32Array(4);
  private readonly maxTextureSide: number;
  private overlayState?: Viewport2DState;
  private overlayWidth = 0;
  private overlayHeight = 0;
  private overlayDpr = 0;
  private gpuBytes = 0;
  private disposed = false;
  private viewId?: string;
  private layers = new Map<string, Viewport2DLayerSpec>();
  private slide?: Slide;
  private awaitingImage = false;
  private usingPreview = false;

  get loading(): boolean {
    return this.awaitingImage;
  }

  get refining(): boolean {
    return this.usingPreview;
  }

  constructor(
    canvas: HTMLCanvasElement,
    private readonly source: TileHttpSource,
    private readonly wake: () => void,
    private readonly limits = {
      maxBytes: 128 * 1024 * 1024,
      maxPending: 32,
      maxUploads: 8,
    },
  ) {
    const gl = canvas.getContext("webgl2", {
      alpha: true,
      premultipliedAlpha: true,
      antialias: false,
    });
    if (!gl) throw new Error(message("WebGL2 is unavailable"));
    this.gl = gl;
    this.maxTextureSide = gl.getParameter(gl.MAX_TEXTURE_SIZE);
    try {
      this.vectorProgram = program(gl, vectorVertexShader, vectorFragmentShader);
      this.tileBuffer = required(gl.createBuffer());
      this.vectorBuffer = required(gl.createBuffer());
      this.markerBuffer = required(gl.createBuffer());
      this.quadArray = this.vertexArray(this.tileBuffer, [2, 2]);
      this.vectorArray = this.vertexArray(this.vectorBuffer, [2, 4]);
      this.markerArray = this.vertexArray(this.markerBuffer, [2, 4, 2, 1], true);
      this.overlayTexture = required(gl.createTexture());
      this.overlayFramebuffer = required(gl.createFramebuffer());
      this.overviewTexture = required(gl.createTexture());
    } catch (error) {
      this.dispose();
      throw error;
    }
  }

  private vertexArray(buffer: WebGLBuffer, sizes: number[], instances = false) {
    const gl = this.gl;
    const array = required(gl.createVertexArray());
    gl.bindVertexArray(array);
    gl.bindBuffer(gl.ARRAY_BUFFER, buffer);
    const stride = sizes.reduce((sum, n) => sum + n, 0) * 4;
    let offset = 0;
    for (let index = 0; index < sizes.length; index++) {
      gl.enableVertexAttribArray(index);
      gl.vertexAttribPointer(
        index,
        sizes[index],
        gl.FLOAT,
        false,
        stride,
        offset,
      );
      if (instances) gl.vertexAttribDivisor(index, 1);
      offset += sizes[index] * 4;
    }
    return array;
  }

  private tileProgram(sampling: Sampling) {
    let compiled = this.programs.get(sampling);
    if (!compiled) {
      const gl = this.gl;
      const handle = program(gl, tileVertexShader, tileFragmentShader(sampling));
      const locations = new Map<string, WebGLUniformLocation | null>();
      compiled = {
        handle,
        uniform(name) {
          let location = locations.get(name);
          if (location === undefined) {
            location = gl.getUniformLocation(handle, name);
            locations.set(name, location);
          }
          return location;
        },
      };
      this.programs.set(sampling, compiled);
    }
    return compiled;
  }

  private drop(id: string, entry: CachedTile) {
    this.gl.deleteTexture(entry.texture);
    this.gpuBytes -= entry.bytes;
    this.tiles.delete(id);
  }

  invalidateLayer(layerId: string, revision: number, dirty?: WorldBounds) {
    this.invalidateRegions(layerId, revision, dirty && [dirty]);
    this.wake();
  }

  private invalidateRegions(layerId: string, revision: number, rects?: readonly WorldBounds[]) {
    if (revision < (this.revisions.get(layerId) ?? -1)) return;
    this.revisions.set(layerId, revision);
    this.blocked.clear();
    if (this.overview?.layer.id === layerId) this.overview = undefined;
    if (this.slide?.id === layerId) {
      this.stopFitTimer();
      if (!rects) this.slide = undefined;
    }
    for (const [id, entry] of this.tiles) {
      if (entry.key.layer === layerId &&
          (entry.key.overview || !rects || rects.some((rect) => nonempty(intersect(rect, entry.bounds))))) {
        this.drop(id, entry);
      }
    }
    for (const [id, request] of this.pending) {
      if (request.key.layer === layerId) this.cancel(id, request);
    }
    for (const id of this.missing) {
      if (idHasLayer(id, layerId)) this.missing.delete(id);
    }
    for (const id of this.retries.keys()) {
      if (idHasLayer(id, layerId)) this.clearRetry(id);
    }
  }

  private clearRetry(id: string) {
    const retry = this.retries.get(id);
    if (retry) clearTimeout(retry.timer);
    this.retries.delete(id);
  }

  private cancel(id: string, request: Request) {
    this.pending.delete(id);
    clearTimeout(request.deadline);
    request.controller.abort();
  }

  private retireSupplied(overview: Overview) {
    if (!("url" in overview.plan)) return;
    const { id } = overview.tiles[0];
    const pending = this.pending.get(id);
    if (pending) this.cancel(id, pending);
    this.missing.delete(id);
    this.blocked.delete(id);
    this.clearRetry(id);
    const tile = this.tiles.get(id);
    if (tile) this.drop(id, tile);
  }

  suspend() {
    this.stopFitTimer();
    this.awaitingImage = this.usingPreview = false;
    for (const [id, request] of this.pending) {
      // Keep decoded tiles waiting for upload; only transport needs stopping.
      if (request.ready === undefined) this.cancel(id, request);
    }
    // Retry immediately on reveal, but keep the failure known so first-frame
    // coverage cannot hide decoded tiles behind a previously failed request.
    for (const retry of this.retries.values()) {
      clearTimeout(retry.timer);
      retry.timer = undefined;
      retry.at = 0;
    }
  }

  invalidateAll() {
    this.suspend();
    this.retries.clear();
    this.pending.clear();
    for (const [id, entry] of this.tiles) this.drop(id, entry);
    this.revisions.clear();
    this.layers.clear();
    this.slide = undefined;
    this.missing.clear();
    this.blocked.clear();
    this.wanted.clear();
    this.overlayState = undefined;
    this.overview = undefined;
    for (const pal of this.palettes.values()) this.gl.deleteTexture(pal.texture);
    this.palettes.clear();
  }

  private retry(id: string) {
    const attempt = (this.retries.get(id)?.attempt ?? 0) + 1;
    this.clearRetry(id);
    if (attempt > 4) {
      this.missing.add(id);
      if (this.missing.size > 4096) {
        this.missing.delete(this.missing.values().next().value!);
      }
      return;
    }
    const delay = 100 * 2 ** (attempt - 1);
    const timer = setTimeout(() => this.wake(), delay);
    this.retries.set(id, { attempt, at: performance.now() + delay, timer });
    if (this.retries.size > 4096) this.clearRetry(this.retries.keys().next().value!);
  }

  get hasFailedTiles(): boolean {
    for (const id of this.wanted) {
      if (this.missing.has(id)) return true;
    }
    return false;
  }

  private request(
    key: TileKey,
    layer: Viewport2DLayerSpec,
    camera: Viewport2DCamera,
    priority?: ReadonlySet<string>,
  ) {
    if (!priority && this.pending.size >= this.limits.maxPending) return;
    const id = keyOf(key);
    if (
      !this.limits.maxUploads || this.tiles.has(id) || this.missing.has(id) || this.blocked.has(id) ||
      (this.retries.get(id)?.at ?? 0) > performance.now()
    ) return;
    const pending = this.pending.get(id);
    if (pending) {
      if (priority) this.watchCoverage(id, pending);
      return;
    }
    if (priority && this.pending.size >= this.limits.maxPending) {
      // A newly advertised thumbnail must get a slot even when every detail
      // request is still in flight. Never preempt another coverage request.
      for (const [other, request] of this.pending) {
        if (priority.has(other) || request.ready !== undefined) continue;
        this.cancel(other, request);
        break;
      }
    }
    if (this.pending.size >= this.limits.maxPending) return;
    const controller = new AbortController();
    const entry: Request = { key, controller };
    this.pending.set(id, entry);
    if (priority) this.watchCoverage(id, entry);
    const source = key.overview ? { ...layer, tileUrlTemplate: key.overview.url } : layer;
    const maxBytes = this.limits.maxBytes;
    const maxSide = this.maxTextureSide;
    const overviewAccept = key.overview?.accepts;
    const accept: TileFilter = (tile) =>
      tile.width <= maxSide &&
      tile.height <= maxSide &&
      (tile.stride ?? tile.width * elementSizes[tile.format]) * tile.height <= maxBytes &&
      (!overviewAccept || overviewAccept(tile));
    this.source.get(source, key, camera, controller.signal, accept).then((tile) => {
      if (this.pending.get(id) !== entry) return;
      clearTimeout(entry.deadline);
      if (tile && tile.revision !== layer.revision) {
        throw new Error("Tile revision changed");
      }
      this.clearRetry(id);
      entry.ready = tile;
      this.wake();
    }).catch(() => {
      if (this.pending.get(id) !== entry) return;
      clearTimeout(entry.deadline);
      this.pending.delete(id);
      this.retry(id);
      this.wake();
    });
  }

  private watchCoverage(id: string, request: Request) {
    if (request.ready !== undefined || request.deadline !== undefined) return;
    // A stalled preview must neither hold the first frame nor occupy the
    // only transport slot indefinitely. A retry never gates the first frame.
    request.deadline = setTimeout(() => {
      this.cancel(id, request);
      this.retry(id);
      this.wake();
    }, coverageTimeoutMs);
  }

  private unavailable(id: string) {
    return this.missing.has(id) || this.blocked.has(id) || this.retries.has(id);
  }

  private stopFitTimer() {
    const fit = this.slide?.fit;
    if (fit?.timer === undefined) return;
    clearTimeout(fit.timer);
    fit.timer = undefined;
  }

  private waitForFit(
    slide: Slide, layer: Viewport2DLayerSpec, plans: readonly DisplayPlan[],
    visible: ReadonlySet<string>, camera: Viewport2DCamera,
    box: Pick<OverviewBox, "pixelWidth" | "pixelHeight" | "dpr">,
  ) {
    if (layer.overviewTileUrlTemplate || !this.limits.maxPending || !this.limits.maxUploads) return false;
    const source = overviewSource(layer, this.limits.maxBytes);
    if (!source || needsOverview(box, camera, source.bounds.maxX, source.bounds.maxY)) return false;

    // Only wait for ordinary top-level display requests. Allow for competing
    // layers and full RGBA tiles even at clipped edges of the slide.
    let count = 0, bytes = 0;
    for (const { layer, tiles, parents, unplanned } of plans) {
      if (parents.length || unplanned.length || layer.tileSize > this.maxTextureSide) return false;
      count += tiles.length;
      bytes += tiles.length * 4 * layer.tileSize ** 2;
      if (count > source.maxTiles || bytes > this.limits.maxBytes) return false;
    }
    for (const id of visible) if (this.unavailable(id)) return false;

    // Bound the entire first fit, not each batch. Expiry releases presentation
    // without cancelling or reissuing any of the display requests.
    const now = performance.now();
    const { centerX, centerY, zoom, rotationDeg } = camera;
    const { pixelWidth, pixelHeight, dpr } = box;
    const fit: InitialFit = slide.fit ??= {
      centerX, centerY, zoom, rotationDeg, pixelWidth, pixelHeight, dpr, until: now + coverageTimeoutMs,
    };
    if (now >= fit.until || centerX !== fit.centerX || centerY !== fit.centerY || rotationDeg !== fit.rotationDeg) return false;
    if (zoom !== fit.zoom) {
      // A resize can recompute the fit zoom, with half a pixel of backing-store
      // rounding. A manual zoom out also contains the slide but ends the hold.
      if (pixelWidth === fit.pixelWidth && pixelHeight === fit.pixelHeight && dpr === fit.dpr) return false;
      if (zoom < fitBounds(camera, source.bounds, (pixelWidth - 0.5) / dpr, (pixelHeight - 0.5) / dpr).zoom) return false;
      fit.zoom = zoom;
    }
    fit.pixelWidth = pixelWidth;
    fit.pixelHeight = pixelHeight;
    fit.dpr = dpr;
    fit.timer ??= setTimeout(() => {
      fit.timer = undefined;
      this.wake();
    }, fit.until - now);
    return true;
  }

  private evict(visible: Set<string>, pinned: ReadonlySet<string> | undefined, incoming: number) {
    const retained = this.overview?.fallback?.image;
    if (this.gpuBytes + incoming > this.limits.maxBytes) {
      // Do not discard good detail for an upload that cannot fit beside the preview.
      let required = incoming + (retained && retained.format !== "overview" ? retained.bytes : 0);
      if (pinned) for (const id of pinned) required += this.tiles.get(id)?.bytes ?? 0;
      if (required > this.limits.maxBytes) return false;
    }
    while (this.gpuBytes + incoming > this.limits.maxBytes) {
      let victim: [string, CachedTile] | undefined;
      for (const entry of this.tiles) {
        const id = entry[0];
        if (entry[1] === retained || pinned?.has(id)) continue;
        if (!visible.has(id)) {
          victim = entry;
          break;
        }
        victim ??= entry;
      }
      if (!victim) return false;
      if (visible.has(victim[0])) this.blocked.add(victim[0]);
      else this.blocked.clear();
      this.drop(...victim);
    }
    return true;
  }

  private consume(visible: Set<string>, pinned?: ReadonlySet<string>) {
    let uploaded = 0;
    const consume = (id: string, request: Request) => {
      const { ready, key } = request;
      if (ready === undefined) return;
      const layer = this.layers.get(key.layer);
      if (
        ready && layer && ready.pixels.byteLength <= this.limits.maxBytes &&
        ready.width <= this.maxTextureSide && ready.height <= this.maxTextureSide &&
        (!key.overview || key.overview.accepts(ready))
      ) {
        if (uploaded >= this.limits.maxUploads) return;
        if (key.overview && this.overview?.fallback) {
          this.retireSupplied(this.overview.fallback);
          this.overview.fallback = undefined;
        }
        const bytes = ready.pixels.byteLength;
        if (!this.evict(visible, pinned, bytes)) {
          this.blocked.add(id);
          this.pending.delete(id);
          return;
        }
        this.tiles.set(id, {
          texture: uploadTile(this.gl, ready),
          width: ready.width,
          height: ready.height,
          format: ready.format,
          bytes,
          key,
          bounds: key.overview?.bounds ?? tileBounds(layer, key),
        });
        this.gpuBytes += bytes;
        uploaded++;
      } else {
        this.missing.add(id);
        if (this.missing.size > 4096) {
          this.missing.delete(this.missing.values().next().value!);
        }
      }
      this.pending.delete(id);
    };
    if (pinned) {
      for (const id of pinned) {
        const request = this.pending.get(id);
        if (request) consume(id, request);
      }
    }
    for (const [id, request] of this.pending) consume(id, request);
  }

  render(
    state: Viewport2DState,
    invalidations: Record<string, PendingViewport2DInvalidation>,
    width: number,
    height: number,
    dpr: number,
    uiZoom: number,
    backdrop: ThemeRgba | null,
    preview?: Viewport2DGeometry,
    showOverview = true,
  ): OverviewLayout | undefined {
    this.awaitingImage = this.usingPreview = false;
    if (
      this.disposed || !positive(width) || !positive(height) || !positive(dpr)
    ) return;
    const gl = this.gl;
    const w = width / dpr, h = height / dpr;
    if (this.viewId !== state.viewId) {
      this.invalidateAll();
      this.viewId = state.viewId;
    }
    const layers = new Map<string, Viewport2DLayerSpec>();
    for (const layer of state.layers) {
      const change = Object.hasOwn(invalidations, layer.id)
        ? invalidations[layer.id]
        : undefined;
      const source = this.layers.get(layer.id);
      if (source && !sameTileSource(source, layer)) {
        this.invalidateRegions(layer.id, this.revisions.get(layer.id)!);
        this.revisions.delete(layer.id);
      }
      const previous = this.revisions.get(layer.id);
      const revision = Math.max(layer.revision, previous ?? 0, change?.revision ?? 0);
      if (previous !== undefined && (previous !== revision || change)) {
        this.invalidateRegions(
          layer.id,
          revision,
          change && !change.fullLayer && change.revision === revision
            ? change.rects : undefined,
        );
      } else if (previous === undefined) this.revisions.set(layer.id, revision);
      layers.set(
        layer.id,
        revision === layer.revision ? layer : { ...layer, revision },
      );
    }
    for (const [id, revision] of this.revisions) {
      if (!layers.has(id)) {
        this.invalidateRegions(id, revision);
        this.revisions.delete(id);
        const pal = this.palettes.get(id);
        if (pal) {
          this.gl.deleteTexture(pal.texture);
          this.palettes.delete(id);
        }
      }
    }

    this.layers = layers;
    const { planeZ: z, planeT: t } = state.camera;
    const visible = new Set<string>();
    const wanted = new Set<string>();
    const inFrame = visibleRegion(state.camera, width, height, dpr);
    const key = (layer: Viewport2DLayerSpec, coord: TileCoord): TileKey => ({
      ...coord,
      layer: layer.id,
      z: state.camera.planeZ,
      t: state.camera.planeT,
    });
    const plans: DisplayPlan[] = [...layers.values()].flatMap((layer) => {
      if (
        layer.kind === "vector" || !layer.tileUrlTemplate ||
        !positive(layer.opacity)
      ) return [];
      const unplanned: WorldBounds[] = [];
      const coords = planPyramidTiles(state.camera, layer, w, h, dpr, (part) => {
        if (inFrame(part)) unplanned.push(part);
      });
      if (!coords.length && !unplanned.length) return [];
      const parents = coords.length ? parentLevels(layer, coords[0].level) : [];
      const tiles: PlannedTile[] = [];
      for (const coord of coords) {
        const bounds = tileBounds(layer, coord);
        if (!inFrame(bounds)) continue;
        const tileKey = key(layer, coord);
        const id = keyOf(tileKey);
        tiles.push({ coord, key: tileKey, id, bounds });
        visible.add(id);
        wanted.add(id);
        if (this.tiles.has(id)) continue;
        visitParents(layer, bounds, parents, (parentCoord, part) => {
          const parent = tileKeyId(layer.id, parentCoord.level, parentCoord.tx, parentCoord.ty, z, t);
          const cached = this.tiles.has(parent);
          if ((cached || this.pending.has(parent)) && inFrame(part)) visible.add(parent);
          return cached;
        });
      }
      return [{ layer, tiles, parents, unplanned }];
    });
    const base = plans.find(({ layer }) => layer.kind === "pyramid" && inFrame({
      minX: 0, minY: 0, maxX: layer.width * layer.pixelSize, maxY: layer.height * layer.pixelSize,
    }))?.layer;
    const cold = base && (this.slide?.id !== base.id || this.slide.z !== z || this.slide.t !== t);
    if (cold) {
      this.stopFitTimer();
      this.slide = { id: base.id, z, t, shown: false };
    } else if (!base && this.slide?.fit) {
      this.stopFitTimer();
      this.slide.fit = undefined;
    }
    // Panning entirely off the slide must not make the return trip a cold fit.
    const activeSlide = base && this.slide;
    const previousBox = this.overview?.layout?.box;
    const box = !showOverview ? undefined :
      previousBox && previousBox.pixelWidth === width && previousBox.pixelHeight === height &&
        previousBox.dpr === dpr && previousBox.zoom === uiZoom
      ? previousBox : overviewBox(width, height, dpr, uiZoom);
    const overview = positive(state.camera.zoom)
      ? prepareOverview(layers.values(), state.camera, this.maxTextureSide, this.limits.maxBytes, this.overview, box)
      : undefined;
    const previous = this.overview;
    if (previous && previous !== overview) {
      if (previous !== overview?.fallback) this.retireSupplied(previous);
      if (previous.fallback && previous.fallback !== overview && previous.fallback !== overview?.fallback) {
        this.retireSupplied(previous.fallback);
      }
    }
    this.overview = overview;
    // A supplied image lives in the ordinary LRU. Mosaic inputs need pinning
    // only until their premultiplied render target has been assembled.
    const inputs = overview?.image?.format === "overview" ? undefined : overview?.ids;
    if (inputs) for (const id of inputs) wanted.add(id);
    if (
      wanted.size !== this.wanted.size ||
      [...wanted].some((id) => !this.wanted.has(id))
    ) {
      this.wanted = wanted;
      this.blocked.clear();
    }
    // Retire offscreen work before uploading. A late completion must not
    // displace a visible detail tile and leave it blocked by the cache budget.
    for (const [id, request] of this.pending) {
      if (!visible.has(id) && !inputs?.has(id)) this.cancel(id, request);
    }
    const pinned = inputs && overview && !overview.tiles.some(({ id }) => this.missing.has(id) || this.blocked.has(id))
      ? inputs : undefined;
    this.consume(visible, pinned);

    gl.clearColor(0, 0, 0, 0);
    gl.enable(gl.BLEND);
    if (overview && !overview.image && pinned) this.loadOverview(overview, state.camera);
    const coverage = overview?.image ? overview : overview?.fallback;
    gl.bindFramebuffer(gl.FRAMEBUFFER, null);
    gl.viewport(0, 0, width, height);
    gl.clear(gl.COLOR_BUFFER_BIT);
    let deferredLayer = false;
    for (const { layer, tiles, parents, unplanned } of plans) {
      const slide = layer === base ? activeSlide : undefined;
      const fallback = coverage?.layer.id === layer.id ? coverage.image : undefined;
      const wait = !slide ? activeSlide && !activeSlide.shown :
        !slide.shown && !fallback &&
        (unplanned.length > 0 || tiles.some(({ id }) => visible.has(id) && !this.tiles.has(id))) &&
        (overview
          ? overview.layer.id === layer.id && !overview.tiles.some(({ id }) => this.unavailable(id))
          : (cold || slide.fit) && this.waitForFit(
            slide, layer, plans, visible, state.camera, box ?? { pixelWidth: width, pixelHeight: height, dpr },
          ));
      if (slide?.fit && (!wait || overview)) {
        this.stopFitTimer();
        slide.fit = undefined;
      }
      if (wait && !slide) deferredLayer = true;
      this.blend(layer.blend === "additive");
      let paletteUploaded = false;
      const draw = (id: string, box: WorldBounds, parent = false) => {
        const tile = this.tiles.get(id);
        if (!tile || !nonempty(box)) return false;
        if (!inFrame(box)) return true;
        if (slide) {
          slide.shown = true;
          if (parent) this.usingPreview = true;
        }
        if (!paletteUploaded && (tile.format === "R8UInt" || tile.format === "R16Label")) {
          this.uploadPalette(layer);
          paletteUploaded = true;
        }
        this.tiles.delete(id);
        this.tiles.set(id, tile);
        this.drawTile(tile, box, layer, state.camera, w, h, dpr);
        return true;
      };
      const fill = !wait && fallback ? (box: WorldBounds) => {
        if (!inFrame(box)) return;
        this.drawTile(fallback, box, layer, state.camera, w, h, dpr);
        if (slide) {
          slide.shown = true;
          this.usingPreview = true;
        }
      } : undefined;
      if (fill) for (const part of unplanned) fill(part);
      for (const { key: tileKey, id, bounds: box } of tiles) {
        if (!visible.has(id)) continue;
        if (wait ? this.tiles.has(id) : draw(id, box)) continue;
        this.request(tileKey, layer, state.camera);
        if (!wait) visitParents(layer, box, parents, (parent, covering) =>
          draw(tileKeyId(layer.id, parent.level, parent.tx, parent.ty, z, t), covering, true), fill);
        if (fill && !this.unavailable(id)) continue;
        visitParents(layer, box, parents, (parent, part) => {
          if (!inFrame(part)) return true;
          const parentId = tileKeyId(layer.id, parent.level, parent.tx, parent.ty, z, t);
          if (this.missing.has(parentId) || this.blocked.has(parentId)) return false;
          this.request(key(layer, parent), layer, state.camera);
          return true;
        });
      }
    }
    if (deferredLayer && activeSlide?.shown) this.wake();
    if (activeSlide && !activeSlide.shown) {
      for (const [id, request] of this.pending) {
        if (request.key.layer === activeSlide.id && !this.retries.has(id)) {
          this.awaitingImage = true;
          break;
        }
      }
    }
    this.blend(false);
    if (positive(state.camera.zoom) && state.vectors.length) {
      this.drawOverlay(state, width, height, dpr);
      gl.useProgram(this.tileProgram("overlay").handle);
      this.quad(this.overlayTexture);
    }
    if (preview) this.drawVectors(state, w, h, preview);
    for (const request of this.pending.values()) {
      if (request.ready === undefined) continue;
      this.wake();
      break;
    }
    if (coverage && box && needsOverview(box, state.camera, coverage.plan.bounds.maxX, coverage.plan.bounds.maxY)) {
      return this.drawOverview(coverage, state.camera, box, backdrop);
    }
  }

  private loadOverview(overview: Overview, camera: Viewport2DCamera) {
    if (overview.tiles.some(({ id }) => this.missing.has(id) || this.blocked.has(id))) return;
    let complete = true;
    for (const { key, id } of overview.tiles) {
      if (this.tiles.has(id)) continue;
      this.request(key, overview.layer, camera, overview.ids);
      complete = false;
    }
    if (!complete) return;
    if ("url" in overview.plan) {
      overview.image = this.tiles.get(overview.tiles[0].id);
    } else {
      this.buildOverview(overview, camera, overview.plan);
      const { bounds, width, height } = overview.plan;
      overview.image = { format: "overview", texture: this.overviewTexture, bounds, width, height };
      overview.fallback = undefined;
      this.blocked.clear();
      this.wake();
    }
  }

  private drawOverview(
    overview: Overview,
    camera: Viewport2DCamera,
    box: OverviewBox,
    backdrop: ThemeRgba | null,
  ) {
    const gl = this.gl;
    const { width: w, height: h, pixelWidth, pixelHeight, offset, padding } = box;
    let layout = overview.layout;
    if (!layout || layout.box !== box) {
      const { bounds } = overview.plan;
      const fitted = fitBounds({ ...camera, rotationDeg: 0 }, bounds, w, h);
      layout = overview.layout = {
        box, bounds, camera: fitted,
        quad: textureQuad(bounds, fitted, w, h, 1),
      };
    }
    const x = pixelWidth - offset - w, y = pixelHeight - offset - h;
    gl.viewport(x, y, w, h);
    // Erase the slide under the entire widget, including its letterbox and
    // chrome. The browser may round fractional CSS edges differently from GL.
    gl.enable(gl.SCISSOR_TEST);
    gl.scissor(x - padding, y - padding, w + 2 * padding, h + 2 * padding);
    if (backdrop) gl.clearColor(backdrop.r / 255, backdrop.g / 255, backdrop.b / 255, 1);
    gl.clear(gl.COLOR_BUFFER_BIT);
    gl.disable(gl.SCISSOR_TEST);
    this.drawTile(overview.image!, layout.bounds, overview.layer, layout.camera, w, h, 1, layout);
    return layout;
  }

  private buildOverview(overview: Overview, camera: Viewport2DCamera, plan: OverviewPlan) {
    const gl = this.gl;
    const { layer, tiles } = overview;
    const { bounds, sourceWidth, sourceHeight, width, height } = plan;
    // Ceil-rounded source dimensions can have different fractional scales.
    // Map the whole layer onto the FBO, without a fit/letterbox margin.
    const fitted = { ...camera, centerX: sourceWidth / 2, centerY: sourceHeight / 2, zoom: 1, rotationDeg: 0 };
    const sx = sourceWidth / bounds.maxX, sy = sourceHeight / bounds.maxY;
    const framebuffer = required(gl.createFramebuffer());
    let source: WebGLTexture | null = null;
    try {
      gl.bindFramebuffer(gl.FRAMEBUFFER, framebuffer);
      if (sourceWidth !== width || sourceHeight !== height) source = required(gl.createTexture());
      this.allocateTarget(source ?? this.overviewTexture, sourceWidth, sourceHeight);
      gl.viewport(0, 0, sourceWidth, sourceHeight);
      gl.clear(gl.COLOR_BUFFER_BIT);
      this.blend(layer.blend === "additive");
      let paletteUploaded = false;
      for (const { id } of tiles) {
        const tile = this.tiles.get(id)!;
        if (!paletteUploaded && (tile.format === "R8UInt" || tile.format === "R16Label")) {
          this.uploadPalette(layer);
          paletteUploaded = true;
        }
        const area = {
          minX: tile.bounds.minX * sx, minY: tile.bounds.minY * sy,
          maxX: tile.bounds.maxX * sx, maxY: tile.bounds.maxY * sy,
        };
        this.drawTile({ ...tile, bounds: area }, area, layer, fitted, sourceWidth, sourceHeight, 1);
      }
      this.blend(false);
      if (source) {
        this.allocateTarget(this.overviewTexture, width, height);
        gl.viewport(0, 0, width, height);
        gl.clear(gl.COLOR_BUFFER_BIT);
        const program = this.tileProgram("overviewArea");
        gl.useProgram(program.handle);
        gl.uniform2i(program.uniform("outputSize"), width, height);
        this.quad(source);
      }
    } finally {
      gl.bindFramebuffer(gl.FRAMEBUFFER, null);
      gl.deleteFramebuffer(framebuffer);
      gl.deleteTexture(source);
    }
  }

  private blend(additive: boolean) {
    const gl = this.gl;
    gl.blendFuncSeparate(
      gl.ONE,
      additive ? gl.ONE : gl.ONE_MINUS_SRC_ALPHA,
      gl.ONE,
      additive ? gl.ONE : gl.ONE_MINUS_SRC_ALPHA,
    );
  }

  private mapTexture(
    program: TileProgram,
    source: Pick<CachedTile, "bounds" | "width" | "height">,
    camera: Viewport2DCamera,
    dpr: number,
    centerX: number,
    centerY: number,
    targetHeight: number,
  ) {
    // Subtract large world coordinates before narrowing to GPU floats.
    // A clipped parent still samples from its full, unclipped texture.
    const gl = this.gl;
    const { bounds, width, height } = source;
    const scale = camera.zoom * dpr;
    if (program.targetHeight !== targetHeight) {
      gl.uniform1f(program.uniform("targetHeight"), targetHeight);
      program.targetHeight = targetHeight;
    }
    gl.uniform4f(
      program.uniform("texelTransform"),
      (bounds.minX - camera.centerX) * scale + centerX,
      (bounds.minY - camera.centerY) * scale + centerY,
      width / ((bounds.maxX - bounds.minX) * scale),
      height / ((bounds.maxY - bounds.minY) * scale),
    );
  }

  private quad(texture: WebGLTexture, vertices: Float32Array = fullQuad) {
    const gl = this.gl;
    gl.activeTexture(gl.TEXTURE0);
    gl.bindTexture(gl.TEXTURE_2D, texture);
    gl.bindVertexArray(this.quadArray);
    gl.bindBuffer(gl.ARRAY_BUFFER, this.tileBuffer);
    gl.bufferData(gl.ARRAY_BUFFER, vertices, gl.STREAM_DRAW);
    gl.drawArrays(gl.TRIANGLE_STRIP, 0, 4);
  }

  private uploadPalette(layer: Viewport2DLayerSpec) {
    const gl = this.gl;
    const count = Math.min(layer.palette.length, 65536);
    let entry = this.palettes.get(layer.id);
    let dirty = !entry;
    if (entry && entry.ref !== layer.palette) {
      if (entry.count !== count) {
        dirty = true;
      } else {
        const data = entry.data;
        for (let i = 0; i < count; i++) {
          const c = layer.palette[i];
          const o = i * 4;
          if (
            data[o] !== c[0] || data[o + 1] !== c[1] ||
            data[o + 2] !== c[2] || data[o + 3] !== c[3]
          ) {
            dirty = true;
            break;
          }
        }
      }
    }
    gl.activeTexture(gl.TEXTURE1);
    if (!entry) {
      const texture = required(gl.createTexture());
      gl.bindTexture(gl.TEXTURE_2D, texture);
      textureParameters(gl, false);
      gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA8, 256, 256, 0, gl.RGBA, gl.UNSIGNED_BYTE, null);
      entry = { texture, data: new Uint8Array(65536 * 4), count: -1, ref: undefined };
      this.palettes.set(layer.id, entry);
      dirty = true;
    } else {
      gl.bindTexture(gl.TEXTURE_2D, entry.texture);
    }
    if (!dirty) {
      entry.ref = layer.palette;
      return;
    }
    entry.data.fill(0);
    for (let i = 0; i < count; i++) {
      entry.data.set(layer.palette[i], i * 4);
    }
    gl.texSubImage2D(
      gl.TEXTURE_2D,
      0,
      0,
      0,
      256,
      256,
      gl.RGBA,
      gl.UNSIGNED_BYTE,
      entry.data,
    );
    entry.count = count;
    entry.ref = layer.palette;
  }

  private drawTile(
    tile: CachedTile | Mosaic,
    box: WorldBounds,
    layer: Viewport2DLayerSpec,
    camera: Viewport2DCamera,
    w: number,
    h: number,
    dpr: number,
    overview?: Overview["layout"],
  ) {
    const gl = this.gl;
    const bounds = tile.bounds;
    const tw = bounds.maxX - bounds.minX, th = bounds.maxY - bounds.minY;
    const mapped = tile.format === "RGBA8" || tile.format === "overview";
    const rotated = camera.rotationDeg % 360 !== 0;
    const prog = this.tileProgram(tile.format);
    gl.useProgram(prog.handle);
    const { uniform } = prog;
    if (prog.rotated !== rotated) {
      gl.uniform1i(uniform("rotated"), Number(rotated));
      prog.rotated = rotated;
    }
    let vertices = overview?.quad;
    if (!rotated) {
      vertices ??= textureQuad(box, camera, w * dpr, h * dpr, dpr, mapped ? undefined : bounds, this.quadScratch);
      if (mapped) {
        const target = overview?.box;
        this.mapTexture(prog, tile, camera, dpr,
          target ? target.pixelWidth - target.offset - w / 2 : w * dpr / 2,
          target ? target.offset + h / 2 : h * dpr / 2,
          target?.pixelHeight ?? h * dpr);
      }
    } else {
      const angle = camera.rotationDeg % 360 * Math.PI / 180, scale = camera.zoom * dpr;
      gl.uniform4f(uniform("camera"), Math.cos(angle), Math.sin(angle), w * dpr / 2, h * dpr / 2);
      gl.uniform4f(uniform("clipBox"),
        (box.minX - camera.centerX) * scale, (box.minY - camera.centerY) * scale,
        (box.maxX - camera.centerX) * scale, (box.maxY - camera.centerY) * scale);
      const pad = 1 / scale;
      const writeVertex = (offset: number, wx: number, wy: number) => {
        const p = worldToView(camera, { x: wx, y: wy }, w, h);
        this.quadScratch[offset] = 2 * p.x / w - 1;
        this.quadScratch[offset + 1] = 1 - 2 * p.y / h;
        this.quadScratch[offset + 2] = (wx - bounds.minX) / tw;
        this.quadScratch[offset + 3] = (wy - bounds.minY) / th;
      };
      writeVertex(0, box.minX - pad, box.minY - pad);
      writeVertex(4, box.maxX + pad, box.minY - pad);
      writeVertex(8, box.minX - pad, box.maxY + pad);
      writeVertex(12, box.maxX + pad, box.maxY + pad);
      vertices = this.quadScratch;
    }
    if (tile.format === "overview") {
      this.quad(tile.texture, vertices);
      return;
    }
    const draw = (
      min: number,
      max: number,
      gamma: number,
      opacity: number,
      tint: readonly number[],
    ) => {
      gl.uniform4f(
        uniform("range"),
        min,
        max,
        positive(gamma) ? gamma : 1,
        clamp(opacity) * clamp(layer.opacity),
      );
      gl.uniform4fv(uniform("tint"), tint);
      this.quad(tile.texture, vertices);
    };
    const fillTint = (rgba: readonly [number, number, number, number]) => {
      this.tintScratch[0] = rgba[0] / 255;
      this.tintScratch[1] = rgba[1] / 255;
      this.tintScratch[2] = rgba[2] / 255;
      this.tintScratch[3] = rgba[3] / 255;
      return this.tintScratch;
    };
    if (tile.format === "R8UInt" || tile.format === "R16Label") {
      gl.uniform1i(uniform("palette"), 1);
      const { layer: tileLayer, level, tx, ty, z: tz, t: tt } = tile.key;
      for (let index = 0; index < labelOffsets.length; index++) {
        const [dx, dy] = labelOffsets[index];
        const neighbor = this.tiles.get(tileKeyId(tileLayer, level, tx + dx, ty + dy, tz, tt));
        const available = neighbor?.format === "R8UInt" || neighbor?.format === "R16Label";
        const unit = index + 2;
        gl.activeTexture(gl.TEXTURE0 + unit);
        gl.bindTexture(gl.TEXTURE_2D, available ? neighbor.texture : tile.texture);
        gl.uniform1i(uniform(labelSides[index]), unit);
        this.borderScratch[index] = available ? 1 : 0;
      }
      gl.uniform4iv(uniform("borders"), this.borderScratch);
      const stroke = layer.channels[0] ? fillTint(layer.channels[0].tint) : this.whiteTint;
      gl.uniform4fv(uniform("outline"), stroke);
      const radius = Math.max(0, layer.outlineWidthPx) / camera.zoom;
      gl.uniform2f(
        uniform("radius"),
        radius * tile.width / tw,
        radius * tile.height / th,
      );
      draw(0, 1, 1, 1, this.whiteTint);
    } else if (!layer.channels.length) {
      draw(0, tile.format === "R16UInt" ? 65535 : 1, 1, 1, this.whiteTint);
    } else {
      for (const channel of layer.channels) {
        if (!channel.visible || !positive(channel.opacity)) continue;
        draw(
          channel.minVal,
          channel.maxVal,
          channel.gamma,
          channel.opacity,
          fillTint(channel.tint),
        );
      }
    }
  }

  private allocateTarget(texture: WebGLTexture, width: number, height: number) {
    const gl = this.gl;
    gl.activeTexture(gl.TEXTURE0);
    gl.bindTexture(gl.TEXTURE_2D, texture);
    textureParameters(gl, true);
    gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA8, width, height, 0, gl.RGBA, gl.UNSIGNED_BYTE, null);
    gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, texture, 0);
  }

  private drawOverlay(
    state: Viewport2DState,
    width: number,
    height: number,
    dpr: number,
  ) {
    const gl = this.gl;
    const resized = width !== this.overlayWidth ||
      height !== this.overlayHeight;
    if (
      !resized && dpr === this.overlayDpr && this.overlayState &&
      sameOverlay(state, this.overlayState)
    ) return;
    gl.bindFramebuffer(gl.FRAMEBUFFER, this.overlayFramebuffer);
    if (resized) this.allocateTarget(this.overlayTexture, width, height);
    gl.clear(gl.COLOR_BUFFER_BIT);
    this.drawVectors(state, width / dpr, height / dpr);
    gl.bindFramebuffer(gl.FRAMEBUFFER, null);
    this.overlayWidth = width;
    this.overlayHeight = height;
    this.overlayDpr = dpr;
    this.overlayState = state;
  }

  private drawVectors(
    state: Viewport2DState,
    w: number,
    h: number,
    preview?: Viewport2DGeometry,
  ) {
    const gl = this.gl;
    const mesh = vectorMesh(state, w, h, preview);
    gl.useProgram(this.vectorProgram);
    gl.bindBuffer(gl.ARRAY_BUFFER, this.vectorBuffer);
    gl.bufferData(gl.ARRAY_BUFFER, mesh.vertices, gl.STREAM_DRAW);
    gl.bindBuffer(gl.ARRAY_BUFFER, this.markerBuffer);
    gl.bufferData(gl.ARRAY_BUFFER, mesh.markers, gl.STREAM_DRAW);
    if (this.markerUniform === undefined) {
      this.markerUniform = gl.getUniformLocation(this.vectorProgram, "markers");
    }
    const markers = this.markerUniform;
    for (const draw of mesh.draws) {
      gl.uniform1i(markers, Number(draw.markers));
      if (draw.markers) {
        gl.bindVertexArray(this.markerArray);
        gl.bindBuffer(gl.ARRAY_BUFFER, this.markerBuffer);
        const base = draw.first * 36;
        gl.vertexAttribPointer(0, 2, gl.FLOAT, false, 36, base);
        gl.vertexAttribPointer(1, 4, gl.FLOAT, false, 36, base + 8);
        gl.vertexAttribPointer(2, 2, gl.FLOAT, false, 36, base + 24);
        gl.vertexAttribPointer(3, 1, gl.FLOAT, false, 36, base + 32);
        gl.drawArraysInstanced(gl.TRIANGLES, 0, 6, draw.count);
      } else {
        gl.bindVertexArray(this.vectorArray);
        gl.drawArrays(gl.TRIANGLES, draw.first, draw.count);
      }
    }
  }

  dispose() {
    this.disposed = true;
    this.invalidateAll();
    const gl = this.gl;
    gl.deleteFramebuffer(this.overlayFramebuffer ?? null);
    for (const texture of [this.overlayTexture, this.overviewTexture]) {
      gl.deleteTexture(texture);
    }
    for (const pal of this.palettes.values()) {
      gl.deleteTexture(pal.texture);
    }
    this.palettes.clear();
    for (
      const buffer of [this.tileBuffer, this.vectorBuffer, this.markerBuffer]
    ) gl.deleteBuffer(buffer);
    for (const vao of [this.quadArray, this.vectorArray, this.markerArray]) {
      gl.deleteVertexArray(vao);
    }
    gl.deleteProgram(this.vectorProgram);
    for (const compiled of this.programs.values()) gl.deleteProgram(compiled.handle);
  }
}
