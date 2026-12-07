export interface PlotlyPayload {
  data?: unknown[];
  layout?: Record<string, unknown>;
  config?: Record<string, unknown>;
}

export function parsePlotlyPayload(
  jsonStr: string,
  logError: (error: unknown) => void = (error) =>
    console.error("Failed to parse Plotly payload:", error),
): PlotlyPayload | null {
  if (jsonStr === "") return null;
  try {
    return JSON.parse(jsonStr) as PlotlyPayload;
  } catch (error) {
    logError(error);
    return null;
  }
}

export function buildPlotlyLayout(
  layout: Record<string, unknown> | undefined,
  width: number,
  aspectRatio: number,
): Record<string, unknown> {
  return {
    ...(layout ?? {}),
    uirevision: "true",
    width,
    height: width * aspectRatio,
  };
}

export function getUplotOptionsKey<
  T extends {
    width?: unknown;
    height?: unknown;
  },
>(
  options: T,
) {
  const { width: _width, height: _height, ...rest } = options;
  return JSON.stringify(rest);
}
