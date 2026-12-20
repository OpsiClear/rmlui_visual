import type {
  Point2D,
  Rgba8,
  Viewport2DGeometry,
  Viewport2DState,
  Viewport2DVectorItem,
} from "../../workbench/types.ts";
import { geometryOutline, samePoint, triangulatePolygon } from "./polygon2d.ts";
import { positive, viewToWorld, worldToView } from "./viewport2dCamera.ts";

export interface VectorDraw {
  markers: boolean;
  first: number;
  count: number;
}

export interface VectorMesh {
  vertices: Float32Array;
  markers: Float32Array;
  draws: VectorDraw[];
}

function color(value: Rgba8, opacity: number) {
  const a = value[3] / 255 * opacity;
  return [value[0] / 255 * a, value[1] / 255 * a, value[2] / 255 * a, a];
}

function layerOpacities(state: Viewport2DState) {
  const layers = new Map<string, number>();
  for (const layer of state.layers) layers.set(layer.id, layer.visible ? Math.min(1, layer.opacity) : 0);
  return layers;
}

interface VectorLabel extends Point2D {
  width: number;
  height: number;
  label: string;
  stroke: Rgba8;
  opacity: number;
}

export function planVectorLabels(
  state: Viewport2DState, width: number, height: number, lineHeight: number, dpr = 1,
): VectorLabel[] {
  const labels: VectorLabel[] = [];
  if (!positive(width) || !positive(height) || !positive(lineHeight) || !positive(dpr) ||
      !positive(state.camera.zoom) || !state.vectors.length) return labels;

  // Share the native reservation, independent of glyph metrics. The DOM paints only the text's actual width.
  const unit = lineHeight / 16;
  if (width < 32 * unit) return labels;
  const pixels = (value: number) => Math.floor(value * dpr + 0.5);
  const widthPx = pixels(Math.min(width, 160 * unit)), heightPx = pixels(20 * unit);
  const gapPx = pixels(4 * unit);
  if (!positive(widthPx) || !positive(heightPx)) return labels;
  const boxWidth = widthPx / dpr, boxHeight = heightPx / dpr;
  const maxX = Math.max(0, width - boxWidth), offset = (heightPx + gapPx) / dpr;
  if (height < offset) return labels;
  const layers = layerOpacities(state);
  const collides = (x: number, y: number) => {
    for (const box of labels) {
      if (Math.abs(x - box.x) < widthPx + gapPx && Math.abs(y - box.y) < heightPx + gapPx) return true;
    }
    return false;
  };
  for (const selected of [true, false]) {
    for (const item of state.vectors) {
      if (labels.length === 128) break;
      if (!item.labelAnchor || !item.label || item.selected !== selected) continue;
      const opacity = layers.get(item.layerId) ?? 1;
      if (!(opacity > 0)) continue;
      const anchor = worldToView(state.camera, item.labelAnchor, width, height);
      if (!(anchor.x >= 0 && anchor.x < width && anchor.y >= 0 && anchor.y < height)) continue;
      const above = anchor.y >= offset;
      if (!above && anchor.y + offset > height) continue;
      const x = pixels(Math.min(maxX, anchor.x));
      const y = pixels(above ? anchor.y - offset : anchor.y + gapPx / dpr);
      if (collides(x, y)) continue;
      labels.push({
        x, y, width: boxWidth, height: boxHeight, label: item.label,
        stroke: selected ? item.selectedStroke : item.stroke, opacity,
      });
    }
  }
  // Keep exact-gap comparisons in device pixels even on fractional-DPR displays.
  if (dpr !== 1) for (const label of labels) {
    label.x /= dpr;
    label.y /= dpr;
  }
  return labels;
}

interface WorldAabb {
  left: number;
  top: number;
  right: number;
  bottom: number;
}

interface CachedPolygonMesh {
  kind: Viewport2DGeometry["kind"];
  points: readonly Point2D[];
  holes: readonly (readonly Point2D[])[];
  outline: readonly Point2D[];
  bounds: WorldAabb;
  triangles?: Point2D[][];
}

const MAX_POLYGON_CACHE_ENTRIES = 2048;
const polygonCacheById = new Map<string, CachedPolygonMesh>();
const polygonCacheByGeom = new WeakMap<Viewport2DGeometry, CachedPolygonMesh>();

function equalPointArray(a: readonly Point2D[], b: readonly Point2D[]): boolean {
  if (a === b) return true;
  if (a.length !== b.length) return false;
  for (let i = 0; i < a.length; i++) {
    if (a[i].x !== b[i].x || a[i].y !== b[i].y) return false;
  }
  return true;
}

function sameGeometryCoords(cached: CachedPolygonMesh, geometry: Viewport2DGeometry): boolean {
  if (cached.kind !== geometry.kind || cached.holes.length !== geometry.holes.length) return false;
  if (!equalPointArray(cached.points, geometry.points)) return false;
  for (let i = 0; i < cached.holes.length; i++) {
    if (!equalPointArray(cached.holes[i], geometry.holes[i])) return false;
  }
  return true;
}

function ringBounds(points: readonly Point2D[]): WorldAabb {
  let left = Infinity, top = Infinity, right = -Infinity, bottom = -Infinity;
  for (const p of points) {
    if (p.x < left) left = p.x;
    if (p.y < top) top = p.y;
    if (p.x > right) right = p.x;
    if (p.y > bottom) bottom = p.y;
  }
  return { left, top, right, bottom };
}

function cachedPolygonData(
  id: string,
  geometry: Viewport2DGeometry,
  needsFill: boolean,
  cacheable: boolean,
): CachedPolygonMesh {
  if (!cacheable) {
    const outline = geometryOutline(geometry);
    const closed = geometry.kind !== "polyline";
    return {
      kind: geometry.kind,
      points: geometry.points,
      holes: geometry.holes,
      outline,
      bounds: ringBounds(outline),
      triangles: closed && needsFill ? triangulatePolygon(outline, geometry.holes) : undefined,
    };
  }
  let entry = id ? polygonCacheById.get(id) : polygonCacheByGeom.get(geometry);
  if (entry && !sameGeometryCoords(entry, geometry)) entry = undefined;
  if (!entry) {
    const outline = geometryOutline(geometry);
    entry = {
      kind: geometry.kind,
      points: geometry.points,
      holes: geometry.holes,
      outline,
      bounds: ringBounds(outline),
    };
    if (id) {
      if (polygonCacheById.size >= MAX_POLYGON_CACHE_ENTRIES) {
        const oldest = polygonCacheById.keys().next().value;
        if (oldest !== undefined) polygonCacheById.delete(oldest);
      }
      polygonCacheById.set(id, entry);
    } else {
      polygonCacheByGeom.set(geometry, entry);
    }
  } else if (id) {
    polygonCacheById.delete(id);
    polygonCacheById.set(id, entry);
  }
  if (needsFill && geometry.kind !== "polyline" && !entry.triangles) {
    entry.triangles = triangulatePolygon(entry.outline, geometry.holes);
  }
  return entry;
}

export function vectorMesh(
  state: Viewport2DState,
  w: number,
  h: number,
  preview?: Viewport2DGeometry,
): VectorMesh {
  const vertices: number[] = [], markers: number[] = [];
  const draws: VectorDraw[] = [];
  const project = (p: Point2D) => worldToView(state.camera, p, w, h);
  const vertex = (array: number[], p: Point2D, paint: number[]) =>
    array.push(2 * p.x / w - 1, 1 - 2 * p.y / h, paint[0], paint[1], paint[2], paint[3]);
  const pushVertex = (array: number[], px: number, py: number, paint: number[]) =>
    array.push(2 * px / w - 1, 1 - 2 * py / h, paint[0], paint[1], paint[2], paint[3]);
  const worldBounds = (pad: number) => {
    const c0 = viewToWorld(state.camera, { x: -pad, y: -pad }, w, h);
    const c1 = viewToWorld(state.camera, { x: w + pad, y: -pad }, w, h);
    const c2 = viewToWorld(state.camera, { x: -pad, y: h + pad }, w, h);
    const c3 = viewToWorld(state.camera, { x: w + pad, y: h + pad }, w, h);
    return {
      left: Math.min(c0.x, c1.x, c2.x, c3.x),
      top: Math.min(c0.y, c1.y, c2.y, c3.y),
      right: Math.max(c0.x, c1.x, c2.x, c3.x),
      bottom: Math.max(c0.y, c1.y, c2.y, c3.y),
    };
  };
  const record = (marker: boolean, first: number, end: number) => {
    if (first === end) return;
    const last = draws[draws.length - 1];
    if (last?.markers === marker) last.count += end - first;
    else draws.push({ markers: marker, first, count: end - first });
  };
  const append = (item: Viewport2DVectorItem, opacity: number) => {
    const fill = color(item.selected ? item.selectedFill : item.fill, opacity);
    const stroke = color(
      item.selected ? item.selectedStroke : item.stroke,
      opacity,
    );
    const { geometry, radiusPx, strokePx } = item;
    if (geometry.kind === "point" || geometry.kind === "points") {
      const paint = fill[3] > 0 ? fill : stroke;
      if (paint[3] === 0 || radiusPx <= 0) return;
      const first = markers.length / 9;
      const { left, top, right, bottom } = worldBounds(radiusPx);
      for (const p of geometry.points) {
        if (!(p.x >= left && p.x <= right && p.y >= top && p.y <= bottom)) {
          continue;
        }
        vertex(markers, project(p), paint);
        markers.push(
          2 * radiusPx / w,
          2 * radiusPx / h,
          geometry.kind === "point" ? 1 : 0,
        );
      }
      record(true, first, markers.length / 9);
      return;
    }
    const first = vertices.length / 6;
    const closed = geometry.kind !== "polyline";
    const { outline: ring, bounds, triangles } = cachedPolygonData(
      item.id,
      geometry,
      closed && fill[3] > 0,
      geometry !== preview,
    );
    const visibleBox = worldBounds(strokePx);
    if (
      bounds.right < visibleBox.left || bounds.left > visibleBox.right ||
      bounds.bottom < visibleBox.top || bounds.top > visibleBox.bottom
    ) {
      return;
    }
    if (triangles) {
      for (const triangle of triangles) {
        for (const p of triangle) vertex(vertices, project(p), fill);
      }
    }
    const line = (points: readonly Point2D[], loop: boolean) => {
      if (points.length < 2 || strokePx <= 0 || stroke[3] === 0) return;
      for (let i = 0; i < points.length - (loop ? 0 : 1); i++) {
        const a = project(points[i]),
          b = project(points[(i + 1) % points.length]);
        const length = Math.hypot(b.x - a.x, b.y - a.y);
        if (!Number.isFinite(length) || length <= 0) continue;
        const half = strokePx / (2 * length);
        const nx = (a.y - b.y) * half, ny = (b.x - a.x) * half;
        const px = a.x + nx, py = a.y + ny;
        const qx = a.x - nx, qy = a.y - ny;
        const rx = b.x + nx, ry = b.y + ny;
        const sx = b.x - nx, sy = b.y - ny;
        pushVertex(vertices, px, py, stroke);
        pushVertex(vertices, qx, qy, stroke);
        pushVertex(vertices, rx, ry, stroke);
        pushVertex(vertices, rx, ry, stroke);
        pushVertex(vertices, qx, qy, stroke);
        pushVertex(vertices, sx, sy, stroke);
      }
    };
    line(ring, closed);
    for (const hole of geometry.holes) line(hole, true);
    record(false, first, vertices.length / 6);
  };
  const appendHandles = (
    geometry: Viewport2DGeometry,
    handleColor: number[],
    cull: boolean,
  ) => {
    if (geometry.kind === "rect" || geometry.kind === "ellipse") return;
    const handleRadius = 4;
    let left = -Infinity, top = -Infinity, right = Infinity, bottom = Infinity;
    if (cull) {
      ({ left, top, right, bottom } = worldBounds(handleRadius));
    }
    const first = markers.length / 9;
    const appendRingHandles = (ring: readonly Point2D[]) => {
      for (const p of ring) {
        if (cull && !(p.x >= left && p.x <= right && p.y >= top && p.y <= bottom)) {
          continue;
        }
        vertex(markers, project(p), handleColor);
        markers.push(2 * handleRadius / w, 2 * handleRadius / h, 0);
      }
    };
    appendRingHandles(geometry.points);
    for (const hole of geometry.holes) appendRingHandles(hole);
    record(true, first, markers.length / 9);
  };
  if (preview) {
    append({
      id: "",
      layerId: "",
      label: "",
      geometry: preview,
      fill: [0, 0, 0, 0],
      stroke: [0, 0, 0, 0],
      selectedFill: [255, 200, 0, 64],
      selectedStroke: [255, 220, 0, 255],
      strokePx: 1.5,
      radiusPx: 3,
      selected: true,
      hitTestable: false,
    }, 1);
    if (state.activeTool === "vertexEdit") {
      appendHandles(preview, color([255, 220, 0, 255], 1), false);
    }
  } else {
    const layers = layerOpacities(state);
    const visibleItems: Array<
      { item: Viewport2DVectorItem; opacity: number }
    > = [];
    for (const item of state.vectors) {
      const opacity = layers.get(item.layerId) ?? 1;
      if (opacity > 0) {
        append(item, opacity);
        visibleItems.push({ item, opacity });
      }
    }
    if (state.activeTool === "vertexEdit") {
      for (const { item, opacity } of visibleItems) {
        if (!item.hitTestable || item.editable === false) continue;
        const handleColor = color(
          item.selected ? [255, 220, 0, 255] : [255, 255, 255, 230],
          opacity,
        );
        appendHandles(item.geometry, handleColor, true);
      }
    }
  }
  // Rebaselining and projection above stay in doubles until vertices enter GPU buffers.
  return {
    vertices: new Float32Array(vertices),
    markers: new Float32Array(markers),
    draws,
  };
}

const equal = <T>(
  a: readonly T[],
  b: readonly T[],
  compare: (x: T, y: T) => boolean,
): boolean =>
  a === b || (a.length === b.length && a.every((x, i) => compare(x, b[i])));
const equalColor = (a: Rgba8, b: Rgba8) => equal(a, b, (x, y) => x === y);
const equalRing = (a: readonly Point2D[], b: readonly Point2D[]) =>
  equal(a, b, samePoint);

export function sameOverlay(a: Viewport2DState, b: Viewport2DState) {
  return a.viewId === b.viewId &&
    a.activeTool === b.activeTool &&
    (Object.keys(a.camera) as (keyof Viewport2DState["camera"])[]).every((
      key,
    ) => a.camera[key] === b.camera[key]) &&
    equal(
      a.layers,
      b.layers,
      (x, y) =>
        x.id === y.id && x.visible === y.visible && x.opacity === y.opacity,
    ) &&
    equal(
      a.vectors,
      b.vectors,
      (x, y) =>
        x.id === y.id && x.layerId === y.layerId && x.selected === y.selected &&
        x.hitTestable === y.hitTestable && (x.editable !== false) === (y.editable !== false) &&
        x.radiusPx === y.radiusPx && x.strokePx === y.strokePx &&
        x.geometry.kind === y.geometry.kind &&
        equalColor(x.fill, y.fill) && equalColor(x.stroke, y.stroke) &&
        equalColor(x.selectedFill, y.selectedFill) &&
        equalColor(x.selectedStroke, y.selectedStroke) &&
        equalRing(x.geometry.points, y.geometry.points) &&
        equal(x.geometry.holes, y.geometry.holes, equalRing),
    );
}
