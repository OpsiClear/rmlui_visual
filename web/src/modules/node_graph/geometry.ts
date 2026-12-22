import {
  body,
  card_max_width,
  gap,
  inset,
  leading,
  outer_gap,
  pointer_target,
  radius,
  stroke,
  title,
  unit,
} from "../../theme/generated/designScale.ts";
import { text_width } from "../../theme/generated/fontAdvances.ts";
import {
  actor_height,
  card_size,
  folder_tab_height,
  folder_tab_width,
  frame_tab,
  grid_ceil,
  group_size,
  line_box,
  lollipop_height,
  metric_width,
  surface_width,
} from "../../theme/generated/visualLayout.ts";
import { route_update } from "../../theme/generated/workbenchPolicy.ts";
import { clamp } from "./camera.ts";
import { worldRadius } from "./detail.ts";
import {
  type GraphRoute,
  groupHeaderBounds,
  routeEdges,
  routePoint,
  stepHitsNode,
} from "./routing.ts";
import type {
  GraphAnchor,
  GraphCamera,
  GraphGroup,
  GraphGuide,
  GraphHit,
  GraphNode,
  GraphPoint,
  GraphPresentation,
  GraphRect,
  NodeGraphScene,
} from "./types.ts";

const cellSize = 240;

class Bounds {
  left = Infinity;
  top = Infinity;
  right = -Infinity;
  bottom = -Infinity;

  include({ x, y }: GraphPoint, width = 0, height = 0) {
    this.left = Math.min(this.left, x);
    this.top = Math.min(this.top, y);
    this.right = Math.max(this.right, x + width);
    this.bottom = Math.max(this.bottom, y + height);
  }

  includeRect(item: GraphRect) {
    this.include(item, item.width, item.height);
  }

  guide(g: GraphGuide) {
    if (g.kind === "start" || g.kind === "end") {
      const x = g.kind === "start" ? g.x : g.x2,
        y = g.kind === "start" ? g.y : g.y2;
      this.include(
        { x: x - g.width / 2, y: y - g.height / 2 },
        g.width,
        g.height,
      );
      this.include(g.kind === "start" ? { x: g.x2, y: g.y2 } : g);
    } else if (g.kind === "bar") {
      this.include(g, Math.max(1, g.width), Math.max(1, g.height));
    } else {
      this.includeRect(g);
      this.include({ x: g.x2, y: g.y2 });
    }
  }

  rect(): GraphRect {
    return {
      x: this.left,
      y: this.top,
      width: this.right - this.left,
      height: this.bottom - this.top,
    };
  }
}

// Native tiny rounded corners have two chords per quadrant. Below this
// diameter the painted mark is a solid, pixel-aligned rectangle.
const minRoundedDiameter = 1 / Math.cos(Math.PI / 8);

export function barBounds(g: GraphGuide, scale: number, box: GraphRect) {
  const w = Math.max(1, g.width), h = Math.max(1, g.height);
  if (Math.min(w, h) * scale >= minRoundedDiameter) {
    box.x = g.x;
    box.y = g.y;
    box.width = w;
    box.height = h;
    return true;
  }
  const left = Math.round(g.x * scale), top = Math.round(g.y * scale);
  box.x = left / scale;
  box.y = top / scale;
  box.width = Math.max(1, Math.round((g.x + w) * scale) - left) / scale;
  box.height = Math.max(1, Math.round((g.y + h) * scale) - top) / scale;
  return false;
}

function rowWidth(line: string) {
  const split = line.indexOf("\t");
  if (split < 0) return text_width(line, body);
  return metric_width(
    text_width(line.slice(0, split), body),
    text_width(line.slice(split + 1), body),
  );
}

export function isFlowShape(shape: GraphNode["shape"]) {
  return shape === "flow_process" || shape === "flow_io" ||
    shape === "flow_subprocess" || shape === "flow_store";
}

function measureNode(n: GraphNode): GraphNode {
  const { shape } = n;
  const titleOnly = shape === "diamond" || shape === "oval" ||
    shape === "figure" || shape === "lollipop" ||
    shape === "lifeline" || shape === "timingBand" || isFlowShape(shape);
  const rail = (!shape || shape === "card") && !n.rows?.length;
  const sections = !titleOnly && !rail && shape !== "frame" &&
    shape !== "hexagon" &&
    shape !== "box3d" && shape !== "pill" && shape !== "document" &&
    shape !== "person";
  const tag = !titleOnly && shape !== "folder" && shape !== "frame"
    ? n.tag
    : undefined;
  const subtitle = !titleOnly && n.subtitle;
  let support = Math.max(
    tag ? text_width(tag.replace(/_/g, " ").toUpperCase(), body) : 0,
    subtitle ? text_width(subtitle, body) : 0,
  );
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
  const top = shape === "figure"
    ? actor_height
    : shape === "lollipop"
    ? lollipop_height
    : shape === "folder"
    ? folder_tab_height
    : shape === "frame"
    ? title + leading
    : shape === "box3d"
    ? inset - unit / 2
    : shape === "person"
    ? title + leading + inset
    : 0;
  const extra = shape === "flow_io" || shape === "flow_subprocess"
    ? 2 * inset
    : shape === "hexagon"
    ? 2 * body
    : shape === "box3d"
    ? top
    : shape === "document"
    ? inset
    : rail
    ? gap
    : 0;
  const size = card_size(
    text_width(n.label, title, true) + extra,
    support + extra,
    rows,
    !!tag,
    !!subtitle,
    sections,
    split,
    !titleOnly && n.badge ? text_width(n.badge, body) : 0,
  );
  let { width } = size;
  if (shape === "folder" && n.tag) {
    width = Math.max(width, surface_width(text_width(n.tag, body)));
  }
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
  return !!scene.lifelines ||
    scene.edges.some((edge) => edge.route === "timeline" || edge.points?.length) ||
    scene.nodes.some((n) =>
      n.shape === "timingBand" || n.shape === "lifeline"
    ) ||
    !!scene.guides?.some((g) =>
      g.kind === "baseline" || g.kind === "tick" || g.kind === "axis" ||
      g.kind === "bar"
    );
}

function layoutNodes(scene: NodeGraphScene, fixed: boolean) {
  if (
    fixed ||
    (!scene.intrinsicSizing && (!scene.separateRows || scene.nodes.length < 2))
  ) return scene.nodes;
  const nodes = scene.intrinsicSizing
    ? scene.nodes.map(measureNode)
    : scene.nodes.slice();
  if (nodes.length < 2) return nodes;
  const order = nodes.map((_, index) => index).sort((a, b) =>
    nodes[a].y - nodes[b].y || nodes[a].x - nodes[b].x
  );
  // Preserve scene paint order and never move the caller's coordinates.
  for (let i = 1; i < order.length; ++i) {
    const n = nodes[order[i]];
    let y = n.y;
    for (let j = 0; j < i; ++j) {
      const prior = nodes[order[j]];
      if (
        n.x < prior.x + prior.width + inset && prior.x < n.x + n.width + inset
      ) {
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

interface GroupMembers {
  index: number;
  nodes: number[];
  children: number[];
  descendants?: GroupMembers[];
  edges?: number[];
  guides?: number[];
}

interface GroupLayout {
  groups: readonly LayoutGroup[];
  byId: ReadonlyMap<string, GroupMembers>;
}

function subtree(
  id: string,
  byId: GroupLayout["byId"],
  groups: readonly LayoutGroup[],
  nodes: readonly GraphNode[],
) {
  const moving = new Set([id]), cards = new Map<string, number>();
  for (const current of moving) {
    const members = byId.get(current)!;
    for (const i of members.children) moving.add(groups[i].id);
    for (const i of members.nodes) cards.set(nodes[i].id, i);
  }
  return { moving, cards };
}

function fitGroup(
  g: LayoutGroup,
  members: GroupMembers,
  nodes: readonly GraphNode[],
  groups: readonly LayoutGroup[],
  scene: NodeGraphScene,
) {
  if (!members.nodes.length && !members.children.length) return;
  const box = new Bounds();
  for (const i of members.nodes) box.includeRect(nodes[i]);
  if (members.descendants) {
    for (const child of members.descendants) {
      box.includeRect(groups[child.index]);
      for (const i of child.nodes) box.includeRect(nodes[i]);
    }
  }
  if (members.edges) {
    for (const i of members.edges) {
      const points = scene.edges[i].points;
      if (points) { for (const point of points) box.include(point); }
    }
  }
  if (members.guides && scene.guides) {
    for (const i of members.guides) box.guide(scene.guides[i]);
  }
  const b = box.rect(), frame = g.shape === "frame";
  const header = frame ? frame_tab(text_width(g.label, body)) : group_size(
    text_width(g.label, title, true),
    g.count ? text_width(String(g.count), body) : 0,
    false,
  );
  const padding = Math.max(inset, g.padding ?? (frame ? inset : outer_gap));
  const width = b.width + padding * 2, height = b.height + inset + padding;
  g.headerHeight = Math.max(header.height, g.headerHeight ?? 0);
  g.width = Math.max(header.width, frame ? grid_ceil(width) : width);
  g.height = g.headerHeight + (frame ? grid_ceil(height) : height);
  g.x = b.x + (b.width - g.width) / 2;
  g.y = b.y - g.headerHeight - inset;
}

function layoutGroups(
  scene: NodeGraphScene,
  nodes: readonly GraphNode[],
  fixed: boolean,
): GroupLayout {
  const byId = new Map<string, GroupMembers>();
  if (!scene.groups?.length) return { groups: [], byId };
  const baseline = scene.guides?.find((guide) => guide.kind === "baseline");
  const groups = scene.groups.map((g, index) => {
    const group: LayoutGroup = { ...g, count: 0 };
    if (g.shape === "lane" && baseline) {
      group.laneWidth = baseline.x - baseline.width - g.x;
    }
    byId.set(group.id, { index, nodes: [], children: [] });
    return group;
  });
  // Resolve legacy scenes once, against authored boxes. Moving a frame across
  // another card must never adopt it, or override even a partial explicit tree.
  const infer = !groups.some((g) => g.groupId) && !nodes.some((n) => n.groupId);
  for (let i = 0; i < nodes.length; ++i) {
    let id = nodes[i].groupId;
    if (infer) {
      const n = scene.nodes[i], x = n.x + n.width / 2, y = n.y + n.height / 2;
      let area = Infinity;
      for (const g of groups) {
        if (
          x >= g.x && x <= g.x + g.width && y >= g.y && y <= g.y + g.height &&
          g.width * g.height < area
        ) {
          id = g.id;
          area = g.width * g.height;
        }
      }
    }
    if (id) byId.get(id)?.nodes.push(i);
  }
  for (let i = 0; i < groups.length; ++i) {
    const parent = groups[i].groupId;
    if (parent) byId.get(parent)?.children.push(i);
  }
  const attachments = groups.some((g) => g.fitMembers) &&
    (scene.edges.some((e) => e.points?.length) ||
      scene.guides?.some((g) => g.nodeId));
  const visited = new Set<LayoutGroup>();
  function fit(g: LayoutGroup) {
    if (visited.has(g)) return;
    visited.add(g);
    const members = byId.get(g.id)!;
    g.count = members.nodes.length;
    for (const i of members.children) {
      fit(groups[i]);
      g.count += groups[i].count;
    }
    if (!g.fitMembers) return;
    // A fixed intermediate box need not contain all its descendants. Index
    // their boxes and owned marks, but never a crossing wire.
    if (members.children.length || attachments) {
      const { moving, cards } = subtree(g.id, byId, groups, nodes);
      if (members.children.length) {
        members.descendants = [];
        for (const id of moving) {
          if (id !== g.id) members.descendants.push(byId.get(id)!);
        }
      }
      if (attachments && scene.guides) {
        for (let i = 0; i < scene.guides.length; ++i) {
          const id = scene.guides[i].nodeId;
          if (id && cards.has(id)) {
            (members.guides ??= []).push(i);
          }
        }
      }
      if (attachments) {
        for (let i = 0; i < scene.edges.length; ++i) {
          const { source, target, points } = scene.edges[i];
          if (
            points?.length && (cards.has(source) || moving.has(source)) &&
            (cards.has(target) || moving.has(target))
          ) {
            (members.edges ??= []).push(i);
          }
        }
      }
    }
    if (!fixed && g.fitMembers === true) {
      fitGroup(g, members, nodes, groups, scene);
    }
  }
  for (const g of groups) fit(g);
  return { groups, byId };
}

// Preserve borrowed and unchanged geometry between drag frames and undo steps.
function mapChanged<T>(
  items: readonly T[],
  update: (item: T) => T,
): readonly T[] {
  let result: T[] | undefined;
  for (let i = 0; i < items.length; ++i) {
    const next = update(items[i]);
    if (next !== items[i]) (result ??= items.slice())[i] = next;
  }
  return result ?? items;
}

function moveGuide(g: GraphGuide, dx: number, dy: number) {
  const x = g.x + dx, y = g.y + dy;
  return g.kind === "bar"
    ? { ...g, x, y }
    : { ...g, x, y, x2: g.x2 + dx, y2: g.y2 + dy };
}

function layoutGuides(scene: NodeGraphScene, nodes: readonly GraphNode[]) {
  if (!scene.guides?.length || nodes === scene.nodes) return scene;
  const shifts = new Map<string, number>();
  for (let i = 0; i < nodes.length; ++i) {
    const dy = nodes[i].y - scene.nodes[i].y;
    if (dy) shifts.set(nodes[i].id, dy);
  }
  if (!shifts.size) return scene;
  const guides = mapChanged(scene.guides, (g) => {
    const dy = g.nodeId && shifts.get(g.nodeId);
    return dy ? moveGuide(g, 0, dy) : g;
  });
  return guides === scene.guides ? scene : { ...scene, guides };
}

function sceneBounds(geometry: GraphGeometry): GraphRect {
  const { scene, nodes, groups, routes } = geometry;
  if (
    scene.bounds === "scene" ||
    (!nodes.length && !groups.length && !routes.length && !scene.guides?.length)
  ) {
    return {
      x: 0,
      y: 0,
      width: Math.max(120, scene.width),
      height: Math.max(120, scene.height),
    };
  }
  const box = new Bounds();
  for (const n of nodes) box.includeRect(n);
  for (const g of groups) box.includeRect(g);
  // Automatic lanes are not waypoints. Hiding or revealing links must not change fit.
  for (const { edge, bounds } of routes) {
    if (edge.points) box.includeRect(bounds);
  }
  if (scene.guides) { for (const guide of scene.guides) box.guide(guide); }
  const b = box.rect();
  // Generated lifelines count as guides, just like explicit activation bars.
  if (scene.lifelines) {
    for (const node of nodes) {
      b.height = Math.max(b.height, geometry.lifelineEnd(node) - b.y);
    }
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
  if (shape === "diamond") {
    return Math.abs(2 * x / w - 1) + Math.abs(2 * y / h - 1) <= 1;
  }
  if (shape === "oval") return (2 * x / w - 1) ** 2 + (2 * y / h - 1) ** 2 <= 1;
  if (shape === "hexagon") {
    return Math.min(x, w - x) >=
      Math.min(body, w / 2) * Math.abs(2 * y / h - 1);
  }
  if (isFlowShape(shape)) {
    if (shape !== "flow_io") return true;
    const slant = Math.min(inset, w / 2), t = y / h;
    return x >= slant * (1 - t) && w - x >= slant * t;
  }
  if (shape === "folder") {
    return y >= folder_tab_height ||
      x <= folder_tab_width(w, text_width(n.tag ?? "", body));
  }
  if (shape === "document") return w - x + y >= Math.min(inset, w / 2, h / 2);
  if (
    shape === "compartments" || shape === "record" || shape === "part" ||
    shape === "profile" || shape === "component" || shape === "frame"
  ) return true;
  if (shape === "box3d") {
    const depth = Math.min(inset - unit / 2, w / 2, h / 2);
    if (Math.min(x + y, w - x + h - y) < depth) return false;
    if (y < depth || x > w - depth) return true;
    w -= depth;
    h -= depth;
    y -= depth;
  }
  const small = shape === "rect" || shape === "timingBand" || shape === "box3d";
  const corner = shape === "pill"
    ? Math.min(h * 0.45, inset + 2 * gap)
    : small
    ? radius
    : shape === "state"
    ? 2 * radius + 2 * unit
    : 2 * radius;
  return insideCorners(x, y, w, h, worldRadius(corner, zoom));
}

function insideCorners(
  x: number,
  y: number,
  w: number,
  h: number,
  corner: number,
) {
  const r = Math.min(corner, w / 2, h / 2);
  const dx = Math.max(0, r - Math.min(x, w - x)),
    dy = Math.max(0, r - Math.min(y, h - y));
  return dx * dx + dy * dy <= r * r;
}

function distanceSquared(p: GraphPoint, a: GraphPoint, b: GraphPoint) {
  const vx = b.x - a.x, vy = b.y - a.y;
  const len = vx * vx + vy * vy;
  const t = len <= 1e-6
    ? 0
    : clamp(((p.x - a.x) * vx + (p.y - a.y) * vy) / len, 0, 1);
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
  private readonly groupIndex: GroupLayout["byId"];
  private smallestSide = Infinity;
  private readonly routesById = new Map<string, GraphRoute>();
  private readonly grid = new Map<string, GraphNode[]>();
  private barBox?: GraphRect;

  constructor(readonly scene: NodeGraphScene, layout?: GroupLayout) {
    if (layout) {
      this.nodes = scene.nodes;
    } else {
      const refit = scene.groups?.some((g) => g.fitMembers === true);
      const fixed = !!(scene.intrinsicSizing || scene.separateRows || refit) &&
        fixedGeometry(scene);
      this.nodes = layoutNodes(scene, fixed);
      this.scene = scene = layoutGuides(scene, this.nodes);
      layout = layoutGroups(scene, this.nodes, fixed || !refit);
    }
    this.groups = layout.groups;
    this.groupIndex = layout.byId;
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

  groupBounds(id: string): GraphRect | null {
    const members = this.groupIndex.get(id);
    if (!members) return null;
    const { x, y, width, height } = this.groups[members.index];
    return { x, y, width, height };
  }

  pickGroup({ x, y }: GraphPoint) {
    for (let i = this.groups.length - 1; i >= 0; --i) {
      const g = this.groups[i];
      if (g.draggable === false || g.shape === "lane") continue;
      const box = g.shape === "frame" ? g : this.headers[i];
      if (
        x >= box.x && x <= box.x + box.width && y >= box.y &&
        y <= box.y + box.height
      ) {
        return { kind: "group" as const, id: g.id };
      }
    }
    return null;
  }

  /** Compute membership once per gesture. Each frame uses the original layout
   * and total displacement, never a newly measured or separated set of cards. */
  groupDrag(id: string) {
    const { moving, cards } = subtree(
      id,
      this.groupIndex,
      this.groups,
      this.nodes,
    );
    const ancestors = new Set<GroupMembers>();
    let parent = this.groups[this.groupIndex.get(id)!.index].groupId;
    while (parent && !moving.has(parent)) {
      const members = this.groupIndex.get(parent);
      if (!members || ancestors.has(members)) break;
      ancestors.add(members);
      parent = this.groups[members.index].groupId;
    }
    return (dx: number, dy: number): GraphGeometry => {
      if (!dx && !dy) return this;
      const translate = <T extends GraphPoint>(p: T) => ({
        ...p,
        x: p.x + dx,
        y: p.y + dy,
      });
      const nodes = mapChanged(
        this.nodes,
        (n) => cards.has(n.id) ? translate(n) : n,
      );
      const groups = this.groups.map((g) =>
        moving.has(g.id) ? translate(g) : g
      );
      const guides = this.scene.guides &&
        mapChanged(
          this.scene.guides,
          (g) => g.nodeId && cards.has(g.nodeId) ? moveGuide(g, dx, dy) : g,
        );
      const edges = mapChanged(this.scene.edges, (e) => {
        if (!e.points?.length) return e;
        const from = cards.has(e.source) || moving.has(e.source);
        const to = cards.has(e.target) || moving.has(e.target);
        const preserveEnd = from !== to && (e.route === "timeline" ||
          !this.byId.has(e.source) || !this.byId.has(e.target));
        let blocked = false;
        if (
          !from && !to && e.route === "orthogonal" &&
          this.byId.has(e.source) && this.byId.has(e.target)
        ) {
          for (const i of cards.values()) {
            if (stepHitsNode(e.points, nodes[i])) {
              blocked = true;
              break;
            }
          }
        }
        switch (route_update(from && to, from !== to, preserveEnd, blocked)) {
          case 1:
            return { ...e, points: e.points.map(translate) };
          case 2:
            return { ...e, points: undefined };
          case 3: {
            const points = e.points.slice(), i = from ? 0 : points.length - 1;
            points[i] = translate(points[i]);
            return { ...e, points };
          }
          default:
            return e;
        }
      });
      const scene = { ...this.scene, nodes, groups, guides, edges };
      for (const members of ancestors) {
        const i = members.index;
        if (!groups[i].fitMembers) continue;
        groups[i] = { ...groups[i] };
        fitGroup(groups[i], members, nodes, groups, scene);
      }
      return new GraphGeometry(scene, { groups, byId: this.groupIndex });
    };
  }

  lifelineEnd(node: GraphNode) {
    const owner = node.groupId && this.groupIndex.get(node.groupId);
    const frame = owner
      ? this.groups[owner.index]
      : this.groups.length === 1
      ? this.groups[0]
      : undefined;
    const bottom = frame?.shape === "frame"
      ? frame.y + frame.height
      : this.scene.height - outer_gap;
    return Math.max(node.y + node.height, bottom - 2 * gap);
  }

  // Expand each obstacle by the half-label, then walk out of overlapping
  // forbidden intervals on either side of the midpoint. On success the box
  // receives the closest clear centre on this run, not on the endpoint chord.
  labelFits(
    box: GraphRect,
    a: GraphPoint,
    b: GraphPoint,
    zoom: number,
    projected: readonly GraphRect[],
    occupied: readonly number[],
    clearance = 2 * gap / zoom,
  ) {
    const dx = b.x - a.x, dy = b.y - a.y;
    const pad = gap / zoom, headerPad = inset / (2 * zoom);
    let before = 0.5, after = 0.5;
    function block(
      x: number,
      y: number,
      right: number,
      bottom: number,
      margin: number,
    ) {
      const left = x - margin - box.width / 2,
        top = y - margin - box.height / 2;
      right += margin + box.width / 2;
      bottom += margin + box.height / 2;
      if (
        Math.max(a.x, b.x) <= left || Math.min(a.x, b.x) >= right ||
        Math.max(a.y, b.y) <= top || Math.min(a.y, b.y) >= bottom
      ) return;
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
      for (const n of this.nodes) {
        block(n.x, n.y, n.x + n.width, n.y + n.height, clearance);
      }
      for (let i = 0; i < this.headers.length; ++i) {
        if (this.groups[i].shape === "lane") continue;
        const g = this.headers[i];
        block(g.x, g.y, g.x + g.width, g.y + g.height, headerPad);
      }
      for (const g of projected) {
        block(g.x, g.y, g.x + g.width, g.y + g.height, pad);
      }
      // Packed world bounds of terminal marks and earlier captions.
      for (let i = 0; i < occupied.length; i += 4) {
        block(
          occupied[i],
          occupied[i + 1],
          occupied[i + 2],
          occupied[i + 3],
          pad,
        );
      }
      if (before < 0 && after > 1) return false;
      if (before === prev && after === next) break;
    }
    const t = before >= 0 && (after > 1 || 0.5 - before <= after - 0.5)
      ? before
      : after;
    box.x = a.x + t * dx - box.width / 2;
    box.y = a.y + t * dy - box.height / 2;
    return true;
  }

  /** The height for a group's title at the current floor. Below the header's
   * own height it may use the empty strip above the members, never a card. */
  titleBand(index: number, line: number, zoom: number) {
    const g = this.groups[index], header = this.headers[index].height;
    const height = line + stroke / zoom;
    if (header >= line || g.height < height) return header;
    const band = { x: g.x, y: g.y, width: g.width, height };
    for (const n of this.nodes) if (overlaps(band, n)) return header;
    for (const other of this.groups) {
      if (other.y > g.y && overlaps(band, other)) return header;
    }
    return line;
  }

  /** Whether an overview at this world rectangle covers a card, a painted
   * header or guide label, a chart mark, or a packed caption from `first` on. */
  minimapOccludes(
    box: GraphRect,
    zoom: number,
    painted: readonly (readonly GraphRect[])[],
    captions: readonly number[],
    first: number,
  ) {
    const margin = gap / zoom;
    for (const n of this.nodes) if (overlaps(box, n, margin)) return true;
    for (const labels of painted) {
      for (const label of labels) if (overlaps(box, label, margin)) return true;
    }
    if (this.scene.guides) {
      for (const g of this.scene.guides) {
        if (g.kind === "bar" && overlaps(box, g, margin)) return true;
      }
    }
    for (let i = first; i < captions.length; i += 4) {
      if (
        box.x < captions[i + 2] + margin &&
        box.x + box.width > captions[i] - margin &&
        box.y < captions[i + 3] + margin &&
        box.y + box.height > captions[i + 1] - margin
      ) return true;
    }
    return false;
  }

  anchor(id: string): GraphAnchor | null {
    const n = this.byId.get(id);
    if (n) {
      const x = n.x + n.width / 2;
      return {
        kind: "node",
        id,
        x,
        y: n.y,
        centerX: x,
        centerY: n.y + n.height / 2,
      };
    }
    const route = this.routesById.get(id);
    if (!route) return null;
    const { x, y } = routePoint(route, 0.5);
    return { kind: "edge", id, x, y, centerX: x, centerY: y };
  }

  private pickBar(
    point: GraphPoint,
    zoom: number,
    raster?: GraphCamera,
  ): GraphHit | null {
    const guides = this.scene.guides;
    if (!guides?.length) return null;
    const x = point.x + (raster?.x ?? 0), y = point.y + (raster?.y ?? 0);
    const scale = raster?.zoom ?? zoom;
    const margin = 1.5 / scale;
    for (let i = guides.length - 1; i >= 0; --i) {
      const g = guides[i];
      if (
        g.kind !== "bar" || !g.nodeId || y < g.y - margin ||
        y > g.y + Math.max(1, g.height) + margin
      ) continue;
      const box = this.barBox ??= { x: 0, y: 0, width: 0, height: 0 };
      const rounded = barBounds(g, scale, box);
      const dx = x - box.x, dy = y - box.y;
      if (dx < 0 || dy < 0 || dx >= box.width || dy >= box.height) continue;
      if (
        rounded &&
        !insideCorners(dx, dy, box.width, box.height, worldRadius(2, zoom))
      ) continue;
      if (this.byId.has(g.nodeId)) {
        return { kind: "node", id: g.nodeId, guideIndex: i };
      }
    }
    return null;
  }

  // Extend only small targets into unoccupied space. Equidistant misses are ambiguous.
  private nearbyCard(point: GraphPoint, target: number): GraphHit | null {
    if (this.smallestSide >= target) return null;
    const { x, y } = point, half = target / 2;
    let nearest: GraphNode | undefined, best = Infinity;
    const left = Math.floor((x - half) / cellSize),
      top = Math.floor((y - half) / cellSize);
    const right = Math.floor((x + half) / cellSize),
      bottom = Math.floor((y + half) / cellSize);
    function consider(bucket: readonly GraphNode[]) {
      for (const n of bucket) {
        if (n === nearest || (n.width >= target && n.height >= target)) {
          continue;
        }
        const dx = Math.max(n.x - x, x - n.x - n.width, 0);
        const dy = Math.max(n.y - y, y - n.y - n.height, 0);
        if (
          (!dx && !dy) || 2 * dx > Math.max(0, target - n.width) ||
          2 * dy > Math.max(0, target - n.height)
        ) continue;
        const distance = dx * dx + dy * dy;
        if (distance < best) {
          nearest = n;
          best = distance;
        } else if (distance === best) nearest = undefined;
      }
    }
    // At Fit on a tall recording even one pointer target can span millions of empty cells.
    if ((right - left + 1) * (bottom - top + 1) > this.nodes.length) {
      consider(this.nodes);
    } else {for (let col = left; col <= right; ++col) {
        for (let row = top; row <= bottom; ++row) {
          const bucket = this.grid.get(`${col}:${row}`);
          if (bucket) consider(bucket);
        }
      }}
    return nearest ? { kind: "node", id: nearest.id } : null;
  }

  pick(
    point: GraphPoint,
    zoom: number,
    drawn: readonly GraphRoute[],
    hoverId: string | null,
    raised?: readonly GraphNode[],
    targetSize: number = pointer_target,
    raster?: GraphCamera,
  ): GraphHit | null {
    const { x, y } = point;
    if (raised) {
      for (let i = raised.length - 1; i >= 0; --i) {
        const n = raised[i];
        if (inside(n, point, zoom)) return { kind: "node", id: n.id };
      }
    }
    const bucket = this.grid.get(
      `${Math.floor(x / cellSize)}:${Math.floor(y / cellSize)}`,
    );
    if (bucket) {
      for (let i = bucket.length - 1; i >= 0; --i) {
        const n = bucket[i];
        if (inside(n, point, zoom)) return { kind: "node", id: n.id };
      }
    }
    const radius = 2 * gap / Math.max(zoom, 0.25);
    let best = radius * radius, nearest: string | null = null;
    for (const { edge, bounds: b, segments } of drawn) {
      if (
        x < b.x - radius || x > b.x + b.width + radius || y < b.y - radius ||
        y > b.y + b.height + radius
      ) continue;
      for (let i = 1; i < segments.length; ++i) {
        const d = distanceSquared(point, segments[i - 1], segments[i]);
        if (d > best) continue;
        if (this.scene.edgePicking !== "nearest") {
          return { kind: "edge", id: edge.id };
        }
        if (nearest === null || d < best || edge.id === hoverId) {
          nearest = edge.id;
          best = d;
        }
      }
    }
    if (nearest !== null) return { kind: "edge", id: nearest };
    return this.pickBar(point, zoom, raster) ??
      this.nearbyCard(point, targetSize / zoom);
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

  constructor(
    readonly geometry: GraphGeometry,
    readonly state: GraphPresentation,
    readonly hover: string | null,
    keyboardFocus = false,
  ) {
    this.selected = state.selectedId ?? null;
    this.focus = keyboardFocus ? hover : state.focusId ?? null;
    this.hasNodeFocus =
      (this.selected !== null && geometry.byId.has(this.selected)) ||
      (hover !== null && geometry.byId.has(hover));
    this.dense = geometry.routes.length > 24;
    for (const route of geometry.routes) {
      const { id, source, target } = route.edge;
      const out = source === this.selected || source === hover;
      const incoming = target === this.selected || target === hover;
      const active = incoming || out || id === this.selected || id === hover ||
        id === this.focus ||
        state.pulses?.has(id) || state.highlightedEdges?.has(id);
      if (!active && state.links === "incident") continue;
      if (out) this.neighbors.add(target);
      if (incoming) this.neighbors.add(source);
      if (
        active ||
        (state.highlightedNodes?.has(source) &&
          state.highlightedNodes.has(target))
      ) this.active.add(id);
      this.visible.push(route);
    }
  }
}
