import {
  type Accessor,
  type Component,
  createEffect,
  createMemo,
  createSignal,
  For,
  Match,
  onCleanup,
  Show,
  Switch,
  untrack,
} from "solid-js";
import { useViewer } from "../../session/ViewerContext.tsx";
import { GuiChannelList, GuiFilePicker, type GuiFilePickerHandler, GuiRangeSlider, GuiScatter } from "./GuiDataControls.tsx";
import {
  parseDocumentColor,
  projectDocumentGuiTree,
  type ProjectedGuiNode,
} from "../scene/documentSceneProjection.ts";
import {
  type BlobCache,
  createBlobCache,
} from "../../protocol/blobCache.ts";
import type {
  DocumentBlobValueJson,
  DocumentValueJson,
} from "../../protocol/layer1Messages.ts";
import {
  buildGuiButtonClickInvoke,
  type DecodedPlotSeries,
  type DecodedRgbaImage,
  decodePlotSeries,
  indexGuiNodes,
  parseDropdownOptions,
  rgbaFromImageBlob,
} from "./documentGuiModel.ts";

export {
  buildGuiButtonClickInvoke,
  type DecodedPlotSeries,
  type DecodedRgbaImage,
  decodePlotSeries,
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

const PLOT_CANVAS_WIDTH = 260;

const GuiPlotView: Component<{
  node: ProjectedGuiNode;
  blobCache: BlobCache | null;
}> = (props) => {
  let canvasRef: HTMLCanvasElement | undefined;
  const [status, setStatus] = createSignal<string>("");
  const [plotData, setPlotData] = createSignal<DecodedPlotSeries | null>(null);
  let requestSeq = 0;

  createEffect(() => {
    const xBlob = asBlob(props.node.properties.x);
    const yBlob = asBlob(props.node.properties.y);
    const cache = props.blobCache;
    const labelsRaw = readStr(props.node.properties.series_labels);

    if (!xBlob || !yBlob || !cache) {
      requestSeq++;
      setPlotData(null);
      setStatus("");
      return;
    }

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
        setStatus("");
      })
      .catch(() => {
        if (seq !== requestSeq) return;
        setPlotData(null);
        setStatus("Failed to load plot data");
      });
  });

  createEffect(() => {
    const data = plotData();
    const height = Math.max(80, Math.round(readNum(props.node.properties.height, 180)));
    const canvas = canvasRef;
    if (!canvas || !data) return;

    canvas.width = PLOT_CANVAS_WIDTH;
    canvas.height = height;
    const ctx = canvas.getContext("2d");
    if (!ctx) return;

    const styles = globalThis.getComputedStyle
      ? globalThis.getComputedStyle(canvas)
      : null;
    const bgColor = readCssColor(styles, "--vscode-editor-background", "Canvas");
    const fgColor = readCssColor(styles, "--vscode-foreground", "CanvasText");
    const borderColor = readCssColor(styles, "--vscode-panel-border", "GrayText");

    ctx.clearRect(0, 0, canvas.width, canvas.height);
    ctx.fillStyle = bgColor;
    ctx.fillRect(0, 0, canvas.width, canvas.height);

    const padLeft = 28;
    const padRight = 8;
    const padTop = 8;
    const padBottom = 18;
    const plotW = Math.max(1, canvas.width - padLeft - padRight);
    const plotH = Math.max(1, canvas.height - padTop - padBottom);

    ctx.strokeStyle = borderColor;
    ctx.lineWidth = 1;
    ctx.strokeRect(padLeft, padTop, plotW, plotH);

    if (data.x.length < 2 || data.series.length === 0) return;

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
    if (!Number.isFinite(minX) || !Number.isFinite(minY)) return;
    if (maxX === minX) maxX = minX + 1;
    if (maxY === minY) maxY = minY + 1;

    for (let idx = 0; idx < data.series.length; idx++) {
      const series = data.series[idx];
      const stroke = readCssColor(
        styles,
        CHART_COLOR_VARS[idx % CHART_COLOR_VARS.length],
        fgColor,
      );
      ctx.strokeStyle = stroke;
      ctx.lineWidth = 1.5;
      ctx.beginPath();
      let started = false;
      const len = Math.min(data.x.length, series.values.length);
      for (let i = 0; i < len; i++) {
        const xv = data.x[i];
        const yv = series.values[i];
        if (!Number.isFinite(xv) || !Number.isFinite(yv)) continue;
        const px = padLeft + ((xv - minX) / (maxX - minX)) * plotW;
        const py = padTop + (1 - (yv - minY) / (maxY - minY)) * plotH;
        if (!started) {
          ctx.moveTo(px, py);
          started = true;
        } else {
          ctx.lineTo(px, py);
        }
      }
      ctx.stroke();
    }

    ctx.fillStyle = fgColor;
    ctx.font = "10px sans-serif";
    ctx.fillText(maxY.toPrecision(3), 2, padTop + 10);
    ctx.fillText(minY.toPrecision(3), 2, padTop + plotH);
  });

  const height = () => Math.max(80, Math.round(readNum(props.node.properties.height, 180)));
  const xLabel = () => readStr(props.node.properties.x_label);
  const yLabel = () => readStr(props.node.properties.y_label);

  return (
    <div
      style={{
        display: "flex",
        "flex-direction": "column",
        gap: "var(--space-1)",
        padding: "var(--space-2) 0",
      }}
      title={props.node.hint || undefined}
    >
      <div
        style={{
          "font-size": "var(--font-small)",
          color: "var(--vscode-foreground)",
          display: "flex",
          "justify-content": "space-between",
        }}
      >
        <span>{props.node.label}</span>
        <Show when={yLabel()}>
          <span style={{ opacity: "var(--opacity-secondary)" }}>{yLabel()}</span>
        </Show>
      </div>
      <canvas
        ref={canvasRef}
        style={{
          width: "100%",
          height: `${height()}px`,
          display: "block",
          "border-radius": "var(--radius-s)",
        }}
      />
      <Show when={xLabel() || status()}>
        <div
          style={{
            "font-size": "var(--font-caption)",
            opacity: "var(--opacity-description)",
            "text-align": "right",
          }}
        >
          {status() || xLabel()}
        </div>
      </Show>
    </div>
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
    const prev = objectUrl();
    if (prev) URL.revokeObjectURL(prev);
  });

  createEffect(() => {
    const blob = asBlob(props.node.properties.data);
    const format = readStr(props.node.properties.format, "png");
    const cache = props.blobCache;

    if (!blob || !cache) {
      requestSeq++;
      setRgbaImage(null);
      setObjectUrl((prev) => {
        if (prev) URL.revokeObjectURL(prev);
        return null;
      });
      return;
    }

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
        const copy = new Uint8Array(bytes.byteLength);
        copy.set(bytes);
        const mime = blob.mime || `image/${format}`;
        const url = URL.createObjectURL(new Blob([copy.buffer], { type: mime }));
        setObjectUrl((prev) => {
          if (prev) URL.revokeObjectURL(prev);
          return url;
        });
      })
      .catch(() => {
        if (seq !== requestSeq) return;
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
    canvas.width = img.width;
    canvas.height = img.height;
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
    <div
      style={{
        display: "flex",
        "flex-direction": "column",
        gap: "var(--space-1)",
        padding: "var(--space-2) 0",
      }}
      title={props.node.hint || undefined}
    >
      <div
        style={{
          "font-size": "var(--font-small)",
          color: "var(--vscode-foreground)",
        }}
      >
        {props.node.label}
      </div>
      <Show when={rgbaImage()}>
        <canvas
          ref={canvasRef}
          style={{
            width: "100%",
            "max-height": `${maxHeight()}px`,
            "object-fit": "contain",
            "border-radius": "var(--radius-s)",
            border: "var(--border-width) solid var(--vscode-panel-border)",
          }}
        />
      </Show>
      <Show when={objectUrl()}>
        {(url) => (
          <img
            src={url()}
            alt={props.node.label}
            style={{
              width: "100%",
              "max-height": `${maxHeight()}px`,
              "object-fit": "contain",
              "border-radius": "var(--radius-s)",
              border: "var(--border-width) solid var(--vscode-panel-border)",
            }}
          />
        )}
      </Show>
      <Show when={caption()}>
        <div
          style={{
            "font-size": "var(--font-caption)",
            opacity: "var(--opacity-description)",
          }}
        >
          {caption()}
        </div>
      </Show>
    </div>
  );
};

const MarkdownLines: Component<{ content: string }> = (props) => {
  const lines = createMemo(() => props.content.split(/\r?\n/));
  return (
    <div
      style={{
        display: "flex",
        "flex-direction": "column",
        gap: "var(--space-1)",
        "font-size": "var(--font-small)",
        color: "var(--vscode-foreground)",
        padding: "var(--space-2) var(--space-2)",
        background: "var(--vscode-editor-background)",
        border: "var(--border-width) solid var(--vscode-panel-border)",
        "border-radius": "var(--radius-s)",
      }}
    >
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

  const rowStyle = () => ({
    display: "grid",
    "grid-template-columns": "minmax(0, 1fr) minmax(0, 1.3fr)",
    "align-items": "center",
    gap: "var(--space-2)",
    "min-height": "var(--size-row)",
    padding: "var(--space-1) 0",
    "font-size": "var(--font-small)",
    color: "var(--vscode-foreground)",
    opacity: node()?.disabled ? "var(--opacity-disabled)" : "1",
  } as const);

  const inputStyle = {
    width: "100%",
    background: "var(--vscode-input-background)",
    color: "var(--vscode-input-foreground)",
    border: "var(--border-width) solid var(--vscode-input-border)",
    "border-radius": "var(--radius-s)",
    padding: "var(--space-1) var(--space-2)",
    "font-size": "var(--font-small)",
    "box-sizing": "border-box",
  } as const;

  const childIds = createMemo(() => node()?.children.map((c) => c.id) ?? []);

  return (
    <Switch>
      <Match when={currentType() === "gui_folder" ? node() : undefined}>
        {(current) => (
          <div
            style={{
              border: "var(--border-width) solid var(--vscode-panel-border)",
              "border-radius": "var(--radius)",
              padding: "var(--space-2)",
              display: "flex",
              "flex-direction": "column",
              gap: "var(--space-1)",
            }}
          >
            <button
              type="button"
              onClick={() => setExpanded((prev) => !prev)}
              style={{
                display: "flex",
                "align-items": "center",
                gap: "var(--space-2)",
                background: "transparent",
                border: "none",
                padding: "0",
                color: "var(--vscode-foreground)",
                "font-size": "var(--font-small)",
                "font-weight": "600",
                cursor: "pointer",
                "text-align": "left",
              }}
              title={current().hint || undefined}
            >
              <span>{expanded() ? "\u25BE" : "\u25B8"}</span>
              <span>{current().label}</span>
            </button>
            <Show when={expanded()}>
              <div
                style={{
                  display: "flex",
                  "flex-direction": "column",
                  gap: "var(--space-1)",
                  "padding-left": "var(--space-2)",
                }}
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
            </Show>
          </div>
        )}
      </Match>

      <Match when={currentType() === "gui_button" ? node() : undefined}>
        {(current) => (
          <div style={{ padding: "var(--space-1) 0" }}>
            <button
              type="button"
              disabled={current().disabled}
              title={current().hint || undefined}
              onClick={() => {
                const c = current();
                const currentClicks = readNum(c.properties.clicks, 0);
                const cmd = buildGuiButtonClickInvoke(c.id, currentClicks);
                props.invokeOperator(cmd.id, cmd.params);
              }}
              style={{
                width: "100%",
                padding: "var(--space-1) var(--space-3)",
                background: "var(--vscode-button-background)",
                color: "var(--vscode-button-foreground)",
                border: "none",
                "border-radius": "var(--radius-s)",
                "font-size": "var(--font-small)",
                cursor: current().disabled ? "default" : "pointer",
                opacity: current().disabled ? "var(--opacity-disabled)" : "1",
              }}
            >
              {current().label}
            </button>
          </div>
        )}
      </Match>

      <Match when={currentType() === "gui_checkbox" ? node() : undefined}>
        {(current) => (
          <label style={rowStyle()} title={current().hint || undefined}>
            <span>{current().label}</span>
            <input
              type="checkbox"
              disabled={current().disabled}
              checked={readBool(current().properties.value, false)}
              onChange={(e) =>
                props.setProperty(
                  current().id,
                  "value",
                  e.currentTarget.checked,
                )}
            />
          </label>
        )}
      </Match>

      <Match when={currentType() === "gui_slider" ? node() : undefined}>
        {(current) => {
          const val = () => readNum(current().properties.value, 0.5);
          const min = () => readNum(current().properties.min, 0);
          const max = () => readNum(current().properties.max, 1);
          const step = () => readNum(current().properties.step, 0.01);
          return (
            <div style={rowStyle()} title={current().hint || undefined}>
              <span>{current().label}</span>
              <div
                style={{
                  display: "flex",
                  "align-items": "center",
                  gap: "var(--space-2)",
                }}
              >
                <input
                  type="range"
                  disabled={current().disabled}
                  min={min()}
                  max={max()}
                  step={step()}
                  value={val()}
                  onInput={(e) => {
                    const next = Number.parseFloat(e.currentTarget.value);
                    if (Number.isFinite(next)) {
                      props.setProperty(current().id, "value", next);
                    }
                  }}
                  style={{ flex: "1" }}
                />
                <span
                  style={{
                    "font-size": "var(--font-caption)",
                    opacity: "var(--opacity-secondary)",
                    "min-width": "var(--size-control)",
                    "text-align": "right",
                  }}
                >
                  {Number(val().toFixed(3))}
                </span>
              </div>
            </div>
          );
        }}
      </Match>

      <Match when={currentType() === "gui_number" ? node() : undefined}>
        {(current) => {
          const min = () => {
            const raw = current().properties.min;
            return raw !== undefined ? readNum(raw, 0) : undefined;
          };
          const max = () => {
            const raw = current().properties.max;
            return raw !== undefined ? readNum(raw, 0) : undefined;
          };
          return (
            <label style={rowStyle()} title={current().hint || undefined}>
              <span>{current().label}</span>
              <input
                type="number"
                disabled={current().disabled}
                min={min()}
                max={max()}
                step={readNum(current().properties.step, 0.1)}
                value={readNum(current().properties.value, 0)}
                onChange={(e) => {
                  const next = Number.parseFloat(e.currentTarget.value);
                  if (Number.isFinite(next)) {
                    props.setProperty(current().id, "value", next);
                  }
                }}
                style={inputStyle}
              />
            </label>
          );
        }}
      </Match>

      <Match when={currentType() === "gui_vector3" ? node() : undefined}>
        {(current) => {
          const vec = () => readVec3(current().properties.value);
          const step = () => readNum(current().properties.step, 0.1);
          const updateAxis = (axis: 0 | 1 | 2, raw: string) => {
            const next = Number.parseFloat(raw);
            if (!Number.isFinite(next)) return;
            const copy: [number, number, number] = [...vec()];
            copy[axis] = next;
            props.setProperty(current().id, "value", {
              $type: "vec3",
              value: copy,
            });
          };
          return (
            <div style={rowStyle()} title={current().hint || undefined}>
              <span>{current().label}</span>
              <div
                style={{
                  display: "grid",
                  "grid-template-columns": "repeat(3, minmax(0, 1fr))",
                  gap: "var(--space-1)",
                }}
              >
                <For each={[0, 1, 2] as const}>
                  {(axis) => (
                    <input
                      type="number"
                      disabled={current().disabled}
                      step={step()}
                      value={vec()[axis]}
                      onChange={(e) => updateAxis(axis, e.currentTarget.value)}
                      style={inputStyle}
                    />
                  )}
                </For>
              </div>
            </div>
          );
        }}
      </Match>

      <Match when={currentType() === "gui_text" ? node() : undefined}>
        {(current) => (
          <label style={rowStyle()} title={current().hint || undefined}>
            <span>{current().label}</span>
            <input
              type="text"
              disabled={current().disabled}
              value={readStr(current().properties.value)}
              onChange={(e) =>
                props.setProperty(current().id, "value", e.currentTarget.value)}
              style={inputStyle}
            />
          </label>
        )}
      </Match>

      <Match when={currentType() === "gui_dropdown" ? node() : undefined}>
        {(current) => {
          const options = () =>
            parseDropdownOptions(readStr(current().properties.options));
          return (
            <label style={rowStyle()} title={current().hint || undefined}>
              <span>{current().label}</span>
              <select
                disabled={current().disabled}
                value={readStr(current().properties.value)}
                onChange={(e) =>
                  props.setProperty(
                    current().id,
                    "value",
                    e.currentTarget.value,
                  )}
                style={inputStyle}
              >
                <For each={options()}>
                  {(option) => <option value={option}>{option}</option>}
                </For>
              </select>
            </label>
          );
        }}
      </Match>

      <Match when={currentType() === "gui_color" ? node() : undefined}>
        {(current) => {
          const colorHex = () =>
            parseDocumentColor(current().properties.value).color;
          return (
            <div style={rowStyle()} title={current().hint || undefined}>
              <span>{current().label}</span>
              <div
                style={{
                  display: "flex",
                  "align-items": "center",
                  gap: "var(--space-2)",
                }}
              >
                <input
                  type="color"
                  disabled={current().disabled}
                  value={colorHex()}
                  onChange={(e) => {
                    const hex6 = e.currentTarget.value.toUpperCase();
                    props.setProperty(current().id, "value", {
                      $type: "color",
                      value: `${hex6}FF`,
                    });
                  }}
                />
                <span
                  style={{
                    "font-size": "var(--font-caption)",
                    opacity: "var(--opacity-secondary)",
                  }}
                >
                  {colorHex()}
                </span>
              </div>
            </div>
          );
        }}
      </Match>

      <Match when={currentType() === "gui_markdown" ? node() : undefined}>
        {(current) => (
          <MarkdownLines content={readStr(current().properties.content)} />
        )}
      </Match>

      <Match when={currentType() === "gui_plot" ? node() : undefined}>
        {(current) => (
          <GuiPlotView node={current()} blobCache={props.blobCache} />
        )}
      </Match>

      <Match when={currentType() === "gui_image" ? node() : undefined}>
        {(current) => (
          <GuiImageView node={current()} blobCache={props.blobCache} />
        )}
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
  );
};

export const DocumentGuiPanel: Component<{ emptyMessage?: string; browse?: GuiFilePickerHandler }> = (
  props,
) => {
  const viewer = useViewer();

  const blobCache = createMemo<BlobCache | null>((prev) => {
    prev?.clear();
    const raw = viewer.serverUrl();
    if (!raw) return null;
    try {
      const url = new URL(
        raw,
        globalThis.location?.href ?? "http://localhost",
      );
      if (url.protocol === "ws:") url.protocol = "http:";
      else if (url.protocol === "wss:") url.protocol = "https:";
      const token = url.searchParams.get("token") ?? undefined;
      return createBlobCache({ baseUrl: url.origin, token });
    } catch {
      return null;
    }
  });

  onCleanup(() => {
    blobCache()?.clear();
  });

  const nodes = createMemo(() =>
    projectDocumentGuiTree(
      viewer.documentStore.roots(),
      viewer.documentStore.objects(),
      viewer.documentStore.evaluatedValues(),
      viewer.documentStore.streamValues(),
    )
  );

  const indexed = createMemo(() => indexGuiNodes(nodes()));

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
      when={nodes().length > 0}
      fallback={
        <Show when={props.emptyMessage}>
          <div class="workbench-view-empty" data-testid="document-gui-empty">
            {props.emptyMessage}
          </div>
        </Show>
      }
    >
      <div
        data-testid="document-gui-panel"
        style={{
          display: "flex",
          "flex-direction": "column",
          gap: "var(--space-2)",
          padding: "var(--space-3)",
          "border-top": "var(--border-width) solid var(--vscode-panel-border)",
        }}
      >
        <For each={indexed().rootIds}>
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
