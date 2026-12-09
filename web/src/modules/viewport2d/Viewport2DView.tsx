import {
  createEffect,
  createMemo,
  createSignal,
  For,
  onCleanup,
  onMount,
  Show,
  untrack,
} from "solid-js";
import type {
  Point2D,
  Viewport2DCamera,
  Viewport2DCommand,
  Viewport2DGeometry,
  PendingViewport2DInvalidation,
  Viewport2DLayerSpec,
  Viewport2DState,
  Viewport2DTool,
  Viewport2DVectorItem,
} from "../../workbench/types.ts";
import {
  distanceToPolyline,
  geometryOutline,
  pointInPolygon,
  samePoint,
} from "./polygon2d.ts";
import { TileHttpSource } from "./tileHttp.ts";
import { pan, positive, viewToWorld, zoomAt } from "./viewport2dCamera.ts";
import { Viewport2DRenderer } from "./Viewport2DRenderer.ts";
import "./viewport2d.css";

interface Props {
  state: Viewport2DState;
  invalidations: Record<string, PendingViewport2DInvalidation>;
  consumeInvalidations: () => Record<string, PendingViewport2DInvalidation>;
  server: string;
  sendViewport2DCommand: (command: Viewport2DCommand) => void;
}

const tools = [
  ["select", "Select"],
  ["rect", "Rect"],
  ["ellipse", "Ellipse"],
  ["polygon", "Polygon"],
  ["polyline", "Polyline"],
  ["points", "Points"],
  ["brush", "Brush"],
  ["vertexEdit", "Edit"],
  ["measure", "Measure"],
] as const;

const pathTool = (tool: Viewport2DTool) =>
  tool === "polygon" || tool === "polyline";
const geometry = (
  kind: Viewport2DGeometry["kind"],
  points: Point2D[],
): Viewport2DGeometry => ({ kind, points, holes: [], label: "" });
const scaleFormat = new Intl.NumberFormat(undefined, {
  maximumSignificantDigits: 3,
});

export function Viewport2DView(props: Props) {
  let canvas!: HTMLCanvasElement;
  let renderer: Viewport2DRenderer | undefined;
  let frame = 0;
  const [mounted, setMounted] = createSignal(false);
  const [lost, setLost] = createSignal(false);
  const [error, setError] = createSignal("");
  const [camera, setCamera] = createSignal(props.state.camera);
  const [tool, setTool] = createSignal(props.state.activeTool);
  const [preview, setPreview] = createSignal<Viewport2DGeometry>();
  const [marquee, setMarquee] = createSignal<
    { start: Point2D; end: Point2D }
  >();
  const [size, setSize] = createSignal({ width: 0, height: 0 });
  let press: {
    id: number;
    start: Point2D;
    last: Point2D;
    pan: boolean;
    additive: boolean;
    vertexEdit?: { itemId: string; ring: number; index: number };
  } | undefined;
  let path: Point2D[] = [];
  let space = false;

  function wake() {
    if (frame || !renderer) return;
    frame = requestAnimationFrame(() => {
      frame = 0;
      const rect = canvas.getBoundingClientRect();
      const dpr = globalThis.devicePixelRatio || 1;
      setSize({ width: rect.width, height: rect.height });
      const width = Math.round(rect.width * dpr),
        height = Math.round(rect.height * dpr);
      if (!width || !height) return;
      if (canvas.width !== width) canvas.width = width;
      if (canvas.height !== height) canvas.height = height;
      try {
        renderer?.render(
          { ...props.state, camera: camera() },
          props.consumeInvalidations(),
          width,
          height,
          dpr,
          preview(),
        );
      } catch (failure) {
        setError(String(failure));
        renderer?.dispose();
        renderer = undefined;
      }
    });
  }

  const remoteCamera = createMemo(() => props.state.camera);
  const remoteTool = createMemo(() => props.state.activeTool);
  createEffect(() => setCamera(remoteCamera()));
  createEffect(() => {
    const requested = remoteTool();
    untrack(() => {
      if (requested !== tool()) chooseTool(requested, false);
    });
  });
  createEffect(() => {
    const server = props.server;
    if (!mounted() || lost()) return;
    try {
      renderer = new Viewport2DRenderer(
        canvas,
        new TileHttpSource(server || location.origin),
        wake,
      );
      setError("");
      wake();
    } catch (failure) {
      setError(String(failure));
    }
    onCleanup(() => {
      cancelAnimationFrame(frame);
      frame = 0;
      renderer?.dispose();
      renderer = undefined;
    });
  });
  createEffect(() => {
    props.state;
    props.invalidations;
    camera();
    preview();
    wake();
  });
  onMount(() => {
    const resize = new ResizeObserver(wake);
    const onLost = (event: Event) => {
      event.preventDefault();
      setLost(true);
    };
    const onRestored = () => setLost(false);
    resize.observe(canvas);
    globalThis.addEventListener("resize", wake);
    canvas.addEventListener("webglcontextlost", onLost);
    canvas.addEventListener("webglcontextrestored", onRestored);
    setMounted(true);
    onCleanup(() => {
      resize.disconnect();
      globalThis.removeEventListener("resize", wake);
      canvas.removeEventListener("webglcontextlost", onLost);
      canvas.removeEventListener("webglcontextrestored", onRestored);
    });
  });

  const scale = createMemo(() => {
    const perPixel = props.state.unitsPerWorld / camera().zoom;
    const limit = Math.min(100, size().width / 3) * perPixel;
    if (!positive(limit)) return;
    const power = 10 ** Math.floor(Math.log10(limit));
    if (!positive(power)) return;
    const units = power * (limit / power >= 5 ? 5 : limit / power >= 2 ? 2 : 1);
    return {
      label: `${scaleFormat.format(units)} ${props.state.unitName}`,
      pixels: units / perPixel,
    };
  });

  function send(command: Omit<Viewport2DCommand, "viewId">) {
    props.sendViewport2DCommand({ ...command, viewId: props.state.viewId });
  }

  function changeCamera(next: Viewport2DCamera, report = true) {
    setCamera(next);
    if (report) send({ command: "setCamera", camera: next });
  }

  function at(event: MouseEvent): Point2D {
    const rect = canvas.getBoundingClientRect();
    return { x: event.clientX - rect.left, y: event.clientY - rect.top };
  }

  function world(point: Point2D) {
    const rect = canvas.getBoundingClientRect();
    return viewToWorld(camera(), point, rect.width, rect.height);
  }

  function zoom(point: Point2D, factor: number) {
    const { width, height } = canvas.getBoundingClientRect();
    changeCamera(zoomAt(camera(), point, width, height, factor));
  }

  function cancel() {
    path = [];
    if (press && canvas.hasPointerCapture(press.id)) {
      canvas.releasePointerCapture(press.id);
    }
    press = undefined;
    setPreview(undefined);
    setMarquee(undefined);
  }

  function chooseTool(next: Viewport2DTool, report = true) {
    cancel();
    setTool(next);
    if (report) send({ command: "setTool", tool: next });
  }

  function finishPath() {
    const mode = tool();
    if (mode !== "polygon" && mode !== "polyline") return;
    if (path.length < (mode === "polygon" ? 3 : 2)) return;
    send({
      command: "createGeometry",
      tool: mode,
      geometry: geometry(mode, path),
    });
    path = [];
    setPreview(undefined);
  }

  function showPath(point: Point2D) {
    if (!path.length) return;
    const points = samePoint(path[path.length - 1], point)
      ? path
      : [...path, point];
    setPreview(
      geometry(
        tool() === "polygon" && points.length >= 3 ? "polygon" : "polyline",
        points,
      ),
    );
  }

  const isVectorVisible = (
    item: Viewport2DVectorItem,
    layers: Map<string, Viewport2DLayerSpec>,
  ) => {
    const layer = layers.get(item.layerId);
    return item.hitTestable && (!layer || (layer.visible && layer.opacity > 0));
  };

  function beginVertexEdit(atWorld: Point2D) {
    const layers = new Map(
      props.state.layers.map((layer) => [layer.id, layer]),
    );
    let bestDistance = 8;
    let picked:
      | { item: Viewport2DVectorItem; ring: number; index: number }
      | undefined;
    for (const item of props.state.vectors) {
      if (!isVectorVisible(item, layers)) continue;
      const checkRing = (ringPoints: readonly Point2D[], ringIndex: number) => {
        for (let i = 0; i < ringPoints.length; i++) {
          const next = Math.hypot(
            ringPoints[i].x - atWorld.x,
            ringPoints[i].y - atWorld.y,
          ) * camera().zoom;
          if (next < bestDistance) {
            bestDistance = next;
            picked = { item, ring: ringIndex, index: i };
          }
        }
      };
      checkRing(item.geometry.points, 0);
      item.geometry.holes.forEach((hole, h) => checkRing(hole, h + 1));
    }
    if (!picked) return undefined;
    setPreview({
      ...picked.item.geometry,
      points: picked.item.geometry.points.map((p) => ({ ...p })),
      holes: picked.item.geometry.holes.map((hole) =>
        hole.map((p) => ({ ...p }))
      ),
    });
    return { itemId: picked.item.id, ring: picked.ring, index: picked.index };
  }

  function select(start: Point2D, end: Point2D, additive: boolean) {
    if (Math.hypot(start.x - end.x, start.y - end.y) >= 3) {
      const corners = [start, { x: end.x, y: start.y }, end, {
        x: start.x,
        y: end.y,
      }].map(world);
      send({
        command: additive ? "addBoxSelection" : "selectBox",
        geometry: geometry("polygon", corners),
      });
      return;
    }
    const point = world(end);
    const layers = new Map(
      props.state.layers.map((layer) => [layer.id, layer]),
    );
    const item = props.state.vectors.findLast((item) => {
      if (!isVectorVisible(item, layers)) return false;
      const shape = item.geometry;
      if (shape.kind === "point" || shape.kind === "points") {
        return shape.points.some((p) =>
          Math.hypot(p.x - point.x, p.y - point.y) * camera().zoom <=
            item.radiusPx + 3
        );
      }
      if (shape.kind === "polyline") {
        return distanceToPolyline(point, shape.points) * camera().zoom <=
          item.strokePx / 2 + 3;
      }
      return pointInPolygon(point, geometryOutline(shape), shape.holes);
    });
    send({
      command: additive ? "addSelection" : "select",
      itemId: item?.id,
      geometry: geometry("point", [point]),
    });
  }

  function pointerDown(event: PointerEvent) {
    if (press || (event.button !== 0 && event.button !== 1 && event.button !== 2)) {
      return;
    }
    const point = at(event);
    const panning = space || event.shiftKey || event.button === 1 ||
      event.button === 2;
    canvas.focus();
    canvas.setPointerCapture(event.pointerId);
    press = {
      id: event.pointerId,
      start: point,
      last: point,
      pan: panning,
      additive: event.ctrlKey || event.metaKey,
    };
    if (!panning) {
      const mode = tool();
      if (mode === "vertexEdit") {
        press.vertexEdit = beginVertexEdit(world(point));
      } else if (mode === "rect" || mode === "ellipse" || mode === "measure") {
        const p = world(point);
        setPreview(geometry(mode === "measure" ? "polyline" : mode, [p, p]));
      } else if (mode === "points" || mode === "brush") {
        setPreview(
          geometry(mode === "brush" ? "polyline" : "points", [world(point)]),
        );
      }
    }
    event.preventDefault();
  }

  function pointerMove(event: PointerEvent) {
    const point = at(event);
    if (press?.id !== event.pointerId) {
      if (pathTool(tool())) showPath(world(point));
      return;
    }
    if (press.pan) {
      changeCamera(
        pan(camera(), point.x - press.last.x, point.y - press.last.y),
        false,
      );
    } else if (tool() === "select") {
      setMarquee({ start: press.start, end: point });
    } else if (pathTool(tool())) showPath(world(point));
    else {
      const draft = preview();
      if (press.vertexEdit && draft) {
        const p = world(point);
        const points = draft.points.map((pt) => ({ ...pt }));
        const holes = draft.holes.map((hole) => hole.map((pt) => ({ ...pt })));
        const targetRing = press.vertexEdit.ring === 0
          ? points
          : holes[press.vertexEdit.ring - 1];
        if (targetRing) targetRing[press.vertexEdit.index] = p;
        setPreview({ ...draft, points, holes });
      } else if (tool() === "measure" && draft) {
        const from = draft.points[0];
        const p = world(point);
        const distance = Math.hypot(p.x - from.x, p.y - from.y) *
          props.state.unitsPerWorld;
        setPreview({
          ...draft,
          points: [from, p],
          label: `${scaleFormat.format(distance)} ${props.state.unitName}`,
        });
      } else if (draft?.kind === "rect" || draft?.kind === "ellipse") {
        setPreview(geometry(draft.kind, [draft.points[0], world(point)]));
      } else if (
        (tool() === "points" || tool() === "brush") && draft &&
        Math.hypot(point.x - press.last.x, point.y - press.last.y) >= 2
      ) {
        draft.points.push(world(point));
        wake();
      }
    }
    press.last = point;
  }

  function pointerUp(event: PointerEvent) {
    if (press?.id !== event.pointerId) return;
    const gesture = press;
    pointerMove(event);
    press = undefined;
    const point = at(event);
    if (gesture.pan) send({ command: "setCamera", camera: camera() });
    else if (tool() === "select") {
      select(gesture.start, point, gesture.additive);
    } else if (pathTool(tool())) {
      const p = world(point);
      if (!path.length || !samePoint(path[path.length - 1], p)) path.push(p);
      showPath(p);
    } else {
      const draft = preview();
      if (draft) {
        if (gesture.vertexEdit) {
          send({
            command: "editGeometry",
            itemId: gesture.vertexEdit.itemId,
            tool: "vertexEdit",
            geometry: draft,
          });
        } else {
          send({ command: "createGeometry", tool: tool(), geometry: draft });
        }
      }
      setPreview(undefined);
    }
    setMarquee(undefined);
  }

  function keyDown(event: KeyboardEvent) {
    const { width, height } = canvas.getBoundingClientRect();
    const center = { x: width / 2, y: height / 2 };
    switch (event.key) {
      case " ":
        space = true;
        break;
      case "Escape":
        cancel();
        break;
      case "Enter":
        finishPath();
        break;
      case "+":
      case "=":
        zoom(center, 1.25);
        break;
      case "-":
        zoom(center, 0.8);
        break;
      case "1": {
        const base = props.state.layers.find((layer) =>
          layer.visible && layer.kind !== "vector" && positive(layer.pixelSize)
        );
        zoom(
          center,
          1 /
            ((base?.pixelSize ?? 1) * camera().zoom *
              (globalThis.devicePixelRatio || 1)),
        );
        break;
      }
      case "ArrowUp":
        changeCamera(pan(camera(), 0, 32));
        break;
      case "ArrowDown":
        changeCamera(pan(camera(), 0, -32));
        break;
      case "ArrowLeft":
        changeCamera(pan(camera(), 32, 0));
        break;
      case "ArrowRight":
        changeCamera(pan(camera(), -32, 0));
        break;
      default:
        return;
    }
    event.preventDefault();
    event.stopPropagation();
  }

  return (
    <div class="rvis-viewport2d">
      <canvas
        ref={canvas}
        aria-label="2D viewport. Press 1 for actual size, plus or minus to zoom, or arrow keys to pan."
        tabIndex={0}
        onPointerDown={pointerDown}
        onPointerMove={pointerMove}
        onPointerUp={pointerUp}
        onPointerCancel={cancel}
        onLostPointerCapture={() => {
          if (press) cancel();
        }}
        onDblClick={finishPath}
        onContextMenu={(event) => event.preventDefault()}
        on:wheel={(event) => {
          event.preventDefault();
          const delta = event.deltaY * (event.deltaMode === 1
            ? 16
            : event.deltaMode === 2
            ? size().height
            : 1);
          zoom(
            at(event),
            Math.exp(-Math.max(-600, Math.min(600, delta)) / 300),
          );
        }}
        onKeyDown={keyDown}
        onKeyUp={(event) => {
          if (event.key === " ") space = false;
        }}
        onBlur={() => {
          space = false;
          if (press) cancel();
        }}
      />
      <div
        class="rvis-viewport2d-tools"
        role="group"
        aria-label="Drawing tools"
      >
        <For each={tools}>
          {([mode, label]) => (
            <button
              type="button"
              aria-pressed={tool() === mode}
              onClick={() => {
                chooseTool(mode);
                canvas.focus();
              }}
            >
              {label}
            </button>
          )}
        </For>
      </div>
      <Show when={marquee()}>
        {(box) => (
          <div
            class="rvis-viewport2d-marquee"
            aria-hidden="true"
            style={{
              left: `${Math.min(box().start.x, box().end.x)}px`,
              top: `${Math.min(box().start.y, box().end.y)}px`,
              width: `${Math.abs(box().end.x - box().start.x)}px`,
              height: `${Math.abs(box().end.y - box().start.y)}px`,
            }}
          />
        )}
      </Show>
      <Show when={scale()}>
        {(bar) => (
          <div
            class="rvis-viewport2d-scale"
            style={{ width: `${bar().pixels}px` }}
          >
            {bar().label}
          </div>
        )}
      </Show>
      <Show when={lost() || error()}>
        <span class="rvis-viewport2d-status" role="status">
          {lost() ? "Restoring WebGL2 context…" : error()}
        </span>
      </Show>
    </div>
  );
}
