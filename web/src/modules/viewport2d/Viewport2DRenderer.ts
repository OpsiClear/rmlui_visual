import type {
  PendingViewport2DInvalidation,
  Rgba8,
  Viewport2DCamera,
  Viewport2DGeometry,
  Viewport2DLayerSpec,
  Viewport2DState,
} from "../../workbench/types.ts";
import {
  intersect,
  nonempty,
  parentLevels,
  planPyramidTiles,
  tileBounds,
  type TileCoord,
  visitParents,
} from "./pyramidPlan.ts";
import {
  type TileFormat,
  TileHttpSource,
  type TilePixels,
} from "./tileHttp.ts";
import { sameOverlay, vectorMesh } from "./vectorOverlay.ts";
import { positive, type WorldBounds, worldToView } from "./viewport2dCamera.ts";
import {
  type Sampling,
  tileFragmentShader,
  tileVertexShader,
  vectorFragmentShader,
  vectorVertexShader,
} from "./viewport2dShaders.ts";

interface TileKey extends TileCoord {
  layer: string;
  z: number;
  t: number;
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

interface Request {
  key: TileKey;
  controller: AbortController;
  ready?: TilePixels | null;
}

const keyOf = (key: TileKey) =>
  JSON.stringify([key.layer, key.level, key.tx, key.ty, key.z, key.t]);
const clamp = (n: number) => n > 0 ? Math.min(1, n) : 0;

function required<T>(value: T | null): T {
  if (value === null) throw new Error("WebGL2 resource allocation failed");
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
            gl.getShaderInfoLog(shader) ?? "Shader compile failed",
          );
        }
        gl.attachShader(out, shader);
      } finally {
        gl.deleteShader(shader);
      }
    }
    gl.linkProgram(out);
    if (!gl.getProgramParameter(out, gl.LINK_STATUS)) {
      throw new Error(gl.getProgramInfoLog(out) ?? "Shader link failed");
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
  private readonly retries = new Map<string, { attempt: number; at: number; timer: number }>();
  private readonly programs = new Map<Sampling, WebGLProgram>();
  private readonly vectorProgram: WebGLProgram;
  private readonly tileBuffer: WebGLBuffer;
  private readonly quadArray: WebGLVertexArrayObject;
  private readonly vectorBuffer: WebGLBuffer;
  private readonly vectorArray: WebGLVertexArrayObject;
  private readonly markerBuffer: WebGLBuffer;
  private readonly markerArray: WebGLVertexArrayObject;
  private readonly overlayTexture: WebGLTexture;
  private readonly overlayFramebuffer: WebGLFramebuffer;
  private readonly palette: WebGLTexture;
  private readonly paletteData = new Uint8Array(65536 * 4);
  private readonly maxTextureSide: number;
  private uploadedPalette?: Rgba8[];
  private overlayState?: Viewport2DState;
  private overlayWidth = 0;
  private overlayHeight = 0;
  private overlayDpr = 0;
  private gpuBytes = 0;
  private disposed = false;
  private viewId?: string;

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
    if (!gl) throw new Error("WebGL2 is unavailable");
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
      this.palette = required(gl.createTexture());
      gl.bindTexture(gl.TEXTURE_2D, this.palette);
      textureParameters(gl, false);
      gl.texImage2D(
        gl.TEXTURE_2D,
        0,
        gl.RGBA8,
        256,
        256,
        0,
        gl.RGBA,
        gl.UNSIGNED_BYTE,
        null,
      );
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
      compiled = program(
        this.gl,
        tileVertexShader,
        tileFragmentShader(sampling),
      );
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
    for (const [id, entry] of this.tiles) {
      if (entry.key.layer === layerId &&
          (!rects || rects.some((rect) => nonempty(intersect(rect, entry.bounds))))) {
        this.drop(id, entry);
      }
    }
    for (const [id, request] of this.pending) {
      if (request.key.layer === layerId) {
        this.pending.delete(id);
        request.controller.abort();
      }
    }
    for (const id of this.missing) {
      if (JSON.parse(id)[0] === layerId) this.missing.delete(id);
    }
    for (const id of this.retries.keys()) {
      if (JSON.parse(id)[0] === layerId) this.clearRetry(id);
    }
  }

  private clearRetry(id: string) {
    const retry = this.retries.get(id);
    if (retry) clearTimeout(retry.timer);
    this.retries.delete(id);
  }

  invalidateAll() {
    for (const [id, entry] of this.tiles) this.drop(id, entry);
    for (const request of this.pending.values()) request.controller.abort();
    this.pending.clear();
    for (const id of this.retries.keys()) this.clearRetry(id);
    this.revisions.clear();
    this.missing.clear();
    this.blocked.clear();
    this.wanted.clear();
    this.overlayState = undefined;
    this.uploadedPalette = undefined;
  }

  private retry(id: string) {
    const attempt = Math.min((this.retries.get(id)?.attempt ?? 0) + 1, 7);
    this.clearRetry(id);
    const delay = 100 * 2 ** (attempt - 1);
    const timer = setTimeout(() => this.wake(), delay);
    this.retries.set(id, { attempt, at: performance.now() + delay, timer });
    if (this.retries.size > 4096) this.clearRetry(this.retries.keys().next().value!);
  }

  private request(
    key: TileKey,
    layer: Viewport2DLayerSpec,
    camera: Viewport2DCamera,
  ) {
    const id = keyOf(key);
    if (
      this.pending.size >= this.limits.maxPending || this.pending.has(id) ||
      this.tiles.has(id) || this.missing.has(id) || this.blocked.has(id) ||
      (this.retries.get(id)?.at ?? 0) > performance.now()
    ) return;
    const controller = new AbortController();
    const entry: Request = { key, controller };
    this.pending.set(id, entry);
    this.source.get(layer, key, camera, controller.signal).then((tile) => {
      if (this.pending.get(id) !== entry) return;
      if (tile?.revision && tile.revision !== layer.revision) {
        throw new Error("Tile revision changed");
      }
      this.clearRetry(id);
      entry.ready = tile;
      this.wake();
    }).catch(() => {
      if (this.pending.get(id) !== entry) return;
      this.pending.delete(id);
      this.retry(id);
      this.wake();
    });
  }

  private evict(visible: Set<string>, incoming: number) {
    while (this.gpuBytes + incoming > this.limits.maxBytes && this.tiles.size) {
      const victim = [...this.tiles].find(([id]) => !visible.has(id)) ??
        this.tiles.entries().next().value!;
      if (visible.has(victim[0])) this.blocked.add(victim[0]);
      this.drop(...victim);
    }
  }

  private consume(
    visible: Set<string>,
    layers: Map<string, Viewport2DLayerSpec>,
  ) {
    let uploaded = 0;
    for (const [id, request] of this.pending) {
      const { ready, key } = request;
      if (ready === undefined) continue;
      const layer = layers.get(key.layer);
      if (
        ready && layer && !request.controller.signal.aborted &&
        ready.pixels.byteLength <= this.limits.maxBytes &&
        ready.width <= this.maxTextureSide &&
        ready.height <= this.maxTextureSide
      ) {
        if (uploaded >= this.limits.maxUploads) continue;
        const bytes = ready.pixels.byteLength;
        this.evict(visible, bytes);
        this.tiles.set(id, {
          texture: uploadTile(this.gl, ready),
          width: ready.width,
          height: ready.height,
          format: ready.format,
          bytes,
          key,
          bounds: tileBounds(layer, key),
        });
        this.gpuBytes += bytes;
        uploaded++;
      } else if (ready === null && !request.controller.signal.aborted) {
        this.missing.add(id);
        if (this.missing.size > 4096) {
          this.missing.delete(this.missing.values().next().value!);
        }
      } else if (ready) {
        this.blocked.add(id);
      }
      this.pending.delete(id);
    }
  }

  render(
    state: Viewport2DState,
    invalidations: Record<string, PendingViewport2DInvalidation>,
    width: number,
    height: number,
    dpr: number,
    preview?: Viewport2DGeometry,
  ) {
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
      }
    }

    const visible = new Set<string>();
    const wanted = new Set<string>();
    const key = (layer: Viewport2DLayerSpec, coord: TileCoord): TileKey => ({
      ...coord,
      layer: layer.id,
      z: state.camera.planeZ,
      t: state.camera.planeT,
    });
    const plans = [...layers.values()].flatMap((layer) => {
      if (
        layer.kind === "vector" || !layer.tileUrlTemplate ||
        !positive(layer.opacity)
      ) return [];
      const tiles = planPyramidTiles(state.camera, layer, w, h, dpr);
      if (!tiles.length) return [];
      const parents = parentLevels(layer, tiles[0].level);
      for (const coord of tiles) {
        const id = keyOf(key(layer, coord));
        visible.add(id);
        wanted.add(id);
        if (this.tiles.has(id)) continue;
        const bounds = tileBounds(layer, coord);
        visitParents(layer, bounds, parents, (coord) => {
          const parent = keyOf(key(layer, coord));
          if (!this.tiles.has(parent)) return false;
          visible.add(parent);
          return true;
        });
      }
      return [{ layer, tiles, parents }];
    });
    if (
      wanted.size !== this.wanted.size ||
      [...wanted].some((id) => !this.wanted.has(id))
    ) {
      this.wanted = wanted;
      this.blocked.clear();
    }
    this.consume(visible, layers);

    gl.bindFramebuffer(gl.FRAMEBUFFER, null);
    gl.viewport(0, 0, width, height);
    gl.clearColor(0, 0, 0, 0);
    gl.clear(gl.COLOR_BUFFER_BIT);
    gl.enable(gl.BLEND);
    for (const { layer, tiles, parents } of plans) {
      this.blend(layer.blend === "additive");
      let paletteUploaded = false;
      const draw = (id: string, box: WorldBounds) => {
        const tile = this.tiles.get(id);
        if (!tile || !nonempty(box)) return false;
        if (!paletteUploaded && (tile.format === "R8UInt" || tile.format === "R16Label")) {
          this.uploadPalette(layer);
          paletteUploaded = true;
        }
        this.tiles.delete(id);
        this.tiles.set(id, tile);
        this.drawTile(tile, box, layer, state.camera, w, h);
        return true;
      };
      for (const coord of tiles) {
        const tileKey = key(layer, coord), id = keyOf(tileKey);
        const box = tileBounds(layer, coord);
        if (draw(id, box)) continue;
        this.request(tileKey, layer, state.camera);
        visitParents(layer, box, parents, (parent, covering) =>
          draw(keyOf(key(layer, parent)), covering));
        visitParents(layer, box, parents, (parent) => {
          const parentKey = key(layer, parent), parentId = keyOf(parentKey);
          if (this.missing.has(parentId) || this.blocked.has(parentId)) return false;
          this.request(parentKey, layer, state.camera);
          return true;
        });
      }
    }
    this.blend(false);
    if (positive(state.camera.zoom) && state.vectors.length) {
      this.drawOverlay(state, width, height, dpr);
      this.quad("overlay", this.overlayTexture, [
        -1,
        1,
        0,
        1,
        1,
        1,
        1,
        1,
        -1,
        -1,
        0,
        0,
        1,
        -1,
        1,
        0,
      ]);
    }
    if (preview) this.drawVectors(state, w, h, preview);
    if (
      this.limits.maxUploads > 0 &&
      [...this.pending.values()].some((request) => request.ready !== undefined)
    ) this.wake();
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

  private quad(sampling: Sampling, texture: WebGLTexture, vertices: number[]) {
    const gl = this.gl;
    gl.useProgram(this.tileProgram(sampling));
    gl.activeTexture(gl.TEXTURE0);
    gl.bindTexture(gl.TEXTURE_2D, texture);
    gl.bindVertexArray(this.quadArray);
    gl.bindBuffer(gl.ARRAY_BUFFER, this.tileBuffer);
    gl.bufferData(gl.ARRAY_BUFFER, new Float32Array(vertices), gl.STREAM_DRAW);
    gl.drawArrays(gl.TRIANGLE_STRIP, 0, 4);
  }

  private uploadPalette(layer: Viewport2DLayerSpec) {
    const gl = this.gl;
    gl.activeTexture(gl.TEXTURE1);
    gl.bindTexture(gl.TEXTURE_2D, this.palette);
    if (samePalette(this.uploadedPalette, layer.palette)) return;
    this.paletteData.fill(0);
    for (let i = 0; i < Math.min(layer.palette.length, 65536); i++) {
      this.paletteData.set(layer.palette[i], i * 4);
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
      this.paletteData,
    );
    this.uploadedPalette = layer.palette.map((c) => [c[0], c[1], c[2], c[3]]);
  }

  private drawTile(
    tile: CachedTile,
    box: WorldBounds,
    layer: Viewport2DLayerSpec,
    camera: Viewport2DCamera,
    w: number,
    h: number,
  ) {
    const gl = this.gl;
    const bounds = tile.bounds;
    const tw = bounds.maxX - bounds.minX, th = bounds.maxY - bounds.minY;
    const project = (x: number, y: number) => {
      const p = worldToView(camera, { x, y }, w, h);
      return [
        2 * p.x / w - 1,
        1 - 2 * p.y / h,
        (x - bounds.minX) / tw,
        (y - bounds.minY) / th,
      ];
    };
    const vertices = [
      ...project(box.minX, box.minY),
      ...project(box.maxX, box.minY),
      ...project(box.minX, box.maxY),
      ...project(box.maxX, box.maxY),
    ];
    const prog = this.tileProgram(tile.format);
    gl.useProgram(prog);
    const uniform = (name: string) => gl.getUniformLocation(prog, name);
    const draw = (
      min: number,
      max: number,
      gamma: number,
      opacity: number,
      tint: number[],
    ) => {
      gl.uniform4f(
        uniform("range"),
        min,
        max,
        positive(gamma) ? gamma : 1,
        clamp(opacity) * clamp(layer.opacity),
      );
      gl.uniform4fv(uniform("tint"), tint);
      this.quad(tile.format, tile.texture, vertices);
    };
    if (tile.format === "R8UInt" || tile.format === "R16Label") {
      gl.uniform1i(uniform("palette"), 1);
      const offsets = [[-1, 0], [1, 0], [0, -1], [0, 1]];
      const borders = ["west", "east", "north", "south"].map((side, index) => {
        const [dx, dy] = offsets[index];
        const { tx, ty } = tile.key;
        const neighbor = this.tiles.get(keyOf({ ...tile.key, tx: tx + dx, ty: ty + dy }));
        const available = neighbor?.format === "R8UInt" || neighbor?.format === "R16Label";
        const unit = index + 2;
        gl.activeTexture(gl.TEXTURE0 + unit);
        gl.bindTexture(gl.TEXTURE_2D, available ? neighbor.texture : tile.texture);
        gl.uniform1i(uniform(side), unit);
        return Number(available);
      });
      gl.uniform4iv(uniform("borders"), borders);
      const stroke = layer.channels[0]?.tint.map((value) => value / 255) ??
        [1, 1, 1, 1];
      gl.uniform4fv(uniform("outline"), stroke);
      const radius = Math.max(0, layer.outlineWidthPx) / camera.zoom;
      gl.uniform2f(
        uniform("radius"),
        radius * tile.width / tw,
        radius * tile.height / th,
      );
      draw(0, 1, 1, 1, [1, 1, 1, 1]);
    } else if (!layer.channels.length) {
      draw(0, tile.format === "R16UInt" ? 65535 : 1, 1, 1, [1, 1, 1, 1]);
    } else {
      for (const channel of layer.channels) {
        if (!channel.visible || !positive(channel.opacity)) continue;
        draw(
          channel.minVal,
          channel.maxVal,
          channel.gamma,
          channel.opacity,
          channel.tint.map((value) => value / 255),
        );
      }
    }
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
    if (resized) {
      gl.activeTexture(gl.TEXTURE0);
      gl.bindTexture(gl.TEXTURE_2D, this.overlayTexture);
      textureParameters(gl, true);
      gl.texImage2D(
        gl.TEXTURE_2D,
        0,
        gl.RGBA8,
        width,
        height,
        0,
        gl.RGBA,
        gl.UNSIGNED_BYTE,
        null,
      );
      gl.framebufferTexture2D(
        gl.FRAMEBUFFER,
        gl.COLOR_ATTACHMENT0,
        gl.TEXTURE_2D,
        this.overlayTexture,
        0,
      );
    }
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
    const markers = gl.getUniformLocation(this.vectorProgram, "markers");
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
    for (const texture of [this.palette, this.overlayTexture]) {
      gl.deleteTexture(texture);
    }
    for (
      const buffer of [this.tileBuffer, this.vectorBuffer, this.markerBuffer]
    ) gl.deleteBuffer(buffer);
    for (const vao of [this.quadArray, this.vectorArray, this.markerArray]) {
      gl.deleteVertexArray(vao);
    }
    for (const compiled of [this.vectorProgram, ...this.programs.values()]) {
      gl.deleteProgram(compiled);
    }
  }
}
