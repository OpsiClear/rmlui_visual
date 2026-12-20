import { clamp } from "./camera.ts";
import type { GraphEdge, GraphGroup, GraphNode, GraphPoint, GraphRect } from "./types.ts";

export interface GraphRoute {
  edge: GraphEdge;
  points: readonly GraphPoint[];
  bezier: boolean;
  bounds: GraphRect;
  /** Polyline approximation for hit testing, not the control polygon. */
  segments: readonly GraphPoint[];
  longest: number;
}

function interpolate(a: GraphPoint, b: GraphPoint, t: number): GraphPoint {
  return { x: a.x + (b.x - a.x) * t, y: a.y + (b.y - a.y) * t };
}

function cubic(p: readonly GraphPoint[], t: number): GraphPoint {
  const u = 1 - t;
  const a = u * u * u, b = 3 * u * u * t, c = 3 * u * t * t, d = t * t * t;
  return {
    x: a * p[0].x + b * p[1].x + c * p[2].x + d * p[3].x,
    y: a * p[0].y + b * p[1].y + c * p[2].y + d * p[3].y,
  };
}

export function routePoint(route: GraphRoute, t: number) {
  const { bezier, points, longest } = route;
  return bezier ? cubic(points, t) : interpolate(points[longest], points[longest + 1], t);
}

function distance(a: GraphPoint, b: GraphPoint) {
  return Math.hypot(b.x - a.x, b.y - a.y);
}

function prepare(edge: GraphEdge, points: readonly GraphPoint[], bezier: boolean): GraphRoute {
  let x = Infinity, y = Infinity, right = -Infinity, bottom = -Infinity;
  let longest = 0, length = 0;
  for (let i = 0; i < points.length; ++i) {
    const p = points[i];
    x = Math.min(x, p.x);
    y = Math.min(y, p.y);
    right = Math.max(right, p.x);
    bottom = Math.max(bottom, p.y);
    if (i > 0) {
      const d = distance(points[i - 1], p);
      if (d > length) {
        longest = i - 1;
        length = d;
      }
    }
  }
  const bounds = { x, y, width: right - x, height: bottom - y };
  let segments = points;
  if (bezier) {
    const count = clamp(Math.ceil(Math.sqrt(length) * 1.5), 12, 96);
    const poly = [points[0]];
    for (let i = 1; i < count; ++i) poly.push(cubic(points, i / count));
    poly.push(points[3]);
    segments = poly;
  }
  return { edge, points, bezier, bounds, segments, longest };
}

type Side = "left" | "right" | "top" | "bottom";
interface Slot {
  edge: GraphEdge;
  source: boolean;
  node: GraphNode;
  side: Side;
  other: number;
  point: GraphPoint;
}

function direction(side: Side) {
  return side === "right" || side === "bottom" ? 1 : -1;
}

function horizontal(side: Side) {
  return side === "right" || side === "left";
}

function distribute(slots: Slot[]) {
  slots.sort((a, b) => a.other - b.other || Number(b.source) - Number(a.source) ||
    (a.edge.id < b.edge.id ? -1 : a.edge.id === b.edge.id ? 0 : 1));
  for (let i = 0; i < slots.length; ++i) {
    const { node, side, point } = slots[i];
    const t = slots.length === 1 ? 0.5 : clamp(0.1 + 0.8 * i / (slots.length - 1), 0.12, 0.88);
    if (horizontal(side)) {
      point.x = node.x + (side === "right" ? node.width : 0);
      point.y = node.y + node.height * t;
    } else {
      point.x = node.x + node.width * t;
      point.y = node.y + (side === "bottom" ? node.height : node.shape === "folder" ? 18 : 0);
    }
  }
}

function rounded(corners: GraphPoint[]) {
  const points = [corners[0]];
  for (let i = 1; i + 1 < corners.length; ++i) {
    const a = corners[i - 1], b = corners[i], c = corners[i + 1];
    const l = distance(a, b), r = distance(b, c);
    if (l < 2 || r < 2) {
      points.push(b);
      continue;
    }
    const radius = Math.min(14, l * 0.45, r * 0.45);
    const start = interpolate(b, a, radius / l), end = interpolate(b, c, radius / r);
    points.push(start);
    for (let j = 1; j <= 4; ++j) {
      const t = j / 4;
      points.push(interpolate(interpolate(start, b, t), interpolate(b, end, t), t));
    }
  }
  points.push(corners[corners.length - 1]);
  return points;
}

function automatic(src: Slot, dst: Slot, index: number, bend: number, nodes: readonly GraphNode[], groups: readonly GraphGroup[]) {
  const { point: a, edge } = src, b = dst.point;
  if (edge.route === "polyline") return prepare(edge, [a, b], false);
  if (edge.route === "orthogonal") {
    const x = (a.x + b.x) / 2;
    return prepare(edge, [a, { x, y: a.y }, { x, y: b.y }, b], false);
  }
  const dx = b.x - a.x, dy = b.y - a.y, dist = Math.hypot(dx, dy);
  const across = horizontal(src.side);
  const start = direction(src.side), end = direction(dst.side);
  const tension = (across ? dx : dy) * start < -12
    ? clamp(90 + Math.abs(dy) * 0.25 + dist * 0.18, 70, 220)
    : clamp(dist * 0.44, 34, 175);
  const control = (p: GraphPoint, sign: number) => ({
    x: p.x + (across ? sign * tension : 0) - (dist > 12 ? dy / dist * bend : 0),
    y: p.y + (across ? 0 : sign * tension) + (dist > 12 ? dx / dist * bend : 0),
  });
  const curve = [a, control(a, start), control(b, end), b];
  // Use the same obstacle envelope and lane spacing as the native canvas.
  let left = Infinity, top = Infinity, right = -Infinity, bottom = -Infinity;
  for (let i = 1; i < 10; ++i) {
    const p = cubic(curve, i / 10);
    for (const n of nodes) {
      if (n === src.node || n === dst.node || p.x < n.x - 14 || p.y < n.y - 14 ||
        p.x > n.x + n.width + 14 || p.y > n.y + n.height + 14) continue;
      left = Math.min(left, n.x);
      top = Math.min(top, n.y);
      right = Math.max(right, n.x + n.width);
      bottom = Math.max(bottom, n.y + n.height);
    }
  }
  if (!Number.isFinite(left)) return prepare(edge, curve, true);
  const offset = index % 5 * 9 + (bend > 0 ? 8 : 0);
  let corners: GraphPoint[];
  if (start === end) {
    const x = start > 0 ? Math.max(a.x, b.x, right) + 24 + offset : Math.min(a.x, b.x, left) - 24 - offset;
    corners = [a, { x, y: a.y }, { x, y: b.y }, b];
  } else if (across) {
    const x1 = a.x + start * (26 + offset), x2 = b.x + end * (26 + offset);
    const cost = (y: number) => Math.abs(a.y - y) + Math.abs(b.y - y) + (groups.some((g) =>
      y >= g.y - 6 && y <= g.y + (g.headerHeight ?? 40) + 6 &&
      Math.max(x1, x2) >= g.x && Math.min(x1, x2) <= g.x + g.width) ? 260 : 0);
    const above = top - 26 - offset, below = bottom + 26 + offset;
    const y = cost(above) <= cost(below) ? above : below;
    corners = [a, { x: x1, y: a.y }, { x: x1, y }, { x: x2, y }, { x: x2, y: b.y }, b];
  } else {
    const y1 = a.y + start * (24 + offset), y2 = b.y + end * (24 + offset);
    const cost = (x: number) => Math.abs(a.x - x) + Math.abs(b.x - x);
    const west = left - 26 - offset, east = right + 26 + offset;
    const x = cost(west) <= cost(east) ? west : east;
    corners = [a, { x: a.x, y: y1 }, { x, y: y1 }, { x, y: y2 }, { x: b.x, y: y2 }, b];
  }
  return prepare(edge, rounded(corners), false);
}

/** Resolve once per layout. Changing visible links must not move shared lanes. */
export function routeEdges(nodes: readonly GraphNode[], byId: ReadonlyMap<string, GraphNode>,
  edges: readonly GraphEdge[], groups: readonly GraphGroup[]): GraphRoute[] {
  const slots = new Map<GraphNode, Map<Side, Slot[]>>();
  const directions = new Map<string, Set<string>>();
  const pairs = new Map<GraphEdge, [Slot, Slot]>();
  let min = Infinity, max = -Infinity;
  for (const n of nodes) {
    min = Math.min(min, n.x);
    max = Math.max(max, n.x + n.width);
  }
  const middle = (min + max) / 2;
  function slot(edge: GraphEdge, node: GraphNode, source: boolean, side: Side, other: GraphNode) {
    let bucket = slots.get(node);
    if (!bucket) slots.set(node, bucket = new Map());
    let list = bucket.get(side);
    if (!list) bucket.set(side, list = []);
    const coordinate = horizontal(side) ? other.y + other.height / 2 : other.x + other.width / 2;
    const value = { edge, node, source, side, other: coordinate, point: { x: 0, y: 0 } };
    list.push(value);
    return value;
  }
  for (const e of edges) {
    if (e.points || e.source === e.target) continue;
    const a = byId.get(e.source), b = byId.get(e.target);
    if (!a || !b) continue;
    let targets = directions.get(e.source);
    if (!targets) directions.set(e.source, targets = new Set());
    targets.add(e.target);
    const ax = a.x + a.width / 2, bx = b.x + b.width / 2;
    const dy = b.y + b.height / 2 - (a.y + a.height / 2);
    let s: Side, t: Side;
    if (Math.abs(dy) < 0.55 * (a.height + b.height)) {
      s = bx >= ax ? "right" : "left";
      t = bx >= ax ? "left" : "right";
    } else if (dy < -1.8 * (a.height + b.height)) {
      s = t = ax >= middle && bx >= middle - 80 ? "right" : "left";
    } else {
      s = dy >= 0 ? "bottom" : "top";
      t = dy >= 0 ? "top" : "bottom";
    }
    pairs.set(e, [slot(e, a, true, s, b), slot(e, b, false, t, a)]);
  }
  for (const sides of slots.values()) for (const list of sides.values()) distribute(list);
  const routes: GraphRoute[] = [];
  for (const e of edges) {
    if (e.points) {
      if (e.points.length >= 2) routes.push(prepare(e, e.points, e.route === "bezier" && e.points.length === 4));
    } else if (e.source === e.target) {
      const n = byId.get(e.source);
      if (!n) continue;
      const x = n.x + n.width, y = n.y + n.height / 2;
      routes.push(prepare(e, [{ x, y: y - 10 }, { x: x + 56, y: y - 42 },
        { x: x + 56, y: y + 42 }, { x, y: y + 10 }], true));
    } else {
      const pair = pairs.get(e);
      if (!pair) continue;
      const bend = directions.get(e.target)?.has(e.source) ? (e.source < e.target ? 20 : -20) : 0;
      routes.push(automatic(pair[0], pair[1], routes.length, bend, nodes, groups));
    }
  }
  return routes;
}
