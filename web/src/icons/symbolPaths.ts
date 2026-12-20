import { onCleanup } from "solid-js";
import { onElementWindow } from "../utils/elementWindow.ts";
// Generated from tools/material_symbols/symbol_paths.py and the bundled
// Material Symbols subset (Apache-2.0, third_party/material-symbols/LICENSE).
import paths from "./symbolPaths.generated.json" with { type: "json" };

type SymbolName = keyof typeof paths;

export function symbolPath(name: string): SymbolName | undefined {
  return Object.hasOwn(paths, name) ? name as SymbolName : undefined;
}

// Match the nonzero winding and subpixel lattice in icons.cpp. The source
// is a 1024-unit square; no platform font hinting enters the mask.
const rows = 16, columns = 32, samples = rows * columns;
const dy = 1024 / rows, dx = 1024 / columns;

export function rasterizeSymbol(name: SymbolName, size: number, pixels: Uint8ClampedArray) {
  const crossings: number[] = [];
  const coverage = new Uint16Array(size);
  const contours = paths[name];
  for (let y = 0; y < size; y++) {
    coverage.fill(0);
    for (let sample = 0; sample < rows; sample++) {
      const scan = (y * rows + sample) * dy + dy / 2;
      crossings.length = 0;
      for (const contour of contours) {
        for (let a = contour.length - 2, b = 0; b < contour.length; a = b, b += 2) {
          const ay = contour[a + 1], by = contour[b + 1];
          if ((ay * size > scan) === (by * size > scan)) continue;
          const x = contour[a] * size + (contour[b] - contour[a]) * (scan - ay * size) / (by - ay);
          const end = Math.max(0, Math.min(size * columns, Math.floor((x + dx / 2) / dx)));
          const edge = end * 2 + Number(by > ay);
          let i = crossings.length;
          while (i && crossings[i - 1] > edge) {
            crossings[i] = crossings[i - 1];
            i--;
          }
          crossings[i] = edge;
        }
      }
      let winding = 0, start = 0;
      for (const edge of crossings) {
        const end = edge >> 1;
        if (winding) {
          while (start < end) {
            const x = Math.floor(start / columns);
            const next = Math.min(end, (x + 1) * columns);
            coverage[x] += next - start;
            start = next;
          }
        }
        winding += (edge & 1) ? 1 : -1;
        start = end;
      }
    }
    for (let x = 0; x < size; x++) {
      pixels[(y * size + x) * 4 + 3] = Math.floor((coverage[x] * 255 + samples / 2) / samples);
    }
  }
}

// Retain the physical mask across theme and interaction changes. A glyph
// still uses live currentColor whenever the backing surface isn't flat.
interface SymbolMask {
  size: number;
  width: number;
  height: number;
  x: number;
  y: number;
  url: string;
  coverage: Uint8ClampedArray;
  inks: Map<string, string>;
}
const masks = new Map<string, SymbolMask>();
const maxMaskCache = 512;
const mounted = new WeakMap<HTMLElement, SymbolMask>();

// A host without a 2D surface can still scale the same nonzero contours as
// a CSS mask, including the custom symbols that have no font codepoint.
const vectorMasks = new Map<SymbolName, string>();
function vectorMask(name: SymbolName) {
  let url = vectorMasks.get(name);
  if (!url) {
    const outline = paths[name].map((contour) => `M${contour.join(" ")}Z`).join("");
    const svg = `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1024 1024"><path d="${outline}"/></svg>`;
    url = `url("data:image/svg+xml,${encodeURIComponent(svg)}")`;
    vectorMasks.set(name, url);
  }
  return url;
}

function applyMask(node: HTMLElement, url: string) {
  node.style.setProperty("--wb-symbol-mask", url);
  node.style.backgroundColor = "currentColor";
}

function bitmap(
  context: CanvasRenderingContext2D, image: ImageData, width: number, height: number, x: number, y: number,
) {
  const { canvas } = context;
  if (canvas.width !== width || canvas.height !== height) {
    canvas.width = width;
    canvas.height = height;
  } else {
    context.clearRect(0, 0, width, height);
  }
  context.putImageData(image, x, y);
  return `url(${canvas.toDataURL()})`;
}

function mask(
  context: CanvasRenderingContext2D, name: SymbolName, size: number, width: number, height: number, x: number, y: number,
) {
  const key = `${name}:${size}:${width}:${height}:${x}:${y}`;
  const cached = masks.get(key);
  if (cached) {
    masks.delete(key);
    masks.set(key, cached);
    return cached;
  }
  const image = context.createImageData(size, size);
  rasterizeSymbol(name, size, image.data);
  const url = bitmap(context, image, width, height, x, y);
  const result: SymbolMask = { size, width, height, x, y, url, coverage: image.data, inks: new Map() };
  if (masks.size >= maxMaskCache) {
    const oldest = masks.keys().next().value;
    if (oldest !== undefined) masks.delete(oldest);
  }
  masks.set(key, result);
  return result;
}

export function symbolOnSurface(node: HTMLElement, color: number, background: number) {
  const glyph = mounted.get(node);
  if (!glyph) return;
  const key = `${color},${background}`;
  const cached = glyph.inks.get(key);
  if (cached) return cached;
  const context = windowWatchers.get(node.ownerDocument.defaultView!)?.context;
  if (!context) return;
  const { size, width, height, x, y, coverage } = glyph;
  const image = context.createImageData(size, size);
  for (let i = 0; i < coverage.length; i += 4) {
    const alpha = coverage[i + 3];
    if (!alpha) continue;
    // icon_mesh stores already rounded byte products, not vertex-tinted
    // atlas samples. The framebuffer rounds the destination separately.
    for (let c = 0; c < 3; c++) {
      const shift = 24 - c * 8;
      image.data[i + c] = Math.round(((color >>> shift) & 255) * alpha / 255) +
        Math.round(((background >>> shift) & 255) * (255 - alpha) / 255);
    }
    image.data[i + 3] = 255;
  }
  const url = bitmap(context, image, width, height, x, y);
  if (glyph.inks.size >= 8) glyph.inks.clear();
  glyph.inks.set(key, url);
  return url;
}

export function watchSymbol(node: HTMLElement, name: SymbolName) {
  onCleanup(onElementWindow(node, (view) => observeSymbol(node, name, view)));
}

interface WindowSymbolWatcher {
  nodes: Map<HTMLElement, SymbolName>;
  observer: ResizeObserver;
  options: ResizeObserverOptions;
  context: CanvasRenderingContext2D;
  density?: MediaQueryList;
  cleanupDensity: () => void;
}

const windowWatchers = new WeakMap<Window & typeof globalThis, WindowSymbolWatcher | null>();

function getWindowWatcher(view: Window & typeof globalThis) {
  const existing = windowWatchers.get(view);
  if (existing !== undefined) return existing;
  const context = view.document.createElement("canvas").getContext("2d");
  if (!context) {
    windowWatchers.set(view, null);
    return null;
  }
  const physical = typeof view.ResizeObserverEntry !== "undefined" &&
    "devicePixelContentBoxSize" in view.ResizeObserverEntry.prototype;
  const options: ResizeObserverOptions = { box: physical ? "device-pixel-content-box" : "content-box" };
  const nodes = new Map<HTMLElement, SymbolName>();
  const state: WindowSymbolWatcher = {
    nodes,
    context,
    options,
    observer: null as unknown as ResizeObserver,
    cleanupDensity: () => {
      state.density?.removeEventListener("change", refreshAll);
      state.density = undefined;
    },
  };
  function refreshAll() {
    state.density = undefined;
    for (const node of nodes.keys()) {
      state.observer.unobserve(node);
      state.observer.observe(node, state.options);
    }
  }
  state.observer = new view.ResizeObserver((entries) => {
    for (const entry of entries) {
      const node = entry.target as HTMLElement;
      const name = nodes.get(node);
      if (!name) continue;
      const box = entry.devicePixelContentBoxSize?.[0];
      const rect = entry.contentRect;
      if (!box && !state.density) {
        state.density = view.matchMedia(`(resolution: ${view.devicePixelRatio}dppx)`);
        state.density.addEventListener("change", refreshAll, { once: true });
      }
      const scale = view.devicePixelRatio;
      const nominalWidth = rect.width * scale, nominalHeight = rect.height * scale;
      const width = box?.inlineSize ?? Math.round(nominalWidth);
      const height = box?.blockSize ?? Math.round(nominalHeight);
      // Snap the origin once, as in icon_mesh. Edge snapping can change
      // either dimension by less than one pixel, not the glyph's center.
      // A larger discrepancy means the window DPR is not the box's scale.
      const w = Math.abs(nominalWidth - width) < 1 ? nominalWidth : width;
      const h = Math.abs(nominalHeight - height) < 1 ? nominalHeight : height;
      const size = Math.round(Math.min(w, h));
      if (!width || !height || !size) continue;
      const x = Math.round((w - size) / 2), y = Math.round((h - size) / 2);
      const glyph = mask(context, name, size, width, height, x, y);
      mounted.set(node, glyph);
      applyMask(node, glyph.url);
    }
  });
  windowWatchers.set(view, state);
  return state;
}

function observeSymbol(node: HTMLElement, name: SymbolName, view: Window & typeof globalThis) {
  const watcher = getWindowWatcher(view);
  if (watcher) {
    watcher.nodes.set(node, name);
    watcher.observer.observe(node, watcher.options);
  } else {
    applyMask(node, vectorMask(name));
  }
  return () => {
    node.style.removeProperty("--wb-symbol-mask");
    node.style.removeProperty("background-color");
    if (!watcher) return;
    watcher.observer.unobserve(node);
    watcher.nodes.delete(node);
    mounted.delete(node);
    if (!watcher.nodes.size) {
      watcher.observer.disconnect();
      watcher.cleanupDensity();
      windowWatchers.delete(view);
    }
  };
}
