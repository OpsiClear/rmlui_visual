import { body, gap, inset, outer_gap, radius } from "../../theme/generated/designScale.ts";
import { text_width } from "../../theme/generated/fontAdvances.ts";
import {
  folder_tab_height, folder_tab_width, frame_tab, group_size, line_box,
} from "../../theme/generated/visualLayout.ts";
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

const defaultHeaderHeight = group_size(0, 0, false).height;
export const actorArms = { halfSpan: 16, y: 36 } as const;

/** A routing obstacle is fixed in model space, independent of current disclosure. */
export function groupHeaderBounds(g: GraphGroup): GraphRect {
  const frame = g.shape === "frame" ? frame_tab(text_width(g.label, body)) : undefined;
  return {
    x: g.x, y: g.y, width: frame ? Math.min(g.width, frame.width) : g.width,
    height: Math.min(g.height, frame?.height ?? g.headerHeight ?? defaultHeaderHeight),
  };
}

export function placeAnchor(n: GraphNode, side: Side, point: GraphPoint, offset: number) {
  const { width: w, height: h, shape } = n;
  const across = horizontal(side);
  if (shape === "figure" && across) {
    point.x = n.x + w / 2 + direction(side) * actorArms.halfSpan;
    point.y = n.y + actorArms.y;
    return;
  }
  // Even a very short side must retain distinct slots for parallel links.
  const margin = Math.min(0.25, (2 * radius + gap) / Math.max(1, across ? h : w));
  const t = clamp(offset, margin, 1 - margin);
  const distance = Math.abs(2 * t - 1), extent = across ? w : h;
  const tab = shape === "folder" ? Math.min(folder_tab_height, h) : 0;
  let cut = 0;
  if (shape === "diamond") cut = extent * distance / 2;
  else if (shape === "oval") cut = extent * (1 - Math.sqrt(1 - distance * distance)) / 2;
  else if (shape === "flow_io") {
    const slant = Math.min(inset, w / 2);
    if (across) cut = slant * (side === "left" ? 1 - t : t);
    else if (slant > 0) cut = h * Math.max(0, 1 - w * (side === "top" ? t : 1 - t) / slant);
  } else if (shape === "hexagon") {
    const bevel = Math.min(body, w / 2);
    cut = across ? bevel * distance : bevel > 0 ? h / 2 * Math.max(0, 1 - w * Math.min(t, 1 - t) / bevel) : 0;
  } else if (shape === "folder" && side === "top" && t * w > folder_tab_width(w, text_width(n.tag ?? "", body))) {
    cut = tab;
  }
  point.x = n.x + (across ? (side === "left" ? cut : w - cut) : w * t);
  point.y = n.y + (across ? tab + (h - tab) * t : side === "top" ? cut : h - cut);
}

function distribute(slots: Slot[]) {
  slots.sort((a, b) => a.other - b.other || Number(b.source) - Number(a.source) ||
    (a.edge.id < b.edge.id ? -1 : a.edge.id === b.edge.id ? 0 : 1));
  for (let i = 0; i < slots.length; ++i) {
    const { node, side, point } = slots[i];
    placeAnchor(node, side, point, slots.length === 1 ? 0.5 : 0.1 + 0.8 * i / (slots.length - 1));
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

/** Axis-aligned legs have exact bounding boxes; even short cards between
 * successive corners must block a step, but touching the perimeter is safe. */
export function stepHitsNode(points: readonly GraphPoint[], n: GraphNode) {
  for (let i = 1; i < points.length; ++i) {
    const a = points[i - 1], b = points[i];
    if (Math.max(a.x, b.x) > n.x && Math.min(a.x, b.x) < n.x + n.width &&
      Math.max(a.y, b.y) > n.y && Math.min(a.y, b.y) < n.y + n.height) return true;
  }
  return false;
}

function headerPenalty(headers: readonly GraphRect[], y: number, x1: number, x2: number) {
  const left = Math.min(x1, x2), right = Math.max(x1, x2);
  return headers.some((g) => y >= g.y - 6 && y <= g.y + g.height + 6 &&
    right >= g.x && left <= g.x + g.width) ? 260 : 0;
}

function orthogonal(src: Slot, dst: Slot, nodes: readonly GraphNode[], headers: readonly GraphRect[], offset: number) {
  const a = src.point, b = dst.point;
  // Route along the port normal first and last. A return between two ports
  // on the same side needs an exterior track, not a turn between the cards.
  const axis = horizontal(src.side) ? "x" : "y", cross = axis === "x" ? "y" : "x";
  const length = axis === "x" ? "width" : "height", breadth = axis === "x" ? "height" : "width";
  const same = src.side === dst.side, forward = direction(src.side) > 0;
  const pad = outer_gap + offset;
  let turn = same ? (forward ? Math.max(a[axis], b[axis]) + pad : Math.min(a[axis], b[axis]) - pad) :
    (a[axis] + b[axis]) / 2;
  let low = Infinity, high = -Infinity;
  function clear(points: GraphPoint[]) {
    let blocked = false;
    for (const n of nodes) {
      if (n === src.node || n === dst.node || !stepHitsNode(points, n)) continue;
      blocked = true;
      low = Math.min(low, n[cross]);
      high = Math.max(high, n[cross] + n[breadth]);
      if (same) turn = forward ? Math.max(turn, n[axis] + n[length] + pad) : Math.min(turn, n[axis] - pad);
    }
    return !blocked;
  }
  const first = { ...a, [axis]: turn }, last = { ...b, [axis]: turn };
  const direct = !same && a[cross] === b[cross] ? [a, b] : [a, first, last, b];
  if (clear(direct)) return direct;
  if (same && turn !== first[axis]) {
    first[axis] = last[axis] = turn;
    if (clear(direct)) return direct;
  }
  function exit(slot: Slot) {
    const p = slot.point, sign = direction(slot.side);
    let reach = pad;
    for (const n of nodes) {
      if (n === src.node || n === dst.node || p[cross] <= n[cross] || p[cross] >= n[cross] + n[breadth]) continue;
      const distance = sign > 0 ? n[axis] - p[axis] : p[axis] - n[axis] - n[length];
      if (distance >= 0) reach = Math.min(reach, distance / 2);
    }
    return p[axis] + sign * reach;
  }
  first[axis] = exit(src);
  last[axis] = exit(dst);
  const p = { ...first }, q = { ...last }, bypass = [a, first, p, q, last, b];
  const cost = (lane: number) => Math.abs(a[cross] - lane) + Math.abs(b[cross] - lane) +
    (axis === "x" ? headerPenalty(headers, lane, first.x, last.x) : 0);
  // A candidate can itself meet another row of cards. Widen only while
  // discovering new extents, trying both sides before moving farther out.
  for (;;) {
    const before = low, after = high;
    let near = low - pad, far = high + pad;
    if (cost(far) < cost(near)) [near, far] = [far, near];
    p[cross] = q[cross] = near;
    if (clear(bypass)) return bypass;
    p[cross] = q[cross] = far;
    if (clear(bypass)) return bypass;
    if (low === before && high === after) {
      p[cross] = q[cross] = near;
      return bypass;
    }
  }
}

function automatic(src: Slot, dst: Slot, index: number, bend: number, nodes: readonly GraphNode[], headers: readonly GraphRect[]) {
  const { point: a, edge } = src, b = dst.point;
  if (edge.route === "polyline") return prepare(edge, [a, b], false);
  if (edge.route === "timeline") {
    const x = (a.x + b.x) / 2;
    return prepare(edge, [a, { x, y: a.y }, { x, y: b.y }, b], false);
  }
  const offset = index % 5 * 9 + (bend > 0 ? 8 : 0);
  if (edge.route === "orthogonal") return prepare(edge, orthogonal(src, dst, nodes, headers, offset), false);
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
  let corners: GraphPoint[];
  if (start === end) {
    const x = start > 0 ? Math.max(a.x, b.x, right) + 24 + offset : Math.min(a.x, b.x, left) - 24 - offset;
    corners = [a, { x, y: a.y }, { x, y: b.y }, b];
  } else if (across) {
    const x1 = a.x + start * (26 + offset), x2 = b.x + end * (26 + offset);
    const cost = (y: number) => Math.abs(a.y - y) + Math.abs(b.y - y) + headerPenalty(headers, y, x1, x2);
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
  edges: readonly GraphEdge[], headers: readonly GraphRect[]): GraphRoute[] {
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
    if (a.shape === "figure" || b.shape === "figure" || Math.abs(dy) < 0.55 * (a.height + b.height)) {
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
      const delta = Math.min(0.25, line_box(body) / (2 * Math.max(1, n.height)));
      const a = { x, y }, b = { x, y };
      placeAnchor(n, "right", a, 0.5 - delta);
      placeAnchor(n, "right", b, 0.5 + delta);
      routes.push(prepare(e, [a, { x: x + 56, y: y - 42 }, { x: x + 56, y: y + 42 }, b], true));
    } else {
      const pair = pairs.get(e);
      if (!pair) continue;
      const bend = directions.get(e.target)?.has(e.source) ? (e.source < e.target ? 20 : -20) : 0;
      routes.push(automatic(pair[0], pair[1], routes.length, bend, nodes, headers));
    }
  }
  return routes;
}
