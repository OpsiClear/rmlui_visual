import type {
  Viewport2DCamera,
  Viewport2DLayerSpec,
} from "../../workbench/types.ts";
import type { TileCoord } from "./pyramidPlan.ts";

export const elementSizes = {
  RGBA8: 4,
  R8: 1,
  R16UInt: 2,
  R32F: 4,
  R8UInt: 1,
  R16Label: 2,
} as const;
export type TileFormat = keyof typeof elementSizes;

export interface TilePixels {
  width: number;
  height: number;
  format: TileFormat;
  revision: number;
  pixels: Uint8Array | Uint16Array | Float32Array;
}

export type TileFilter = (tile: Pick<TilePixels, "format" | "width" | "height"> & { stride?: number }) => boolean;

interface TileMetadata extends Omit<TilePixels, "pixels"> {
  row: number;
  stride: number;
}

function tileMetadata(headers: Headers): TileMetadata {
  const format = headers.get("X-Tile-Format") as TileFormat;
  const width = Number(headers.get("X-Tile-Width")),
    height = Number(headers.get("X-Tile-Height"));
  const revision = Number(headers.get("X-Tile-Revision"));
  if (
    !Object.hasOwn(elementSizes, format) ||
    ![width, height].every((n) => Number.isSafeInteger(n) && n > 0) ||
    !Number.isSafeInteger(revision) || revision < 0
  ) throw new Error("Invalid tile metadata");
  const row = width * elementSizes[format];
  const stride = Number(headers.get("X-Tile-Stride-Bytes")) || row;
  if (
    !Number.isSafeInteger(row) ||
    !Number.isSafeInteger(stride) ||
    stride < row ||
    !Number.isSafeInteger(row * height) ||
    !Number.isSafeInteger(stride * height)
  ) throw new Error("Invalid tile stride or payload");
  return { format, width, height, revision, row, stride };
}

function unpackTile(metadata: TileMetadata, bytes: ArrayBuffer): TilePixels {
  const { format, width, height, revision, row, stride } = metadata;
  if (bytes.byteLength < stride * (height - 1) + row) throw new Error("Invalid tile stride or payload");
  let packed = bytes;
  if (stride !== row || bytes.byteLength !== row * height) {
    const src = new Uint8Array(bytes), dst = new Uint8Array(row * height);
    for (let y = 0; y < height; y++) {
      dst.set(src.subarray(y * stride, y * stride + row), y * row);
    }
    packed = dst.buffer;
  }
  const pixels = format === "R32F"
    ? new Float32Array(packed)
    : format === "R16UInt" || format === "R16Label"
    ? new Uint16Array(packed)
    : new Uint8Array(packed);
  return { width, height, format, revision, pixels };
}

export function decodeTile(headers: Headers, bytes: ArrayBuffer): TilePixels {
  return unpackTile(tileMetadata(headers), bytes);
}

// Preview dimensions are supplied by the host, not by the tile grid. Enforce
// the accepted byte bound even for a chunked or compressed response.
async function previewBytes(response: Response, metadata: TileMetadata, accept: TileFilter) {
  const { row, stride, height } = metadata;
  const limit = stride * height, length = Number(response.headers.get("Content-Length"));
  if (!accept(metadata) || length > limit) {
    await response.body?.cancel();
    return null;
  }
  if (!response.body) {
    const buffer = await response.arrayBuffer();
    return buffer.byteLength <= limit ? buffer : null;
  }
  if (length > 0 && !response.headers.has("Content-Encoding")) {
    const buffer = await response.arrayBuffer();
    return buffer.byteLength <= limit ? buffer : null;
  }
  const reader = response.body.getReader();
  const data = new Uint8Array(limit);
  let offset = 0;
  for (;;) {
    const { done, value } = await reader.read();
    if (done) return offset >= stride * (height - 1) + row ? data.buffer : null;
    if (offset + value.length > limit) {
      await reader.cancel();
      return null;
    }
    data.set(value, offset);
    offset += value.length;
  }
}

export class TileHttpSource {
  private readonly base: URL;
  private readonly token: string | null;
  private readonly cache = new Map<
    string,
    { tile: TilePixels; etag: string }
  >();
  private bytes = 0;

  constructor(
    server: string,
    private readonly fetchTile = fetch,
    private readonly maxBytes = 32 * 1024 * 1024,
  ) {
    this.base = new URL(
      server,
      globalThis.location?.href ?? "http://localhost",
    );
    if (this.base.protocol === "ws:") this.base.protocol = "http:";
    if (this.base.protocol === "wss:") this.base.protocol = "https:";
    if (this.base.protocol !== "https:" && this.base.protocol !== "http:") {
      throw new Error("Invalid tile server");
    }
    this.token = this.base.searchParams.get("token");
  }

  async get(
    layer: Viewport2DLayerSpec,
    coord: TileCoord,
    camera: Viewport2DCamera,
    signal: AbortSignal,
    accept?: TileFilter,
  ) {
    if (!layer.tileUrlTemplate) return null;
    const variables: Record<string, number | string> = {
      level: coord.level,
      x: coord.tx,
      y: coord.ty,
      z: camera.planeZ,
      t: camera.planeT,
      rev: layer.revision,
      revision: layer.revision,
      layerId: layer.id,
    };
    const path = layer.tileUrlTemplate.replace(
      /\{(\w+)\}/g,
      (match, name: string) =>
        Object.hasOwn(variables, name)
          ? encodeURIComponent(variables[name])
          : match,
    );
    const url = new URL(path, this.base.origin);
    if (url.origin !== this.base.origin) {
      throw new Error("Tile URL must use the session origin");
    }
    url.searchParams.set("z", String(camera.planeZ));
    url.searchParams.set("t", String(camera.planeT));
    url.searchParams.delete("rev");
    const key = url.href;
    url.searchParams.set("rev", String(layer.revision));
    const cached = this.cache.get(key);
    if (cached) {
      this.cache.delete(key);
      this.cache.set(key, cached);
    }
    const headers = new Headers();
    if (this.token) headers.set("Authorization", `Bearer ${this.token}`);
    if (cached) headers.set("If-None-Match", cached.etag);
    // Browser fetch must not receive the tile source as its Window receiver.
    const { fetchTile } = this;
    const response = await fetchTile(url, {
      headers,
      signal,
      redirect: "error",
      cache: "no-store",
    });
    if (response.status === 304 && cached) {
      if (accept && !accept(cached.tile)) return null;
      const headerRev = response.headers.get("X-Tile-Revision")?.trim();
      const parsedRev = headerRev ? Number(headerRev) : NaN;
      const revision = Number.isSafeInteger(parsedRev) && parsedRev >= 0
        ? parsedRev
        : layer.revision;
      if (cached.tile.revision !== revision) {
        cached.tile = { ...cached.tile, revision };
      }
      return cached.tile;
    }
    if (response.status === 404 || response.status === 204) return null;
    if (!response.ok) {
      throw new Error(`Tile request failed (${response.status})`);
    }
    const metadata = tileMetadata(response.headers);
    const bytes = accept ? await previewBytes(response, metadata, accept) : await response.arrayBuffer();
    if (!bytes) return null;
    const tile = unpackTile(metadata, bytes);
    const etag = response.headers.get("ETag");
    if (etag && !signal.aborted && tile.pixels.byteLength <= this.maxBytes) {
      const previous = this.cache.get(key);
      this.bytes -= previous?.tile.pixels.byteLength ?? 0;
      this.cache.delete(key);
      this.cache.set(key, { tile, etag });
      this.bytes += tile.pixels.byteLength;
      for (const [oldKey, entry] of this.cache) {
        if (this.bytes <= this.maxBytes) break;
        this.bytes -= entry.tile.pixels.byteLength;
        this.cache.delete(oldKey);
      }
    }
    return tile;
  }
}
