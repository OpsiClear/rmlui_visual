import {
  body, card_max_width, gap, inset, leading, outer_gap, pointer_target, radius, title, unit,
} from "../../theme/generated/designScale.ts";
import { text_width } from "../../theme/generated/fontAdvances.ts";
import {
  actor_height, card_size, folder_tab_height, folder_tab_width, grid_ceil, group_size, line_box, lollipop_height,
  metric_width,
  surface_width,
} from "../../theme/generated/visualLayout.ts";
import { clamp } from "./camera.ts";
import { worldRadius } from "./detail.ts";
import { type GraphRoute, groupHeaderBounds, routeEdges, routePoint } from "./routing.ts";
import type {
  GraphAnchor, GraphGroup, GraphHit, GraphNode, GraphPoint, GraphPresentation,
  GraphRect, NodeGraphScene,
} from "./types.ts";

const cellSize = 240;

function bounds(items: readonly GraphRect[]): GraphRect {
  let x = Infinity, y = Infinity, right = -Infinity, bottom = -Infinity;
  for (const item of items) {
    x = Math.min(x, item.x);
    y = Math.min(y, item.y);
    right = Math.max(right, item.x + item.width);
    bottom = Math.max(bottom, item.y + item.height);
  }
  return { x, y, width: right - x, height: bottom - y };
}

function rowWidth(line: string) {
  const split = line.indexOf("\t");
  if (split < 0) return text_width(line, body);
  return metric_width(text_width(line.slice(0, split), body), text_width(line.slice(split + 1), body));
}

export function isFlowShape(shape: GraphNode["shape"]) {
  return shape === "flow_process" || shape === "flow_io" || shape === "flow_subprocess" || shape === "flow_store";
}

function measureNode(n: GraphNode): GraphNode {
  const { shape } = n;
  const titleOnly = shape === "diamond" || shape === "oval" || shape === "figure" || shape === "lollipop" ||
    shape === "lifeline" || shape === "timingBand" || isFlowShape(shape);
  const rail = (!shape || shape === "card") && !n.rows?.length;
  const sections = !titleOnly && !rail && shape !== "frame" && shape !== "hexagon" &&
    shape !== "box3d" && shape !== "pill" && shape !== "document" && shape !== "person";
  const tag = !titleOnly && shape !== "folder" && shape !== "frame" ? n.tag : undefined;
  const subtitle = !titleOnly && n.subtitle;
  let support = Math.max(tag ? text_width(tag.replace(/_/g, " ").toUpperCase(), body) : 0,
    subtitle ? text_width(subtitle, body) : 0);
  let rows = 0, split = 0;
  if (!titleOnly) {
    const details = n.details !== n.rows ? n.details : undefined;
    for (const lines of [details, n.rows, n.lowerRows]) {
      if (!lines) continue;
      if (lines === n.lowerRows) split = rows;
      for (const line of lines) {
        if (!line) continue;
        support = Math.max(support, rowWidth(line));
        ++rows;
      }
    }
  }
  const top = shape === "figure" ? actor_height : shape === "lollipop" ? lollipop_height :
    shape === "folder" ? folder_tab_height : shape === "frame" ? title + leading :
    shape === "box3d" ? inset - unit / 2 : shape === "person" ? title + leading + inset : 0;
  const extra = shape === "flow_io" || shape === "flow_subprocess" ? 2 * inset :
    shape === "hexagon" ? 2 * body : shape === "box3d" ? top : shape === "document" ? inset : rail ? gap : 0;
  const size = card_size(text_width(n.label, title, true) + extra, support + extra, rows,
    !!tag, !!subtitle, sections, split, !titleOnly && n.badge ? text_width(n.badge, body) : 0);
  let { width } = size;
  if (shape === "folder" && n.tag) width = Math.max(width, surface_width(text_width(n.tag, body)));
  if (shape === "diamond" || shape === "oval") {
    const t = line_box(title) / size.height;
    const span = shape === "diamond" ? 1 - t : Math.sqrt(1 - t * t);
    width = Math.min(card_max_width, grid_ceil(width / span));
  }
  const height = size.height + top;
  return width === n.width && height === n.height ? n : { ...n, width, height };
}

function fixedGeometry(scene: NodeGraphScene) {
  // These coordinates are coupled to a projection, not just a collection of freely sized cards.
  return !!scene.lifelines || scene.edges.some((edge) => edge.points?.length) ||
    scene.nodes.some((n) => n.shape === "timingBand" || n.shape === "lifeline") ||
    !!scene.guides?.some((g) => g.kind === "baseline" || g.kind === "tick" || g.kind === "axis" || g.kind === "bar");
}

function layoutNodes(scene: NodeGraphScene, fixed: boolean) {
  if (fixed || (!scene.intrinsicSizing && (!scene.separateRows || scene.nodes.length < 2))) return scene.nodes;
  const nodes = scene.intrinsicSizing ? scene.nodes.map(measureNode) : scene.nodes.slice();
  if (nodes.length < 2) return nodes;
  const order = nodes.map((_, index) => index).sort((a, b) => nodes[a].y - nodes[b].y || nodes[a].x - nodes[b].x);
  // Preserve scene paint order and never move the caller's coordinates.
  for (let i = 1; i < order.length; ++i) {
    const n = nodes[order[i]];
    let y = n.y;
    for (let j = 0; j < i; ++j) {
      const prior = nodes[order[j]];
      if (n.x < prior.x + prior.width + inset && prior.x < n.x + n.width + inset) {
        y = Math.max(y, prior.y + prior.height + outer_gap);
      }
    }
    if (y !== n.y) nodes[order[i]] = { ...n, y };
  }
  return nodes;
}

export interface LayoutGroup extends GraphGroup {
  count: number;
  laneWidth?: number;
}

function layoutGroups(scene: NodeGraphScene, nodes: readonly GraphNode[], fixed: boolean): LayoutGroup[] {
  if (!scene.groups?.length) return [];
  const baseline = scene.guides?.find((guide) => guide.kind === "baseline");
  const byId = new Map<string, LayoutGroup>();
  const groups = scene.groups.map((g) => {
    const group: LayoutGroup = { ...g, count: 0 };
    if (g.shape === "lane" && baseline) group.laneWidth = baseline.x - baseline.width - g.x;
    byId.set(group.id, group);
    return group;
  });
  const members = new Map<LayoutGroup, GraphRect[]>();
  const children = new Map<LayoutGroup, LayoutGroup[]>();
  function attach<T>(map: Map<LayoutGroup, T[]>, parent: LayoutGroup, item: T) {
    const list = map.get(parent);
    if (list) list.push(item);
    else map.set(parent, [item]);
  }
  for (let i = 0; i < nodes.length; ++i) {
    const n = nodes[i];
    let owner = n.groupId ? byId.get(n.groupId) : undefined;
    if (!n.groupId && !fixed) {
      // Infer membership from the original box, before intrinsic sizing or separation.
      const source = scene.nodes[i], x = source.x + source.width / 2, y = source.y + source.height / 2;
      for (const g of groups) {
        if (g.fitMembers && x >= g.x && x <= g.x + g.width && y >= g.y && y <= g.y + g.height &&
          (!owner || owner.width * owner.height > g.width * g.height)) owner = g;
      }
    }
    if (!owner) continue;
    ++owner.count;
    if (!fixed && owner.fitMembers) attach(members, owner, n);
  }
  for (const g of groups) {
    const parent = g.groupId && byId.get(g.groupId);
    if (parent) attach(children, parent, g);
  }
  if (!children.size && !members.size) return groups;
  const visited = new Set<LayoutGroup>();
  function fit(g: LayoutGroup) {
    if (visited.has(g)) return;
    visited.add(g);
    const nested = children.get(g);
    if (nested) for (const child of nested) {
      fit(child);
      g.count += child.count;
      if (!fixed && g.fitMembers) attach(members, g, child);
    }
    const list = members.get(g);
    if (!list) return;
    const b = bounds(list);
    const header = group_size(text_width(g.label, title, true), g.count ? text_width(String(g.count), body) : 0, false);
    const padding = Math.max(inset, g.padding ?? outer_gap);
    g.headerHeight = Math.max(header.height, g.headerHeight ?? 0);
    g.width = Math.max(header.width, b.width + padding * 2);
    g.height = b.height + g.headerHeight + inset + padding;
    g.x = b.x + (b.width - g.width) / 2;
    g.y = b.y - g.headerHeight - inset;
  }
  for (const g of groups) fit(g);
  return groups;
}

function sceneBounds(geometry: GraphGeometry): GraphRect {
  const { scene, nodes, groups, routes } = geometry;
  if (scene.bounds === "scene" || (!nodes.length && !groups.length && !routes.length)) {
    return { x: 0, y: 0, width: Math.max(120, scene.width), height: Math.max(120, scene.height) };
  }
  const rects: GraphRect[] = [...nodes, ...groups];
  // Automatic lanes are not waypoints. Hiding or revealing links must not change fit.
  for (const route of routes) if (route.edge.points) rects.push(route.bounds);
  for (const guide of scene.guides ?? []) {
    rects.push(guide);
    if (guide.x2 || guide.y2) rects.push({ x: guide.x2, y: guide.y2, width: 0, height: 0 });
  }
  const b = bounds(rects);
  // Generated lifelines count as guides, just like explicit activation bars.
  if (scene.lifelines) for (const node of nodes) {
    b.height = Math.max(b.height, geometry.lifelineEnd(node) - b.y);
  }
  b.width = Math.max(120, b.width);
  b.height = Math.max(120, b.height);
  return b;
}

function overlaps(a: GraphRect, b: GraphRect, margin = 0) {
  return a.x < b.x + b.width + margin && a.x + a.width > b.x - margin &&
    a.y < b.y + b.height + margin && a.y + a.height > b.y - margin;
}

function inside(n: GraphNode, p: GraphPoint, zoom: number) {
  const { shape } = n, x = p.x - n.x;
  let w = n.width, h = n.height, y = p.y - n.y;
  if (x < 0 || y < 0 || x > w || y > h || w <= 0 || h <= 0) return false;
  if (shape === "diamond") return Math.abs(2 * x / w - 1) + Math.abs(2 * y / h - 1) <= 1;
  if (shape === "oval") return (2 * x / w - 1) ** 2 + (2 * y / h - 1) ** 2 <= 1;
  if (shape === "hexagon") return Math.min(x, w - x) >= Math.min(body, w / 2) * Math.abs(2 * y / h - 1);
  if (isFlowShape(shape)) {
    if (shape !== "flow_io") return true;
    const slant = Math.min(inset, w / 2), t = y / h;
    return x >= slant * (1 - t) && w - x >= slant * t;
  }
  if (shape === "folder") return y >= folder_tab_height || x <= folder_tab_width(w, text_width(n.tag ?? "", body));
  if (shape === "document") return w - x + y >= Math.min(inset, w / 2, h / 2);
  if (shape === "compartments" || shape === "record" || shape === "part" ||
    shape === "profile" || shape === "component" || shape === "frame") return true;
  if (shape === "box3d") {
    const depth = Math.min(inset - unit / 2, w / 2, h / 2);
    if (Math.min(x + y, w - x + h - y) < depth) return false;
    if (y < depth || x > w - depth) return true;
    w -= depth;
    h -= depth;
    y -= depth;
  }
  const small = shape === "rect" || shape === "timingBand" || shape === "box3d";
  const corner = shape === "pill" ? Math.min(h * 0.45, inset + 2 * gap) : small ? radius :
    shape === "state" ? 2 * radius + 2 * unit : 2 * radius;
  const r = Math.min(worldRadius(corner, zoom), w / 2, h / 2);
  const dx = Math.max(0, r - Math.min(x, w - x)), dy = Math.max(0, r - Math.min(y, h - y));
  return dx * dx + dy * dy <= r * r;
}

function distanceSquared(p: GraphPoint, a: GraphPoint, b: GraphPoint) {
  const vx = b.x - a.x, vy = b.y - a.y;
  const len = vx * vx + vy * vy;
  const t = len <= 1e-6 ? 0 : clamp(((p.x - a.x) * vx + (p.y - a.y) * vy) / len, 0, 1);
  const dx = p.x - (a.x + t * vx), dy = p.y - (a.y + t * vy);
  return dx * dx + dy * dy;
}

/** Immutable, scene-local layout and hit index. */
export class GraphGeometry {
  readonly nodes: readonly GraphNode[];
  readonly groups: readonly LayoutGroup[];
  readonly routes: readonly GraphRoute[];
  readonly bounds: GraphRect;
  readonly byId = new Map<string, GraphNode>();
  private readonly headers: GraphRect[];
  private smallestSide = Infinity;
  private readonly routesById = new Map<string, GraphRoute>();
  private readonly grid = new Map<string, GraphNode[]>();

  constructor(readonly scene: NodeGraphScene) {
    const refit = scene.groups?.some((g) => g.fitMembers);
    const fixed = !!(scene.intrinsicSizing || scene.separateRows || refit) && fixedGeometry(scene);
    this.nodes = layoutNodes(scene, fixed);
    this.groups = layoutGroups(scene, this.nodes, fixed || !refit);
    this.headers = this.groups.map(groupHeaderBounds);
    for (const n of this.nodes) {
      this.smallestSide = Math.min(this.smallestSide, n.width, n.height);
      this.byId.set(n.id, n);
      const right = Math.floor((n.x + n.width) / cellSize);
      const bottom = Math.floor((n.y + n.height) / cellSize);
      for (let x = Math.floor(n.x / cellSize); x <= right; ++x) {
        for (let y = Math.floor(n.y / cellSize); y <= bottom; ++y) {
          const key = `${x}:${y}`;
          let list = this.grid.get(key);
          if (!list) this.grid.set(key, list = []);
          list.push(n);
        }
      }
    }
    this.routes = routeEdges(this.nodes, this.byId, scene.edges, this.headers);
    for (const route of this.routes) this.routesById.set(route.edge.id, route);
    this.bounds = sceneBounds(this);
  }

  lifelineEnd(node: GraphNode) {
    return Math.max(node.y + node.height + 60, this.scene.height - 32);
  }

  // Expand each obstacle by the half-label, then walk out of overlapping
  // forbidden intervals on either side of the midpoint. On success the box
  // receives the closest clear centre on this run, not on the endpoint chord.
  labelFits(box: GraphRect, a: GraphPoint, b: GraphPoint, zoom: number,
    projected: readonly GraphRect[], occupied: readonly number[]) {
    const dx = b.x - a.x, dy = b.y - a.y;
    const pad = gap / zoom, headerPad = inset / (2 * zoom);
    let before = 0.5, after = 0.5;
    function block(x: number, y: number, right: number, bottom: number, margin: number) {
      const left = x - margin - box.width / 2, top = y - margin - box.height / 2;
      right += margin + box.width / 2;
      bottom += margin + box.height / 2;
      if (Math.max(a.x, b.x) <= left || Math.min(a.x, b.x) >= right ||
        Math.max(a.y, b.y) <= top || Math.min(a.y, b.y) >= bottom) return;
      let enter = -Infinity, leave = Infinity;
      if (dx) {
        enter = ((dx > 0 ? left : right) - a.x) / dx;
        leave = ((dx > 0 ? right : left) - a.x) / dx;
      }
      if (dy) {
        enter = Math.max(enter, ((dy > 0 ? top : bottom) - a.y) / dy);
        leave = Math.min(leave, ((dy > 0 ? bottom : top) - a.y) / dy);
      }
      if (enter < before && before < leave) before = enter;
      if (enter < after && after < leave) after = leave;
    }
    for (;;) {
      const prev = before, next = after;
      for (const n of this.nodes) block(n.x, n.y, n.x + n.width, n.y + n.height, 2 * pad);
      for (let i = 0; i < this.headers.length; ++i) {
        if (this.groups[i].shape === "lane") continue;
        const g = this.headers[i];
        block(g.x, g.y, g.x + g.width, g.y + g.height, headerPad);
      }
      for (const g of projected) block(g.x, g.y, g.x + g.width, g.y + g.height, pad);
      // Packed world bounds of terminal marks and earlier captions.
      for (let i = 0; i < occupied.length; i += 4) {
        block(occupied[i], occupied[i + 1], occupied[i + 2], occupied[i + 3], pad);
      }
      if (before < 0 && after > 1) return false;
      if (before === prev && after === next) break;
    }
    const t = before >= 0 && (after > 1 || 0.5 - before <= after - 0.5) ? before : after;
    box.x = a.x + t * dx - box.width / 2;
    box.y = a.y + t * dy - box.height / 2;
    return true;
  }

  minimapOccludes(box: GraphRect, selected: string | null) {
    const node = selected !== null && this.byId.get(selected);
    if (node && overlaps(box, node)) return true;
    if (this.scene.guides) for (const g of this.scene.guides) {
      if (g.kind === "bar" && overlaps(box, g)) return true;
    }
    return false;
  }

  anchor(id: string): GraphAnchor | null {
    const n = this.byId.get(id);
    if (n) {
      const x = n.x + n.width / 2;
      return { kind: "node", id, x, y: n.y, centerX: x, centerY: n.y + n.height / 2 };
    }
    const route = this.routesById.get(id);
    if (!route) return null;
    const { x, y } = routePoint(route, 0.5);
    return { kind: "edge", id, x, y, centerX: x, centerY: y };
  }

  // Extend only small targets into unoccupied space. Equidistant misses are ambiguous.
  private nearbyCard(point: GraphPoint, target: number): GraphHit | null {
    if (this.smallestSide >= target) return null;
    const { x, y } = point, half = target / 2;
    let nearest: GraphNode | undefined, best = Infinity;
    const right = Math.floor((x + half) / cellSize), bottom = Math.floor((y + half) / cellSize);
    for (let col = Math.floor((x - half) / cellSize); col <= right; ++col) {
      for (let row = Math.floor((y - half) / cellSize); row <= bottom; ++row) {
        const bucket = this.grid.get(`${col}:${row}`);
        if (!bucket) continue;
        for (const n of bucket) {
          if (n === nearest || (n.width >= target && n.height >= target)) continue;
          const dx = Math.max(n.x - x, x - n.x - n.width, 0);
          const dy = Math.max(n.y - y, y - n.y - n.height, 0);
          if ((!dx && !dy) || 2 * dx > Math.max(0, target - n.width) || 2 * dy > Math.max(0, target - n.height)) continue;
          const distance = dx * dx + dy * dy;
          if (distance < best) {
            nearest = n;
            best = distance;
          } else if (distance === best) nearest = undefined;
        }
      }
    }
    return nearest ? { kind: "node", id: nearest.id } : null;
  }

  pick(point: GraphPoint, zoom: number, drawn: readonly GraphRoute[], hoverId: string | null,
    raised?: readonly GraphNode[], targetSize: number = pointer_target): GraphHit | null {
    const { x, y } = point;
    if (raised) for (let i = raised.length - 1; i >= 0; --i) {
      const n = raised[i];
      if (inside(n, point, zoom)) return { kind: "node", id: n.id };
    }
    const bucket = this.grid.get(`${Math.floor(x / cellSize)}:${Math.floor(y / cellSize)}`);
    if (bucket) {
      for (let i = bucket.length - 1; i >= 0; --i) {
        const n = bucket[i];
        if (inside(n, point, zoom)) return { kind: "node", id: n.id };
      }
    }
    const radius = 2 * gap / Math.max(zoom, 0.25);
    let best = radius * radius, nearest: string | null = null;
    for (const { edge, bounds: b, segments } of drawn) {
      if (x < b.x - radius || x > b.x + b.width + radius || y < b.y - radius || y > b.y + b.height + radius) continue;
      for (let i = 1; i < segments.length; ++i) {
        const d = distanceSquared(point, segments[i - 1], segments[i]);
        if (d > best) continue;
        if (this.scene.edgePicking !== "nearest") return { kind: "edge", id: edge.id };
        if (nearest === null || d < best || edge.id === hoverId) {
          nearest = edge.id;
          best = d;
        }
      }
    }
    return nearest === null ? this.nearbyCard(point, targetSize / zoom) : { kind: "edge", id: nearest };
  }
}

/** Recompute when presentation changes, never for each animation frame. */
export class LinkPresentation {
  readonly visible: GraphRoute[] = [];
  readonly active = new Set<string>();
  readonly neighbors = new Set<string>();
  readonly hasNodeFocus: boolean;
  readonly dense: boolean;
  readonly focus: string | null;
  readonly selected: string | null;

  constructor(readonly geometry: GraphGeometry, readonly state: GraphPresentation, readonly hover: string | null) {
    this.selected = state.selectedId ?? null;
    this.focus = state.focusId ?? null;
    this.hasNodeFocus = (this.selected !== null && geometry.byId.has(this.selected)) ||
      (hover !== null && geometry.byId.has(hover));
    this.dense = geometry.routes.length > 24;
    for (const route of geometry.routes) {
      const { id, source, target } = route.edge;
      const out = source === this.selected || source === hover;
      const incoming = target === this.selected || target === hover;
      const active = incoming || out || id === this.selected || id === hover || id === this.focus ||
        state.pulses?.has(id) || state.highlightedEdges?.has(id);
      if (!active && state.links === "incident") continue;
      if (out) this.neighbors.add(target);
      if (incoming) this.neighbors.add(source);
      if (active || (state.highlightedNodes?.has(source) && state.highlightedNodes.has(target))) this.active.add(id);
      this.visible.push(route);
    }
  }
}
