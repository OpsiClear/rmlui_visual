import {
  Component,
  createEffect,
  createMemo,
  createSignal,
  onCleanup,
  Show,
} from "solid-js";
import { LucideIcon } from "../utils/LucideIcon.tsx";
import HoverTooltip from "./HoverTooltip.tsx";
import { GuiPlotlyMessage } from "../WebsocketMessages.ts";
import { ViserDisplayComponent } from "./common.tsx";
import { folderWrapper } from "./Folder.css.ts";
import { useGuiConfig } from "./hooks/index.ts";
import {
  buildPlotlyLayout,
  parsePlotlyPayload,
  type PlotlyPayload,
} from "./plottingUtils.ts";

interface PlotWithAspectProps {
  jsonStr: string;
  aspectRatio: number;
  onExpand?: () => void;
}

const PlotWithAspect: Component<PlotWithAspectProps> = (props) => {
  const [isHovered, setIsHovered] = createSignal(false);
  const [containerWidth, setContainerWidth] = createSignal(0);
  let plotRef: HTMLDivElement | undefined;
  let containerRef: HTMLDivElement | undefined;

  const plotJson = createMemo<PlotlyPayload | null>(() => {
    return parsePlotlyPayload(props.jsonStr);
  });

  // Handle resize observer
  createEffect(() => {
    const plot = plotJson();
    if (!containerRef || !plot) return;

    const resizeObserver = new ResizeObserver((entries) => {
      for (const entry of entries) {
        setContainerWidth(entry.contentRect.width);
      }
    });

    resizeObserver.observe(containerRef);
    setContainerWidth(containerRef.getBoundingClientRect().width);

    onCleanup(() => {
      resizeObserver.disconnect();
    });
  });

  // Update plot when width or data changes
  createEffect(() => {
    const width = containerWidth();
    const plot = plotJson();
    if (!plotRef) return;
    if (!plot) {
      // @ts-expect-error Plotly is hydrated via dynamic eval at runtime, so the global has no static type.
      Plotly.purge(plotRef);
      return;
    }
    if (width === 0) return;

    const layout = buildPlotlyLayout(plot.layout, width, props.aspectRatio);

    // @ts-expect-error Plotly is hydrated via dynamic eval at runtime, so the global has no static type.
    Plotly.react(plotRef, plot.data ?? [], layout, plot.config);
  });

  onCleanup(() => {
    if (!plotRef) return;
    // @ts-expect-error Plotly is hydrated via dynamic eval at runtime, so the global has no static type.
    Plotly.purge(plotRef);
  });

  return (
    <div
      ref={containerRef}
      class={folderWrapper}
      style={{
        position: "relative",
        border: "1px solid var(--vscode-panel-border)",
        display: plotJson() ? undefined : "none",
      }}
      onMouseEnter={() => props.onExpand && setIsHovered(true)}
      onMouseLeave={() => props.onExpand && setIsHovered(false)}
    >
      <div ref={plotRef} />
      <Show when={props.onExpand && isHovered()}>
        <HoverTooltip text="Expand plot" popup>
          <button
            type="button"
            onClick={props.onExpand}
            style={{
              position: "absolute",
              bottom: "8px",
              right: "8px",
              background: "rgba(255, 255, 255, 0.9)",
              "backdrop-filter": "blur(4px)",
              "z-index": "var(--viser-zIndex-base, 1)",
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

const PlotlyComponent: Component<{ uuid: string }> = (props) => {
  const { config, visible } = useGuiConfig<GuiPlotlyMessage>(props.uuid);

  const [opened, setOpened] = createSignal(false);

  return (
    <Show when={visible()}>
      <ViserDisplayComponent>
        <PlotWithAspect
          jsonStr={config()?.props?._plotly_json_str ?? ""}
          aspectRatio={config()?.props?.aspect ?? 1}
          onExpand={() => setOpened(true)}
        />

        {/* Modal - Note: This is a simplified implementation. For production, use a proper modal component */}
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
              <PlotWithAspect
                jsonStr={config()?.props?._plotly_json_str ?? ""}
                aspectRatio={config()?.props?.aspect ?? 1}
              />
            </div>
          </div>
        </Show>
      </ViserDisplayComponent>
    </Show>
  );
};

export default PlotlyComponent;
