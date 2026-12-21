import { focus_zoom } from "../../theme/generated/visualLayout.ts";
import type { GraphCamera, GraphPoint, GraphRect } from "./types.ts";

export function clamp(value: number, low: number, high: number) {
  return Math.min(high, Math.max(low, value));
}

export function project(camera: GraphCamera, width: number, height: number, point: GraphPoint): GraphPoint {
  return {
    x: (point.x - camera.x) * camera.zoom + width / 2,
    y: (point.y - camera.y) * camera.zoom + height / 2,
  };
}

export function unproject(camera: GraphCamera, width: number, height: number, point: GraphPoint): GraphPoint {
  return {
    x: (point.x - width / 2) / camera.zoom + camera.x,
    y: (point.y - height / 2) / camera.zoom + camera.y,
  };
}

export const minimapPadding = 7;

/** Letterbox graph bounds for a viewport, including minimap drawing and input. */
export function overview(bounds: GraphRect, width: number, height: number, padding = 4): GraphCamera {
  return {
    x: bounds.x + bounds.width / 2,
    y: bounds.y + bounds.height / 2,
    zoom: Math.min((width - 2 * padding) / bounds.width, (height - 2 * padding) / bounds.height),
  };
}

const minZoom = 0.1, maxZoom = 4;
// Keep projected coordinates and grid indices within whole-pixel precision at any zoom.
const coordinateLimit = 2 ** 52 / maxZoom;

export class GraphNavigation {
  readonly view: GraphCamera = { x: 0, y: 0, zoom: 1 };
  autoFit = true;
  target: GraphCamera | null = null;
  width = 0;
  height = 0;

  constructor(private readonly padding = 48) {}

  fit(bounds: GraphRect, immediate: boolean) {
    this.autoFit = true;
    this.target = null;
    if (!this.width || !this.height) return;
    const goal = overview(bounds, this.width, this.height, Math.max(8, this.padding));
    // Match NodeGraphView::fit_view, including its limits on very large and small scenes.
    goal.zoom = clamp(goal.zoom, 0.14, 1.35);
    if (goal.x === this.view.x && goal.y === this.view.y && goal.zoom === this.view.zoom) return;
    if (immediate) Object.assign(this.view, goal);
    else this.target = goal;
  }

  resize(width: number, height: number, bounds: GraphRect) {
    if (this.width === width && this.height === height) return;
    this.width = width;
    this.height = height;
    if (this.autoFit) this.fit(bounds, true);
  }

  restoreCamera(x: number, y: number, zoom: number) {
    if (!(Math.abs(x) < coordinateLimit && Math.abs(y) < coordinateLimit) ||
      !Number.isFinite(zoom) || zoom <= 0) return false;
    this.panTo(x, y);
    this.view.zoom = clamp(zoom, minZoom, maxZoom);
    return true;
  }

  setZoom(bounds: GraphRect, zoom: number) {
    this.restoreCamera(bounds.x + bounds.width / 2, bounds.y + bounds.height / 2, zoom);
  }

  zoomBy(factor: number, at?: GraphPoint) {
    if (!Number.isFinite(factor) || factor <= 0) return;
    this.autoFit = false;
    this.target = null;
    const zoom = clamp(this.view.zoom * factor, minZoom, maxZoom);
    if (at) {
      const d = 1 / this.view.zoom - 1 / zoom;
      this.view.x += (at.x - this.width / 2) * d;
      this.view.y += (at.y - this.height / 2) * d;
    }
    this.view.zoom = zoom;
  }

  panTo(x: number, y: number) {
    this.autoFit = false;
    this.target = null;
    this.view.x = x;
    this.view.y = y;
  }

  flyTo(point: GraphPoint, zoom = Math.max(this.view.zoom, focus_zoom)) {
    this.autoFit = false;
    this.target = { x: point.x, y: point.y, zoom };
  }

  advance() {
    const { view, target } = this;
    if (!target) return;
    view.x += (target.x - view.x) * 0.22;
    view.y += (target.y - view.y) * 0.22;
    view.zoom += (target.zoom - view.zoom) * 0.22;
    if (Math.abs(target.x - view.x) < 0.4 && Math.abs(target.y - view.y) < 0.4 &&
      Math.abs(target.zoom - view.zoom) < 0.004) {
      Object.assign(view, target);
      this.target = null;
    }
  }
}
