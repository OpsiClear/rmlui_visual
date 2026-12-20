import { clamp } from "./camera.ts";
import { type GraphRoute, routeEdges, routePoint } from "./routing.ts";
import type {
  GraphAnchor, GraphGroup, GraphHit, GraphNode, GraphPoint, GraphPresentation,
  GraphRect, NodeGraphScene,
} from "./types.ts";

const cellSize = 240;
const utf8 = new TextEncoder();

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

function layoutNodes(scene: NodeGraphScene) {
  if (!scene.separateRows || scene.nodes.length < 2) return scene.nodes;
  const nodes = scene.nodes.slice();
  const order = nodes.map((_, index) => index).sort((a, b) => nodes[a].y - nodes[b].y || nodes[a].x - nodes[b].x);
  // Preserve scene paint order and never move the caller's coordinates.
  for (let i = 0; i < order.length; ++i) {
    const n = nodes[order[i]];
    let y = n.y;
    for (let j = 0; j < i; ++j) {
      const prior = nodes[order[j]];
      if (n.x < prior.x + prior.width + 12 && prior.x < n.x + n.width + 12) {
        y = Math.max(y, prior.y + prior.height + 22);
      }
    }
    if (y !== n.y) nodes[order[i]] = { ...n, y };
  }
  return nodes;
}

export interface LayoutGroup extends GraphGroup {
  count: number;
}

function layoutGroups(scene: NodeGraphScene, nodes: readonly GraphNode[]): LayoutGroup[] {
  if (!scene.groups?.length) return [];
  const members = new Map<string, GraphNode[]>();
  for (const n of nodes) {
    if (!n.groupId) continue;
    let list = members.get(n.groupId);
    if (!list) members.set(n.groupId, list = []);
    list.push(n);
  }
  return scene.groups.map((g) => {
    const list = members.get(g.id);
    const group = { ...g, count: list?.length ?? 0 };
    if (g.fitMembers && list && nodes.length > 1) {
      const b = bounds(list);
      const padding = Math.max(12, g.padding ?? 24), header = Math.max(28, g.headerHeight ?? 40);
      const minWidth = g.label ? clamp(utf8.encode(g.label).length * 8.2 + 128, 220, 440) : 180;
      group.width = Math.max(minWidth, b.width + padding * 2);
      group.height = Math.max(84, b.height + header + 10 + padding);
      group.x = b.x + (b.width - group.width) / 2;
      group.y = b.y - header - 10;
    }
    return group;
  });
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

function overlaps(a: GraphRect, b: GraphRect, margin = 0, height = b.height) {
  return a.x < b.x + b.width + margin && a.x + a.width > b.x - margin &&
    a.y < b.y + height + margin && a.y + a.height > b.y - margin;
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
  private readonly routesById = new Map<string, GraphRoute>();
  private readonly grid = new Map<string, GraphNode[]>();

  constructor(readonly scene: NodeGraphScene) {
    this.nodes = layoutNodes(scene);
    this.groups = layoutGroups(scene, this.nodes);
    for (const n of this.nodes) {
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
    this.routes = routeEdges(this.nodes, this.byId, scene.edges, this.groups);
    for (const route of this.routes) this.routesById.set(route.edge.id, route);
    this.bounds = sceneBounds(this);
  }

  lifelineEnd(node: GraphNode) {
    return Math.max(node.y + node.height + 60, this.scene.height - 32);
  }

  labelFits(box: GraphRect, placed: readonly GraphRect[]) {
    for (const n of this.nodes) if (overlaps(box, n, 8)) return false;
    for (const g of this.groups) if (overlaps(box, g, 6, g.headerHeight ?? 40)) return false;
    for (const other of placed) if (overlaps(box, other, 4)) return false;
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

  pick(point: GraphPoint, zoom: number, drawn: readonly GraphRoute[], hoverId: string | null): GraphHit | null {
    const { x, y } = point;
    const bucket = this.grid.get(`${Math.floor(x / cellSize)}:${Math.floor(y / cellSize)}`);
    if (bucket) {
      for (let i = bucket.length - 1; i >= 0; --i) {
        const n = bucket[i];
        if (x >= n.x && y >= n.y && x <= n.x + n.width && y <= n.y + n.height) {
          return { kind: "node", id: n.id };
        }
      }
    }
    const radius = 8 / Math.max(zoom, 0.25);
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
    return nearest === null ? null : { kind: "edge", id: nearest };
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
