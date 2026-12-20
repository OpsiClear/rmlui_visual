import type {
  Point2D,
  Viewport2DCamera,
  Viewport2DInvalidation,
  Viewport2DState,
} from "../../workbench/types.ts";

export type WorldBounds = NonNullable<
  Viewport2DInvalidation["dirtyWorldBounds"]
>;

export const positive = (value: number) => value > 0 && Number.isFinite(value);

const rulerFormat = new Intl.NumberFormat("en-US", { maximumSignificantDigits: 1 });
const distanceFormat = new Intl.NumberFormat("en-US", { maximumSignificantDigits: 3, useGrouping: false });
const calibrationFormat = new Intl.NumberFormat("en-US", { maximumSignificantDigits: 6, useGrouping: false });

export function viewportScale(state: Pick<Viewport2DState, "micronsPerWorld" | "unitName" | "unitsPerWorld">) {
  const { micronsPerWorld, unitName, unitsPerWorld } = state;
  const unit = micronsPerWorld || unitName === "um" || unitName === "μm" ? "µm" : unitName;
  const { x, y } = micronsPerWorld ?? { x: unitsPerWorld, y: unitsPerWorld };
  const length = (dx: number, dy: number) => Math.hypot(dx * x, dy * y);
  const label = (value: number, formatter: Intl.NumberFormat) => unit === "µm" && value >= 1000
    ? `${formatter.format(value / 1000)} mm`
    : `${formatter.format(value)} ${unit}`;
  return {
    unit, x, y,
    distance(dx: number, dy: number) {
      return label(length(dx, dy), distanceFormat);
    },
    pixelSize(worldPerPixel: number) {
      const size = calibrationFormat.format(x * worldPerPixel);
      const axes = x === y ? size : `${size} × ${calibrationFormat.format(y * worldPerPixel)}`;
      return `${axes} ${unit}/px`;
    },
    ruler(width: number, zoom: number, rotation: number, dpr: number) {
      const direction = x !== y && rotation % 180 ? rotate(1, 0, -rotation) : undefined;
      const perPixel = (direction ? length(direction.x, direction.y) : x) / zoom;
      const limit = Math.min(120, width / 3) * perPixel;
      if (!positive(limit)) return;
      const power = 10 ** Math.floor(Math.log10(limit));
      if (!positive(power)) return;
      const units = Math.floor(limit / power) * power;
      // CSS snaps filled boxes to whole pixels. Paint the calibrated fractional tip separately.
      const physical = units / perPixel * dpr;
      const span = Math.ceil(physical);
      const axis = x === y || rotation % 90 ? "" : rotation % 180 ? " (Y)" : " (X)";
      return { label: label(units, rulerFormat) + axis, pixels: span / dpr, coverage: physical - (span - 1) };
    },
  };
}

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
  const zoom = Math.min(1e6, Math.max(1e-6, camera.zoom * factor));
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
  const zoom = Math.min(1e6, Math.max(1e-6, Math.min(
    w / (Math.abs(a.x) + Math.abs(b.x)),
    h / (Math.abs(a.y) + Math.abs(b.y)),
  )));
  return updateCamera(camera, bounds.minX + dx * 0.5, bounds.minY + dy * 0.5, zoom);
}
