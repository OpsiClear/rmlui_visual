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

const canvasMinScale = 1e-6, maxZoom = 4, fitCeiling = 1.35;
// Keep projected coordinates and grid indices within whole-pixel precision at any zoom.
const coordinateLimit = 2 ** 52 / maxZoom;

function validCenter(x: number, y: number) {
  return Math.abs(x) < coordinateLimit && Math.abs(y) < coordinateLimit;
}

// Match NodeGraphView: leave room to zoom out even when Fit is below the usual 10% stop.
function zoomFloor(fit: number) {
  return clamp(fit / 2, canvasMinScale, 0.1);
}

export class GraphNavigation {
  readonly view: GraphCamera = { x: 0, y: 0, zoom: 1 };
  autoFit = true;
  target: GraphCamera | null = null;
  width = 0;
  height = 0;

  private minZoom = 0.1;
  constructor(private readonly padding = 48) {}

  private framing(bounds: GraphRect) {
    if (!(bounds.width > 0 && bounds.height > 0) || !Number.isFinite(this.padding)) return;
    // In narrow splits leave at least half of each axis for the diagram.
    const pad = Math.min(Math.max(8, this.padding), Math.min(this.width, this.height) / 4);
    const goal = overview(bounds, this.width, this.height, pad);
    if (validCenter(goal.x, goal.y)) return goal;
  }

  zoomToNode(bounds: GraphRect) {
    const goal = this.framing(bounds);
    if (!goal) return false;
    // Keep a closer manual zoom if the entire node still fits.
    return this.restoreCamera(goal.x, goal.y, Math.min(goal.zoom, Math.max(this.view.zoom, fitCeiling)));
  }

  fit(bounds: GraphRect, immediate: boolean) {
    const goal = this.framing(bounds);
    if (!goal) return;
    this.autoFit = true;
    this.target = null;
    if (!(this.width > 0 && this.height > 0)) return;
    goal.zoom = clamp(goal.zoom, canvasMinScale, fitCeiling);
    this.minZoom = zoomFloor(goal.zoom);
    if (goal.x === this.view.x && goal.y === this.view.y && goal.zoom === this.view.zoom) return;
    if (immediate) Object.assign(this.view, goal);
    else this.target = goal;
  }

  resize(width: number, height: number, bounds?: GraphRect) {
    if (this.width === width && this.height === height) return;
    this.width = width;
    this.height = height;
    if (this.autoFit && bounds) this.fit(bounds, true);
  }

  restoreCamera(x: number, y: number, zoom: number) {
    if (!Number.isFinite(zoom) || zoom <= 0 || !this.panTo(x, y)) return false;
    // A saved view may have been fitted to a smaller pane or restored before layout.
    this.view.zoom = clamp(zoom, canvasMinScale, maxZoom);
    this.minZoom = Math.min(this.minZoom, zoomFloor(this.view.zoom));
    return true;
  }

  setZoom(bounds: GraphRect, zoom: number) {
    this.restoreCamera(bounds.x + bounds.width / 2, bounds.y + bounds.height / 2, zoom);
  }

  zoomBy(factor: number, at?: GraphPoint) {
    if (!Number.isFinite(factor) || factor <= 0) return;
    // The user can interrupt an animated fit while still below the new scene's floor.
    const zoom = clamp(this.view.zoom * factor, Math.min(this.minZoom, this.view.zoom), maxZoom);
    let { x, y } = this.view;
    if (at) {
      const d = 1 / this.view.zoom - 1 / zoom;
      x += (at.x - this.width / 2) * d;
      y += (at.y - this.height / 2) * d;
    }
    if (this.panTo(x, y)) this.view.zoom = zoom;
  }

  panTo(x: number, y: number) {
    if (!validCenter(x, y)) return false;
    this.autoFit = false;
    this.target = null;
    this.view.x = x;
    this.view.y = y;
    return true;
  }

  flyTo(point: GraphPoint, zoom = Math.max(this.view.zoom, focus_zoom)) {
    if (!validCenter(point.x, point.y) || !Number.isFinite(zoom) || zoom <= 0) return;
    this.autoFit = false;
    this.target = { x: point.x, y: point.y, zoom: clamp(zoom, canvasMinScale, maxZoom) };
  }

  advance() {
    const { view, target } = this;
    if (!target) return;
    view.x += (target.x - view.x) * 0.22;
    view.y += (target.y - view.y) * 0.22;
    view.zoom += (target.zoom - view.zoom) * 0.22;
    if (Math.abs(target.x - view.x) < 0.4 && Math.abs(target.y - view.y) < 0.4 &&
      Math.abs(target.zoom - view.zoom) < 0.004 * Math.min(1, target.zoom)) {
      Object.assign(view, target);
      this.target = null;
    }
  }
}
