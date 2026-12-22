import { project_dash } from "../../theme/generated/visualLayout.ts";
import {
  clamp,
  type GraphNavigation,
  minimapPadding,
  overview,
  project,
  unproject,
} from "./camera.ts";
import { DiagnosticLayer } from "./diagnostics.ts";
import { drawEdge, drawLabel } from "./edges.ts";
import type { LinkPresentation } from "./geometry.ts";
import {
  arrowLabel,
  backgroundGuide,
  drawGroup,
  foregroundGuide,
  gridLayer,
} from "./layers.ts";
import { drawNode } from "./nodes.ts";
import { Paint } from "./paint.ts";
import { graphPalette } from "./palette.ts";
import type { GraphRoute } from "./routing.ts";
import type {
  GraphCamera,
  GraphGrid,
  GraphNode,
  GraphPoint,
  GraphRect,
  NodeGraphSnapshot,
} from "./types.ts";

function context(canvas: HTMLCanvasElement) {
  const c = canvas.getContext("2d");
  if (!c) throw new Error("Node graph requires a 2D canvas context");
  return c;
}

// Native canvas_placement uses std::round, including for negative half pixels.
function roundPixel(value: number) {
  return value < 0 ? -Math.round(-value) : Math.round(value);
}

function onScreen(rect: GraphRect, view: GraphRect) {
  return rect.x + rect.width >= view.x - 120 &&
    rect.y + rect.height >= view.y - 120 &&
    rect.x <= view.x + view.width + 120 && rect.y <= view.y + view.height + 120;
}

// The native overview uses pixel-aligned rectangles and a one-pixel inside border.
function minimapRect(
  c: CanvasRenderingContext2D,
  x: number,
  y: number,
  width: number,
  height: number,
  color: string,
  fillAlpha: number,
  borderAlpha = 0,
) {
  const left = Math.round(x), top = Math.round(y);
  const w = Math.round(x + width) - left, h = Math.round(y + height) - top;
  c.fillStyle = color;
  c.globalAlpha = fillAlpha / 255;
  c.fillRect(left, top, w, h);
  if (borderAlpha) {
    c.globalAlpha = borderAlpha / 255;
    c.lineWidth = 1;
    c.strokeStyle = color;
    c.strokeRect(left + 0.5, top + 0.5, w - 1, h - 1);
  }
}

/** Keep only the handles painted in the last frame. Input, accessibility and
 * projected overlays then agree even during a camera transition. */
export class GraphRenderer {
  private paint: Paint;
  private readonly mini?: CanvasRenderingContext2D;
  // The host's corner first, then the alternatives, as fractions of the canvas.
  private miniFrames?: GraphRect[];
  private miniFrame?: GraphRect;
  private readonly camera: GraphCamera = { x: 0, y: 0, zoom: 1 };
  private readonly barRaster: GraphCamera = { x: 0, y: 0, zoom: 1 };
  private width = 0;
  private height = 0;
  private animating = false;
  private links?: LinkPresentation;
  private readonly labels: number[] = [];
  private readonly marks = new DiagnosticLayer();
  private readonly captions: GraphRoute[][] = [[], [], []];
  private readonly drawnNodes: GraphNode[] = [];
  private readonly drawnEdges: GraphRoute[] = [];
  private readonly activeNodes: GraphNode[] = [];
  private readonly activeEdges: GraphRoute[] = [];

  constructor(
    private readonly canvas: HTMLCanvasElement,
    minimap?: HTMLCanvasElement,
  ) {
    this.paint = new Paint(
      context(canvas),
      graphPalette(
        (canvas.ownerDocument.defaultView ?? globalThis).getComputedStyle(
          canvas,
        ),
      ),
    );
    if (minimap) this.mini = context(minimap);
  }

  refreshTheme() {
    this.paint = new Paint(
      this.paint.ctx,
      graphPalette(
        (this.canvas.ownerDocument.defaultView ?? globalThis).getComputedStyle(
          this.canvas,
        ),
      ),
    );
  }

  /** Give the overview back to its host position. */
  resetMinimap() {
    this.mini?.canvas.style.removeProperty("translate");
    this.miniFrames = this.miniFrame = undefined;
  }

  // The host positions the overview. Measure its footprint once per layout,
  // including when it is hidden, and mirror it into the other three corners.
  private minimapFrames(map: HTMLCanvasElement, canvas: DOMRectReadOnly) {
    this.resetMinimap();
    if (map.hidden) map.hidden = false;
    const box = map.getBoundingClientRect();
    const left = Math.max(canvas.left, box.left),
      top = Math.max(canvas.top, box.top);
    const x = (left - canvas.left) / canvas.width,
      y = (top - canvas.top) / canvas.height,
      width = (Math.min(canvas.right, box.right) - left) / canvas.width,
      height = (Math.min(canvas.bottom, box.bottom) - top) / canvas.height;
    const frames = [{ x, y, width, height }];
    if (width > 0 && height > 0) {
      const across = 1 - x - width;
      // The far edge has no host controls to clear, so it takes the side margin.
      const margin = Math.min(x, across) * canvas.width / canvas.height;
      const opposite = y + height / 2 > 0.5 ? margin : 1 - height - margin;
      frames.push(
        { x: across, y, width, height },
        { x, y: opposite, width, height },
        { x: across, y: opposite, width, height },
      );
    }
    return frames;
  }

  private minimap(
    links: LinkPresentation,
    view: GraphRect,
    canvas: DOMRectReadOnly,
    firstCaption: number,
  ) {
    const c = this.mini;
    if (!c) return;
    const { nodes, scene, bounds, groups } = links.geometry;
    const { width, height } = c.canvas;
    const fits = scene.hideMinimapWhenFit !== false && view.x <= bounds.x &&
      view.y <= bounds.y &&
      view.x + view.width >= bounds.x + bounds.width &&
      view.y + view.height >= bounds.y + bounds.height;
    let hidden = fits || nodes.length < 6 || this.width < 440 ||
      this.height < 260 ||
      bounds.width <= 1 || bounds.height <= 1 || width <= 2 * minimapPadding ||
      height <= 2 * minimapPadding;
    if (!hidden) {
      const frames = this.miniFrames ??= this.minimapFrames(c.canvas, canvas);
      const { zoom, groupHeaders, guideLabels } = this.paint;
      const painted = [groupHeaders, guideLabels];
      const frame = frames.find((f) =>
        f.width <= 0 || f.height <= 0 ||
        !links.geometry.minimapOccludes(
          {
            x: view.x + view.width * f.x,
            y: view.y + view.height * f.y,
            width: view.width * f.width,
            height: view.height * f.height,
          },
          zoom,
          painted,
          this.labels,
          firstCaption,
        )
      );
      hidden = !frame;
      if (frame && frame !== this.miniFrame) {
        // Move the element itself, so its clicks and focus outline follow.
        const [home] = frames, { style } = c.canvas;
        if (frame === home) style.removeProperty("translate");
        else {
          style.setProperty(
            "translate",
            `${Math.round((frame.x - home.x) * this.width)}px ${
              Math.round((frame.y - home.y) * this.height)
            }px`,
          );
        }
        this.miniFrame = frame;
      }
    }
    if (c.canvas.hidden !== hidden) c.canvas.hidden = hidden;
    if (hidden) return;
    const camera = overview(bounds, width, height, minimapPadding);
    const scale = camera.zoom,
      x = width / 2 - camera.x * scale,
      y = height / 2 - camera.y * scale;
    const p = this.paint, { palette } = p;
    const radius = p.radius(7) * p.zoom, stroke = p.stroke(1.1) * p.zoom;
    c.clearRect(0, 0, width, height);
    c.save();
    c.beginPath();
    c.roundRect(0, 0, width, height, radius);
    c.fillStyle = palette.alt;
    c.globalAlpha = 224 / 255;
    c.fill();
    c.beginPath();
    c.roundRect(
      stroke / 2,
      stroke / 2,
      width - stroke,
      height - stroke,
      radius - stroke / 2,
    );
    c.lineWidth = stroke;
    c.strokeStyle = palette.border;
    c.globalAlpha = 235 / 255;
    c.stroke();
    for (const g of groups) {
      minimapRect(
        c,
        x + g.x * scale,
        y + g.y * scale,
        Math.max(2, g.width * scale),
        Math.max(2, g.height * scale),
        palette.color(g.color ?? "neutral"),
        34,
        95,
      );
    }
    for (const n of nodes) {
      const selected = links.selected === n.id;
      minimapRect(
        c,
        x + n.x * scale,
        y + n.y * scale,
        Math.max(2.5, n.width * scale),
        Math.max(2, n.height * scale),
        selected ? palette.selection : palette.color(n.color ?? "blue"),
        selected ? 245 : 190,
      );
    }
    const left = clamp(x + view.x * scale, 2, width - 6),
      top = clamp(y + view.y * scale, 2, height - 6);
    const right = clamp(x + (view.x + view.width) * scale, left + 4, width - 2);
    const bottom = clamp(
      y + (view.y + view.height) * scale,
      top + 4,
      height - 2,
    );
    minimapRect(
      c,
      left,
      top,
      right - left,
      bottom - top,
      palette.colors.accent,
      34,
      215,
    );
    c.restore();
  }

  render(
    nav: GraphNavigation,
    links: LinkPresentation,
    grid: GraphGrid,
    step: number,
    phase: number,
    dpr: number,
    grabbedGroup?: string,
  ) {
    const { width, height, view } = nav;
    const { geometry } = links;
    const { groups, nodes, scene } = geometry;
    const {
      canvas,
      paint: p,
      labels,
      captions,
      drawnEdges,
      drawnNodes,
      activeEdges,
      activeNodes,
    } = this;
    const { ctx: c, palette } = p;
    const { zoom } = view;
    const visible = {
      x: view.x - width / (2 * zoom),
      y: view.y - height / (2 * zoom),
      width: width / zoom,
      height: height / zoom,
    };
    // Snap the absolute device-space origin once for all layers, then express it
    // relative to the canvas clip. Keep navigation and hit testing in world space.
    const frame = canvas.getBoundingClientRect();
    const left = frame.left * dpr, top = frame.top * dpr, scale = zoom * dpr;
    const tx = roundPixel(left - visible.x * scale) - roundPixel(left);
    const ty = roundPixel(top - visible.y * scale) - roundPixel(top);
    // A subpixel interval may paint just one device pixel. Invert the same snapped origin for picking it.
    this.barRaster.x = -tx / scale - visible.x;
    this.barRaster.y = -ty / scale - visible.y;
    this.barRaster.zoom = scale;
    const w = Math.round(width * dpr), h = Math.round(height * dpr);
    if (canvas.width !== w) canvas.width = w;
    if (canvas.height !== h) canvas.height = h;
    c.setTransform(dpr, 0, 0, dpr, 0, 0);
    c.fillStyle = palette.background;
    c.fillRect(0, 0, width, height);
    c.save();
    c.setTransform(scale, 0, 0, scale, tx, ty);
    p.begin(zoom, dpr);
    p.hoverId = links.hover;
    p.identityVisible = false;
    gridLayer(p, visible, grid, step);
    for (let i = 0; i < groups.length; ++i) {
      const g = groups[i];
      if (onScreen(g, visible)) {
        drawGroup(
          p,
          g,
          g.id === links.hover,
          g.id === grabbedGroup || g.id === links.selected,
          geometry.titleBand(i, p.bandLine, zoom),
        );
      }
    }
    const guideAlpha = (palette.light ? 110 : 96) / 255;
    if (scene.lifelines) {
      const stroke = p.stroke(1.3);
      c.save();
      c.setLineDash([
        project_dash(5, zoom) / zoom,
        project_dash(4, zoom) / zoom,
      ]);
      c.globalAlpha = guideAlpha;
      for (const n of nodes) {
        const x = n.x + n.width / 2, y = n.y + n.height;
        p.line(x, y, x, geometry.lifelineEnd(n), palette.muted, stroke);
      }
      c.restore();
    }
    if (scene.guides) {
      p.groupHeaders.sort((a, b) => a.y - b.y);
      for (const guide of scene.guides) {
        backgroundGuide(p, guide, scale, guideAlpha);
      }
    }
    let pulsing = false;
    labels.length =
      drawnEdges.length =
      drawnNodes.length =
      activeEdges.length =
      activeNodes.length =
        0;
    for (const queue of captions) queue.length = 0;
    const diagnostics = p.detail.summary && links.state.diagnostics?.size
      ? links.state.diagnostics
      : undefined;
    let occupied: number[] | undefined = diagnostics ? labels : undefined;
    for (const route of links.visible) {
      if (!onScreen(route.bounds, visible)) continue;
      drawnEdges.push(route);
      if (!p.detail.edgeLabel(route.edge, links)) continue;
      const { id } = route.edge;
      const priority = id === links.selected || id === links.hover
        ? 0
        : links.active.has(id)
        ? 1
        : 2;
      captions[priority].push(route);
      occupied = labels;
    }
    // Keep picking in input order. Resolve every terminal mark before laying
    // out text over the wires, giving the focused caption first choice.
    for (const route of drawnEdges) {
      if (links.active.has(route.edge.id)) activeEdges.push(route);
      else drawEdge(p, links, route, phase, occupied);
    }
    for (const route of activeEdges) {
      if (drawEdge(p, links, route, phase, occupied)) pulsing = true;
    }
    const firstCaption = labels.length;
    for (const queue of captions) {
      for (const route of queue) drawLabel(p, links, route, labels);
    }
    if (this.mini && scene.guides) {
      for (const guide of scene.guides) {
        const label = arrowLabel(p, guide);
        if (label) p.guideLabels.push(label);
      }
    }
    for (const n of nodes) {
      if (!onScreen(n, visible)) continue;
      if (
        n.id === links.selected || n.id === links.hover || n.id === links.focus
      ) activeNodes.push(n);
      else drawnNodes.push(n);
    }
    drawnNodes.push(...activeNodes);
    if (
      width !== this.width || height !== this.height ||
      geometry !== this.links?.geometry
    ) this.miniFrames = undefined;
    this.width = width;
    this.height = height;
    this.minimap(links, visible, frame, firstCaption);
    if (diagnostics) {
      const mini = this.mini && !this.mini.canvas.hidden
        ? this.miniFrame
        : undefined;
      this.marks.begin(p, visible, drawnNodes, labels, mini);
    }
    for (let i = 0; i < drawnNodes.length; ++i) {
      const n = drawnNodes[i];
      const mark = drawNode(p, n, links, phase);
      if (p.identityVisible && n.id === p.hoverId && (n.x < visible.x || n.y < visible.y ||
        n.x + n.width > visible.x + visible.width || n.y + n.height > visible.y + visible.height)) {
        p.identityVisible = false;
      }
      if (
        mark && diagnostics && n.width * zoom >= 40 && n.height * zoom >= 24
      ) {
        this.marks.symbol(
          p,
          n.x + 0.75 * n.width,
          n.y - 3 / zoom,
          diagnostics.get(n.id) === "error",
          mark,
          i + 1,
        );
      }
      if (links.state.pulses?.has(n.id)) pulsing = true;
    }
    if (diagnostics) this.marks.edges(p, links, drawnEdges);
    if (scene.guides) {
      for (const guide of scene.guides) foregroundGuide(p, guide);
    }
    c.restore();
    this.animating = !!nav.target;
    Object.assign(this.camera, view);
    this.links = links;
    return pulsing;
  }

  get visibleIdentity() {
    return this.paint.identityVisible ? this.paint.hoverId : null;
  }

  pick(at: GraphPoint, targetSize: number) {
    if (!this.links) return null;
    const world = unproject(this.camera, this.width, this.height, at);
    return this.links.geometry.pick(
      world,
      this.camera.zoom,
      this.drawnEdges,
      this.links.hover,
      this.activeNodes,
      targetSize,
      this.barRaster,
    ) ?? this.links.geometry.pickGroup(world);
  }

  snapshot(details = false): NodeGraphSnapshot | null {
    if (!this.links) return null;
    const { camera, width, height, animating, links } = this;
    const snapshot: NodeGraphSnapshot = {
      camera: { ...camera },
      width,
      height,
      animating,
      selectedId: links.selected,
      hoverId: links.hover,
      visibleEdgeIds: this.drawnEdges.map(({ edge }) => edge.id),
      nodes: this.drawnNodes.map((n) => ({
        id: n.id,
        label: n.label,
        ...project(camera, width, height, n),
        width: n.width * camera.zoom,
        height: n.height * camera.zoom,
      })),
    };
    if (details) {
      snapshot.groups = links.geometry.groups.map((g) => ({
        id: g.id,
        groupId: g.groupId,
        ...project(camera, width, height, g),
        width: g.width * camera.zoom,
        height: g.height * camera.zoom,
      }));
      snapshot.edges = links.geometry.routes.map(({ edge, points }) => ({
        id: edge.id,
        source: edge.source,
        target: edge.target,
        points: points.map((p) => project(camera, width, height, p)),
      }));
    }
    return snapshot;
  }
}
