import type {
  Point2D,
  Viewport2DCamera,
  Viewport2DInvalidation,
} from "../../workbench/types.ts";

export type WorldBounds = NonNullable<
  Viewport2DInvalidation["dirtyWorldBounds"]
>;

export const positive = (value: number) => value > 0 && Number.isFinite(value);

function rotate(x: number, y: number, degrees: number): Point2D {
  let angle = degrees % 720;
  if (angle > 360) angle -= 720;
  if (angle < -360) angle += 720;
  if (angle > 180) angle -= 360;
  if (angle < -180) angle += 360;
  angle *= 0.01745329251994329577;
  const cosine = Math.cos(angle), sine = Math.sin(angle);
  return { x: x * cosine - y * sine, y: x * sine + y * cosine };
}

export function worldToView(
  camera: Viewport2DCamera,
  p: Point2D,
  width: number,
  height: number,
): Point2D {
  const at = rotate(
    (p.x - camera.centerX) * camera.zoom,
    (p.y - camera.centerY) * camera.zoom,
    camera.rotationDeg,
  );
  return { x: at.x + width * 0.5, y: at.y + height * 0.5 };
}

export function viewToWorld(
  camera: Viewport2DCamera,
  p: Point2D,
  width: number,
  height: number,
): Point2D {
  const at = rotate(
    (p.x - width * 0.5) / camera.zoom,
    (p.y - height * 0.5) / camera.zoom,
    -camera.rotationDeg,
  );
  return { x: at.x + camera.centerX, y: at.y + camera.centerY };
}

function updateCamera(
  camera: Viewport2DCamera,
  centerX: number,
  centerY: number,
  zoom: number,
): Viewport2DCamera {
  return Number.isFinite(centerX) && Number.isFinite(centerY) && positive(zoom)
    ? { ...camera, centerX, centerY, zoom }
    : camera;
}

export function zoomAt(
  camera: Viewport2DCamera,
  p: Point2D,
  width: number,
  height: number,
  factor: number,
): Viewport2DCamera {
  const zoom = camera.zoom * factor;
  if (!positive(camera.zoom) || !positive(factor) || !positive(zoom)) {
    return camera;
  }
  const before = viewToWorld(camera, p, width, height);
  const after = viewToWorld({ ...camera, zoom }, p, width, height);
  return updateCamera(
    camera,
    camera.centerX + (before.x - after.x),
    camera.centerY + (before.y - after.y),
    zoom,
  );
}

export function pan(
  camera: Viewport2DCamera,
  dx: number,
  dy: number,
): Viewport2DCamera {
  if (!positive(camera.zoom)) return camera;
  const delta = rotate(dx / camera.zoom, dy / camera.zoom, -camera.rotationDeg);
  return updateCamera(camera, camera.centerX - delta.x, camera.centerY - delta.y, camera.zoom);
}

export function fitBounds(
  camera: Viewport2DCamera,
  bounds: WorldBounds,
  width: number,
  height: number,
  padding = 0,
): Viewport2DCamera {
  const dx = bounds.maxX - bounds.minX, dy = bounds.maxY - bounds.minY;
  const w = width - 2 * padding, h = height - 2 * padding;
  if (
    !positive(w) || !positive(h) || !positive(dx) || !positive(dy) ||
    padding < 0
  ) return camera;
  const a = rotate(dx, 0, camera.rotationDeg),
    b = rotate(0, dy, camera.rotationDeg);
  const zoom = Math.min(
    w / (Math.abs(a.x) + Math.abs(b.x)),
    h / (Math.abs(a.y) + Math.abs(b.y)),
  );
  return updateCamera(camera, bounds.minX + dx * 0.5, bounds.minY + dy * 0.5, zoom);
}
