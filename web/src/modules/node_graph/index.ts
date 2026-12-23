import {
  outer_gap,
  pointer_target,
  touch_target,
} from "../../theme/generated/designScale.ts";
import {
  clamp,
  GraphNavigation,
  minimapPadding,
  overview,
  project,
  unproject,
} from "./camera.ts";
import { GraphGeometry, LinkPresentation } from "./geometry.ts";
import { GraphRenderer } from "./renderer.ts";
import type {
  GraphHit,
  GraphNode,
  GraphPoint,
  GraphPresentation,
  GraphRect,
  NodeGraphViewport,
  NodeGraphViewportOptions,
} from "./types.ts";

export type * from "./types.ts";

type Hover =
  | GraphHit
  | { kind: "group"; id: string; guideIndex?: never }
  | null;

interface GroupDrag {
  id: string;
  origin: GraphGeometry;
  move?: (dx: number, dy: number) => GraphGeometry;
  dx: number;
  dy: number;
  pending: boolean;
}

/** The workbench presents overlays; the graph owns hit testing, gesture
 * arbitration, focus and projection. Neither depends on application state. */
export interface NodeGraphTools {
  readonly menuOpen: boolean;
  preview?(node: GraphNode, bounds: () => DOMRectReadOnly, identityVisible: boolean, leave: () => void): void;
  menu?(node: GraphNode, point: GraphPoint, zoom: () => void): void;
  contains(target: EventTarget | null): boolean;
  dismiss(): void;
  dispose(): void;
}

/** The workbench scales its own lengths instead of zooming the page, so a canvas
 * has to scale what it paints. */
function interfaceScale(canvas: HTMLCanvasElement) {
  const { style } = canvas.ownerDocument.documentElement;
  return Number(style.getPropertyValue("--workbench-zoom")) || 1;
}

/** Own the canvas and its input until disposal. The application decides what
 * selection and activation mean and supplies the resulting presentation. */
export function createNodeGraphViewport(
  options: NodeGraphViewportOptions,
  tools?: NodeGraphTools,
): NodeGraphViewport {
  const { canvas, minimap } = options;
  const view = canvas.ownerDocument.defaultView ?? globalThis;
  const renderer = new GraphRenderer(canvas, minimap);
  // Works in logical pixels, as on the desktop: CSS pixels / interface scale.
  const nav = new GraphNavigation(options.fitPadding);
  let scale = interfaceScale(canvas);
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
  let keyboardFocus = false;
  let previewTimer: ReturnType<typeof view.setTimeout> | undefined;
  let afterMotion = false;
  let pointerX = 0, pointerY = 0;
  let drag: {
    x: number;
    y: number;
    cx: number;
    cy: number;
    moved: boolean;
    group?: GroupDrag;
  } | null = null;
  const undo: GraphGeometry[] = [], redo: GraphGeometry[] = [];
  const cursor = canvas.style.cursor;
  const addTabStop = !canvas.hasAttribute("tabindex");
  const mapHidden = minimap?.hidden ?? false;
  const events = new view.AbortController();
  const { signal } = events;

  function invalidate(overlay = true) {
    notify ||= overlay;
    if (!disposed && geometry && frame === undefined) {
      frame = view.requestAnimationFrame(draw);
    }
  }

  // Returns whether the pane changed, which also refits a fitted camera.
  function measure() {
    const previous = scale;
    scale = interfaceScale(canvas);
    const width = canvas.clientWidth / scale, height = canvas.clientHeight / scale;
    const resized = nav.width !== width || nav.height !== height;
    if (resized) {
      dismissTools();
      nav.resize(width, height, geometry?.bounds);
    }
    if (resized || scale !== previous) invalidate();
    return resized;
  }

  function resize() {
    if (!geometry) return;
    if (pendingTheme && canvas.isConnected) refreshTheme();
    measure();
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
    links ??= new LinkPresentation(geometry, state, hover?.id ?? null, keyboardFocus);
    nav.advance();
    const pulsing = renderer.render(
      nav,
      links,
      grid,
      step,
      time * 0.0015,
      view.devicePixelRatio || 1,
      scale,
      drag?.moved ? drag.group?.id : undefined,
    );
    painted = geometry;
    if (notify) {
      notify = false;
      options.onViewportChange?.({ ...nav.view });
    }
    if (afterMotion && !nav.target) preview();
    if (nav.target || pulsing) invalidate(!!nav.target);
  }

  function dismissTools() {
    afterMotion = false;
    if (previewTimer !== undefined) {
      view.clearTimeout(previewTimer);
      previewTimer = undefined;
    }
    tools?.dismiss();
  }

  function zoomToNode(id: string) {
    const node = geometry?.byId.get(id);
    if (!node || drag || !nav.zoomToNode(node)) return false;
    dismissTools();
    invalidate();
    return true;
  }

  // The canvas may be CSS-scaled independently of the backing store and DPR.
  function clientBounds(box: GraphRect, pointer: boolean) {
    const frame = canvas.getBoundingClientRect();
    const point = project(nav.view, nav.width, nav.height, box);
    const sx = frame.width / nav.width, sy = frame.height / nav.height;
    const x = frame.left + point.x * sx, y = frame.top + point.y * sy;
    let left = clamp(x, frame.left, frame.right);
    let top = clamp(y, frame.top, frame.bottom);
    let right = clamp(x + box.width * nav.view.zoom * sx, frame.left, frame.right);
    let bottom = clamp(y + box.height * nav.view.zoom * sy, frame.top, frame.bottom);
    if (pointer) {
      // Include the enlarged pick target, even if it lies outside the painted card.
      left = Math.min(left, pointerX);
      top = Math.min(top, pointerY);
      right = Math.max(right, pointerX);
      bottom = Math.max(bottom, pointerY);
    }
    // A single mark can fill the entire viewport. Keep its pointer/focus exposed.
    const margin = outer_gap * scale;
    if (bottom - top >= frame.height - margin && right - left >= frame.width - margin) {
      top = bottom = pointer ? pointerY : (top + bottom) / 2;
    }
    return new view.DOMRect(left, top, right - left, bottom - top);
  }

  function preview() {
    previewTimer = undefined;
    afterMotion = false;
    if (!tools?.preview || tools.menuOpen || drag || !canvas.isConnected ||
      !geometry || painted !== geometry || hover?.kind !== "node" || !nav.width || !nav.height) return;
    if (nav.target) {
      afterMotion = true;
      return;
    }
    if (!keyboardFocus) {
      const frame = canvas.getBoundingClientRect();
      if (!frame.width || !frame.height) return;
      const hit = renderer.pick({
        x: (pointerX - frame.left) * nav.width / frame.width,
        y: (pointerY - frame.top) * nav.height / frame.height,
      }, targetSize);
      if (hit?.kind !== "node" || hit.id !== hover.id || hit.guideIndex !== hover.guideIndex) {
        setHover(hit);
        return;
      }
    }
    const node = geometry.byId.get(hover.id);
    if (!node) return;
    const box = hover.guideIndex === undefined ? node : geometry.scene.guides![hover.guideIndex];
    tools.preview(node, () => clientBounds(box, !keyboardFocus),
      !keyboardFocus && renderer.visibleIdentity === node.id, () => {
        // Entering the card deferred canvas mouseleave. Removing the card under
        // the pointer won't deliver a second leave, but keyboard focus is independent.
        if (!keyboardFocus && !canvas.matches(":hover")) setHover(null);
        else dismissTools();
      });
  }

  function setHover(next: Hover, keyboard = false) {
    if (
      next?.id === hover?.id && next?.kind === hover?.kind &&
      next?.guideIndex === hover?.guideIndex && keyboard === keyboardFocus
    ) return;
    if (tools && !tools.menuOpen) dismissTools();
    keyboardFocus = keyboard;
    hover = next;
    if (tools?.preview && next?.kind === "node" && !drag && !tools.menuOpen) {
      previewTimer = view.setTimeout(preview, 450);
    }
    if (!drag) {
      canvas.style.cursor = next && next.kind !== "group" ? "pointer" : "grab";
    }
    links = undefined;
    options.onHover?.(next?.kind === "group" ? null : next);
    invalidate();
  }

  function keyboardNode(graph: GraphGeometry) {
    const selected = state.selectedId && graph.byId.get(state.selectedId);
    const focused = state.focusId && graph.byId.get(state.focusId);
    const current = hover?.kind === "node" && graph.byId.get(hover.id);
    return keyboardFocus && current || selected || focused || current || graph.nodes[0];
  }

  function nodeKey(event: KeyboardEvent, graph: GraphGeometry) {
    if (!tools || drag || event.ctrlKey || event.altKey || event.metaKey || !graph.nodes.length) return false;
    const { key } = event;
    if (event.shiftKey && key !== "F10") return false;
    const node = keyboardNode(graph);
    if (key === "ContextMenu" || key === "F10" && event.shiftKey) {
      if (!tools.menu || !nav.width || !nav.height) return false;
      dismissTools();
      const rect = clientBounds(node, false);
      tools.menu(node, { x: rect.left + rect.width / 2, y: rect.top + rect.height / 2 }, () => zoomToNode(node.id));
    } else if (key === " " || key === "Enter") {
      const action = key === "Enter" ? options.onActivate ?? options.onSelect : options.onSelect;
      if (!action) return false;
      dismissTools();
      if (!event.repeat) action({ kind: "node", id: node.id });
    } else {
      const nodes = graph.nodes;
      const count = nodes.length;
      let index: number;
      switch (key) {
        case "Home": index = 0; break;
        case "End": index = count - 1; break;
        case "ArrowUp":
        case "ArrowLeft": index = (nodes.indexOf(node) + count - 1) % count; break;
        case "ArrowDown":
        case "ArrowRight": index = (nodes.indexOf(node) + 1) % count; break;
        default: return false;
      }
      setHover({ kind: "node", id: nodes[index].id }, true);
    }
    return true;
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
    return painted === geometry
      ? renderer.pick(local(event), targetSize)
      : null;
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
  if (tools) {
    canvas.addEventListener("pointerdown", dismissTools, { signal });
    canvas.addEventListener("pointercancel", () => {
      cancelDrag();
      setHover(null);
    }, { signal });
    canvas.addEventListener("focus", () => {
      if (drag || tools.menuOpen || !geometry?.nodes.length || !canvas.matches(":focus-visible")) return;
      setHover({ kind: "node", id: keyboardNode(geometry).id }, true);
    }, { signal });
    canvas.addEventListener("contextmenu", (event) => {
      if (!tools.menu || event.defaultPrevented || drag || !geometry) return;
      const hit = pick(event);
      if (hit?.kind !== "node") return;
      const node = geometry.byId.get(hit.id);
      if (!node) return;
      event.preventDefault();
      event.stopPropagation();
      dismissTools();
      canvas.focus({ preventScroll: true });
      tools.menu(node, { x: event.clientX, y: event.clientY }, () => zoomToNode(node.id));
    }, { signal });
    canvas.addEventListener("blur", (event) => {
      if (tools.menuOpen || tools.contains(event.relatedTarget)) return;
      if (keyboardFocus) setHover(null);
      else dismissTools();
    }, { signal });
    view.addEventListener("blur", dismissTools, { signal });
    view.addEventListener("keydown", (event) => {
      if ((previewTimer !== undefined || afterMotion) && event.key === "Escape" && !event.isComposing) dismissTools();
    }, { capture: true, signal });
  }
  canvas.addEventListener("mousedown", (event) => {
    if (tools) {
      dismissTools();
      if (keyboardFocus) setHover(null);
    }
    if (event.button !== 0 || !geometry) return;
    nav.target = null;
    const point = local(event);
    const hit = painted === geometry && geometry.groups.length
      ? renderer.pick(point, targetSize)
      : null;
    drag = { ...point, cx: nav.view.x, cy: nav.view.y, moved: false };
    canvas.focus({ preventScroll: true });
    if (hit?.kind === "group") {
      drag.group = {
        id: hit.id,
        origin: geometry,
        dx: 0,
        dy: 0,
        pending: false,
      };
    }
    canvas.style.cursor = "grabbing";
  }, { signal });
  canvas.addEventListener("mouseleave", (event) => {
    if (!keyboardFocus && !tools?.contains(event.relatedTarget)) setHover(null);
  }, { signal });
  function moveDrag(event: MouseEvent) {
    if (!drag) return;
    const point = local(event);
    const dx = point.x - drag.x, dy = point.y - drag.y;
    if (!drag.moved && Math.abs(dx) <= 3 && Math.abs(dy) <= 3) return;
    drag.moved = true;
    if (drag.group) {
      const x = dx / nav.view.zoom, y = dy / nav.view.zoom;
      if (drag.group.dx === x && drag.group.dy === y) return;
      drag.group.dx = x;
      drag.group.dy = y;
      drag.group.pending = true;
    } else {
      nav.panTo(drag.cx - dx / nav.view.zoom, drag.cy - dy / nav.view.zoom);
    }
    setHover(null);
    invalidate();
  }
  view.addEventListener("mousemove", (event) => {
    if (drag) moveDrag(event);
    else if (event.target === canvas) {
      if (tools) {
        if (tools.menuOpen || event.buttons) return;
        pointerX = event.clientX;
        pointerY = event.clientY;
      }
      setHover(pick(event));
    }
  }, { signal });
  view.addEventListener("mouseup", (event) => {
    if (!drag || event.button !== 0) return;
    moveDrag(event);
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
      if (tools?.preview && targetSize === touch_target && hit?.kind === "node") {
        pointerX = event.clientX;
        pointerY = event.clientY;
        setHover(null);
        setHover(hit);
      }
      options.onSelect?.(hit?.kind === "group" ? null : hit);
    }
  }, { signal });
  view.addEventListener("blur", cancelDrag, { signal });
  canvas.addEventListener("blur", cancelDrag, { signal });
  canvas.addEventListener("keydown", (event) => {
    if (
      event.target !== canvas || event.defaultPrevented || event.isComposing ||
      !geometry
    ) return;
    if (nodeKey(event, geometry)) {
      event.preventDefault();
      event.stopPropagation();
      return;
    }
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
    if (!event.deltaY) return;
    event.preventDefault();
    if (drag) return;
    if (tools) setHover(null);
    nav.zoomBy(event.deltaY < 0 ? 1.12 : 1 / 1.12, local(event));
    invalidate();
  }, { passive: false, signal });
  minimap?.addEventListener("click", (event) => {
    if (!geometry) return;
    const rect = minimap.getBoundingClientRect();
    const { width, height } = minimap;
    const point = unproject(
      overview(geometry.bounds, width, height, minimapPadding * scale),
      width,
      height,
      {
        x: (event.clientX - rect.left) * width / rect.width,
        y: (event.clientY - rect.top) * height / rect.height,
      },
    );
    if (tools) setHover(null);
    nav.flyTo(point, nav.view.zoom);
    invalidate();
  }, { signal });
  const observer = new view.ResizeObserver(resize);
  observer.observe(canvas);
  // A canvas that keeps its size gets no resize notice for a new scale.
  const appearance = new view.MutationObserver(() => {
    if (interfaceScale(canvas) !== scale) resize();
  });
  appearance.observe(canvas.ownerDocument.documentElement, {
    attributes: true,
    attributeFilter: ["style"],
  });
  view.addEventListener("resize", resize, { signal });
  function refreshTheme() {
    // A parked workbench view has no inherited custom properties.
    pendingTheme = !canvas.isConnected;
    if (pendingTheme) return;
    renderer.refreshTheme();
    invalidate();
  }
  canvas.ownerDocument.fonts?.addEventListener("loadingdone", refreshTheme, {
    signal,
  });

  return {
    setScene(scene) {
      dismissTools();
      geometry = new GraphGeometry(scene);
      undo.length = redo.length = 0;
      links = undefined;
      endDrag();
      setHover(null);
      if (!measure() && nav.autoFit) nav.fit(geometry.bounds, !painted);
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
      dismissTools();
      nav.fit(geometry.bounds, immediate);
      invalidate();
    },
    view() {
      measure(); // The pane can have changed since the last resize notice.
      return { ...nav.view, width: nav.width, height: nav.height };
    },
    restoreCamera({ x, y, zoom }) {
      if (!nav.restoreCamera(x, y, zoom)) return;
      dismissTools();
      cancelDrag();
      invalidate();
    },
    setZoom(zoom) {
      if (!geometry) return;
      dismissTools();
      nav.setZoom(geometry.bounds, zoom);
      invalidate();
    },
    zoomBy(factor, at) {
      dismissTools();
      nav.zoomBy(factor, at && { x: at.x / scale, y: at.y / scale });
      invalidate();
    },
    zoomToNode,
    flyTo(point) {
      dismissTools();
      nav.flyTo(point);
      invalidate();
    },
    worldToScreen(point) {
      const { x, y } = project(nav.view, nav.width, nav.height, point);
      return { x: x * scale, y: y * scale };
    },
    screenToWorld: ({ x, y }) =>
      unproject(nav.view, nav.width, nav.height, { x: x / scale, y: y / scale }),
    anchor: (id) => geometry?.anchor(id) ?? null,
    groupBounds: (id) => geometry?.groupBounds(id) ?? null,
    clearHover: () => setHover(null),
    snapshot: (details) => renderer.snapshot(details),
    dispose() {
      disposed = true;
      events.abort();
      dismissTools();
      tools?.dispose();
      observer.disconnect();
      appearance.disconnect();
      if (frame !== undefined) view.cancelAnimationFrame(frame);
      canvas.style.cursor = cursor;
      if (addTabStop) canvas.removeAttribute("tabindex");
      renderer.dispose();
      if (minimap) minimap.hidden = mapHidden;
    },
  };
}
