import { outer_gap, pointer_target, touch_target } from "../../theme/generated/designScale.ts";
import { GraphNavigation, minimapPadding, overview, project, unproject } from "./camera.ts";
import { GraphGeometry, LinkPresentation } from "./geometry.ts";
import { GraphRenderer } from "./renderer.ts";
import type {
  GraphHit, GraphPresentation, NodeGraphViewport, NodeGraphViewportOptions,
} from "./types.ts";

export type * from "./types.ts";

type Hover = GraphHit | { kind: "group"; id: string } | null;

interface GroupDrag {
  id: string;
  origin: GraphGeometry;
  move?: (dx: number, dy: number) => GraphGeometry;
  dx: number;
  dy: number;
  pending: boolean;
}

/** Own the canvas and its input until disposal. The application decides what
 * selection and activation mean and supplies the resulting presentation. */
export function createNodeGraphViewport(options: NodeGraphViewportOptions): NodeGraphViewport {
  const { canvas, minimap } = options;
  const view = canvas.ownerDocument.defaultView ?? globalThis;
  const renderer = new GraphRenderer(canvas, minimap);
  const nav = new GraphNavigation(options.fitPadding);
  let geometry: GraphGeometry | undefined;
  let state: GraphPresentation = {};
  let links: LinkPresentation | undefined;
  let grid = options.grid ?? "dots";
  const step = options.gridStep ?? outer_gap;
  let targetSize: number = pointer_target;
  let frame: number | undefined;
  let notify = false;
  let painted: GraphGeometry | undefined;
  let disposed = false;
  let pendingTheme = !canvas.isConnected;
  let hover: Hover = null;
  let drag: { x: number; y: number; cx: number; cy: number; moved: boolean; group?: GroupDrag } | null = null;
  const undo: GraphGeometry[] = [], redo: GraphGeometry[] = [];
  const cursor = canvas.style.cursor;
  const addTabStop = !canvas.hasAttribute("tabindex");
  const mapHidden = minimap?.hidden ?? false;
  const events = new view.AbortController();
  const { signal } = events;

  function invalidate(overlay = true) {
    notify ||= overlay;
    if (!disposed && geometry && frame === undefined) frame = view.requestAnimationFrame(draw);
  }

  function resize() {
    if (!geometry) return;
    if (pendingTheme && canvas.isConnected) refreshTheme();
    nav.resize(canvas.clientWidth, canvas.clientHeight, geometry.bounds);
    invalidate();
  }

  // Reroute at most once per frame, also flushing the final delta on release.
  function applyGroupMove() {
    const group = drag?.group;
    if (!group?.pending) return;
    group.pending = false;
    group.move ??= group.origin.groupDrag(group.id);
    geometry = group.move(group.dx, group.dy);
    links = undefined;
  }

  function draw(time: number) {
    frame = undefined;
    applyGroupMove();
    if (!geometry || !nav.width || !nav.height) return;
    links ??= new LinkPresentation(geometry, state, hover?.id ?? null);
    nav.advance();
    const pulsing = renderer.render(nav, links, grid, step, time * 0.0015, view.devicePixelRatio || 1,
      drag?.moved ? drag.group?.id : undefined);
    painted = geometry;
    if (notify) {
      notify = false;
      options.onViewportChange?.({ ...nav.view });
    }
    if (nav.target || pulsing) invalidate(!!nav.target);
  }

  function setHover(next: Hover) {
    if (next?.id === hover?.id && next?.kind === hover?.kind) return;
    hover = next;
    if (!drag) canvas.style.cursor = next && next.kind !== "group" ? "pointer" : "grab";
    links = undefined;
    options.onHover?.(next?.kind === "group" ? null : next);
    invalidate();
  }

  function local(event: MouseEvent) {
    const rect = canvas.getBoundingClientRect();
    return {
      x: (event.clientX - rect.left) * nav.width / rect.width,
      y: (event.clientY - rect.top) * nav.height / rect.height,
    };
  }

  function pick(event: MouseEvent) {
    // Never dispatch a stale ID after replacing a scene between frames.
    return painted === geometry ? renderer.pick(local(event), targetSize) : null;
  }

  function endDrag() {
    drag = null;
    canvas.style.cursor = hover && hover.kind !== "group" ? "pointer" : "grab";
  }

  function cancelDrag() {
    if (drag?.group && drag.moved) {
      geometry = drag.group.origin;
      links = undefined;
      invalidate();
    }
    endDrag();
  }

  if (addTabStop) canvas.tabIndex = 0;
  canvas.style.cursor = "grab";
  // Pointer events identify the source of the compatibility mouse sequence.
  function setPointerTarget(event: PointerEvent) {
    targetSize = event.pointerType === "touch" ? touch_target : pointer_target;
  }
  canvas.addEventListener("pointerdown", setPointerTarget, { signal });
  canvas.addEventListener("pointermove", setPointerTarget, { signal });
  canvas.addEventListener("mousedown", (event) => {
    if (event.button !== 0 || !geometry) return;
    canvas.focus({ preventScroll: true });
    nav.target = null;
    const point = local(event);
    const hit = painted === geometry && geometry.groups.length ? renderer.pick(point, targetSize) : null;
    drag = { ...point, cx: nav.view.x, cy: nav.view.y, moved: false };
    if (hit?.kind === "group") {
      drag.group = { id: hit.id, origin: geometry, dx: 0, dy: 0, pending: false };
    }
    canvas.style.cursor = "grabbing";
  }, { signal });
  canvas.addEventListener("mouseleave", () => setHover(null), { signal });
  view.addEventListener("mousemove", (event) => {
    if (!drag) {
      if (event.target === canvas) setHover(pick(event));
      return;
    }
    const point = local(event);
    const dx = point.x - drag.x, dy = point.y - drag.y;
    if (!drag.moved && Math.abs(dx) <= 3 && Math.abs(dy) <= 3) return;
    drag.moved = true;
    if (drag.group) {
      drag.group.dx = dx / nav.view.zoom;
      drag.group.dy = dy / nav.view.zoom;
      drag.group.pending = true;
    } else {
      nav.panTo(drag.cx - dx / nav.view.zoom, drag.cy - dy / nav.view.zoom);
    }
    setHover(null);
    invalidate();
  }, { signal });
  view.addEventListener("mouseup", (event) => {
    if (!drag || event.button !== 0) return;
    const click = !drag.moved;
    if (drag.group && !click) {
      applyGroupMove();
      if (geometry !== drag.group.origin) {
        if (undo.length === 40) undo.shift();
        undo.push(drag.group.origin);
        redo.length = 0;
      }
      invalidate();
    }
    endDrag();
    if (click) {
      const hit = pick(event);
      options.onSelect?.(hit?.kind === "group" ? null : hit);
    }
  }, { signal });
  view.addEventListener("blur", cancelDrag, { signal });
  canvas.addEventListener("blur", cancelDrag, { signal });
  canvas.addEventListener("keydown", (event) => {
    if (event.target !== canvas || event.defaultPrevented || event.isComposing || !geometry) return;
    if (event.key === "Escape" && drag?.group) {
      cancelDrag();
    } else {
      if (drag || !(event.ctrlKey || event.metaKey) || event.altKey) return;
      const key = event.key.toLowerCase();
      if (key !== "z" && key !== "y") return;
      const forward = key === "y" || event.shiftKey;
      const next = (forward ? redo : undo).pop();
      if (!next) return;
      (forward ? undo : redo).push(geometry);
      geometry = next;
      links = undefined;
      setHover(null);
      invalidate();
    }
    event.preventDefault();
    event.stopPropagation();
  }, { signal });
  canvas.addEventListener("dblclick", (event) => {
    const hit = pick(event);
    if (hit && hit.kind !== "group") options.onActivate?.(hit);
  }, { signal });
  canvas.addEventListener("wheel", (event) => {
    event.preventDefault();
    if (drag?.group) return;
    nav.zoomBy(event.deltaY < 0 ? 1.12 : 1 / 1.12, local(event));
    invalidate();
  }, { passive: false, signal });
  minimap?.addEventListener("click", (event) => {
    if (!geometry) return;
    const rect = minimap.getBoundingClientRect();
    const { width, height } = minimap;
    const point = unproject(overview(geometry.bounds, width, height, minimapPadding), width, height, {
      x: (event.clientX - rect.left) * width / rect.width,
      y: (event.clientY - rect.top) * height / rect.height,
    });
    nav.flyTo(point, nav.view.zoom);
    invalidate();
  }, { signal });
  const observer = new view.ResizeObserver(resize);
  observer.observe(canvas);
  view.addEventListener("resize", resize, { signal });
  function refreshTheme() {
    // A parked workbench view has no inherited custom properties.
    pendingTheme = !canvas.isConnected;
    if (pendingTheme) return;
    renderer.refreshTheme();
    invalidate();
  }
  canvas.ownerDocument.fonts?.addEventListener("loadingdone", refreshTheme, { signal });

  return {
    setScene(scene) {
      geometry = new GraphGeometry(scene);
      undo.length = redo.length = 0;
      links = undefined;
      endDrag();
      setHover(null);
      const resized = nav.width !== canvas.clientWidth || nav.height !== canvas.clientHeight;
      if (!resized && nav.autoFit) nav.fit(geometry.bounds, !painted);
      resize();
    },
    setPresentation(presentation) {
      state = presentation;
      links = undefined;
      invalidate();
    },
    setGrid(style) {
      grid = style;
      invalidate();
    },
    refreshTheme,
    fit(immediate = false) {
      if (!geometry) return;
      nav.fit(geometry.bounds, immediate);
      invalidate();
    },
    restoreCamera({ x, y, zoom }) {
      if (!nav.restoreCamera(x, y, zoom)) return;
      cancelDrag();
      invalidate();
    },
    setZoom(zoom) {
      if (!geometry) return;
      nav.setZoom(geometry.bounds, zoom);
      invalidate();
    },
    zoomBy(factor, at) {
      nav.zoomBy(factor, at);
      invalidate();
    },
    flyTo(point) {
      nav.flyTo(point);
      invalidate();
    },
    worldToScreen: (point) => project(nav.view, nav.width, nav.height, point),
    screenToWorld: (point) => unproject(nav.view, nav.width, nav.height, point),
    anchor: (id) => geometry?.anchor(id) ?? null,
    groupBounds: (id) => geometry?.groupBounds(id) ?? null,
    clearHover: () => setHover(null),
    snapshot: (details) => renderer.snapshot(details),
    dispose() {
      disposed = true;
      events.abort();
      observer.disconnect();
      if (frame !== undefined) view.cancelAnimationFrame(frame);
      canvas.style.cursor = cursor;
      if (addTabStop) canvas.removeAttribute("tabindex");
      if (minimap) minimap.hidden = mapHidden;
    },
  };
}
