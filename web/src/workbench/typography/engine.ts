/// <reference lib="dom" />

export interface TextOptions {
  px: number;
  weight: number;
  width: number;
  mode: 0 | 1 | 2 | 3;
  spacing: number;
  color: number; // 0xRRGGBBAA
  opacity?: number; // Vertex opacity, applied before sampling the glyph atlas.
  background?: number; // Reference color for rounding.
  solid?: boolean; // The ink sits entirely on this opaque surface.
  inset?: boolean;
}

type TextStyle = Pick<TextOptions, "px" | "weight" | "spacing">;

export interface TextLine {
  width: number;
  left: number; // Ink origin relative to the advance box.
  top: number;
  ascent: number;
  descent: number;
  height: number;
  consumed: number; // UTF-16 units, suitable for text.slice(consumed)
  missing: boolean;
  image: ImageData | null;
}

export interface TextEngine {
  measure(text: string, style: TextStyle): number;
  render(text: string, options: TextOptions): TextLine;
  ready(): Promise<void>;
  onInvalidate(listener: () => void): () => void;
}

// wasm32 ABI of rmlui_visual/text_engine.h; pointers are linear-memory offsets.
export interface TextExports extends WebAssembly.Exports {
  memory: WebAssembly.Memory;
  _initialize(): void;
  malloc(bytes: number): number;
  free(ptr: number): void;
  rv_text_create(): number;
  rv_text_destroy(engine: number): void;
  rv_text_face(
    engine: number, data: number, length: number, weight: number, index: number,
  ): number;
  rv_text_size(engine: number, face: number, weight: number, px: number): number;
  rv_text_nominal(
    engine: number, face: number, weight: number, px: number, codepoint: number,
    out: number,
  ): number;
  rv_text_layout(
    engine: number, face: number, weight: number, px: number, utf8: number,
    length: number, width: number, mode: number, spacing: number,
  ): number;
  rv_text_raster(engine: number, face: number, id: number, px: number): number;
  rv_text_paint(
    engine: number, line: number, px: number, rgba: number, width: number,
    height: number, x: number, baseline: number, color: number,
  ): number;
}

export async function instantiateTextEngine(
  source: Uint8Array<ArrayBuffer> | Response,
): Promise<TextExports> {
  const { instance } = source instanceof Uint8Array
    ? await WebAssembly.instantiate(source, {})
    : source.headers.get("content-type") === "application/wasm"
    ? await WebAssembly.instantiateStreaming(source, {})
    : await WebAssembly.instantiate(await source.arrayBuffer(), {});
  const api = instance.exports as TextExports;
  api._initialize();
  return api;
}

async function asset(url: URL): Promise<Response> {
  const response = await fetch(url, { mode: "same-origin" });
  if (!response.ok) {
    throw new Error(`Cannot load ${url.pathname}: HTTP ${response.status}`);
  }
  return response;
}

async function font(url: URL): Promise<ArrayBuffer> {
  return (await asset(url)).arrayBuffer();
}

let singleton: Promise<TextEngine> | undefined;

export function loadTextEngine(): Promise<TextEngine> {
  return singleton ??= Promise.all([
    asset(new URL("./text_engine.wasm", import.meta.url)).then(instantiateTextEngine),
    font(new URL("../../../../examples/notes/resources/IBMPlexSans-Regular.ttf", import.meta.url)),
    font(new URL("../../../../examples/notes/resources/IBMPlexSans-Semibold.ttf", import.meta.url)),
  ]).then(([api, regular, semibold]) => new Engine(api, regular, semibold)).catch((err) => {
    singleton = undefined;
    throw err;
  });
}

const faceOrder = ["regular", "semibold", "cjk", "emoji"] as const;
type Face = typeof faceOrder[number];
type Fallback = "cjk" | "emoji";
const weight = { regular: 400, semibold: 600, cjk: 0, emoji: 0 };
const cacheLimit = 16 * 1024 * 1024;
const maxEntries = 2048;
const emoji = /\p{Emoji}/u;
const cjk = /[\p{scx=Han}\p{scx=Hangul}\p{scx=Katakana}\p{scx=Hiragana}\p{scx=Bopomofo}\u3000-\u303f\u31c0-\u33ff\ufe10-\ufe4f\uff00-\uffef]/u;

function hostFont(name: Fallback): URL | undefined {
  if (typeof document === "undefined") return;
  const url = document.querySelector<HTMLMetaElement>(
    `meta[name="rmlui-font-${name}"]`,
  )?.content.trim();
  return url ? new URL(url, document.baseURI) : undefined;
}

function utf16Length(bytes: Uint8Array, length: number): number {
  let units = 0;
  for (let i = 0; i < length; ++i) {
    const byte = bytes[i];
    if (byte < 0x80 || byte >= 0xc0) units += byte >= 0xf0 ? 2 : 1;
  }
  return units;
}

function cost(key: string, line: TextLine): number {
  return 2 * key.length + (line.image?.data.byteLength ?? 0);
}

// The retained renderer multiplies the atlas by the vertex color before
// blending. Its shader truncates the product to 12 fractional bits, then
// stores UNORM8. Inset text uses straight alpha and rounds only the sum.
function product(ink: number, coverage: number) {
  return Math.round(Math.floor(ink * coverage * 4096 / (255 * 255)) * 255 / 4096);
}

function composite(data: Uint8ClampedArray, offset: number, coverage: number, options: TextOptions) {
  // RmlUi truncates the premultiplied vertex channels independently. A CSS
  // opacity layer would instead scale the already antialiased text bitmap.
  const opacity = options.opacity;
  const alpha = opacity === undefined ? Math.round(coverage * (options.color & 255) / 255)
    : product(Math.trunc(255 * opacity), coverage);
  if (!alpha) return;
  const prior = data[offset + 3];
  // Software image blits truncate destination * (256 - alpha) / 256,
  // unlike the rounded UNORM product on the GPU. Finish covered pixels
  // here on flat surfaces; never fill the transparent gaps between glyphs.
  const total = options.solid ? 255 : alpha + Math.round(prior * (255 - alpha) / 255);
  for (let c = 0; c < 3; c++) {
    const shift = 24 - c * 8;
    const ink = (options.color >>> shift) & 255;
    const background = ((options.background ?? 0) >>> shift) & 255;
    const back = Math.round(data[offset + c] * prior / 255) + Math.round(background * (255 - prior) / 255);
    const pixel = options.inset ? Math.round((ink * alpha + back * (255 - alpha)) / 255)
      : (opacity === undefined ? product(ink, alpha) : product(Math.trunc(ink * opacity), coverage)) +
        Math.round(back * (255 - alpha) / 255);
    // Keep straight-alpha coverage over moving tracks, images and gradients.
    data[offset + c] = total === 255 ? pixel
      : Math.round((pixel - Math.round(background * (255 - total) / 255)) * 255 / total);
  }
  data[offset + 3] = total;
}

class Engine implements TextEngine {
  private handle: number;
  private readonly faces: Partial<Record<Face, { ptr: number; size: number }>> = {};
  private readonly sources = { cjk: hostFont("cjk"), emoji: hostFont("emoji") };
  private readonly requests: Promise<void>[] = [];
  private readonly listeners = new Set<() => void>();
  private readonly encoder = new TextEncoder();
  private readonly decoder = new TextDecoder();
  private scratch = 0;
  private capacity = 0;
  private current?: { key: string; ptr: number; line: TextLine };
  private readonly cache = new Map<string, TextLine>();
  private readonly palettes = new Map<string, Uint32Array>();
  private cachedBytes = 0;

  constructor(
    private readonly api: TextExports,
    regular: ArrayBuffer,
    semibold: ArrayBuffer,
  ) {
    this.handle = api.rv_text_create();
    if (!this.handle) throw new Error("Cannot initialize text engine");
    this.register("regular", regular);
    this.register("semibold", semibold);
  }

  private allocate(size: number): number {
    const ptr = this.api.malloc(size);
    if (!ptr) throw new Error("Text engine memory exhausted");
    return ptr;
  }

  private register(name: Face, bytes: ArrayBuffer) {
    // FreeType borrows the bytes. Reuse them in native fallback order even
    // when the emoji download finishes before the CJK face is requested.
    const api = this.api;
    const size = bytes.byteLength;
    const rebuild = name === "cjk" && this.faces.emoji !== undefined;
    const ptr = this.allocate(size);
    const handle = rebuild ? api.rv_text_create() : this.handle;
    if (!handle) {
      api.free(ptr);
      throw new Error("Cannot rebuild font fallback chain");
    }
    new Uint8Array(api.memory.buffer, ptr, size).set(new Uint8Array(bytes));
    this.faces[name] = { ptr, size };
    for (const role of faceOrder) {
      const face = this.faces[role];
      if (!face || (!rebuild && name !== role)) continue;
      if (!api.rv_text_face(handle, face.ptr, face.size, weight[role], 0)) {
        if (rebuild) api.rv_text_destroy(handle);
        api.free(ptr);
        delete this.faces[name];
        throw new Error(`Cannot register ${role} font`);
      }
    }
    if (rebuild) {
      api.rv_text_destroy(this.handle);
      this.handle = handle;
    }
  }

  private request(name: Fallback) {
    const url = this.sources[name];
    if (!url) return;
    this.sources[name] = undefined;
    const request = font(url).then((bytes) => {
      this.register(name, bytes);
      this.current = undefined;
      this.cache.clear();
      this.cachedBytes = 0;
      for (const invalidate of this.listeners) invalidate();
    });
    this.requests.push(request);
    request.catch((error) => console.error(`Cannot load ${name} font`, error));
  }

  async ready(): Promise<void> {
    for (const result of await Promise.allSettled(this.requests)) {
      if (result.status === "rejected") throw result.reason;
    }
  }

  onInvalidate(listener: () => void): () => void {
    this.listeners.add(listener);
    return () => this.listeners.delete(listener);
  }

  private missing(view: DataView, line: number, text: Uint8Array): boolean {
    const count = view.getInt32(line + 4, true);
    let glyph = view.getUint32(line + 12, true);
    let missing = false;
    for (let i = 0; i < count; ++i, glyph += 24) {
      if (view.getInt32(glyph + 4, true) !== 0) continue;
      missing = true;
      if (!this.sources.cjk && !this.sources.emoji) break;
      const cluster = view.getUint32(glyph + 8, true);
      const first = text[cluster];
      const n = first < 0x80 ? 1 : first < 0xe0 ? 2 : first < 0xf0 ? 3 : 4;
      const char = this.decoder.decode(text.subarray(cluster, cluster + n));
      // CJK faces also cover Greek, Cyrillic and symbols such as U+3297
      // that have the Emoji property. Keep the native fallback order.
      const pictograph = emoji.test(char);
      if (!pictograph || cjk.test(char)) this.request("cjk");
      if (pictograph) this.request("emoji");
    }
    return missing;
  }

  private reserve(size: number): number {
    if (size > this.capacity) {
      const capacity = Math.max(1024, size, this.capacity * 2);
      this.api.free(this.scratch);
      this.capacity = 0;
      this.scratch = 0;
      this.scratch = this.allocate(capacity);
      this.capacity = capacity;
    }
    return this.scratch;
  }

  private layout(
    key: string, text: string, style: TextStyle, width: number, mode: number,
  ) {
    const api = this.api;
    const { weight, px, spacing } = style;
    const input = this.reserve(3 * text.length + 1);
    const { written } = this.encoder.encodeInto(
      text, new Uint8Array(api.memory.buffer, input, this.capacity),
    );
    const ptr = api.rv_text_layout(
      this.handle, 0, weight, px, input, written, width, mode, spacing,
    );
    if (!ptr) throw new Error("Text layout failed");
    const metrics = api.rv_text_size(this.handle, 0, weight, px);
    if (!metrics) throw new Error("Cannot read font metrics");
    // Any call into the reactor can grow memory and detach earlier views.
    const view = new DataView(api.memory.buffer);
    const bytes = new Uint8Array(api.memory.buffer, input, written);
    const consumed = view.getInt32(ptr + 8, true);
    const line: TextLine = {
      width: view.getInt32(ptr, true),
      left: 0,
      top: 0,
      ascent: view.getInt32(metrics, true),
      descent: view.getInt32(metrics + 4, true),
      height: view.getInt32(metrics + 8, true),
      consumed: consumed === written ? text.length : written === text.length
        ? consumed
        : utf16Length(bytes, consumed),
      missing: this.missing(view, ptr, bytes),
      image: null,
    };
    return { key, ptr, line };
  }

  private glyphs(
    ptr: number, px: number,
    visit: (x: number, y: number, w: number, h: number, bytes: Uint8Array, alpha: number) => void,
  ) {
    const api = this.api;
    let view = new DataView(api.memory.buffer);
    let bytes = new Uint8Array(view.buffer);
    const count = view.getInt32(ptr + 4, true);
    let glyph = view.getUint32(ptr + 12, true);
    for (let i = 0; i < count; i++, glyph += 24) {
      const bitmap = api.rv_text_raster(this.handle, view.getInt32(glyph, true), view.getInt32(glyph + 4, true), px);
      if (!bitmap) throw new Error("Text rasterization failed");
      if (view.buffer !== api.memory.buffer) {
        view = new DataView(api.memory.buffer);
        bytes = new Uint8Array(view.buffer);
      }
      const alpha = view.getUint32(bitmap + 16, true);
      if (!alpha) continue;
      visit(
        view.getInt32(glyph + 12, true) + view.getInt32(bitmap, true),
        view.getInt32(glyph + 16, true) - view.getInt32(bitmap + 4, true),
        view.getInt32(bitmap + 8, true), view.getInt32(bitmap + 12, true), bytes, alpha,
      );
    }
  }

  private paint(ptr: number, line: TextLine, options: TextOptions, ink: string): TextLine {
    // Keep the full shaped slot, including sidebearings. Expand it only
    // for overhanging ink; never let that change the next item's advance.
    let left = 0, right = line.width, top = Infinity, bottom = -Infinity;
    const glyphs: Array<{ x: number; y: number; w: number; h: number; pixels: Uint8Array }> = [];
    this.glyphs(ptr, options.px, (x, y, w, h, bytes, alpha) => {
      left = Math.min(left, x);
      right = Math.max(right, x + w);
      top = Math.min(top, y);
      bottom = Math.max(bottom, y + h);
      glyphs.push({ x, y, w, h, pixels: bytes.slice(alpha, alpha + w * h) });
    });
    if (top === Infinity) return line;
    const width = right - left, height = bottom - top;
    if (width <= 0 || height <= 0) return line;
    if (4 * width * height > cacheLimit) throw new RangeError("Text image is too large");
    let palette = this.palettes.get(ink);
    if (!palette) {
      const colors = new Uint8ClampedArray(256 * 4);
      for (let a = 1; a <= 255; a++) composite(colors, a * 4, a, options);
      palette = new Uint32Array(colors.buffer);
      if (this.palettes.size >= 128) this.palettes.clear();
      this.palettes.set(ink, palette);
    }
    const image = new ImageData(width, height);
    const pixels = new Uint32Array(image.data.buffer);
    for (const g of glyphs) {
      let start = (g.y - top) * width + g.x - left;
      let idx = 0;
      for (let row = 0; row < g.h; row++, start += width) {
        for (let col = 0; col < g.w; col++) {
          const coverage = g.pixels[idx++];
          if (!coverage) continue;
          const at = start + col;
          if (!pixels[at]) pixels[at] = palette[coverage];
          else composite(image.data, at * 4, coverage, options);
        }
      }
    }
    return { ...line, left, top: top + line.ascent, image };
  }

  private resolve(text: string, style: TextStyle, paint?: TextOptions): TextLine {
    if (text.length > 262144) throw new RangeError("Text run is too long");
    const mode = paint?.mode ?? 0;
    const width = paint?.mode ? paint.width : 0;
    const key = `${style.px},${style.weight},${style.spacing},${mode},${width}:${text}`;
    const ink = paint
      ? `${paint.color},${paint.background ?? ""},${+!!paint.inset},${+!!paint.solid},${paint.opacity ?? 1}` : "";
    const cacheKey = `${ink}:${key}`;
    const hit = this.cache.get(cacheKey);
    if (hit) {
      this.cache.delete(cacheKey);
      this.cache.set(cacheKey, hit);
      return hit;
    }
    // A natural-width measurement followed by paint needs only one shape.
    if (this.current?.key !== key) {
      this.current = undefined;
      this.current = this.layout(key, text, style, width, mode);
    }
    const { ptr, line } = this.current;
    const result = paint && !line.missing ? this.paint(ptr, line, paint, ink) : line;
    this.cache.set(cacheKey, result);
    this.cachedBytes += cost(cacheKey, result);
    while (this.cachedBytes > cacheLimit || this.cache.size > maxEntries) {
      const oldest = this.cache.keys().next().value!;
      this.cachedBytes -= cost(oldest, this.cache.get(oldest)!);
      this.cache.delete(oldest);
    }
    return result;
  }

  measure(text: string, style: TextStyle): number {
    return this.resolve(text, style).width;
  }

  render(text: string, options: TextOptions): TextLine {
    return this.resolve(text, options, options);
  }
}
