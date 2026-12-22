import { body, gap, inset, leading, radius, stroke } from "../../theme/generated/designScale.ts";
import { project_dash } from "../../theme/generated/visualLayout.ts";
import { clamp } from "./camera.ts";
import type { LinkPresentation } from "./geometry.ts";
import type { Paint } from "./paint.ts";
import { type GraphRoute, routePoint } from "./routing.ts";
import type { GraphPoint, GraphRect } from "./types.ts";

const positions = [0.5, 0.36, 0.64, 0.26, 0.74, 0.18, 0.82];

interface Lane {
  vertical: boolean;
  axis: number;
  start: number;
  end: number;
  origin: number;
  limit: number;
}

// The camera translation is already snapped. Centre a 1 CSS px stroke
// between grid lines, without moving the underlying route or hit geometry.
function laneAxis(value: number, zoom: number) {
  return (Math.floor(value * zoom) + 0.5) / zoom;
}

// Shared overview runs must use the painted role, not just the authored one.
function passiveColor(links: LinkPresentation, edge: GraphRoute["edge"]) {
  const { state } = links;
  const severity = !links.hasNodeFocus && !state.dimOthers && state.diagnostics?.get(edge.id);
  if (severity) return severity === "error" ? "red" : "amber";
  return edge.color;
}

// The retained native layer paints each shared straight run once. For the
// immediate canvas, assign each portion to a route that actually covers it so
// viewport culling still works. Keep terminal segments, bends and hits intact.
const overviewLanes = new WeakMap<LinkPresentation, Map<GraphRoute, Lane[]>>();

function prepareLanes(links: LinkPresentation) {
  const byRoute = new Map<GraphRoute, Lane[]>();
  const tracks = new Map<string, Lane[]>();
  for (const route of links.visible) {
    const { edge, points } = route;
    if (route.bezier || points.length < 4 || links.active.has(edge.id)) continue;
    const color = passiveColor(links, edge) ?? "neutral";
    for (let i = 2; i + 1 < points.length; ++i) {
      const a = points[i - 1], b = points[i];
      const vertical = a.x === b.x;
      if (vertical === (a.y === b.y)) continue; // diagonal or zero length
      const axis = vertical ? a.x : a.y;
      const start = vertical ? a.y : a.x, end = vertical ? b.y : b.x;
      const lane = { vertical, axis, start: Math.min(start, end), end: Math.max(start, end), origin: 0, limit: 0 };
      const key = `${vertical}:${axis}:${color}:${edge.stroke ?? "solid"}`;
      let track = tracks.get(key);
      if (!track) tracks.set(key, track = []);
      track.push(lane);
      let segments = byRoute.get(route);
      if (!segments) byRoute.set(route, segments = []);
      segments[i] = lane;
    }
  }
  for (const track of tracks.values()) {
    track.sort((a, b) => a.start - b.start);
    for (let i = 0; i < track.length;) {
      const first = i, origin = track[i].start;
      let covered = track[i++].end;
      while (i < track.length && track[i].start <= covered) {
        const lane = track[i++];
        lane.start = covered;
        covered = Math.max(covered, lane.end);
      }
      for (let j = first; j < i; ++j) {
        track[j].origin = origin;
        track[j].limit = covered;
      }
    }
  }
  overviewLanes.set(links, byRoute);
  return byRoute;
}

function drawMarker(p: Paint, route: GraphRoute, tail: boolean, color: string, size: number,
  active: boolean, crowded: boolean, occupied?: number[]) {
  const { edge, points } = route;
  const kind = tail ? edge.tail : edge.head ?? "filled_arrow";
  const last = points.length - 1;
  const tip = points[tail ? 0 : last];
  if (!kind || kind === "none") {
    occupied?.push(tip.x, tip.y, tip.x, tip.y);
    return;
  }
  let i = tail ? 1 : last - 1;
  let length = Math.hypot(tip.x - points[i].x, tip.y - points[i].y);
  while (i > 0 && i < last && length < 1e-4) {
    i += tail ? 1 : -1;
    length = Math.hypot(tip.x - points[i].x, tip.y - points[i].y);
  }
  if (length < 1e-4) return;
  const from = points[i], pull = 1.5 / p.zoom;
  const ux = (tip.x - from.x) / length, uy = (tip.y - from.y) / length;
  const x = tip.x - ux * pull, y = tip.y - uy * pull;
  if (occupied) {
    const r = kind === "open_arrow" || kind === "filled_arrow" || kind === "solid_triangle" ? size : 2 * size;
    occupied.push(x - r, y - r, x + r, y + r);
  }
  if (kind !== "open_arrow") {
    p.marker(from, tip, kind, color, size, pull);
    return;
  }
  const wing = size * (crowded ? 0.4 : 0.5);
  const width = Math.max(p.stroke(1.6), (!active ? 1 : crowded ? 1.25 : 1.6) / p.zoom);
  const c = p.ctx;
  c.beginPath();
  c.moveTo(x - ux * size + uy * wing, y - uy * size - ux * wing);
  c.lineTo(x, y);
  c.lineTo(x - ux * size - uy * wing, y - uy * size + ux * wing);
  if (active && !crowded) {
    c.strokeStyle = p.palette.background;
    c.lineWidth = width + 2 / p.zoom;
    c.stroke();
  }
  c.strokeStyle = color;
  c.lineWidth = width;
  c.stroke();
}

/** The quantity in a caption or tag, with its marker or unit. Undefined without
 * exactly one number or when the format is unclear. A whole number before a word
 * is a count of it, while anything shorter may be a unit. */
export function captionQuantity(text: string) {
  let quantity = "", bare = false;
  for (const word of text.split(" ")) {
    if (/^[×+-]?\d/.test(word)) {
      if (quantity || !/^[×+-]?[\d.,]+%?$/.test(word)) return;
      quantity = word;
      bare = !/^×|%$/.test(word);
    } else if (word && bare) {
      bare = false;
      const separator = /^[!-$&-/:-@[-`{-~·]/.test(word);
      const counted = /^[+-]?\d+$/.test(quantity) && /^[A-Za-z]{4,}$/.test(word);
      if (!separator && !counted) quantity += ` ${word}`;
    }
  }
  return quantity || undefined;
}

export function drawLabel(p: Paint, links: LinkPresentation, route: GraphRoute, occupied: number[]) {
  const { edge, points, longest } = route;
  const { label, id, labelMode } = edge;
  if (!label) return;
  const { palette, zoom, detail } = p;
  const pad = gap / zoom;
  const box: GraphRect = { x: 0, y: 0, width: 0, height: (detail.micro + leading + gap) / zoom };
  // A nonzero side sets the box beside the run, clear of its arrowheads.
  function slot(a: GraphPoint, b: GraphPoint, dx: number, dy: number, side: number) {
    if (side) {
      const length = Math.hypot(dx, dy);
      if (!length) return false;
      const nx = -dy / length, ny = dx / length;
      const reach = side * ((Math.abs(nx) * box.width + Math.abs(ny) * box.height) / 2 + inset / zoom);
      a = { x: a.x + nx * reach, y: a.y + ny * reach };
      b = { x: b.x + nx * reach, y: b.y + ny * reach };
    }
    return links.geometry.labelFits(box, a, b, zoom, p.groupHeaders, occupied, side ? pad : 2 * pad);
  }
  function fit(width: number, side = 0) {
    box.width = width + 2 * pad;
    if (route.bezier) {
      const [a, b, c, d] = points;
      for (const t of positions) {
        const point = routePoint(route, t), s = 1 - t;
        const dx = s * s * (b.x - a.x) + 2 * s * t * (c.x - b.x) + t * t * (d.x - c.x);
        const dy = s * s * (b.y - a.y) + 2 * s * t * (c.y - b.y) + t * t * (d.y - c.y);
        if (slot(point, point, dx, dy, side)) return true;
      }
      return false;
    }
    const a = points[longest], b = points[longest + 1];
    if (a.x === b.x && a.y === b.y) return false;
    if (slot(a, b, b.x - a.x, b.y - a.y, side)) return true;
    for (let i = 0; i + 1 < points.length; ++i) {
      const a = points[i], b = points[i + 1];
      if (i !== longest && (a.x !== b.x || a.y !== b.y) && slot(a, b, b.x - a.x, b.y - a.y, side)) return true;
    }
    return false;
  }

  // The caption has no fixed pixel cap. Try the whole projected run, then the
  // body floor, then a whole quantity. Only an explicit or focused label without
  // one is shortened to free space, since a cut could lose or alter a number.
  let text = label, key: object = route;
  let role: "micro" | "compact" = "micro";
  let inner = p.captionWidth(key, text, role);
  let placed = fit(inner);
  if (!placed && detail.micro > body) {
    role = "compact";
    box.height = (body + leading + gap) / zoom;
    inner = p.captionWidth(key, text, role);
    placed = fit(inner);
  }
  if (!placed) {
    const quantity = captionQuantity(label);
    if (quantity) {
      // The edge keys the short run, so neither measurement evicts the other.
      text = quantity;
      key = edge;
      inner = p.captionWidth(key, text, role);
      if (!fit(inner) && !fit(inner, 1) && !fit(inner, -1)) return;
    } else {
      const focused = id === links.selected || id === links.hover || (links.active.has(id) && links.active.size <= 10);
      if (!focused && (links.dense || (labelMode !== "always" && labelMode !== "auto"))) return;
      let low = 0, high = Math.ceil(inner * zoom);
      while (high - low > 1) {
        const mid = Math.floor((low + high) / 2);
        if (fit(mid / zoom)) low = mid;
        else high = mid;
      }
      inner = low / zoom;
      if (!p.canCaption(key, text, inner, role)) return;
      box.width = inner + 2 * pad;
    }
  }
  const { x, y, width, height } = box;
  occupied.push(x, y, x + width, y + height);
  p.box(x, y, width, height, p.radius(radius), palette.card, palette.border, p.stroke(stroke));
  p.caption(key, text, x + width / 2, y + height / 2, inner, role, "center");
}

export function drawEdge(p: Paint, links: LinkPresentation, route: GraphRoute, phase: number, occupied?: number[]) {
  const { edge, points, bezier } = route;
  const { id, source, target, stroke, weight = 1 } = edge;
  const { ctx: c, palette, zoom } = p;
  const { state, selected, hover, dense } = links;
  const pulse = state.pulses?.get(id);
  const active = links.active.has(id);
  const out = source === selected || source === hover, incoming = target === selected || target === hover;
  const dim = !active && (links.hasNodeFocus || state.dimOthers);
  const paint = active ? edge.color : passiveColor(links, edge);
  const role = paint !== "neutral" ? paint : undefined;
  let baseColor = role ? palette.color(role) : palette.edge;
  let emphasis: "hover" | "incident" | undefined;
  if (pulse) baseColor = palette.color(pulse);
  else if (id === selected) baseColor = palette.selection;
  else if (id === hover) emphasis = "hover";
  else if (state.highlightedEdges?.has(id) || id === links.focus) baseColor = palette.colors.accent;
  else if (out || incoming) {
    if (role) emphasis = "incident";
    else baseColor = out ? palette.colors.blue : palette.colors.amber;
  } else if (active) baseColor = palette.colors.accent;
  const color = palette.ink(baseColor, emphasis);
  const base = active ? id === selected ? 2.5 : out ? 2.25 : 2.05 : dim ? 1.1 : dense ? 1.25 : 1.75;
  const floor = active ? 2 : dim ? 1 : 1.25;
  const overview = dense && !p.detail.summary && !active;
  const width = overview ? 1 / zoom : Math.max(floor / zoom, p.stroke(Math.min(base + 0.12 * clamp(weight - 1, 0, 5), 2.9)));
  const lanes = overview && !bezier ? (overviewLanes.get(links) ?? prepareLanes(links)).get(route) : undefined;
  const animated = !!(edge.animateHighlight && active);
  const dashed = animated || (stroke && stroke !== "solid");
  c.save();
  c.beginPath();
  if (bezier) {
    c.moveTo(points[0].x, points[0].y);
    c.bezierCurveTo(points[1].x, points[1].y, points[2].x, points[2].y, points[3].x, points[3].y);
  } else for (let i = 0; i < points.length; ++i) {
    let { x, y } = points[i];
    if (overview) {
      const a = points[i - 1], b = points[i + 1];
      if (a?.x === x || b?.x === x) x = laneAxis(x, zoom);
      if (a?.y === y || b?.y === y) y = laneAxis(y, zoom);
    }
    if (!i || lanes?.[i]) c.moveTo(x, y);
    else c.lineTo(x, y);
  }
  if (pulse) {
    c.globalAlpha = 0.28 + 0.22 * Math.sin(phase * 3);
    c.strokeStyle = color;
    c.lineWidth = 8;
    c.stroke();
  }
  if (active) {
    c.globalAlpha = 236 / 255;
    c.strokeStyle = palette.background;
    c.lineWidth = width + Math.max(2 / zoom, p.stroke(2.4));
    c.stroke();
    c.globalAlpha = 1;
  }
  c.strokeStyle = color;
  c.lineWidth = width;
  if (dashed) {
    const dotted = !animated && stroke === "dotted";
    const dash = Math.max(dotted ? 1.5 : 3, project_dash(animated ? 8 : dotted ? 2 : 6, zoom));
    const space = Math.max(overview ? (dotted ? 3.5 : 4) : 2, project_dash(animated ? 5 : dotted ? 3.4 : 4.2, zoom));
    c.setLineDash([dash / zoom, space / zoom]);
    if (animated) c.lineDashOffset = -phase * 18 / zoom;
  }
  c.stroke();
  if (lanes) {
    for (const lane of lanes) {
      if (!lane || lane.start >= lane.end) continue;
      const { vertical } = lane;
      const axis = laneAxis(lane.axis, zoom);
      // Round boundaries, not lengths: adjacent owners must meet and
      // continue the dash pattern of the same merged native run.
      const origin = Math.round(lane.origin * zoom);
      const snap = origin !== Math.round(lane.limit * zoom);
      const start = snap ? Math.round(lane.start * zoom) / zoom : lane.start;
      const end = snap ? Math.round(lane.end * zoom) / zoom : lane.end;
      if (dashed) c.lineDashOffset = start - (snap ? origin / zoom : lane.origin);
      c.beginPath();
      c.moveTo(vertical ? axis : start, vertical ? start : axis);
      c.lineTo(vertical ? axis : end, vertical ? end : axis);
      c.stroke();
    }
  }
  if (dashed) c.setLineDash([]);
  const crowded = overview || (dense && !p.detail.summary && links.active.size > 10 &&
    id !== selected && id !== hover && id !== links.focus && !pulse && !state.highlightedEdges?.has(id));
  const size = (crowded ? clamp(8.5 * zoom, active ? 4.5 : 3.75, 5.5) :
    id === selected ? 8.5 : active ? 7.5 : dense ? 5.5 : 6.5) / Math.min(zoom, 1.15);
  drawMarker(p, route, false, color, size, active, crowded, occupied);
  drawMarker(p, route, true, color, size, active, crowded, occupied);
  c.restore();
  return animated || !!pulse;
}
