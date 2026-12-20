import type { Point2D, Viewport2DGeometry } from "../../workbench/types.ts";

type Ring = readonly Point2D[];
type Triangle = [Point2D, Point2D, Point2D];
type Edge = (a: Point2D, b: Point2D) => boolean;

const finite = (p: Point2D) => Number.isFinite(p.x) && Number.isFinite(p.y);
export const samePoint = (a: Point2D, b: Point2D) => a.x === b.x && a.y === b.y;
const cross = (a: Point2D, b: Point2D, c: Point2D) =>
  (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);

function onSegment(p: Point2D, a: Point2D, b: Point2D) {
  return cross(a, b, p) === 0 && p.x >= Math.min(a.x, b.x) &&
    p.x <= Math.max(a.x, b.x) &&
    p.y >= Math.min(a.y, b.y) && p.y <= Math.max(a.y, b.y);
}

function intersects(a: Point2D, b: Point2D, c: Point2D, d: Point2D) {
  if (
    Math.max(a.x, b.x) < Math.min(c.x, d.x) || Math.min(a.x, b.x) > Math.max(c.x, d.x) ||
    Math.max(a.y, b.y) < Math.min(c.y, d.y) || Math.min(a.y, b.y) > Math.max(c.y, d.y)
  ) return false;
  const abc = cross(a, b, c),
    abd = cross(a, b, d),
    cda = cross(c, d, a),
    cdb = cross(c, d, b);
  if (
    onSegment(c, a, b) || onSegment(d, a, b) || onSegment(a, c, d) ||
    onSegment(b, c, d)
  ) return true;
  return ((abc > 0 && abd < 0) || (abc < 0 && abd > 0)) &&
    ((cda > 0 && cdb < 0) || (cda < 0 && cdb > 0));
}

function anyEdge(ring: Ring, predicate: Edge) {
  return ring.some((p, i) => predicate(p, ring[(i + 1) % ring.length]));
}

export function signedArea(ring: Ring) {
  let sum = 0;
  for (let i = 2; i < ring.length; i++) {
    sum += cross(ring[0], ring[i - 1], ring[i]);
  }
  return sum / 2;
}

function clean(source: Ring, ccw: boolean): Point2D[] | null {
  if (!source.every(finite)) return null;
  const ring = source.filter((p, i) => !i || !samePoint(p, source[i - 1]));
  if (ring.length > 1 && samePoint(ring[0], ring[ring.length - 1])) ring.pop();
  for (let changed = true; changed && ring.length >= 3;) {
    changed = false;
    for (let i = 0; ring.length >= 3 && i < ring.length;) {
      const n = ring.length;
      if (onSegment(ring[i], ring[(i + n - 1) % n], ring[(i + 1) % n])) {
        ring.splice(i, 1);
        if (i === 0 || i >= ring.length) changed = true;
        else i--;
      } else i++;
    }
  }
  const area = signedArea(ring);
  if (ring.length < 3 || !Number.isFinite(area) || area === 0) return null;
  const n = ring.length;
  for (let i = 0; i < n; i++) {
    const next = (i + 1) % n;
    if (cross(ring[i], ring[next], ring[(i + 2) % n]) === 0) return null;
    for (let j = i + 2; j < n; j++) {
      if (
        (j + 1) % n !== i &&
        intersects(ring[i], ring[next], ring[j], ring[(j + 1) % n])
      ) return null;
    }
  }
  return (area > 0) === ccw ? ring : ring.reverse();
}

function pointInRing(p: Point2D, ring: Ring) {
  if (ring.length < 3 || !finite(p)) return false;
  let inside = false;
  for (let i = 0; i < ring.length; i++) {
    const a = ring[i], b = ring[(i + 1) % ring.length];
    if (!finite(a) || !finite(b)) return false;
    if (onSegment(p, a, b)) return true;
    if ((a.y > p.y) !== (b.y > p.y) && (cross(a, b, p) > 0) === (b.y > a.y)) {
      inside = !inside;
    }
  }
  return inside;
}

export function pointInPolygon(
  p: Point2D,
  outer: Ring,
  holes: readonly Ring[],
) {
  return pointInRing(p, outer) && !holes.some((hole) => pointInRing(p, hole));
}

function blocksBridge(a: Point2D, b: Point2D, c: Point2D, d: Point2D) {
  if (!intersects(a, b, c, d)) return false;
  const ac = samePoint(a, c),
    ad = samePoint(a, d),
    bc = samePoint(b, c),
    bd = samePoint(b, d);
  if (!(ac || ad || bc || bd)) return true;
  return cross(a, b, c) === 0 && cross(a, b, d) === 0 && (
    (!ac && !bc && onSegment(c, a, b)) || (!ad && !bd && onSegment(d, a, b)) ||
    (!ac && !ad && onSegment(a, c, d)) || (!bc && !bd && onSegment(b, c, d)) ||
    ((ac || ad) && (bc || bd))
  );
}

function bridge(
  perimeter: Point2D[],
  hole: Ring,
  outer: Ring,
  holes: readonly Ring[],
) {
  let outerIndex = 0, holeIndex = 0, best = Infinity;
  for (let i = 0; i < perimeter.length; i++) {
    const a = perimeter[i];
    for (let j = 0; j < hole.length; j++) {
      const b = hole[j], distance = Math.hypot(a.x - b.x, a.y - b.y);
      if (distance >= best) continue;
      const blocked = (c: Point2D, d: Point2D) => blocksBridge(a, b, c, d);
      if (
        anyEdge(perimeter, blocked) ||
        holes.some((ring) => anyEdge(ring, blocked))
      ) continue;
      if (
        !pointInPolygon(
          { x: a.x * 0.5 + b.x * 0.5, y: a.y * 0.5 + b.y * 0.5 },
          outer,
          holes,
        )
      ) continue;
      const prev = perimeter[(i + perimeter.length - 1) % perimeter.length];
      const next = perimeter[(i + 1) % perimeter.length];
      const leftIn = cross(prev, a, b) >= 0, leftOut = cross(a, next, b) >= 0;
      if (
        cross(prev, a, next) > 0 ? !(leftIn && leftOut) : !(leftIn || leftOut)
      ) continue;
      best = distance;
      outerIndex = i;
      holeIndex = j;
    }
  }
  if (!Number.isFinite(best)) return null;
  const walk = Array.from(
    { length: hole.length + 1 },
    (_, i) => hole[(holeIndex + i) % hole.length],
  );
  return perimeter.slice(0, outerIndex + 1).concat(
    walk,
    perimeter.slice(outerIndex),
  );
}

export function triangulatePolygon(
  outer: Ring,
  holes: readonly Ring[],
): Triangle[] {
  const boundary = clean(outer, true);
  if (!boundary) return [];
  const overlap = (a: Ring, b: Ring) =>
    anyEdge(a, (p, q) => anyEdge(b, (r, s) => intersects(p, q, r, s)));
  const rings: Point2D[][] = [];
  for (const source of holes) {
    const hole = clean(source, false);
    if (!hole || !pointInRing(hole[0], boundary) || overlap(hole, boundary)) {
      return [];
    }
    if (
      rings.some((other) =>
        overlap(hole, other) || pointInRing(hole[0], other) ||
        pointInRing(other[0], hole)
      )
    ) return [];
    rings.push(hole);
  }
  const rightmost = (ring: Ring) =>
    ring.reduce((x, p) => Math.max(x, p.x), -Infinity);
  rings.sort((a, b) => rightmost(b) - rightmost(a));
  let ring = boundary.slice();
  for (const hole of rings) {
    const next = bridge(ring, hole, boundary, rings);
    if (!next) return [];
    ring = next;
  }
  const triangles: Triangle[] = [];
  while (ring.length > 3) {
    const n = ring.length;
    let ear = -1;
    for (let i = 0; i < n; i++) {
      const a = ring[(i + n - 1) % n], b = ring[i], c = ring[(i + 1) % n];
      if (onSegment(b, a, c) && !samePoint(a, c) &&
        !ring.some((point, index) => index !== i && samePoint(point, b))) {
        ear = i;
        break;
      }
      if (cross(a, b, c) <= 0) continue;
      const minX = Math.min(a.x, b.x, c.x), maxX = Math.max(a.x, b.x, c.x);
      const minY = Math.min(a.y, b.y, c.y), maxY = Math.max(a.y, b.y, c.y);
      if (
        ring.some((p) =>
          p.x >= minX && p.x <= maxX && p.y >= minY && p.y <= maxY &&
          !samePoint(p, a) && !samePoint(p, b) && !samePoint(p, c) &&
          cross(a, b, p) >= 0 && cross(b, c, p) >= 0 && cross(c, a, p) >= 0
        )
      ) continue;
      triangles.push([a, b, c]);
      ear = i;
      break;
    }
    if (ear < 0) return [];
    ring.splice(ear, 1);
  }
  const last = cross(ring[0], ring[1], ring[2]);
  if (last < 0) return [];
  if (last > 0) triangles.push([ring[0], ring[1], ring[2]]);
  return triangles;
}

export function geometryOutline(geometry: Viewport2DGeometry): Ring {
  if (geometry.kind !== "rect" && geometry.kind !== "ellipse") {
    return geometry.points;
  }
  const [a, b] = geometry.points;
  if (!a || !b) return [];
  if (geometry.kind === "rect") {
    return [a, { x: b.x, y: a.y }, b, { x: a.x, y: b.y }];
  }
  return Array.from({ length: 64 }, (_, i) => {
    const angle = i * (2 * Math.PI / 64);
    return {
      x: a.x + (b.x - a.x) * (0.5 + 0.5 * Math.cos(angle)),
      y: a.y + (b.y - a.y) * (0.5 + 0.5 * Math.sin(angle)),
    };
  });
}

export function distanceToPolyline(p: Point2D, ring: Ring): number {
  let distance = Infinity;
  for (let i = 1; i < ring.length; i++) {
    const a = ring[i - 1], b = ring[i];
    const length = Math.hypot(b.x - a.x, b.y - a.y);
    const x = length ? (b.x - a.x) / length : 0,
      y = length ? (b.y - a.y) / length : 0;
    const t = Math.max(0, Math.min(length, (p.x - a.x) * x + (p.y - a.y) * y));
    distance = Math.min(
      distance,
      Math.hypot(p.x - a.x - t * x, p.y - a.y - t * y),
    );
  }
  return distance;
}
