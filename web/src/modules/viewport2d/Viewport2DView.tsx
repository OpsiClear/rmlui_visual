import {
  createEffect,
  createMemo,
  createSignal,
  Index,
  onCleanup,
  onMount,
  Show,
  untrack,
  useContext,
} from "solid-js";
import type {
  ActionContext,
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
import { WorkbenchIcon } from "../../icons/WorkbenchIcon.tsx";
import { type EditorTool, EditorToolbar, EditorToolbarHost } from "../../workbench/components/EditorToolbar.tsx";
import { TileHttpSource } from "./tileHttp.ts";
import { fitBounds, pan, positive, viewportScale, viewToWorld, zoomAt } from "./viewport2dCamera.ts";
import { formatCssColor, parseThemeColor, type ThemeRgba } from "../../theme/colorResolver.ts";
import type { OverviewLayout } from "./overviewGeometry.ts";
import { Viewport2DRenderer } from "./Viewport2DRenderer.ts";
import { Viewport2DOverview } from "./Viewport2DOverview.tsx";
import "./viewport2d.css";
import { isViewport2DDimension } from "../../protocol/layer1Messages.ts";
import { onEditorWindow, useEditorView } from "../../workbench/editorDocuments.ts";
import { message, t } from "../../workbench/locale.ts";
import { planVectorLabels } from "./vectorOverlay.ts";

interface Props {
  state: Viewport2DState;
  connected?: boolean;
  invalidations: Record<string, PendingViewport2DInvalidation>;
  consumeInvalidations: () => Record<string, PendingViewport2DInvalidation>;
  readInvalidations?: (sinceSeq: number) => {
    seq: number;
    invalidations: Record<string, PendingViewport2DInvalidation>;
  };
  server: string;
  sendViewport2DCommand: (command: Viewport2DCommand) => void;
}

const tools = [
  ["select", message("Select"), "arrow_selector_tool", message("Click or drag a box to select")],
  ["rect", message("Rectangle"), "rectangle", message("Drag to draw a rectangle")],
  ["ellipse", message("Ellipse"), "circle", message("Drag to draw an ellipse")],
  ["polygon", message("Polygon"), "pentagon", message("Click vertices, then Enter to finish")],
  ["polyline", message("Polyline"), "polyline", message("Click points, then Enter to finish")],
  ["points", message("Points"), "scatter_plot", message("Click or drag to place points")],
  ["vertexEdit", message("Edit vertices"), "format_shapes", message("Drag a vertex to move it")],
  ["brush", message("Brush"), "brush", message("Drag to draw a freehand stroke")],
  ["measure", message("Measure"), "straighten", message("Drag to measure a distance")],
] as const;

const drawingChoice = { role: "choice", group: "viewport2d.drawing" } as const;
const command = { role: "command" } as const;
const holeActionId = "viewport2d.drawHole";
type HoleTarget = Required<Pick<ActionContext, "view" | "item" | "scope">>;

// Depict the actual drawing primitives. Text editing and connected scatter
// symbols are ambiguous when picking vertices or individual points.
const outlines = {
  actual: "M5 13L9 10V22M6 22H12M14 14H16M14 19H16M19 13L23 10V22M20 22H26",
  scale: "M6 11V21H26V11M11 17V21M16 14V21M21 17V21",
};

function toolGlyph(mode: Viewport2DTool | "hole" | "actual" | "scale") {
  if (mode === "brush" || mode === "measure") return;
  if (mode !== "actual" && mode !== "scale") {
    const name = mode === "vertexEdit" ? "draw_vertices" : `draw_${mode}`;
    return () => <WorkbenchIcon name={name} size="md" />;
  }
  return () => (
    <svg
      class="rvis-viewport2d-tool-glyph" viewBox="0 0 32 32" aria-hidden="true"
      fill="none" stroke="currentColor" stroke-width="1.35"
    >
      <path d={outlines[mode]} />
    </svg>
  );
}

const pathTool = (tool: Viewport2DTool) =>
  tool === "polygon" || tool === "polyline";

function perpendicularDistance(p: Point2D, a: Point2D, b: Point2D): number {
  const dx = b.x - a.x, dy = b.y - a.y;
  const len = Math.hypot(dx, dy);
  if (!(len > 0)) return Math.hypot(p.x - a.x, p.y - a.y);
  return Math.abs(dy * p.x - dx * p.y + b.x * a.y - b.y * a.x) / len;
}

function simplifyPolyline(points: Point2D[], tolerance: number): Point2D[] {
  if (points.length <= 3 || !(tolerance > 0)) return points;
  const keep = new Uint8Array(points.length);
  keep[0] = 1;
  keep[points.length - 1] = 1;
  const stack: number[] = [0, points.length - 1];
  while (stack.length > 0) {
    const end = stack.pop()!;
    const start = stack.pop()!;
    let maxDist = 0;
    let split = start;
    const first = points[start];
    const last = points[end];
    for (let i = start + 1; i < end; i++) {
      const dist = perpendicularDistance(points[i], first, last);
      if (dist > maxDist) {
        maxDist = dist;
        split = i;
      }
    }
    if (maxDist > tolerance) {
      keep[split] = 1;
      if (split - start > 1) stack.push(start, split);
      if (end - split > 1) stack.push(split, end);
    }
  }
  const result: Point2D[] = [];
  for (let i = 0; i < points.length; i++) {
    if (keep[i]) result.push(points[i]);
  }
  return result;
}
const geometry = (
  kind: Viewport2DGeometry["kind"],
  points: Point2D[],
): Viewport2DGeometry => ({ kind, points, holes: [], label: "" });
const zoomFormat = new Intl.NumberFormat("en-US", {
  style: "percent",
  useGrouping: false,
  maximumSignificantDigits: 3,
  maximumFractionDigits: 0,
  roundingPriority: "morePrecision",
  roundingMode: "halfEven",
});
const sameCamera = (a: Viewport2DCamera, b: Viewport2DCamera) =>
  a.centerX === b.centerX &&
  a.centerY === b.centerY &&
  a.zoom === b.zoom &&
  a.rotationDeg === b.rotationDeg &&
  a.planeZ === b.planeZ &&
  a.planeT === b.planeT;

export function Viewport2DView(props: Props) {
  let canvas!: HTMLCanvasElement;
  let renderer: Viewport2DRenderer | undefined;
  let frame = 0;
  let parked = false;
  let surfaceWindow: Window | undefined;
  let uiZoom = 1;
  let backdrop: ThemeRgba | null = null;
  let reportViewId: string | undefined;
  let reportedWidth = 0, reportedHeight = 0;
  const empty = createMemo(() => !!props.state.emptyMessage);
  const readOnly = createMemo(() => !!props.state.readOnly);
  const canUse = (mode: Viewport2DTool) => !readOnly() || mode === "select" || mode === "measure";
  const [mounted, setMounted] = createSignal(false);
  const [lost, setLost] = createSignal(false);
  const [failure, setFailure] = createSignal<unknown>();
  const [tileError, setTileError] = createSignal(false);
  const [imageStatus, setImageStatus] = createSignal<"loading" | "preview">();
  const [panningState, setPanningState] = createSignal(false);
  const [spaceState, setSpaceState] = createSignal(false);
  const [vertexHover, setVertexHover] = createSignal(false);
  const loading = () => imageStatus() === "loading";
  const status = createMemo(() => {
    if (lost()) return t("Restoring WebGL2 context…");
    const error = failure();
    if (error instanceof Error && error.name === "Error") return t("Error: {message}", { message: t(error.message) });
    if (error !== undefined) return String(error);
    return loading() ? t("Loading image…") : "";
  });
  const [camera, setCamera] = createSignal(props.state.camera);
  const magnification = createMemo(() => camera().zoom);
  const [pixelRatio, setPixelRatio] = createSignal(1);
  const [labelLine, setLabelLine] = createSignal(0);
  const [labelFrame, setLabelFrame] = createSignal<Viewport2DState>();
  const hasLabels = createMemo(() => props.state.vectors.some((item) => item.labelAnchor && item.label));
  const [detachedCamera, setDetachedCamera] = createSignal(false);
  const [tool, setTool] = createSignal(props.state.activeTool);
  const editor = useContext(EditorToolbarHost);
  const view = useEditorView();
  const holeAction = createMemo(() => {
    if (!editor) return;
    const action = editor.store.describeAction(holeActionId, { view: editor.view });
    if (action?.status.visible && action.definition.placements.some(({ surface }) => surface === "editor.title")) {
      return action.status;
    }
  });
  const ownsHole = createMemo(() => !!holeAction() && !empty() && editor?.active() && view.active());
  const [hole, setHole] = createSignal<HoleTarget>();
  const armed = createMemo(() => !!hole() && !!holeAction()?.checked);
  const gestureTool = createMemo(() => armed() ? "polygon" : tool());
  let acknowledged = false;
  const [preview, setPreview] = createSignal<Viewport2DGeometry>();
  const [measurement, setMeasurement] = createSignal("");
  const [overview, setOverview] = createSignal<OverviewLayout>();
  const [showScale, setShowScale] = createSignal<boolean>();
  const [showOverview, setShowOverview] = createSignal(true);
  const physical = createMemo(() => viewportScale(props.state), undefined, {
    equals: (a, b) => a.unit === b.unit && a.x === b.x && a.y === b.y,
  });
  const scaleVisible = createMemo(() => showScale() ?? physical().unit !== "px");
  const [marquee, setMarquee] = createSignal<
    { start: Point2D; end: Point2D }
  >();
  const [size, setSize] = createSignal({ width: 0, height: 0 });
  const navigatorVisible = createMemo(() =>
    showOverview() && (!editor || editor.active()) && view.active() && !preview() && !marquee()
  );
  const baseLayer = createMemo(() => props.state.layers.find((layer) =>
    layer.visible && layer.kind !== "vector" && positive(layer.pixelSize)
  ));
  const fitLayer = createMemo(() => {
    const id = props.state.fitLayerId;
    if (!id || empty() || detachedCamera()) return;
    return props.state.layers.find((layer) => layer.id === id);
  });
  let press: {
    id: number;
    start: Point2D;
    last: Point2D;
    lastSample: Point2D;
    button: number;
    camera: Viewport2DCamera;
    moved: boolean;
    pan: boolean;
    additive: boolean;
    vertexEdit?: { itemId: string; ring: number; index: number };
  } | undefined;
  let path: Point2D[] = [];
  let space = false;
  let suppressContextMenu = false;
  let lastWasPan = false;
  let lastViewId = props.state.viewId;
  let lastCameraEpoch = props.state.cameraEpoch;
  let lastFitId = fitLayer()?.id;
  let fitPaused = false;
  let lastRemoteCamera = props.state.camera;
  let sentCameras: Viewport2DCamera[] = [];
  let lastLocalCameraMs = 0;
  let invalidationSeq = 0;
  let cameraCommitFrame = 0;
  let pendingCommitCamera: Viewport2DCamera | undefined;
  let overviewDragging = false;
  const activePointers = new Map<number, Point2D>();
  let pinchActive = false;

  function recordSentCamera(next: Viewport2DCamera) {
    // Ignore in-flight fit snapshots until the host acknowledges manual mode.
    fitPaused = !!fitLayer();
    lastLocalCameraMs = Date.now();
    sentCameras.push(next);
    if (sentCameras.length > 64) sentCameras.shift();
  }

  const frameState = createMemo(() => {
    const state = props.state;
    const localCamera = camera(), activeTool = gestureTool();
    return localCamera === state.camera && activeTool === state.activeTool
      ? state
      : { ...state, camera: localCamera, activeTool };
  });

  function wake() {
    if (frame || parked || !surfaceWindow || (!renderer && reportViewId === undefined && !fitLayer())) return;
    frame = surfaceWindow.requestAnimationFrame(draw);
  }

  function updateSize(rect: DOMRectReadOnly) {
    const previous = size();
    const hidden = !rect.width || !rect.height;
    if (parked === hidden && previous.width === rect.width && previous.height === rect.height) return false;
    parked = hidden;
    setSize(rect);
    return true;
  }

  function draw() {
    updateSize(canvas.getBoundingClientRect());
    paint();
  }

  function suspendRenderer() {
    setLabelFrame(undefined);
    setImageStatus(undefined);
    setTileError(false);
    renderer?.suspend();
  }

  function disposeRenderer() {
    setLabelFrame(undefined);
    setImageStatus(undefined);
    setTileError(false);
    setOverview(undefined);
    renderer?.dispose();
    renderer = undefined;
  }

  function paint() {
    frame = 0;
    const rect = size();
    if (reportViewId !== undefined) {
      const width = Math.round(rect.width), height = Math.round(rect.height);
      if (
        (width !== reportedWidth || height !== reportedHeight) &&
        isViewport2DDimension(width) && isViewport2DDimension(height)
      ) {
        reportedWidth = width;
        reportedHeight = height;
        props.sendViewport2DCommand({ viewId: reportViewId, command: "resize", width, height });
      }
    }
    if (!renderer) return;
    const dpr = surfaceWindow?.devicePixelRatio || 1;
    setPixelRatio(dpr);
    const width = Math.round(rect.width * dpr), height = Math.round(rect.height * dpr);
    if (!width || !height) return suspendRenderer();
    if (canvas.width !== width) canvas.width = width;
    if (canvas.height !== height) canvas.height = height;
    try {
      // The primary pane owns the queue. Its sibling reads non-destructively via the cursor.
      let changes: Record<string, PendingViewport2DInvalidation>;
      if (view.secondary && props.readInvalidations) {
        const next = props.readInvalidations(invalidationSeq);
        invalidationSeq = next.seq;
        changes = next.invalidations;
      } else {
        changes = view.secondary ? props.invalidations : props.consumeInvalidations();
      }
      const state = frameState();
      setOverview(renderer.render(state, changes, width, height, dpr, uiZoom, backdrop, preview(), navigatorVisible()));
      setLabelFrame(hasLabels() ? state : undefined);
      setImageStatus(renderer.loading ? "loading" : renderer.refining ? "preview" : undefined);
      setTileError(renderer.hasFailedTiles);
    } catch (error) {
      disposeRenderer();
      setFailure(() => error);
    }
  }

  const remoteCamera = createMemo(() => props.state.camera);
  const remoteTool = createMemo(() => props.state.activeTool);
  createEffect(() => {
    physical();
    if (untrack(tool) === "measure") resetToolGesture();
  });
  createEffect(() => {
    const viewId = props.state.viewId;
    const cameraEpoch = props.state.cameraEpoch;
    props.state.revision;
    const next = remoteCamera();
    const layer = fitLayer();
    if (view.secondary && detachedCamera()) {
      if (viewId === lastViewId) return;
      setDetachedCamera(false);
    }
    // A host override can equal an earlier optimistic zoom or arrive before pointer-up.
    if (viewId !== lastViewId || cameraEpoch !== lastCameraEpoch || layer?.id !== lastFitId) {
      lastViewId = viewId;
      lastCameraEpoch = cameraEpoch;
      lastFitId = layer?.id;
      lastRemoteCamera = next;
      fitPaused = false;
      sentCameras = [];
      lastLocalCameraMs = 0;
      cancel(true);
      if (!layer) {
        setCamera(next);
        return;
      }
    }
    if (layer) {
      if (fitPaused) return;
      const { width, height } = size();
      if (press?.pan || !width || !height) return;
      const fitted = fitBounds(next, {
        minX: 0, minY: 0,
        maxX: layer.width * layer.pixelSize,
        maxY: layer.height * layer.pixelSize,
      }, width, height);
      if (!sameCamera(fitted, untrack(camera))) setCamera(fitted);
      return;
    }
    if (press?.pan || pinchActive || overviewDragging) return;
    if (sameCamera(next, untrack(camera))) {
      lastRemoteCamera = next;
      sentCameras = [];
      return;
    }
    if (sentCameras.some((c) => sameCamera(c, next))) return;
    if (
      sameCamera(next, lastRemoteCamera) &&
      Date.now() - lastLocalCameraMs < 300
    ) return;
    lastRemoteCamera = next;
    sentCameras = [];
    setCamera(next);
  });
  createEffect(() => {
    const requested = canUse(remoteTool()) ? remoteTool() : "select";
    if (empty()) {
      space = false;
      cancel(true);
      return;
    }
    untrack(() => {
      if (requested !== tool()) chooseTool(requested, false);
    });
  });
  createEffect(() => {
    const server = props.server;
    if (!mounted() || lost() || empty()) return;
    try {
      renderer = new Viewport2DRenderer(
        canvas,
        new TileHttpSource(server || location.origin),
        wake,
      );
      setFailure(undefined);
      wake();
    } catch (error) {
      setFailure(() => error);
    }
    onCleanup(disposeRenderer);
  });
  createEffect(() => {
    const state = frameState();
    const requested = !view.secondary && state.reportSize && props.connected !== false ? state.viewId : undefined;
    if (requested !== reportViewId) {
      reportViewId = requested;
      reportedWidth = reportedHeight = 0;
    }
    props.invalidations;
    preview();
    navigatorVisible();
    wake();
  });
  onMount(() => {
    onCleanup(onEditorWindow(canvas, (view) => {
      surfaceWindow = view;
      // The first frame in a new window can precede its first size notification.
      parked = false;
      setMounted(true);
      const resize = new view.ResizeObserver(([entry]) => {
        // ResizeObserver runs after rAF. Let the fit effect settle, then fold
        // its queued frame into this paint so the overview and bitmap agree.
        if (!updateSize(entry.contentRect)) return;
        if (frame) view.cancelAnimationFrame(frame);
        paint();
      });
      resize.observe(canvas);
      // Appearance can change without resizing the editor. Detached windows
      // inherit their own copy of the root workbench and theme tokens.
      const root = view.document.documentElement;
      const updateAppearance = () => {
        uiZoom = Number(root.style.getPropertyValue("--workbench-zoom")) || 1;
        backdrop = parseThemeColor(root.style.getPropertyValue("--vscode-editor-background").trim());
        setLabelLine(Number.parseFloat(view.getComputedStyle(canvas).lineHeight));
        wake();
      };
      const appearance = new view.MutationObserver(updateAppearance);
      appearance.observe(root, { attributes: true, attributeFilter: ["style"] });
      view.addEventListener("resize", wake);
      updateAppearance();
      return () => {
        appearance.disconnect();
        resize.disconnect();
        view.removeEventListener("resize", wake);
        view.cancelAnimationFrame(frame);
        frame = 0;
        flushCameraCommit();
        surfaceWindow = undefined;
        if (!canvas.isConnected) suspendRenderer();
      };
    }));
    const onLost = (event: Event) => {
      event.preventDefault();
      setLost(true);
    };
    const onRestored = () => setLost(false);
    canvas.addEventListener("webglcontextlost", onLost);
    canvas.addEventListener("webglcontextrestored", onRestored);
    onCleanup(() => {
      overviewDragging = false;
      canvas.removeEventListener("webglcontextlost", onLost);
      canvas.removeEventListener("webglcontextrestored", onRestored);
    });
  });

  const scale = createMemo(() => scaleVisible()
    ? physical().ruler(size().width, magnification(), camera().rotationDeg, pixelRatio()) : undefined);
  const calibration = createMemo(() => {
    const spacing = physical().unit === "px" ? t("Calibration unknown") : physical().pixelSize(baseLayer()?.pixelSize ?? 1);
    const caption = props.state.sourceScaleCaption;
    return caption ? `${caption} · ${spacing}` : spacing;
  });

  function send(command: Omit<Viewport2DCommand, "viewId">) {
    if (command.geometry && (fitLayer() || view.secondary)) command.camera = camera();
    if (command.command === "setCamera" && props.state.cameraEpoch !== undefined) command.cameraEpoch = props.state.cameraEpoch;
    props.sendViewport2DCommand({ ...command, viewId: props.state.viewId });
  }

  function flushCameraCommit() {
    if (cameraCommitFrame && surfaceWindow) {
      surfaceWindow.cancelAnimationFrame(cameraCommitFrame);
    }
    cameraCommitFrame = 0;
    const queued = pendingCommitCamera;
    pendingCommitCamera = undefined;
    if (queued && !view.secondary) {
      recordSentCamera(queued);
      send({ command: "setCamera", camera: queued });
    }
  }

  function commitCamera(next: Viewport2DCamera, immediate = false) {
    if (view.secondary) {
      setDetachedCamera(true);
      return;
    }
    if (immediate || !surfaceWindow) {
      if (cameraCommitFrame) surfaceWindow?.cancelAnimationFrame(cameraCommitFrame);
      cameraCommitFrame = 0;
      pendingCommitCamera = undefined;
      recordSentCamera(next);
      send({ command: "setCamera", camera: next });
      return;
    }
    if (!cameraCommitFrame) {
      recordSentCamera(next);
      send({ command: "setCamera", camera: next });
      cameraCommitFrame = surfaceWindow.requestAnimationFrame(() => {
        cameraCommitFrame = 0;
        const queued = pendingCommitCamera;
        pendingCommitCamera = undefined;
        if (queued && !view.secondary) {
          recordSentCamera(queued);
          send({ command: "setCamera", camera: queued });
        }
      });
    } else {
      pendingCommitCamera = next;
    }
  }

  function changeCamera(next: Viewport2DCamera, report = true, immediate = true) {
    if (sameCamera(camera(), next)) return;
    setCamera(next);
    if (report) commitCamera(next, immediate);
  }

  function at(event: MouseEvent): Point2D {
    const rect = canvas.getBoundingClientRect();
    return { x: event.clientX - rect.left, y: event.clientY - rect.top };
  }

  function world(point: Point2D) {
    const rect = canvas.getBoundingClientRect();
    return viewToWorld(camera(), point, rect.width, rect.height);
  }

  function zoom(point: Point2D, factor: number, immediate = true) {
    const { width, height } = canvas.getBoundingClientRect();
    changeCamera(zoomAt(camera(), point, width, height, factor), true, immediate);
  }

  function clearDraft() {
    path = [];
    setPreview(undefined);
    setMeasurement("");
    setMarquee(undefined);
  }

  function cancelPress(discardCamera = false, clearTouchPointers = true) {
    const gesture = press;
    press = undefined;
    const wasPinch = pinchActive;
    if (clearTouchPointers) {
      for (const pointerId of activePointers.keys()) {
        if (canvas.hasPointerCapture(pointerId)) canvas.releasePointerCapture(pointerId);
      }
      activePointers.clear();
      pinchActive = false;
    }
    setPanningState(pinchActive);
    setVertexHover(false);
    if (
      gesture && (clearTouchPointers || !activePointers.has(gesture.id)) &&
      canvas.hasPointerCapture(gesture.id)
    ) {
      canvas.releasePointerCapture(gesture.id);
    }
    if (discardCamera) {
      if (cameraCommitFrame && surfaceWindow) surfaceWindow.cancelAnimationFrame(cameraCommitFrame);
      cameraCommitFrame = 0;
      pendingCommitCamera = undefined;
    }
    if (wasPinch && clearTouchPointers && !discardCamera) {
      flushCameraCommit();
    }
    if (gesture?.pan) {
      if (!discardCamera && clearTouchPointers) {
        const next = camera();
        if (!sameCamera(gesture.camera, next)) commitCamera(next, true);
      }
      return;
    }
    clearDraft();
  }

  function cancel(discardCamera = false) {
    overviewDragging = false;
    cancelPress(discardCamera, true);
  }

  function resetToolGesture() {
    // A host tool or calibration change invalidates drawing, not a camera drag.
    if (press?.pan) clearDraft();
    else if (press) cancel();
    else clearDraft();
  }

  function selectedArea() {
    if (empty() || readOnly() || props.connected === false) return;
    let selected: Viewport2DVectorItem | undefined;
    for (const item of props.state.vectors) {
      if (!item.selected) continue;
      if (selected || !item.hitTestable) return;
      const layer = props.state.layers.find((entry) => entry.id === item.layerId);
      if (layer && (!layer.visible || layer.opacity <= 0)) return;
      const kind = item.geometry.kind;
      if (kind !== "polygon" && kind !== "rect" && kind !== "ellipse") return;
      selected = item;
    }
    return selected?.id;
  }

  function currentTarget(target: HoleTarget) {
    return target.view === props.state.viewId && target.scope === String(props.state.revision) &&
      target.item === selectedArea();
  }

  function prepareHole(context: ActionContext) {
    const view = props.state.viewId;
    if (context.view && context.view !== view && context.view !== editor?.view) return context;
    const item = selectedArea();
    const scope = String(props.state.revision);
    if (!item || (context.item && context.item !== item) || (context.scope && context.scope !== scope)) return;
    const target = { ...context, view, item, scope };
    cancel();
    acknowledged = false;
    setHole(hole() || holeAction()?.checked ? undefined : target);
    canvas.focus({ preventScroll: true });
    return target;
  }

  function stopHole(restore = false) {
    if (!hole()) return;
    setHole(undefined);
    cancel();
    if (restore) send({ command: "setTool", tool: tool() });
  }

  // Checked state can arrive from a different browser. Require this editor's
  // explicit activation and the original target before accepting any vertices.
  createEffect(() => {
    if (!editor || !ownsHole()) return;
    onCleanup(editor.store.bindEditorActionTarget(holeActionId, prepareHole));
    onCleanup(() => {
      const target = hole();
      if (target) stopHole(currentTarget(target));
    });
  });
  createEffect(() => {
    const target = hole();
    if (!target) return;
    const status = holeAction();
    if (!status?.enabled || !currentTarget(target) || (acknowledged && !status.checked)) stopHole();
    else if (status.checked) acknowledged = true;
  });

  function chooseTool(next: Viewport2DTool, report = true) {
    if (empty() || !canUse(next)) return;
    resetToolGesture();
    setHole(undefined);
    setTool(next);
    if (report) send({ command: "setTool", tool: next });
  }

  function finishPath() {
    const mode = gestureTool();
    if (mode !== "polygon" && mode !== "polyline") return;
    if (path.length < (mode === "polygon" ? 3 : 2)) return;
    const target = hole();
    if (target) {
      if (armed() && currentTarget(target)) {
        send({ command: "addHole", itemId: target.item, tool: "polygon", geometry: geometry("polygon", path) });
      }
      stopHole();
      return;
    }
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
        gestureTool() === "polygon" && points.length >= 3 ? "polygon" : "polyline",
        points,
      ),
    );
  }

  const layersById = createMemo(() =>
    new Map(props.state.layers.map((layer) => [layer.id, layer]))
  );
  const isVectorVisible = (
    item: Viewport2DVectorItem,
    layers: Map<string, Viewport2DLayerSpec>,
  ) => {
    const layer = layers.get(item.layerId);
    return item.hitTestable && (!layer || (layer.visible && layer.opacity > 0));
  };

  function findNearestVertex(atWorld: Point2D) {
    const layers = layersById();
    let bestDistance = 8;
    let picked:
      | { item: Viewport2DVectorItem; ring: number; index: number }
      | undefined;
    for (const item of props.state.vectors) {
      if (!isVectorVisible(item, layers) || item.editable === false) continue;
      if (item.geometry.kind === "rect" || item.geometry.kind === "ellipse") {
        continue;
      }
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
    return picked;
  }

  function beginVertexEdit(atWorld: Point2D) {
    const picked = findNearestVertex(atWorld);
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

  function findNearestEdge(atWorld: Point2D) {
    const layers = layersById();
    let bestDistance = 10;
    let picked:
      | { item: Viewport2DVectorItem; ring: number; index: number; point: Point2D }
      | undefined;
    for (const item of props.state.vectors) {
      if (!isVectorVisible(item, layers) || item.editable === false) continue;
      if (item.geometry.kind === "rect" || item.geometry.kind === "ellipse" ||
          item.geometry.kind === "point" || item.geometry.kind === "points") {
        continue;
      }
      const closed = item.geometry.kind === "polygon";
      const checkRing = (ringPoints: readonly Point2D[], ringIndex: number) => {
        const segCount = closed || ringIndex > 0 ? ringPoints.length : Math.max(0, ringPoints.length - 1);
        for (let i = 0; i < segCount; i++) {
          const a = ringPoints[i];
          const b = ringPoints[(i + 1) % ringPoints.length];
          const dx = b.x - a.x, dy = b.y - a.y;
          const len2 = dx * dx + dy * dy;
          const t = len2 > 0 ? Math.max(0, Math.min(1, ((atWorld.x - a.x) * dx + (atWorld.y - a.y) * dy) / len2)) : 0;
          const proj = { x: a.x + t * dx, y: a.y + t * dy };
          const dist = Math.hypot(atWorld.x - proj.x, atWorld.y - proj.y) * camera().zoom;
          if (dist < bestDistance) {
            bestDistance = dist;
            picked = { item, ring: ringIndex, index: i + 1, point: proj };
          }
        }
      };
      checkRing(item.geometry.points, 0);
      item.geometry.holes.forEach((hole, h) => checkRing(hole, h + 1));
    }
    return picked;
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
    const layers = layersById();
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
      const ring = geometryOutline(shape);
      if (pointInPolygon(point, ring, shape.holes)) return true;
      const tol = item.strokePx / 2 + 3;
      const hitClosed = (pts: readonly Point2D[]) =>
        pts.length >= 2 && (
          distanceToPolyline(point, pts) * camera().zoom <= tol ||
          distanceToPolyline(point, [pts[pts.length - 1], pts[0]]) * camera().zoom <= tol
        );
      return hitClosed(ring) || shape.holes.some(hitClosed);
    });
    send({
      command: additive ? "addSelection" : "select",
      itemId: item?.id,
      geometry: geometry("point", [point]),
    });
  }

  let lastCursorPoint: Point2D = { x: 0, y: 0 };

  function pointerDown(event: PointerEvent) {
    if (empty()) return;
    const point = at(event);
    lastCursorPoint = point;
    if (event.pointerType === "touch") {
      activePointers.set(event.pointerId, point);
      if (activePointers.size >= 2) {
        canvas.focus();
        canvas.setPointerCapture(event.pointerId);
        cancelPress(false, false);
        pinchActive = true;
        setPanningState(true);
        event.preventDefault();
        return;
      }
    }
    if (press || (event.button !== 0 && event.button !== 1 && event.button !== 2)) {
      return;
    }
    const panning = space || event.shiftKey || event.button === 1 ||
      event.button === 2;
    lastWasPan = panning;
    if (!panning && hole() && !armed()) return;
    if (event.button === 2) suppressContextMenu = false;
    canvas.focus();
    canvas.setPointerCapture(event.pointerId);
    press = {
      id: event.pointerId,
      start: point,
      last: point,
      lastSample: point,
      button: event.button,
      camera: camera(),
      moved: false,
      pan: panning,
      additive: event.ctrlKey || event.metaKey,
    };
    setPanningState(panning);
    if (!panning) {
      const mode = gestureTool();
      if (mode === "vertexEdit") {
        press.vertexEdit = beginVertexEdit(world(point));
      } else if (mode === "rect" || mode === "ellipse" || mode === "measure") {
        if (mode === "measure") setMeasurement("");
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
    lastCursorPoint = point;
    if (event.pointerType === "touch" && activePointers.has(event.pointerId)) {
      const entries = Array.from(activePointers.entries());
      if (entries.length >= 2) {
        const [first, second] = entries;
        const prevCentroid = { x: (first[1].x + second[1].x) / 2, y: (first[1].y + second[1].y) / 2 };
        const prevDist = Math.hypot(second[1].x - first[1].x, second[1].y - first[1].y);
        activePointers.set(event.pointerId, point);
        const updated = Array.from(activePointers.values());
        const nextCentroid = { x: (updated[0].x + updated[1].x) / 2, y: (updated[0].y + updated[1].y) / 2 };
        const nextDist = Math.hypot(updated[1].x - updated[0].x, updated[1].y - updated[0].y);
        const rect = canvas.getBoundingClientRect();
        let nextCam = pan(camera(), nextCentroid.x - prevCentroid.x, nextCentroid.y - prevCentroid.y);
        if (prevDist > 1 && nextDist > 1) {
          nextCam = zoomAt(nextCam, nextCentroid, rect.width, rect.height, nextDist / prevDist);
        }
        changeCamera(nextCam, true, false);
        return;
      }
      activePointers.set(event.pointerId, point);
      if (pinchActive) return;
    }
    if (press?.id !== event.pointerId) {
      if (pathTool(gestureTool())) showPath(world(point));
      if (!press && gestureTool() === "vertexEdit") {
        setVertexHover(!!findNearestVertex(world(point)));
      } else if (vertexHover()) {
        setVertexHover(false);
      }
      return;
    }
    if (Math.hypot(point.x - press.start.x, point.y - press.start.y) >= 4) {
      press.moved = true;
    }
    if (press.pan) {
      changeCamera(
        pan(camera(), point.x - press.last.x, point.y - press.last.y),
        false,
      );
    } else if (gestureTool() === "select") {
      setMarquee({ start: press.start, end: point });
    } else if (pathTool(gestureTool())) showPath(world(point));
    else {
      const draft = preview();
      const vertexEdit = press.vertexEdit;
      if (vertexEdit && draft) {
        const p = world(point);
        if (vertexEdit.ring === 0) {
          const points = draft.points.slice();
          points[vertexEdit.index] = p;
          setPreview({ ...draft, points });
        } else {
          const holeIndex = vertexEdit.ring - 1;
          const holes = draft.holes.map((hole, idx) => {
            if (idx !== holeIndex) return hole;
            const copy = hole.slice();
            copy[vertexEdit.index] = p;
            return copy;
          });
          setPreview({ ...draft, holes });
        }
      } else if (tool() === "measure" && draft) {
        const from = draft.points[0];
        const p = world(point);
        setPreview({
          ...draft,
          points: [from, p],
          label: physical().distance(p.x - from.x, p.y - from.y),
        });
      } else if (draft?.kind === "rect" || draft?.kind === "ellipse") {
        setPreview(geometry(draft.kind, [draft.points[0], world(point)]));
      } else if (
        (tool() === "points" || tool() === "brush") && draft &&
        Math.hypot(point.x - press.lastSample.x, point.y - press.lastSample.y) >= 2
      ) {
        draft.points.push(world(point));
        press.lastSample = point;
        wake();
      }
    }
    press.last = point;
  }

  function pointerUp(event: PointerEvent) {
    if (event.pointerType === "touch") {
      activePointers.delete(event.pointerId);
      if (pinchActive) {
        if (activePointers.size === 0) {
          pinchActive = false;
          setPanningState(false);
          flushCameraCommit();
        }
        return;
      }
    }
    if (press?.id !== event.pointerId) return;
    const gesture = press;
    pointerMove(event);
    press = undefined;
    setPanningState(false);
    const point = at(event);
    if (gesture.pan) {
      if (gesture.button === 2 && gesture.moved) suppressContextMenu = true;
      const next = camera();
      if (gesture.button === 2 && !gesture.moved) {
        setCamera(gesture.camera);
      } else if (!sameCamera(gesture.camera, next)) {
        commitCamera(next, true);
      }
    } else if (gestureTool() === "select") {
      select(gesture.start, point, gesture.additive);
    } else if (pathTool(gestureTool())) {
      const p = world(point);
      const lastPt = path[path.length - 1];
      const micro = lastPt && Math.hypot(p.x - lastPt.x, p.y - lastPt.y) * camera().zoom < 2;
      if (!path.length || (!samePoint(lastPt, p) && !micro)) path.push(p);
      showPath(p);
    } else {
      const draft = preview();
      if (draft) {
        const finalGeometry = tool() === "brush" && draft.points.length > 3
          ? { ...draft, points: simplifyPolyline(draft.points, 1.5 / camera().zoom) }
          : draft;
        if (tool() === "measure" && finalGeometry.label) {
          setMeasurement(finalGeometry.label);
        }
        if (gesture.vertexEdit) {
          send({
            command: "editGeometry",
            itemId: gesture.vertexEdit.itemId,
            tool: "vertexEdit",
            geometry: finalGeometry,
            stateRevision: props.state.revision,
          });
        } else if (!readOnly()) {
          send({ command: "createGeometry", tool: tool(), geometry: finalGeometry });
        }
      }
      setPreview(undefined);
    }
    setMarquee(undefined);
  }

  function zoomCenter(factor: number | "actual") {
    const { width, height } = canvas.getBoundingClientRect();
    if (factor === "actual") {
      factor = 1 /
        ((baseLayer()?.pixelSize ?? 1) * camera().zoom *
          (surfaceWindow?.devicePixelRatio || 1));
    }
    changeCamera(zoomAt(
      camera(),
      { x: width / 2, y: height / 2 },
      width,
      height,
      factor,
    ));
    canvas.focus({ preventScroll: true });
  }

  const deleteHoveredVertex = () => {
    const picked = findNearestVertex(world(lastCursorPoint));
    if (!picked) return false;
    const minPts = picked.item.geometry.kind === "polyline" && picked.ring === 0 ? 2 : 3;
    const ring = picked.ring === 0
      ? picked.item.geometry.points
      : picked.item.geometry.holes[picked.ring - 1];
    if (!ring || ring.length <= minPts) return false;
    const nextRing = ring.filter((_, i) => i !== picked.index);
    const nextGeom = picked.ring === 0
      ? { ...picked.item.geometry, points: nextRing }
      : {
        ...picked.item.geometry,
        holes: picked.item.geometry.holes.map((h, idx) => idx === picked.ring - 1 ? nextRing : h),
      };
    send({ command: "editGeometry", itemId: picked.item.id, tool: "vertexEdit", geometry: nextGeom, stateRevision: props.state.revision });
    return true;
  };

  function keyDown(event: KeyboardEvent) {
    if (empty()) return;
    if ((event.ctrlKey || event.metaKey) && event.key.toLowerCase() === "z" && !event.altKey) {
      if (pathTool(gestureTool()) && path.length) {
        path.pop();
        if (path.length) showPath(world(lastCursorPoint));
        else setPreview(undefined);
        event.preventDefault();
        event.stopPropagation();
        return;
      }
    }
    if (
      event.key !== "Escape" && (event.ctrlKey || event.metaKey || event.altKey)
    ) return;
    switch (event.key) {
      case " ":
        space = true;
        setSpaceState(true);
        break;
      case "Backspace":
        if (pathTool(gestureTool()) && path.length) {
          path.pop();
          if (path.length) showPath(world(lastCursorPoint));
          else setPreview(undefined);
          break;
        }
        if (gestureTool() === "vertexEdit" && !readOnly() && deleteHoveredVertex()) break;
        return;
      case "Delete":
        if (gestureTool() === "vertexEdit" && !readOnly() && deleteHoveredVertex()) break;
        return;
      case "i":
      case "I":
        if (gestureTool() === "vertexEdit" && !readOnly()) {
          const edge = findNearestEdge(world(lastCursorPoint));
          if (!edge) return;
          const ring = edge.ring === 0
            ? edge.item.geometry.points
            : edge.item.geometry.holes[edge.ring - 1];
          if (!ring) return;
          const nextRing = [...ring.slice(0, edge.index), edge.point, ...ring.slice(edge.index)];
          const nextGeom = edge.ring === 0
            ? { ...edge.item.geometry, points: nextRing }
            : {
              ...edge.item.geometry,
              holes: edge.item.geometry.holes.map((h, idx) => idx === edge.ring - 1 ? nextRing : h),
            };
          send({ command: "editGeometry", itemId: edge.item.id, tool: "vertexEdit", geometry: nextGeom, stateRevision: props.state.revision });
          break;
        }
        return;
      case "Escape":
        if (hole()) stopHole(true);
        else if (
          press || pinchActive || path.length > 0 ||
          preview() !== undefined || marquee() !== undefined || measurement() !== ""
        ) cancel();
        else return;
        break;
      case "Enter":
        finishPath();
        break;
      case "+":
      case "=":
        zoomCenter(1.25);
        break;
      case "-":
        zoomCenter(0.8);
        break;
      case "1":
        zoomCenter("actual");
        break;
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

  const drawingTools: EditorTool[] = tools.map(([mode, label, icon, hint]) => ({
    id: mode, icon,
    get label() { return t(label); },
    get hint() { return t(hint); },
    toolbar: drawingChoice,
    group: mode === "select" ? 0 : mode === "vertexEdit" ? 2 : mode === "measure" ? 3 : 1,
    primary: mode === "select" || mode === "rect",
    glyph: toolGlyph(mode),
    get checked() { return !armed() && tool() === mode; },
    get enabled() { return canUse(mode); },
    run() {
      chooseTool(mode);
      canvas.focus({ preventScroll: true });
    },
  }));
  const zoomTools: EditorTool[] = [
    { id: "out", get label() { return t("Zoom out"); }, toolbar: command, icon: "remove", shortcut: "-", run: () => zoomCenter(0.8) },
    { id: "actual", get label() { return t("Actual size"); }, toolbar: command, glyph: toolGlyph("actual"), shortcut: "1",
      run: () => zoomCenter("actual") },
    { id: "in", get label() { return t("Zoom in"); }, toolbar: command, icon: "add", shortcut: "+", ariaKeyShortcuts: "= Shift+=",
      run: () => zoomCenter(1.25) },
    {
      id: "scale",
      get label() { return t("Show scale bar"); },
      toolbar: { role: "toggle" },
      glyph: toolGlyph("scale"),
      get checked() { return scaleVisible(); },
      run: () => setShowScale(!scaleVisible()),
    },
    {
      id: "overview",
      get label() { return t("Show overview when zoomed"); },
      toolbar: { role: "toggle" },
      icon: "image",
      get checked() { return showOverview(); },
      run: () => setShowOverview(!showOverview()),
    },
  ];
  const holeGlyph = toolGlyph("hole");
  const defaultToolbar = { tools: drawingTools, overflow: zoomTools };
  const toolbar = createMemo(() => {
    if (!editor) return defaultToolbar;
    const views = editor.store.toolbarTools();
    if (!Object.hasOwn(views, editor.view)) return defaultToolbar;
    const remaining = new Map<string, EditorTool>();
    for (const item of drawingTools) remaining.set(item.id, item);
    for (const item of zoomTools) remaining.set(item.id, item);
    const tools: EditorTool[] = [];
    for (const id of views[editor.view]) {
      const item = remaining.get(id);
      if (!item) continue;
      tools.push(item);
      remaining.delete(id);
    }
    return { tools, overflow: [...remaining.values()] };
  });

  const surface = (
    <div class="rvis-viewport2d">
      <canvas
        ref={canvas}
        aria-label={t("2D viewport")}
        aria-description={t("Press 1 for actual size, plus or minus to zoom, or arrow keys to pan. Hold Space and drag to pan. Enter finishes a path. Escape cancels.")}
        aria-keyshortcuts="1 - = Shift+= ArrowLeft ArrowRight ArrowUp ArrowDown Space Enter Escape"
        data-tool={armed() ? "hole" : tool()}
        data-zoom={camera().zoom}
        data-panning={panningState() ? "true" : undefined}
        data-space={spaceState() ? "true" : undefined}
        data-vertex-hover={vertexHover() ? "true" : undefined}
        aria-hidden={empty() || undefined}
        aria-busy={loading() || undefined}
        tabIndex={empty() ? -1 : 0}
        onPointerDown={pointerDown}
        onPointerMove={pointerMove}
        onPointerUp={pointerUp}
        onPointerCancel={() => cancel(false)}
        onLostPointerCapture={(event) => {
          if (press?.id === event.pointerId) cancel();
          else if (activePointers.has(event.pointerId)) {
            activePointers.delete(event.pointerId);
            if (pinchActive && activePointers.size === 0) {
              pinchActive = false;
              setPanningState(false);
              flushCameraCommit();
            }
          }
        }}
        onDblClick={() => {
          if (!lastWasPan) finishPath();
        }}
        onContextMenu={(event) => {
          if (suppressContextMenu) {
            suppressContextMenu = false;
            event.preventDefault();
          }
        }}
        on:wheel={(event) => {
          if (empty()) return;
          event.preventDefault();
          const delta = event.deltaY * (event.deltaMode === 1
            ? 16
            : event.deltaMode === 2
            ? size().height
            : 1);
          const divisor = event.ctrlKey ? 100 : 300;
          zoom(
            at(event),
            Math.exp(-Math.max(-600, Math.min(600, delta)) / divisor),
            false,
          );
        }}
        onKeyDown={keyDown}
        onKeyUp={(event) => {
          if (event.key === " ") {
            space = false;
            setSpaceState(false);
          }
        }}
        onBlur={() => {
          space = false;
          setSpaceState(false);
          if (press || pinchActive) cancel();
        }}
      />
      <Show when={!empty()} fallback={
        <div class="rvis-viewport2d-status" role="status">{props.state.emptyMessage}</div>
      }>
        <Overlays />
      </Show>
    </div>
  );

  return (
    <div class="rvis-viewport2d-frame">
      <Show when={!empty()}>
        <EditorToolbar
          label={t("Drawing tools")}
          class="rvis-viewport2d-tools"
          caption={baseLayer()?.label}
          modified={props.state.modified}
          showActiveChoice
          scope={String(props.state.revision)}
          tools={toolbar().tools}
          overflow={toolbar().overflow}
          configureAction={(id, action) => {
            if (id !== holeActionId) return;
            action.toolbar = drawingChoice;
            action.primary = false;
            action.glyph = holeGlyph;
            action.checked = armed();
            action.hint = t("Click vertices inside the selected area, then Enter to add a hole. Escape cancels.");
          }}
        />
      </Show>
      {surface}
    </div>
  );

  function Overlays() {
    const labels = createMemo(() => {
      const state = labelFrame();
      if (!state) return [];
      // Project through the rounded framebuffer dimensions, just like the vector mesh.
      const dpr = pixelRatio(), { width, height } = size();
      return planVectorLabels(state, Math.round(width * dpr) / dpr, Math.round(height * dpr) / dpr, labelLine(), dpr);
    });
    const readoutsPaddingEnd = createMemo(() => {
      const ov = overview();
      const h = size().height;
      if (!ov || !h) return undefined;
      const { box } = ov;
      const bottomEdge = (box.offset + box.height + box.padding) / box.dpr;
      if (h - bottomEdge >= 72 * box.zoom) return undefined;
      return `${Math.ceil((box.width + box.offset + box.padding) / box.dpr)}px`;
    });
    return <>
      <Show when={labels().length}>
        <ul class="rvis-viewport2d-labels" aria-label={t("Visible vector labels")}>
          <Index each={labels()}>{(caption) => {
            const placement = () => {
              const { x, y, width, height, stroke: [r, g, b, a], opacity } = caption();
              return {
                left: `${x}px`, top: `${y}px`, "max-width": `${width}px`, height: `${height}px`,
                "--label-stroke": formatCssColor({ r, g, b, a: a / 255 * opacity }),
              };
            };
            return <li class="rvis-viewport2d-label" style={placement()}><span>{caption().label}</span></li>;
          }}</Index>
        </ul>
      </Show>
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
      <Viewport2DOverview
        overview={overview()}
        camera={camera()}
        changeCamera={changeCamera}
        onDraggingChange={(dragging) => {
          overviewDragging = dragging;
        }}
        canvas={canvas}
      />
      <div
        class="rvis-viewport2d-readouts"
        style={{ "padding-inline-end": readoutsPaddingEnd() }}
      >
        <Show when={size().width && size().height}>
          <div class="rvis-viewport2d-readout">
            <Show when={scale()}>
              {(bar) => (
                <div class="rvis-viewport2d-scale" role="group" aria-label={t("Horizontal scale")}>
                  <div class="rvis-viewport2d-scale-label"><span>{bar().label}</span></div>
                  <div
                    class="rvis-viewport2d-scale-bar"
                    style={{
                      width: `${bar().pixels}px`,
                      "--scale-pixel": `${1 / pixelRatio()}px`,
                      "--scale-coverage": `${bar().coverage * 100}%`,
                    }}
                  />
                </div>
              )}
            </Show>
            <div class="rvis-viewport2d-values">
              <div class="rvis-viewport2d-digital">
                <span>{t("Zoom")}</span>
                <span class="rvis-viewport2d-zoom" data-zoom={magnification()} role="status"
                  aria-label={t("Digital zoom")} aria-live="off">
                  {zoomFormat.format(magnification())}
                </span>
                <Show when={imageStatus() === "preview" && baseLayer()}>
                  <span class="rvis-viewport2d-preview">{t("Preview")}</span>
                </Show>
              </div>
              <div class="rvis-viewport2d-calibration"><span>{calibration()}</span></div>
            </div>
          </div>
        </Show>
        <Show when={tool() === "measure" && (preview()?.label || measurement())}>
          {(label) => (
            <div
              class="rvis-viewport2d-measure"
              role="status"
              aria-label={t("Measured distance")}
              aria-live={preview() ? "off" : "polite"}
            >
              {label()}
            </div>
          )}
        </Show>
      </div>
      <span role="status" classList={{ "rvis-viewport2d-status": !!status(), "rvis-viewport2d-loading": loading() }}>
        {status()}
      </span>
      <Show when={tileError() && !status()}>
        <div class="rvis-viewport2d-tile-error" role="status">{t("Some tiles failed to load")}</div>
      </Show>
    </>;
  }
}
