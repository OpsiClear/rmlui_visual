import { DESIGN_METRIC_TOKENS } from "../../theme/generated/designTokens.generated.ts";
import type { Viewport2DCamera } from "../../workbench/types.ts";
import { viewToWorld, type WorldBounds, worldToView } from "./viewport2dCamera.ts";

const margin = parseFloat(DESIGN_METRIC_TOKENS["--space-4"]);
const inset = margin + parseFloat(DESIGN_METRIC_TOKENS["--space-3"]);
const controlHeight = parseFloat(DESIGN_METRIC_TOKENS["--size-input"]);
const indicator = parseFloat(DESIGN_METRIC_TOKENS["--border-indicator"]);

// The GL viewport and SVG viewBox share integer framebuffer pixels. Only the
// main camera operates in CSS pixels; workbench zoom is not a camera scale.
export interface OverviewBox {
  pixelWidth: number;
  pixelHeight: number;
  dpr: number;
  zoom: number;
  width: number;
  height: number;
  offset: number;
  padding: number;
  stroke: number;
}

export function overviewBox(
  pixelWidth: number, pixelHeight: number, dpr: number, zoom: number,
): OverviewBox | undefined {
  const scale = zoom * dpr;
  const offset = Math.round(inset * scale);
  const width = Math.round(Math.min(pixelWidth * 0.28, 180 * scale, (pixelHeight - 2 * offset) / 0.6));
  const height = Math.round(width * 0.6);
  if (height < Math.round(controlHeight * scale)) return;
  return {
    pixelWidth, pixelHeight, dpr, zoom, width, height, offset,
    padding: offset - Math.round(margin * scale),
    stroke: Math.max(1, Math.round(indicator * Math.max(1, zoom) * dpr)),
  };
}

// Fit can come from a saved or synchronized camera without a fit request.
// Allow half a framebuffer pixel for rounding the canvas backing dimensions.
export function needsOverview(
  box: Pick<OverviewBox, "pixelWidth" | "pixelHeight" | "dpr">,
  camera: Viewport2DCamera, width: number, height: number,
) {
  const radians = (camera.rotationDeg % 360) * Math.PI / 180;
  const c = Math.cos(radians), s = Math.sin(radians);
  const dx = width / 2 - camera.centerX, dy = height / 2 - camera.centerY;
  const right = Math.abs(dx * c - dy * s) + (width * Math.abs(c) + height * Math.abs(s)) / 2;
  const bottom = Math.abs(dx * s + dy * c) + (width * Math.abs(s) + height * Math.abs(c)) / 2;
  const scale = camera.zoom * box.dpr;
  return right * scale > box.pixelWidth / 2 + 0.5 || bottom * scale > box.pixelHeight / 2 + 0.5;
}

export interface OverviewLayout {
  box: OverviewBox;
  bounds: WorldBounds;
  camera: Viewport2DCamera;
}

export function overviewCenter(
  map: OverviewLayout,
  camera: Viewport2DCamera,
  rect: Pick<DOMRectReadOnly, "left" | "top" | "width" | "height">,
  clientX: number,
  clientY: number,
) {
  const { width, height } = map.box;
  const point = viewToWorld(map.camera, {
    x: (clientX - rect.left) * width / rect.width,
    y: (clientY - rect.top) * height / rect.height,
  }, width, height);
  return {
    ...camera,
    centerX: Math.max(map.bounds.minX, Math.min(map.bounds.maxX, point.x)),
    centerY: Math.max(map.bounds.minY, Math.min(map.bounds.maxY, point.y)),
  };
}

type Vertex = [number, number];

// Intersect the outer edges first, then inset the stroke. At high magnification
// keep at least one device pixel between the edges of the position marker.
function interval(center: number, radius: number, limit: number, stroke: number) {
  const lo = Math.max(0, center - radius), hi = Math.min(limit, center + radius);
  if (hi <= lo) return;
  const minimum = 2 * stroke + 1;
  const extra = Math.max(0, (minimum - (hi - lo)) / 2);
  const start = Math.max(0, Math.min(limit - minimum, Math.round(lo - extra)));
  const end = Math.min(limit, Math.max(start + minimum, Math.round(hi + extra)));
  return [start + stroke / 2, end - stroke / 2];
}

function clip(points: Vertex[], nx: number, ny: number, limit: number) {
  if (!points.length) return points;
  const result: Vertex[] = [];
  let [x, y] = points[points.length - 1];
  let before = limit - nx * x - ny * y;
  for (const point of points) {
    const distance = limit - nx * point[0] - ny * point[1];
    if ((before < 0) !== (distance < 0)) {
      const t = before / (before - distance);
      result.push([x + (point[0] - x) * t, y + (point[1] - y) * t]);
    }
    if (distance >= 0) result.push(point);
    [x, y] = point;
    before = distance;
  }
  return result;
}

export function overviewFrame(map: OverviewLayout, camera: Viewport2DCamera): Vertex[] {
  const { width, height, pixelWidth, pixelHeight, dpr, stroke } = map.box;
  const { x, y } = worldToView(map.camera, { x: camera.centerX, y: camera.centerY }, width, height);
  const factor = map.camera.zoom / (camera.zoom * dpr) / 2;
  const w = pixelWidth * factor, h = pixelHeight * factor;
  if (camera.rotationDeg % 90 === 0) {
    const swap = camera.rotationDeg % 180 !== 0;
    const a = interval(x, swap ? h : w, width, stroke);
    const b = interval(y, swap ? w : h, height, stroke);
    return a && b ? [[a[0], b[0]], [a[1], b[0]], [a[1], b[1]], [a[0], b[1]]] : [];
  }

  // Clip the map against the rotated camera's four half-planes. Clamping
  // individual vertices loses corners when two camera edges leave the map.
  const r = stroke / 2, right = width - r, bottom = height - r;
  let points: Vertex[] = [[r, r], [right, r], [right, bottom], [r, bottom]];
  const angle = (camera.rotationDeg % 360) * Math.PI / 180;
  const c = Math.cos(angle), s = Math.sin(angle);
  const u = x * c - y * s, v = x * s + y * c;
  const dx = Math.max(r + 0.5, w - r), dy = Math.max(r + 0.5, h - r);
  points = clip(points, c, -s, dx + u);
  points = clip(points, -c, s, dx - u);
  points = clip(points, s, c, dy + v);
  return clip(points, -s, -c, dy - v);
}
