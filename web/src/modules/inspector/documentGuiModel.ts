export interface DecodedPlotSeries {
  x: number[];
  series: Array<{ label: string; values: number[] }>;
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
  for (let i = 0; i < pixelCount; i++) {
    const src = i * 3;
    const dst = i * 4;
    rgba[dst] = bytes[src];
    rgba[dst + 1] = bytes[src + 1];
    rgba[dst + 2] = bytes[src + 2];
    rgba[dst + 3] = 255;
  }
  return { width, height, rgba };
}

export interface GuiNodeTreeShape<T extends { id: string; children: readonly T[] }> {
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
