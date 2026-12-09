import type {
  Point2D,
  Rgba8,
  Viewport2DGeometry,
  Viewport2DState,
  Viewport2DVectorItem,
} from "../../workbench/types.ts";
import { geometryOutline, samePoint, triangulatePolygon } from "./polygon2d.ts";
import { viewToWorld, worldToView } from "./viewport2dCamera.ts";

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
    array.push(2 * p.x / w - 1, 1 - 2 * p.y / h, ...paint);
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
      const corners = [-radiusPx, w + radiusPx].flatMap((x) =>
        [-radiusPx, h + radiusPx].map((y) =>
          viewToWorld(state.camera, { x, y }, w, h)
        )
      );
      const xs = corners.map((p) => p.x), ys = corners.map((p) => p.y);
      const left = Math.min(...xs),
        top = Math.min(...ys),
        right = Math.max(...xs),
        bottom = Math.max(...ys);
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
    const ring = geometryOutline(geometry);
    const closed = geometry.kind !== "polyline";
    if (closed && fill[3] > 0) {
      for (const triangle of triangulatePolygon(ring, geometry.holes)) {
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
        const p = { x: a.x + nx, y: a.y + ny },
          q = { x: a.x - nx, y: a.y - ny };
        const r = { x: b.x + nx, y: b.y + ny },
          s = { x: b.x - nx, y: b.y - ny };
        for (const point of [p, q, r, r, q, s]) vertex(vertices, point, stroke);
      }
    };
    line(ring, closed);
    for (const hole of geometry.holes) line(hole, true);
    record(false, first, vertices.length / 6);
  };
  if (preview) {
    append({
      id: "",
      layerId: "",
      label: "",
      geometry: preview,
      selected: true,
      hitTestable: false,
      fill: [0, 0, 0, 0],
      stroke: [0, 0, 0, 0],
      selectedFill: [255, 200, 0, 64],
      selectedStroke: [255, 220, 0, 255],
      strokePx: 1.5,
      radiusPx: 3,
    }, 1);
  } else {
    const layers = new Map(state.layers.map((layer) => [layer.id, layer]));
    for (const item of state.vectors) {
      const layer = layers.get(item.layerId);
      if (!layer || (layer.visible && layer.opacity > 0)) {
        append(item, layer ? Math.min(1, layer.opacity) : 1);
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
        x.radiusPx === y.radiusPx && x.strokePx === y.strokePx &&
        x.geometry.kind === y.geometry.kind &&
        equalColor(x.fill, y.fill) && equalColor(x.stroke, y.stroke) &&
        equalColor(x.selectedFill, y.selectedFill) &&
        equalColor(x.selectedStroke, y.selectedStroke) &&
        equalRing(x.geometry.points, y.geometry.points) &&
        equal(x.geometry.holes, y.geometry.holes, equalRing),
    );
}
