import { card_max_width, gap, inset, leading, pointer_target, radius, stroke } from "../../theme/generated/designScale.ts";
import { project_dash } from "../../theme/generated/visualLayout.ts";
import { clamp } from "./camera.ts";
import type { LinkPresentation } from "./geometry.ts";
import type { Paint } from "./paint.ts";
import { type GraphRoute, routePoint } from "./routing.ts";
import type { GraphRect } from "./types.ts";

const positions = [0.5, 0.36, 0.64, 0.26, 0.74];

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

// The retained native layer paints each shared straight run once. For the
// immediate canvas, assign each portion to a route that actually covers it so
// viewport culling still works. Keep terminal segments, bends and hits intact.
const overviewLanes = new WeakMap<LinkPresentation, Map<GraphRoute, Lane[]>>();

function prepareLanes(links: LinkPresentation) {
  const byRoute = new Map<GraphRoute, Lane[]>();
  const tracks = new Map<string, Lane[]>();
  for (const route of links.visible) {
    const { edge, points } = route;
    if (route.bezier || links.active.has(edge.id)) continue;
    for (let i = 2; i + 1 < points.length; ++i) {
      const a = points[i - 1], b = points[i];
      const vertical = a.x === b.x;
      if (vertical === (a.y === b.y)) continue; // diagonal or zero length
      const axis = vertical ? a.x : a.y;
      const start = vertical ? a.y : a.x, end = vertical ? b.y : b.x;
      const lane = { vertical, axis, start: Math.min(start, end), end: Math.max(start, end), origin: 0, limit: 0 };
      const key = `${vertical}:${axis}:${edge.color ?? "neutral"}:${edge.stroke ?? "solid"}`;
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
  active: boolean, crowded: boolean) {
  const { edge, points } = route;
  const kind = tail ? edge.tail : edge.head ?? "filled_arrow";
  if (!kind || kind === "none") return;
  const last = points.length - 1;
  const tip = points[tail ? 0 : last];
  let i = tail ? 1 : last - 1;
  while (i > 0 && i < last && points[i].x === tip.x && points[i].y === tip.y) i += tail ? 1 : -1;
  const from = points[i], pull = 1.5 / p.zoom;
  if (kind !== "open_arrow") {
    p.marker(from, tip, kind, color, size, pull);
    return;
  }
  const dx = tip.x - from.x, dy = tip.y - from.y;
  const length = Math.hypot(dx, dy);
  if (length < 1e-4) return;
  const ux = dx / length, uy = dy / length;
  const x = tip.x - ux * pull, y = tip.y - uy * pull;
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

function drawLabel(p: Paint, links: LinkPresentation, route: GraphRoute, placed: GraphRect[]) {
  const { label } = route.edge;
  const { palette, zoom, detail } = p;
  if (!label || !detail.edgeLabel(route.edge, links)) return;
  const text = p.captionWidth(route, label, "micro");
  const width = clamp(text + (inset + gap) / zoom, (pointer_target + inset + gap) / zoom, card_max_width / (2 * zoom));
  const height = (detail.micro + leading + gap) / zoom;
  const inner = width - 2 * gap / zoom;
  if (!route.edge.labelMode && !links.active.has(route.edge.id) && text > inner) return;
  if (!p.canCaption(route, label, inner, "micro")) return;
  const box = { x: 0, y: 0, width, height };
  for (const t of positions) {
    const point = routePoint(route, t);
    box.x = point.x - width / 2;
    box.y = point.y - height / 2;
    if (!links.geometry.labelFits(box, placed)) continue;
    placed.push(box);
    p.box(box.x, box.y, width, height, p.radius(radius), palette.card, palette.border, p.stroke(stroke));
    p.caption(route, label, point.x, point.y, inner, "micro", "center");
    return;
  }
}

export function drawEdge(p: Paint, links: LinkPresentation, route: GraphRoute, phase: number, placed: GraphRect[]) {
  const { edge, points, bezier } = route;
  const { id, source, target, stroke, weight = 1 } = edge;
  const { ctx: c, palette, zoom } = p;
  const { state, selected, hover, dense } = links;
  const pulse = state.pulses?.get(id);
  const active = links.active.has(id);
  const out = source === selected || source === hover, incoming = target === selected || target === hover;
  const dim = !active && (links.hasNodeFocus || state.dimOthers);
  const role = edge.color && edge.color !== "neutral" ? edge.color : undefined;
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
  drawMarker(p, route, false, color, size, active, crowded);
  drawMarker(p, route, true, color, size, active, crowded);
  drawLabel(p, links, route, placed);
  c.restore();
  return animated || !!pulse;
}
