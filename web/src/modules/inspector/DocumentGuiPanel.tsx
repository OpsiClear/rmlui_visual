import {
  type Accessor,
  type Component,
  createEffect,
  createMemo,
  createSignal,
  createUniqueId,
  For,
  Match,
  onCleanup,
  onMount,
  Show,
  Switch,
  untrack,
} from "solid-js";
import { useViewer } from "../../session/ViewerContext.tsx";
import { useTheme } from "../../theme/ThemeProvider.tsx";
import { GuiChannelList, GuiFilePicker, type GuiFilePickerHandler, GuiRangeSlider, GuiScatter } from "./GuiDataControls.tsx";
import { projectDocumentGuiTree, type ProjectedGuiNode } from "../scene/documentGuiProjection.ts";
import { parseDocumentColor } from "../scene/documentValues.ts";
import type { BlobCache } from "../../protocol/blobCache.ts";
import type {
  DocumentBlobValueJson,
  DocumentValueJson,
} from "../../protocol/layer1Messages.ts";
import {
  buildGuiButtonClickInvoke,
  type DecodedPlotSeries,
  type DecodedRgbaImage,
  decodePlotSeries,
  filterGuiRootIds,
  indexGuiNodes,
  parseDropdownOptions,
  rgbaFromImageBlob,
} from "./documentGuiModel.ts";
import { WorkbenchIcon, IconLabel } from "../../icons/WorkbenchIcon.tsx";
import { PropertyInput, PropertySlider, watchPropertyVector } from "./PropertyPanelView.tsx";
import { InspectorChoice } from "../scene/CollectionInspector.tsx";
import { t } from "../../workbench/locale.ts";

export {
  buildGuiButtonClickInvoke,
  type DecodedPlotSeries,
  type DecodedRgbaImage,
  decodePlotSeries,
  filterGuiRootIds,
  indexGuiNodes,
  parseDropdownOptions,
  rgbaFromImageBlob,
};

function readBool(v: DocumentValueJson | undefined, fallback: boolean): boolean {
  return typeof v === "boolean" ? v : fallback;
}

function readNum(v: DocumentValueJson | undefined, fallback: number): number {
  if (typeof v === "number" && Number.isFinite(v)) return v;
  if (
    typeof v === "object" &&
    v !== null &&
    "$type" in v &&
    v.$type === "int" &&
    typeof v.value === "number" &&
    Number.isFinite(v.value)
  ) {
    return v.value;
  }
  return fallback;
}

function readStr(v: DocumentValueJson | undefined, fallback = ""): string {
  return typeof v === "string" ? v : fallback;
}

function readVec3(v: DocumentValueJson | undefined): [number, number, number] {
  if (Array.isArray(v) && v.length >= 3) {
    return [
      Number(v[0]) || 0,
      Number(v[1]) || 0,
      Number(v[2]) || 0,
    ];
  }
  if (
    typeof v === "object" &&
    v !== null &&
    "$type" in v &&
    v.$type === "vec3" &&
    Array.isArray(v.value)
  ) {
    return [
      Number(v.value[0]) || 0,
      Number(v.value[1]) || 0,
      Number(v.value[2]) || 0,
    ];
  }
  return [0, 0, 0];
}

function asBlob(v: DocumentValueJson | undefined): DocumentBlobValueJson | null {
  if (
    typeof v === "object" &&
    v !== null &&
    "$type" in v &&
    v.$type === "blob" &&
    typeof v.hash === "string"
  ) {
    return v;
  }
  return null;
}

function readCssColor(
  styles: CSSStyleDeclaration | null,
  varName: string,
  fallback: string,
): string {
  const value = styles?.getPropertyValue(varName).trim();
  return value || fallback;
}

const CHART_COLOR_VARS = [
  "--vscode-charts-blue",
  "--vscode-charts-orange",
  "--vscode-charts-green",
  "--vscode-charts-purple",
  "--vscode-charts-red",
] as const;

const themeDocObservers = new WeakMap<
  Document,
  { observer: MutationObserver; listeners: Set<() => void> }
>();

function watchDocumentThemeAttributes(doc: Document, cb: () => void): () => void {
  if (typeof MutationObserver === "undefined" || !doc.documentElement) return () => {};
  let entry = themeDocObservers.get(doc);
  if (!entry) {
    const listeners = new Set<() => void>();
    const observer = new MutationObserver(() => {
      for (const fn of [...listeners]) {
        if (listeners.has(fn)) fn();
      }
    });
    observer.observe(doc.documentElement, {
      attributes: true,
      attributeFilter: ["style", "class"],
    });
    entry = { observer, listeners };
    themeDocObservers.set(doc, entry);
  }
  entry.listeners.add(cb);
  return () => {
    const current = themeDocObservers.get(doc);
    if (!current) return;
    current.listeners.delete(cb);
    if (!current.listeners.size) {
      current.observer.disconnect();
      themeDocObservers.delete(doc);
    }
  };
}

const PLOT_CANVAS_WIDTH = 260;

const GuiPlotView: Component<{
  node: ProjectedGuiNode;
  blobCache: BlobCache | null;
}> = (props) => {
  let canvasRef: HTMLCanvasElement | undefined;
  let theme: ReturnType<typeof useTheme> | null = null;
  try {
    theme = useTheme();
  } catch {
    theme = null;
  }
  const [failed, setFailed] = createSignal(false);
  const [plotData, setPlotData] = createSignal<DecodedPlotSeries | null>(null);
  const [canvasWidth, setCanvasWidth] = createSignal(PLOT_CANVAS_WIDTH);
  const [deviceDpr, setDeviceDpr] = createSignal(Math.max(1, globalThis.devicePixelRatio || 1));
  const [themeRevision, setThemeRevision] = createSignal(0);
  let requestSeq = 0;

  onMount(() => {
    const canvas = canvasRef;
    if (!canvas) return;
    const view = canvas.ownerDocument.defaultView ?? globalThis;
    const syncWidth = () => {
      if (canvas.clientWidth > 0) {
        setCanvasWidth(Math.max(120, Math.round(canvas.clientWidth)));
      }
    };
    syncWidth();
    let resizeObserver: ResizeObserver | undefined;
    if (typeof ResizeObserver !== "undefined") {
      resizeObserver = new ResizeObserver(syncWidth);
      resizeObserver.observe(canvas);
    }

    let stopDprMedia: (() => void) | undefined;
    const syncDpr = () => {
      stopDprMedia?.();
      const dpr = Math.max(1, view.devicePixelRatio || 1);
      setDeviceDpr(dpr);
      const media = view.matchMedia?.(`(resolution: ${dpr}dppx)`);
      if (media) {
        media.addEventListener("change", syncDpr, { once: true });
        stopDprMedia = () => media.removeEventListener("change", syncDpr);
      } else {
        stopDprMedia = undefined;
      }
    };
    syncDpr();

    const bumpTheme = () => setThemeRevision((r) => r + 1);
    const forcedMedia = view.matchMedia?.("(forced-colors: active)");
    forcedMedia?.addEventListener("change", bumpTheme);

    const stopThemeObserver = watchDocumentThemeAttributes(canvas.ownerDocument, bumpTheme);

    onCleanup(() => {
      requestSeq++;
      resizeObserver?.disconnect();
      stopDprMedia?.();
      forcedMedia?.removeEventListener("change", bumpTheme);
      stopThemeObserver();
    });
  });

  const plotKey = createMemo(() => {
    const xBlob = asBlob(props.node.properties.x);
    const yBlob = asBlob(props.node.properties.y);
    if (!xBlob || !yBlob || !props.blobCache) return "";
    const labelsRaw = readStr(props.node.properties.series_labels);
    return `${xBlob.hash}:${xBlob.dtype}|${yBlob.hash}:${yBlob.dtype}:${yBlob.shape.join(",")}|${labelsRaw}`;
  });
  let loadedPlotKey = "";
  let loadedPlotCache: BlobCache | null = null;

  createEffect(() => {
    const key = plotKey();
    const cache = props.blobCache;

    if (!key || !cache) {
      loadedPlotKey = "";
      loadedPlotCache = null;
      requestSeq++;
      setPlotData(null);
      setFailed(false);
      return;
    }
    if (key === loadedPlotKey && cache === loadedPlotCache) return;
    loadedPlotKey = key;
    loadedPlotCache = cache;
    const xBlob = asBlob(props.node.properties.x);
    const yBlob = asBlob(props.node.properties.y);
    const labelsRaw = readStr(props.node.properties.series_labels);
    if (!xBlob || !yBlob) return;

    const seq = ++requestSeq;
    void Promise.all([cache.getTypedArray(xBlob), cache.getTypedArray(yBlob)])
      .then(([xArr, yArr]) => {
        if (seq !== requestSeq) return;
        const decoded = decodePlotSeries(
          xArr as ArrayLike<number>,
          yArr as ArrayLike<number>,
          yBlob.shape,
          labelsRaw,
        );
        setPlotData(decoded);
        setFailed(false);
      })
      .catch(() => {
        if (seq !== requestSeq) return;
        loadedPlotKey = "";
        loadedPlotCache = null;
        setPlotData(null);
        setFailed(true);
      });
  });

  const height = createMemo(() => Math.max(80, Math.round(readNum(props.node.properties.height, 180))));

  createEffect(() => {
    const data = plotData();
    const cssWidth = canvasWidth();
    const dpr = deviceDpr();
    theme?.resolvedMode();
    theme?.themeName();
    theme?.colorCustomizations();
    themeRevision();
    const plotHeight = height();
    const canvas = canvasRef;
    if (!canvas) return;

    const targetW = Math.round(cssWidth * dpr);
    const targetH = Math.round(plotHeight * dpr);
    if (canvas.width !== targetW) canvas.width = targetW;
    if (canvas.height !== targetH) canvas.height = targetH;
    const ctx = canvas.getContext("2d");
    if (!ctx) return;
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    ctx.clearRect(0, 0, cssWidth, plotHeight);
    if (!data) return;

    const view = canvas.ownerDocument.defaultView ?? globalThis;
    const forcedColors = view.matchMedia?.("(forced-colors: active)").matches ?? false;
    const styles = !forcedColors && view.getComputedStyle
      ? view.getComputedStyle(canvas)
      : null;
    const bgColor = forcedColors ? "Canvas" : readCssColor(styles, "--vscode-editor-background", "Canvas");
    const fgColor = forcedColors ? "CanvasText" : readCssColor(styles, "--vscode-foreground", "CanvasText");
    const borderColor = forcedColors ? "GrayText" : readCssColor(styles, "--vscode-panel-border", "GrayText");

    ctx.fillStyle = bgColor;
    ctx.fillRect(0, 0, cssWidth, plotHeight);

    let minX = Number.POSITIVE_INFINITY;
    let maxX = Number.NEGATIVE_INFINITY;
    let minY = Number.POSITIVE_INFINITY;
    let maxY = Number.NEGATIVE_INFINITY;
    for (const xv of data.x) {
      if (!Number.isFinite(xv)) continue;
      if (xv < minX) minX = xv;
      if (xv > maxX) maxX = xv;
    }
    for (const s of data.series) {
      for (const yv of s.values) {
        if (!Number.isFinite(yv)) continue;
        if (yv < minY) minY = yv;
        if (yv > maxY) maxY = yv;
      }
    }

    const font = "10px sans-serif";
    ctx.font = font;
    const maxYLabel = Number.isFinite(maxY) ? maxY.toPrecision(3) : "";
    const minYLabel = Number.isFinite(minY) ? minY.toPrecision(3) : "";
    const measuredW = Math.max(
      maxYLabel ? ctx.measureText(maxYLabel).width : 0,
      minYLabel ? ctx.measureText(minYLabel).width : 0,
    );
    const padLeft = Math.min(Math.floor(cssWidth * 0.4), Math.max(28, Math.ceil(measuredW) + 8));
    const padRight = 8;
    const padTop = 8;
    const padBottom = 18;
    const plotW = Math.max(1, cssWidth - padLeft - padRight);
    const plotH = Math.max(1, plotHeight - padTop - padBottom);

    ctx.strokeStyle = borderColor;
    ctx.lineWidth = 1;
    ctx.strokeRect(padLeft, padTop, plotW, plotH);

    if (data.x.length < 2 || data.series.length === 0 || !Number.isFinite(minX) || !Number.isFinite(minY)) return;
    const normalizeAxis = (v: number, low: number, high: number): number => {
      if (low === high) return 0.5;
      const span = high - low;
      if (Number.isFinite(span)) return (v - low) / span;
      return (v / 2 - low / 2) / (high / 2 - low / 2);
    };

    for (let idx = 0; idx < data.series.length; idx++) {
      const series = data.series[idx];
      const stroke = forcedColors
        ? (idx === 0 ? "Highlight" : fgColor)
        : readCssColor(
            styles,
            CHART_COLOR_VARS[idx % CHART_COLOR_VARS.length],
            fgColor,
          );
      ctx.strokeStyle = stroke;
      ctx.lineWidth = 1.5;
      ctx.beginPath();
      let started = false;
      const len = Math.min(data.x.length, series.values.length);
      const maxColumns = Math.max(4, Math.floor(plotW * 2));
      if (len <= maxColumns) {
        for (let i = 0; i < len; i++) {
          const xv = data.x[i];
          const yv = series.values[i];
          if (!Number.isFinite(xv) || !Number.isFinite(yv)) continue;
          const px = padLeft + normalizeAxis(xv, minX, maxX) * plotW;
          const py = padTop + (1 - normalizeAxis(yv, minY, maxY)) * plotH;
          if (!started) {
            ctx.moveTo(px, py);
            started = true;
          } else {
            ctx.lineTo(px, py);
          }
        }
      } else {
        const numBuckets = Math.max(1, Math.ceil(plotW));
        let curBucket = -1;
        let bucketX = 0;
        let firstY = 0, minBY = 0, maxBY = 0, lastY = 0;
        const flushBucket = () => {
          if (curBucket < 0) return;
          if (!started) {
            ctx.moveTo(bucketX, firstY);
            started = true;
          } else {
            ctx.lineTo(bucketX, firstY);
          }
          if (minBY !== firstY && minBY !== lastY) ctx.lineTo(bucketX, minBY);
          if (maxBY !== firstY && maxBY !== lastY) ctx.lineTo(bucketX, maxBY);
          if (lastY !== firstY) ctx.lineTo(bucketX, lastY);
        };
        for (let i = 0; i < len; i++) {
          const xv = data.x[i];
          const yv = series.values[i];
          if (!Number.isFinite(xv) || !Number.isFinite(yv)) continue;
          const nx = normalizeAxis(xv, minX, maxX);
          const py = padTop + (1 - normalizeAxis(yv, minY, maxY)) * plotH;
          const bucket = Math.min(numBuckets - 1, Math.max(0, Math.floor(nx * numBuckets)));
          if (bucket !== curBucket) {
            flushBucket();
            curBucket = bucket;
            bucketX = padLeft + nx * plotW;
            firstY = minBY = maxBY = lastY = py;
          } else {
            if (py < minBY) minBY = py;
            if (py > maxBY) maxBY = py;
            lastY = py;
          }
        }
        flushBucket();
      }
      ctx.stroke();
    }

    ctx.fillStyle = fgColor;
    ctx.font = font;
    const labelMaxW = Math.max(1, padLeft - 4);
    ctx.fillText(maxYLabel, 2, padTop + 10, labelMaxW);
    ctx.fillText(minYLabel, 2, padTop + plotH, labelMaxW);
  });

  const legend = () => {
    const { series_labels, x_label, y_label } = props.node.properties;
    const axes = [readStr(x_label), readStr(y_label)].filter(Boolean).join(" / ");
    return [readStr(series_labels), axes].filter(Boolean).join(" · ");
  };

  return (
    <>
      <span class="workbench-property-label">{props.node.label}</span>
      <canvas
        ref={canvasRef}
        class="gui-media"
        role="img"
        aria-label={props.node.label}
        style={{ height: `${height()}px` }}
      />
      <Show when={failed() ? t("Failed to load plot data") : legend()}>
        {(caption) => <div class="gui-caption" role={failed() ? "alert" : undefined}>{caption()}</div>}
      </Show>
    </>
  );
};

const GuiImageView: Component<{
  node: ProjectedGuiNode;
  blobCache: BlobCache | null;
}> = (props) => {
  let canvasRef: HTMLCanvasElement | undefined;
  const [objectUrl, setObjectUrl] = createSignal<string | null>(null);
  const [rgbaImage, setRgbaImage] = createSignal<DecodedRgbaImage | null>(null);
  let requestSeq = 0;

  onCleanup(() => {
    requestSeq++;
    canvasRef = undefined;
    const prev = objectUrl();
    if (prev) URL.revokeObjectURL(prev);
  });

  const imageKey = createMemo(() => {
    const blob = asBlob(props.node.properties.data);
    if (!blob || !props.blobCache) return "";
    const format = readStr(props.node.properties.format, "png");
    return `${blob.hash}:${blob.dtype}:${blob.shape.join(",")}:${blob.mime ?? ""}:${format}`;
  });
  let loadedImageKey = "";
  let loadedImageCache: BlobCache | null = null;

  createEffect(() => {
    const key = imageKey();
    const cache = props.blobCache;

    if (!key || !cache) {
      loadedImageKey = "";
      loadedImageCache = null;
      requestSeq++;
      setRgbaImage(null);
      setObjectUrl((prev) => {
        if (prev) URL.revokeObjectURL(prev);
        return null;
      });
      return;
    }
    if (key === loadedImageKey && cache === loadedImageCache) return;
    loadedImageKey = key;
    loadedImageCache = cache;
    const blob = asBlob(props.node.properties.data);
    const format = readStr(props.node.properties.format, "png");
    if (!blob) return;

    const seq = ++requestSeq;
    void cache
      .getBytes(blob.hash)
      .then((bytes) => {
        if (seq !== requestSeq) return;
        const rawRgba = rgbaFromImageBlob(bytes, blob.dtype, blob.shape);
        if (rawRgba) {
          setObjectUrl((prev) => {
            if (prev) URL.revokeObjectURL(prev);
            return null;
          });
          setRgbaImage(rawRgba);
          return;
        }
        setRgbaImage(null);
        const mime = blob.mime || `image/${format}`;
        const blobPart = bytes.buffer instanceof ArrayBuffer
          ? new Uint8Array(bytes.buffer, bytes.byteOffset, bytes.byteLength)
          : bytes.slice();
        const url = URL.createObjectURL(new Blob([blobPart], { type: mime }));
        setObjectUrl((prev) => {
          if (prev) URL.revokeObjectURL(prev);
          return url;
        });
      })
      .catch(() => {
        if (seq !== requestSeq) return;
        loadedImageKey = "";
        loadedImageCache = null;
        setRgbaImage(null);
        setObjectUrl((prev) => {
          if (prev) URL.revokeObjectURL(prev);
          return null;
        });
      });
  });

  createEffect(() => {
    const img = rgbaImage();
    const canvas = canvasRef;
    if (!img || !canvas) return;
    if (canvas.width !== img.width) canvas.width = img.width;
    if (canvas.height !== img.height) canvas.height = img.height;
    const ctx = canvas.getContext("2d");
    if (!ctx) return;
    const imageData = ctx.createImageData(img.width, img.height);
    imageData.data.set(img.rgba);
    ctx.putImageData(imageData, 0, 0);
  });

  const maxHeight = () =>
    Math.max(40, Math.round(readNum(props.node.properties.max_height, 240)));
  const caption = () => readStr(props.node.properties.caption);

  return (
    <>
      <span class="workbench-property-label">{props.node.label}</span>
      <Show when={rgbaImage()}>
        <canvas
          ref={canvasRef}
          class="gui-media"
          role="img"
          aria-label={props.node.label}
          style={{ "max-height": `${maxHeight()}px` }}
        />
      </Show>
      <Show when={objectUrl()}>
        {(url) => (
          <img
            class="gui-media"
            src={url()}
            alt={props.node.label}
            style={{ "max-height": `${maxHeight()}px` }}
          />
        )}
      </Show>
      <Show when={caption()}>
        <div class="gui-caption">{caption()}</div>
      </Show>
    </>
  );
};

const MarkdownLines: Component<{ content: string }> = (props) => {
  const lines = createMemo(() => props.content.split(/\r?\n/));
  return (
    <div class="gui-markdown">
      <For each={lines()}>
        {(line) => {
          const trimmed = line.trim();
          if (trimmed.startsWith("### ")) {
            return (
              <div style={{ "font-weight": "600" }}>
                {trimmed.slice(4)}
              </div>
            );
          }
          if (trimmed.startsWith("## ") || trimmed.startsWith("# ")) {
            const text = trimmed.startsWith("## ")
              ? trimmed.slice(3)
              : trimmed.slice(2);
            return (
              <div style={{ "font-weight": "700" }}>
                {text}
              </div>
            );
          }
          if (trimmed.startsWith("- ") || trimmed.startsWith("* ")) {
            return (
              <div style={{ "padding-left": "var(--space-3)" }}>
                {`\u2022 ${trimmed.slice(2)}`}
              </div>
            );
          }
          return <div>{line || "\u00A0"}</div>;
        }}
      </For>
    </div>
  );
};

const GuiNodeItem: Component<{
  nodeId: string;
  byId: Accessor<ReadonlyMap<string, ProjectedGuiNode>>;
  blobCache: BlobCache | null;
  setProperty: (objectId: string, prop: string, value: unknown) => void;
  invokeOperator: (id: string, params: Record<string, unknown>) => void;
  browse?: GuiFilePickerHandler;
}> = (props) => {
  const node = () => props.byId().get(props.nodeId);
  const currentType = () => node()?.type;
  const commit = (property: string, value: unknown) => props.setProperty(props.nodeId, property, value);

  const [expanded, setExpanded] = createSignal(
    untrack(() => readBool(node()?.properties.expand_by_default, true)),
  );

  const controlId = createUniqueId();
  const childIds = createMemo(() => node()?.children.map((child) => child.id) ?? []);

  return (
    <div
      class={currentType() === "gui_folder" ? "gui-folder" : "workbench-property-row"}
      title={node()?.hint || undefined}
    >
      <Switch>
        <Match when={currentType() === "gui_folder" ? node() : undefined}>
          {(current) => (
            <>
              <button
                type="button"
                class="workbench-section-header gui-folder-header"
                id={`${controlId}-header`}
                title={current().hint || current().label}
                aria-expanded={expanded()}
                aria-controls={controlId}
                onClick={() => setExpanded((prev) => !prev)}
              >
                <WorkbenchIcon name={expanded() ? "expand_more" : "chevron_right"} />
                <IconLabel text={current().label} />
              </button>
              <div
                id={controlId}
                class="gui-folder-body"
                role="group"
                aria-labelledby={`${controlId}-header`}
                hidden={!expanded()}
              >
                <For each={childIds()}>
                  {(childId) => (
                    <GuiNodeItem
                      nodeId={childId}
                      byId={props.byId}
                      blobCache={props.blobCache}
                      setProperty={props.setProperty}
                      invokeOperator={props.invokeOperator}
                      browse={props.browse}
                    />
                  )}
                </For>
              </div>
            </>
          )}
        </Match>

        <Match when={currentType() === "gui_button" ? node() : undefined}>
          {(current) => (
            <button
              class="workbench-view-action"
              title={current().hint || current().label}
              type="button"
              disabled={current().disabled}
              onClick={() => {
                const clicks = readNum(current().properties.clicks, 0);
                const cmd = buildGuiButtonClickInvoke(current().id, clicks);
                props.invokeOperator(cmd.id, cmd.params);
              }}
            >
              <IconLabel text={current().label} />
            </button>
          )}
        </Match>

        <Match when={currentType() === "gui_checkbox" ? node() : undefined}>
          {(current) => (
            <label class="workbench-property-controls">
              <input
                class="workbench-property-checkbox"
                type="checkbox"
                disabled={current().disabled}
                checked={readBool(current().properties.value, false)}
                onChange={(event) => commit("value", event.currentTarget.checked)}
              />
              <span class="workbench-property-label">
                <IconLabel text={current().label} />
              </span>
            </label>
          )}
        </Match>

        <Match when={currentType() === "gui_slider" ? node() : undefined}>
          {(current) => (
            <>
              <label class="workbench-property-label" for={controlId}>{current().label}</label>
              <PropertySlider
                id={controlId}
                label={current().label}
                disabled={current().disabled}
                min={readNum(current().properties.min, 0)}
                max={readNum(current().properties.max, 1)}
                step={readNum(current().properties.step, 0.01)}
                value={readNum(current().properties.value, 0.5)}
                change={(value) => commit("value", value)}
              />
            </>
          )}
        </Match>

        <Match when={currentType() === "gui_number" || currentType() === "gui_text" ||
            currentType() === "gui_color" ? node() : undefined}>
          {(current) => {
            const draft = createMemo(() => {
              const raw = current().properties.value;
              if (current().type === "gui_number") return String(readNum(raw, 0));
              if (current().type === "gui_text") return readStr(raw);
              const { color, opacity } = parseDocumentColor(raw);
              return (color + Math.round(opacity * 255).toString(16).padStart(2, "0")).toUpperCase();
            });
            return (
              <>
                <label class="workbench-property-label" for={controlId}>{current().label}</label>
                <div class="workbench-property-controls">
                  <PropertyInput
                    id={controlId}
                    label={current().label}
                    draft={draft()}
                    disabled={current().disabled}
                    numeric={current().type === "gui_number"}
                    color={current().type === "gui_color"}
                    min={current().properties.min === undefined ? undefined : readNum(current().properties.min, 0)}
                    max={current().properties.max === undefined ? undefined : readNum(current().properties.max, 0)}
                    step={readNum(current().properties.step, 0.1)}
                    onCommit={(text) => {
                      if (current().type === "gui_color") {
                        const value = text.trim().toUpperCase();
                        commit("value", { $type: "color", value: value.length === 7 ? `${value}FF` : value });
                      } else {
                        commit("value", current().type === "gui_number" ? Number(text) : text);
                      }
                    }}
                  />
                </div>
              </>
            );
          }}
        </Match>

        <Match when={currentType() === "gui_vector3" ? node() : undefined}>
          {(current) => {
            const vector = createMemo(() => readVec3(current().properties.value));
            return (
              <>
                <label class="workbench-property-label" for={`${controlId}-X`}>{current().label}</label>
                <div
                  ref={(group) => onMount(() => watchPropertyVector(group))}
                  class="workbench-property-controls workbench-property-controls--vector"
                >
                  <For each={["X", "Y", "Z"]}>
                    {(axis, index) => (
                      <div class="workbench-property-component">
                        <label class="workbench-property-axis" for={`${controlId}-${axis}`}>
                          {axis}
                        </label>
                        <PropertyInput
                          id={`${controlId}-${axis}`}
                          label={`${current().label} ${axis}`}
                          numeric
                          step={readNum(current().properties.step, 0.1)}
                          draft={String(vector()[index()])}
                          disabled={current().disabled}
                          onCommit={(draft) => {
                            const value = [...vector()];
                            value[index()] = Number(draft);
                            commit("value", { $type: "vec3", value });
                          }}
                        />
                      </div>
                    )}
                  </For>
                </div>
              </>
            );
          }}
        </Match>

        <Match when={currentType() === "gui_dropdown" ? node() : undefined}>
          {(current) => {
            const options = createMemo(() => parseDropdownOptions(readStr(current().properties.options)));
            const value = () => readStr(current().properties.value);
            return (
              <label>
                <span class="workbench-property-label">{current().label}</span>
                <InspectorChoice>
                  <select
                    class="workbench-property-select"
                    disabled={current().disabled}
                    value={value()}
                    onChange={(event) => commit("value", event.currentTarget.value)}
                  >
                    <Show when={!options().includes(value())}>
                      <option value={value()} selected disabled hidden>{value() || "—"}</option>
                    </Show>
                    <For each={options()}>
                      {(option) => <option value={option} selected={option === value()}>{option}</option>}
                    </For>
                  </select>
                </InspectorChoice>
              </label>
            );
          }}
        </Match>

        <Match when={currentType() === "gui_markdown" ? node() : undefined}>
          {(current) => <MarkdownLines content={readStr(current().properties.content)} />}
        </Match>
        <Match when={currentType() === "gui_plot" ? node() : undefined}>
          {(current) => <GuiPlotView node={current()} blobCache={props.blobCache} />}
        </Match>
        <Match when={currentType() === "gui_image" ? node() : undefined}>
          {(current) => <GuiImageView node={current()} blobCache={props.blobCache} />}
        </Match>
        <Match when={currentType() === "gui_range_slider" ? node() : undefined}>
          {(current) => <GuiRangeSlider node={current()} blobCache={props.blobCache} commit={commit} />}
        </Match>
        <Match when={currentType() === "gui_scatter" ? node() : undefined}>
          {(current) => <GuiScatter node={current()} blobCache={props.blobCache} commit={commit} />}
        </Match>
        <Match when={currentType() === "gui_channel_list" ? node() : undefined}>
          {(current) => <GuiChannelList node={current()} commit={commit} />}
        </Match>
        <Match when={currentType() === "gui_file_picker" ? node() : undefined}>
          {(current) => <GuiFilePicker node={current()} browse={props.browse} commit={commit} />}
        </Match>
      </Switch>
      <Show when={currentType() !== "gui_folder" && node()?.hint}>
        {(hint) => <div class="gui-caption">{hint()}</div>}
      </Show>
    </div>
  );
};

export const DocumentGuiPanel: Component<{
  emptyMessage?: string;
  browse?: GuiFilePickerHandler;
  rootId?: string;
}> = (
  props,
) => {
  const viewer = useViewer();

  const blobCache = viewer.blobCache;

  const nodes = createMemo(() =>
    projectDocumentGuiTree(
      viewer.documentStore.roots(),
      viewer.documentStore.objects(),
      viewer.documentStore.evaluatedValues(),
      viewer.documentStore.streamValues(),
    )
  );

  const indexed = createMemo(() => indexGuiNodes(nodes()));
  const visibleRootIds = createMemo(() => filterGuiRootIds(indexed(), props.rootId));

  const setProperty = (objectId: string, prop: string, value: unknown) => {
    viewer.layer1Sender.invokeOperator("scene.set_property", {
      object: objectId,
      property: prop,
      value,
    });
  };

  const invokeOperator = (id: string, params: Record<string, unknown>) => {
    viewer.layer1Sender.invokeOperator(id, params);
  };

  return (
    <Show
      when={visibleRootIds().length > 0}
      fallback={
        <Show when={props.emptyMessage}>
          <div class="workbench-view-empty" role="status" data-testid="document-gui-empty">
            {props.emptyMessage}
          </div>
        </Show>
      }
    >
      <div class="workbench-property-panel gui-controls" data-testid="document-gui-panel">
        <For each={visibleRootIds()}>
          {(id) => (
            <GuiNodeItem
              nodeId={id}
              byId={() => indexed().byId}
              blobCache={blobCache()}
              setProperty={setProperty}
              invokeOperator={invokeOperator}
              browse={props.browse}
            />
          )}
        </For>
      </div>
    </Show>
  );
};
