import type {
  Viewport2DCamera,
  Viewport2DLayerSpec,
} from "../../workbench/types.ts";
import type { TileCoord } from "./pyramidPlan.ts";

const elementSizes = {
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

export function decodeTile(headers: Headers, bytes: ArrayBuffer): TilePixels {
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
    !Number.isSafeInteger(stride) || stride < row ||
    bytes.byteLength < stride * (height - 1) + row
  ) {
    throw new Error("Invalid tile stride or payload");
  }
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
    const response = await this.fetchTile(url, {
      headers,
      signal,
      redirect: "error",
      cache: "no-store",
    });
    if (response.status === 304 && cached) {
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
    const tile = decodeTile(response.headers, await response.arrayBuffer());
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
