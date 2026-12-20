export interface DecodedPlotSeries {
  x: number[];
  series: Array<{ label: string; values: number[] }>;
}

type GuiProperties = Readonly<Record<string, unknown>>;

function finite(value: unknown, fallback: number) {
  const raw = value && typeof value === "object" && "$type" in value &&
      value.$type === "int" && "value" in value
    ? value.value
    : value;
  return typeof raw === "number" && Number.isFinite(raw) ? raw : fallback;
}

export function clampGuiRange(
  values: readonly unknown[],
  lower: number,
  upper: number,
): [number, number, number] {
  const lo = Math.max(lower, Math.min(upper, finite(values[0], lower)));
  const hi = Math.max(lo, Math.min(upper, finite(values[1], upper)));
  return [lo, hi, Math.max(1e-6, finite(values[2], 1))];
}

export function projectGuiRange(properties: GuiProperties) {
  let lower = finite(properties.bounds_min, 0);
  let upper = finite(properties.bounds_max, 1);
  if (lower >= upper) [lower, upper] = [0, 1];
  const stored = properties.range;
  const vector = stored && typeof stored === "object" && "$type" in stored &&
      stored.$type === "vec3" && "value" in stored
    ? stored.value
    : stored;
  return {
    lower,
    upper,
    step: Math.max(1e-6, finite(properties.step, 0.01)),
    range: clampGuiRange(
      Array.isArray(vector) ? vector : [0, 1, 1],
      lower,
      upper,
    ),
  };
}

export function decodeGuiHistogram(
  values: ArrayLike<number | bigint>,
): number[] {
  let peak = 0;
  const bins = Array.from(values, (raw) => {
    const value = Math.max(0, finite(Number(raw), 0));
    peak = Math.max(peak, value);
    return value;
  });
  return peak > 0 ? bins.map((value) => value / peak) : bins;
}

export function parseGuiIds(raw: unknown): string[] {
  if (typeof raw !== "string" || !raw) return [];
  const ids = raw.split(/,|\r\n|\r|\n/).map((id) =>
    id.replace(/^[ \t]+|[ \t]+$/g, "")
  );
  if (/[,\r\n]$/.test(raw)) ids.pop();
  return ids;
}

export interface GuiScatterPoint {
  id: string;
  x: number;
  y: number;
  color?: number;
}

export function projectGuiScatter(properties: GuiProperties) {
  return {
    ids: parseGuiIds(properties.point_ids),
    selectedIds: parseGuiIds(properties.selected_ids),
    height: Math.max(80, finite(properties.height, 200)),
    xLabel: typeof properties.x_label === "string" ? properties.x_label : "",
    yLabel: typeof properties.y_label === "string" ? properties.y_label : "",
  };
}

export function decodeGuiScatter(
  xs: ArrayLike<number | bigint>,
  ys: ArrayLike<number | bigint>,
  colors: ArrayLike<number | bigint>,
  ids: readonly string[],
): GuiScatterPoint[] {
  const points: GuiScatterPoint[] = [];
  for (let i = 0; i < Math.min(xs.length, ys.length); i++) {
    const x = Number(xs[i]);
    const y = Number(ys[i]);
    if (!Number.isFinite(x) || !Number.isFinite(y)) continue;
    const color = Number(colors[i]);
    points.push({
      id: ids[i] || String(i),
      x,
      y,
      color: Number.isFinite(color) ? color : undefined,
    });
  }
  return points;
}

export interface GuiChannelEntry {
  id: string;
  name: string;
  visible: boolean;
  color: string;
  min: number;
  max: number;
  gamma: number;
  opacity: number;
}

export function parseGuiChannels(raw: unknown): GuiChannelEntry[] | null {
  if (typeof raw !== "string") return null;
  try {
    const entries: unknown = JSON.parse(raw);
    if (!Array.isArray(entries)) return null;
    const ids = new Set<string>();
    const channels: GuiChannelEntry[] = [];
    for (const entry of entries) {
      if (
        !entry || typeof entry !== "object" || Array.isArray(entry) ||
        typeof entry.id !== "string" || !entry.id || ids.has(entry.id)
      ) return null;
      const {
        id,
        name = "",
        visible = true,
        color = "",
        min = 0,
        max = 1,
        gamma = 1,
        opacity = 1,
      } = entry;
      if (
        typeof name !== "string" || typeof color !== "string" ||
        typeof visible !== "boolean" ||
        ![min, max, gamma, opacity].every((value) =>
          typeof value === "number" && Number.isFinite(value)
        )
      ) return null;
      ids.add(id);
      channels.push({
        id,
        name: name || id,
        visible,
        color,
        min,
        max: Math.max(min, max),
        gamma: Math.max(1e-6, gamma),
        opacity: Math.min(1, Math.max(0, opacity)),
      });
    }
    return channels;
  } catch {
    return null;
  }
}

export interface GuiFilePickerRequest {
  id: string;
  path: string;
  mode: "open_file" | "open_folder" | "save_file";
  filters: string;
}

export function projectGuiFilePicker(id: string, properties: GuiProperties) {
  const mode =
    properties.mode === "open_folder" || properties.mode === "save_file"
      ? properties.mode
      : "open_file";
  const request: GuiFilePickerRequest = {
    id,
    mode,
    path: typeof properties.path === "string" ? properties.path : "",
    filters: typeof properties.filters === "string" ? properties.filters : "",
  };
  return {
    request,
    placeholder: typeof properties.placeholder === "string"
      ? properties.placeholder
      : "",
  };
}

export interface DecodedRgbaImage {
  width: number;
  height: number;
  rgba: Uint8ClampedArray;
}

export function parseDropdownOptions(raw: string): string[] {
  if (!raw) return [];
  const separator = /\r?\n/.test(raw) ? /\r?\n/ : ",";
  return raw
    .split(separator)
    .map((entry) => entry.trim())
    .filter((entry) => entry.length > 0);
}

export function buildGuiButtonClickInvoke(
  objectId: string,
  currentClicks: number,
) {
  const safeClicks = Number.isFinite(currentClicks)
    ? Math.trunc(currentClicks)
    : 0;
  return {
    id: "scene.set_property" as const,
    params: {
      object: objectId,
      property: "clicks",
      value: { $type: "int" as const, value: safeClicks + 1 },
    },
  };
}

export function decodePlotSeries(
  x: ArrayLike<number>,
  y: ArrayLike<number>,
  yShape: readonly number[],
  seriesLabelsRaw: string,
): DecodedPlotSeries {
  const n = x.length;
  const xOut: number[] = new Array(n);
  for (let i = 0; i < n; i++) {
    xOut[i] = Number(x[i]);
  }
  const labels = seriesLabelsRaw
    .split(",")
    .map((s) => s.trim())
    .filter((s) => s.length > 0);

  const series: Array<{ label: string; values: number[] }> = [];
  if (n === 0 || y.length === 0) {
    return { x: xOut, series };
  }

  if (yShape.length === 2 && yShape[0] > 0 && yShape[1] > 0) {
    const rows = yShape[0];
    const cols = yShape[1];
    if (
      Number.isSafeInteger(rows) &&
      Number.isSafeInteger(cols) &&
      rows <= y.length &&
      cols <= Math.floor(y.length / rows)
    ) {
      if (rows === n && cols !== n) {
        // Shape [N, S]: column-major series extraction per sample row.
        for (let s = 0; s < cols; s++) {
          const values = new Array<number>(n);
          for (let i = 0; i < n; i++) {
            values[i] = Number(y[i * cols + s]);
          }
          series.push({
            label: labels[s] ?? `series ${s + 1}`,
            values,
          });
        }
        return { x: xOut, series };
      }
      // Shape [S, N] (including S === N square fallback).
      const count = Math.min(n, cols);
      for (let s = 0; s < rows; s++) {
        const values = new Array<number>(count);
        for (let i = 0; i < count; i++) {
          values[i] = Number(y[s * cols + i]);
        }
        series.push({
          label: labels[s] ?? `series ${s + 1}`,
          values,
        });
      }
      return { x: xOut.slice(0, count), series };
    }
  }

  const count = Math.min(n, y.length);
  const values = new Array<number>(count);
  for (let i = 0; i < count; i++) {
    values[i] = Number(y[i]);
  }
  series.push({
    label: labels[0] ?? "series 1",
    values,
  });
  return { x: xOut.slice(0, count), series };
}

export function rgbaFromImageBlob(
  bytes: Uint8Array,
  dtype: string,
  shape: readonly number[],
): DecodedRgbaImage | null {
  if (dtype !== "uint8" || shape.length !== 3) {
    return null;
  }
  const height = shape[0];
  const width = shape[1];
  const channels = shape[2];
  if (
    !Number.isInteger(height) ||
    !Number.isInteger(width) ||
    height <= 0 ||
    width <= 0 ||
    (channels !== 3 && channels !== 4)
  ) {
    return null;
  }
  const pixelCount = width * height;
  if (bytes.byteLength < pixelCount * channels) {
    return null;
  }
  if (channels === 4) {
    const rgba = new Uint8ClampedArray(pixelCount * 4);
    rgba.set(bytes.subarray(0, pixelCount * 4));
    return { width, height, rgba };
  }
  const rgba = new Uint8ClampedArray(pixelCount * 4);
  writeRgbPixels(bytes, rgba);
  return { width, height, rgba };
}

export function writeRgbPixels(bytes: Uint8Array, rgba: Uint8ClampedArray) {
  for (let src = 0, dst = 0; dst < rgba.length; src += 3, dst += 4) {
    rgba[dst] = bytes[src];
    rgba[dst + 1] = bytes[src + 1];
    rgba[dst + 2] = bytes[src + 2];
    rgba[dst + 3] = 255;
  }
}

export interface GuiNodeTreeShape<
  T extends { id: string; children: readonly T[] },
> {
  rootIds: string[];
  byId: Map<string, T>;
}

export function indexGuiNodes<T extends { id: string; children: readonly T[] }>(
  roots: readonly T[],
): GuiNodeTreeShape<T> {
  const byId = new Map<string, T>();
  const visit = (node: T) => {
    byId.set(node.id, node);
    for (const child of node.children) visit(child);
  };
  const rootIds: string[] = [];
  for (const root of roots) {
    rootIds.push(root.id);
    visit(root);
  }
  return { rootIds, byId };
}

export function filterGuiRootIds<T extends { id: string; children: readonly T[] }>(
  indexed: GuiNodeTreeShape<T>,
  rootId?: string,
): string[] {
  if (!rootId) return indexed.rootIds;
  return indexed.byId.has(rootId) ? [rootId] : [];
}
