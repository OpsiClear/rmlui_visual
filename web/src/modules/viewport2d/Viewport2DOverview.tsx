import { onCleanup, Show } from "solid-js";
import type { Viewport2DCamera } from "../../workbench/types.ts";
import { t } from "../../workbench/locale.ts";
import { overviewCenter, overviewFrame, type OverviewLayout } from "./overviewGeometry.ts";

interface Props {
  overview: OverviewLayout | undefined;
  camera: Viewport2DCamera;
  changeCamera: (camera: Viewport2DCamera, report?: boolean, immediate?: boolean) => void;
  onDraggingChange?: (dragging: boolean) => void;
  canvas: HTMLCanvasElement;
}

function placement({ box }: OverviewLayout) {
  const { pixelWidth, pixelHeight, offset, padding, width, height, dpr } = box;
  const margin = offset - padding;
  return {
    right: `${100 * margin / pixelWidth}%`,
    top: `${100 * margin / pixelHeight}%`,
    width: `${100 * (width + 2 * padding) / pixelWidth}%`,
    height: `${100 * (height + 2 * padding) / pixelHeight}%`,
    "--overview-padding": `${padding / dpr}px`,
  };
}

export function Viewport2DOverview(props: Props) {
  function center(event: PointerEvent & { currentTarget: SVGSVGElement }, immediate: boolean) {
    const map = props.overview;
    if (!map || !event.currentTarget.hasPointerCapture(event.pointerId)) return;
    const rect = event.currentTarget.getBoundingClientRect();
    if (!rect.width || !rect.height) return;
    props.changeCamera(overviewCenter(map, props.camera, rect, event.clientX, event.clientY), true, immediate);
  }

  function finish(event: PointerEvent & { currentTarget: SVGSVGElement }) {
    if (event.currentTarget.hasPointerCapture(event.pointerId)) {
      center(event, true);
      event.currentTarget.releasePointerCapture(event.pointerId);
    }
    props.onDraggingChange?.(false);
  }

  return (
    <Show when={props.overview}>
      {(map) => {
        onCleanup(() => props.onDraggingChange?.(false));
        return (
          <div class="rvis-viewport2d-overview" style={placement(map())}>
          <svg
            role="img"
            aria-label={t("Image overview")}
            aria-description={t("The outline marks the visible area. Click or drag to center the view, or use the arrow keys in the viewport to pan.")}
            width="100%"
            height="100%"
            viewBox={`0 0 ${map().box.width} ${map().box.height}`}
            preserveAspectRatio="none"
            onPointerDown={(event) => {
              if (!event.isPrimary || event.button !== 0) return;
              event.preventDefault();
              props.canvas.focus({ preventScroll: true });
              event.currentTarget.setPointerCapture(event.pointerId);
              props.onDraggingChange?.(true);
              center(event, false);
            }}
            onPointerMove={(event) => center(event, false)}
            onPointerUp={finish}
            onPointerCancel={() => props.onDraggingChange?.(false)}
            onLostPointerCapture={() => props.onDraggingChange?.(false)}
          >
            <polygon
              points={overviewFrame(map(), props.camera).join(" ")}
              stroke-width={map().box.stroke}
              stroke-linejoin={props.camera.rotationDeg % 90 ? "round" : "miter"}
              shape-rendering={props.camera.rotationDeg % 90 ? "auto" : "crispEdges"}
            />
          </svg>
        </div>
        );
      }}
    </Show>
  );
}
