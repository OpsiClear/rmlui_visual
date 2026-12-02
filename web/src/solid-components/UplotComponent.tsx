import {
  Component,
  createEffect,
  createMemo,
  createSignal,
  on,
  onCleanup,
  onMount,
  Show,
} from "solid-js";
import { LucideIcon } from "../utils/LucideIcon.tsx";
import HoverTooltip from "./HoverTooltip.tsx";
import "uplot/dist/uPlot.min.css";
import "./UplotComponent.css";
import { GuiUplotMessage } from "../WebsocketMessages.ts";
import { ViserDisplayComponent } from "./common.tsx";
import { folderWrapper } from "./Folder.css.ts";
import uPlot from "uplot";
import { useTheme } from "../theme/ThemeProvider.tsx";
import { useGuiConfig } from "./hooks/index.ts";
import { getUplotOptionsKey } from "./plottingUtils.ts";

interface PlotComponentProps {
  props: GuiUplotMessage["props"];
  onExpand?: () => void;
}

/**
 * Native SolidJS wrapper for uPlot (replacing uplot-react)
 */
const SolidUplot: Component<{
  options: uPlot.Options;
  optionsKey: string;
  data: uPlot.AlignedData;
  onCreate?: (chart: uPlot) => void;
  onDelete?: () => void;
  resetScales?: boolean;
}> = (props) => {
  let containerRef: HTMLDivElement | undefined;
  let chartRef: uPlot | undefined;

  const recreateChart = () => {
    if (!containerRef) return;

    if (chartRef) {
      props.onDelete?.();
      chartRef.destroy();
    }

    chartRef = new uPlot(props.options, props.data, containerRef);
    props.onCreate?.(chartRef);
  };

  onMount(() => {
    recreateChart();
  });

  // Handle data updates
  createEffect(() => {
    if (chartRef && props.data) {
      chartRef.setData(props.data, props.resetScales !== false);
    }
  });

  // Handle options updates (recreate chart)
  createEffect(() => {
    const options = props.options;
    if (chartRef && containerRef && options.width && options.height) {
      chartRef.setSize({
        width: options.width,
        height: options.height as number,
      });
    }
  });

  // Recreate the chart when non-size options change.
  createEffect(on(() => props.optionsKey, () => {
    if (!containerRef) return;
    recreateChart();
  }, { defer: true }));

  onCleanup(() => {
    if (chartRef) {
      props.onDelete?.();
      chartRef.destroy();
      chartRef = undefined;
    }
  });

  return <div ref={containerRef} />;
};

// Individual plot component.
const PlotComponent: Component<PlotComponentProps> = (props) => {
  const [isHovered, setIsHovered] = createSignal(false);
  const [containerWidth, setContainerWidth] = createSignal(0);
  const [plotObj, setPlotObj] = createSignal<uPlot>();
  let containerRef: HTMLDivElement | undefined;

  // Get theme from ThemeProvider for dark mode support
  const theme = useTheme();
  const colorScheme = () => theme.resolvedMode();
  const textColor = () =>
    colorScheme() === "dark"
      ? "var(--vscode-descriptionForeground)"
      : "var(--vscode-foreground)";
  const gridColor = () =>
    colorScheme() === "dark"
      ? "rgba(255, 255, 255, 0.03)"
      : "var(--vscode-panel-border)";

  // Handle resize observer
  createEffect(() => {
    if (!containerRef) return;

    const resizeObserver = new ResizeObserver((entries) => {
      for (const entry of entries) {
        setContainerWidth(entry.contentRect.width);
      }
    });

    resizeObserver.observe(containerRef);

    onCleanup(() => {
      resizeObserver.disconnect();
    });
  });

  // Convert inputs to Float64Array once per update.
  const processedData = createMemo(() => {
    const convertedData = props.props.data.map((array: Uint8Array) => {
      return new Float64Array(
        array.buffer.slice(
          array.byteOffset,
          array.byteOffset + array.byteLength,
        ),
      );
    });
    let xMin = Infinity;
    let xMax = -Infinity;
    for (const val of convertedData[0]) {
      if (val < xMin) xMin = val;
      if (val > xMax) xMax = val;
    }
    return { data: convertedData as uPlot.AlignedData, xMin, xMax };
  });

  // Build uPlot options from the props.
  const plotOptions = createMemo(() => {
    // Process axes to add theme-aware defaults if not specified by user.
    let processedAxes = props.props.axes as any;
    if (processedAxes === undefined || processedAxes === null) {
      processedAxes = [
        { stroke: textColor(), grid: { stroke: gridColor(), show: true } },
        { stroke: textColor(), grid: { stroke: gridColor(), show: true } },
      ];
    } else {
      processedAxes = processedAxes.map((axis: any) => {
        if (axis === undefined || axis === null) return axis;

        const result = { ...axis };

        if (result.stroke === undefined) {
          result.stroke = textColor();
        }

        if (result.grid === undefined) {
          result.grid = { stroke: gridColor() };
        } else if (result.grid !== null && result.grid.stroke === undefined) {
          result.grid = { ...result.grid, stroke: gridColor() };
        }

        if (result.ticks === undefined) {
          result.ticks = { stroke: textColor() };
        } else if (result.ticks !== null && result.ticks.stroke === undefined) {
          result.ticks = { ...result.ticks, stroke: textColor() };
        }

        return result;
      });
    }

    const width = containerWidth();
    return {
      width: width,
      height: (width / props.props.aspect) as any,
      title: props.props.title || undefined,
      mode: props.props.mode || undefined,
      series: (props.props.series as any) || [],
      cursor: (props.props.cursor as any) || undefined,
      bands: props.props.bands || undefined,
      scales: props.props.scales || undefined,
      axes: processedAxes,
      legend: (props.props.legend as any) || undefined,
      focus: props.props.focus || undefined,
      padding: [0, 24, 0, 0] as [number, number, number, number],
    } as uPlot.Options;
  });

  const plotOptionsKey = createMemo(() => {
    return getUplotOptionsKey(plotOptions());
  });

  // Manual scale reset logic
  let xScaleState = {
    relMin: 0.0,
    relMax: 1.0,
  };

  createEffect(() => {
    const plot = plotObj();
    const { xMin, xMax } = processedData();
    if (!plot) return;
    const xScaleKey = Object.keys(plot.scales)[0];
    const xScale = plot.scales[xScaleKey];
    if (xScale.auto === false) {
      return;
    }
    const span = xMax - xMin;
    plot.setScale(xScaleKey, {
      min: xMin + xScaleState.relMin * span,
      max: xMin + xScaleState.relMax * span,
    });

    onCleanup(() => {
      xScaleState = {
        relMin: ((xScale.min ?? 0.0) - xMin) / span,
        relMax: ((xScale.max ?? 1.0) - xMin) / span,
      };
    });
  });

  return (
    <div
      ref={containerRef}
      class={`${folderWrapper} uplot-container`}
      style={{
        position: "relative",
        border: "1px solid var(--vscode-panel-border)",
      }}
      onMouseEnter={() => props.onExpand && setIsHovered(true)}
      onMouseLeave={() => props.onExpand && setIsHovered(false)}
    >
      <Show when={containerWidth() > 0 && plotOptions()}>
        <SolidUplot
          resetScales={false}
          onCreate={(chart: uPlot) => {
            setPlotObj(chart);
          }}
          onDelete={() => {
            setPlotObj(undefined);
          }}
          optionsKey={plotOptionsKey()}
          options={plotOptions()}
          data={processedData().data}
        />
      </Show>
      <Show when={props.onExpand && isHovered()}>
        <HoverTooltip text="Expand plot" popup>
          <button
            type="button"
            onClick={props.onExpand}
            style={{
              position: "absolute",
              top: "8px",
              right: "8px",
              background: colorScheme() === "dark"
                ? "rgba(255, 255, 255, 0.1)"
                : "rgba(255, 255, 255, 0.9)",
              "backdrop-filter": "blur(4px)",
              border: "none",
              padding: "0.25em",
              cursor: "pointer",
              "border-radius": "4px",
              display: "flex",
              "align-items": "center",
              "justify-content": "center",
            }}
          >
            <LucideIcon name="maximize-2" size={14} stroke-width={2} />
          </button>
        </HoverTooltip>
      </Show>
    </div>
  );
};

const UplotComponent: Component<{ uuid: string }> = (props) => {
  const { config, visible } = useGuiConfig<GuiUplotMessage>(props.uuid);

  const [opened, setOpened] = createSignal(false);

  // Create a derived props object for PlotComponent
  const plotProps = () => config()?.props;

  return (
    <Show when={visible()}>
      <ViserDisplayComponent>
        {/* Small plot with expand button. */}
        <Show when={plotProps()}>
          {(p) => (
            <PlotComponent
              props={p()}
              onExpand={() => setOpened(true)}
            />
          )}
        </Show>

        {/* Modal with larger plot - simplified implementation */}
        <Show when={opened()}>
          <div
            style={{
              position: "fixed",
              top: 0,
              left: 0,
              right: 0,
              bottom: 0,
              background: "rgba(0, 0, 0, 0.5)",
              display: "flex",
              "align-items": "center",
              "justify-content": "center",
              "z-index": "var(--viser-zIndex-modal)",
            }}
            onClick={() => setOpened(false)}
          >
            <div
              style={{
                background: "var(--vscode-editor-background)",
                padding: "2em",
                "border-radius": "8px",
                "max-width": "90vw",
                "max-height": "90vh",
                overflow: "auto",
              }}
              onClick={(e) => e.stopPropagation()}
            >
              <Show when={plotProps()}>
                {(p) => <PlotComponent props={p()} />}
              </Show>
            </div>
          </div>
        </Show>
      </ViserDisplayComponent>
    </Show>
  );
};

export default UplotComponent;
