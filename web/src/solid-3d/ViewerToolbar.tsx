/**
 * ViewerToolbar — Floating vertical toolbar on the 3D canvas.
 */

import * as THREE from "three";
import {
  type Component,
  createEffect,
  onCleanup,
  onMount,
  Show,
} from "solid-js";
import { useThree } from "../three/useThree.ts";
import { LucideIcon } from "../utils/LucideIcon.tsx";
import HoverTooltip from "../solid-components/HoverTooltip.tsx";
import { toolbarButton } from "../solid-components/ComponentStyles.css.ts";
import {
  useViewer,
  useViewerViewportMutable,
} from "../context/ViewerContext.tsx";

function saveCanvasAsPng(canvas: HTMLCanvasElement | null | undefined) {
  if (!canvas) return;
  const supportsFileSystemAccess = "showSaveFilePicker" in window &&
    (() => {
      try {
        return globalThis.self === globalThis.top;
      } catch {
        return false;
      }
    })();

  if (supportsFileSystemAccess) {
    const fileHandlePromise = showSaveFilePicker({
      suggestedName: "render.png",
      types: [{ accept: { "image/png": [".png"] } }],
    });
    canvas.toBlob(async (blob) => {
      if (!blob) return;
      const handle = await fileHandlePromise;
      const w = await handle.createWritable();
      await w.write(blob);
      await w.close();
    });
  } else {
    canvas.toBlob((blob) => {
      if (!blob) return;
      const href = URL.createObjectURL(blob);
      const a = document.createElement("a");
      a.href = href;
      a.download = "render.png";
      document.body.appendChild(a);
      a.click();
      document.body.removeChild(a);
      URL.revokeObjectURL(href);
    });
  }
}

const TOOLBAR_STYLE = {
  position: "absolute",
  top: "var(--viser-spacing-sm, 8px)",
  left: "var(--viser-spacing-sm, 8px)",
  "z-index": "200",
  display: "flex",
  "flex-direction": "column",
  gap: "var(--viser-spacing-xxs, 2px)",
  padding: "var(--viser-spacing-xs, 4px)",
  color:
    "var(--vscode-editorWidget-foreground, var(--vscode-editor-foreground))",
  "background-color":
    "var(--vscode-editorWidget-background, var(--vscode-editor-background))",
  border:
    "1px solid var(--vscode-editorWidget-border, var(--vscode-editorWidget-foreground))",
  "border-radius": "var(--viser-radius-sm, 6px)",
  "pointer-events": "auto",
  "backdrop-filter": "blur(8px)",
} as const;

interface ToolbarButtonProps {
  icon: string;
  tooltip: string;
  active: () => boolean;
  onClick: () => void;
  toggle?: boolean;
}

const ToolbarButton: Component<ToolbarButtonProps> = (props) => {
  return (
    <HoverTooltip text={props.tooltip} popup>
      <button
        type="button"
        class={toolbarButton}
        data-active={props.active() || undefined}
        aria-label={props.tooltip}
        aria-pressed={props.toggle ? props.active() : undefined}
        onClick={props.onClick}
        style={{ color: "inherit" }}
      >
        <LucideIcon name={props.icon} size={16} />
      </button>
    </HoverTooltip>
  );
};

export const ViewerToolbar: Component = () => {
  const viewer = useViewer();
  const viewport = useViewerViewportMutable();

  const showGrid = () => viewer.showGrid();
  const showAxes = () => viewer.showAxes();
  const showStats = () => viewer.devSettingsStore.state.showStats;
  const showCrosshair = () => viewer.showOrbitOriginTool();
  const showTimelineToggle = () =>
    viewer.timelineOverlayController() !== null &&
    viewer.timelineOverlayController()!.visible();
  const timelinePanelOpen = () => viewer.timelinePanelOpen();

  return (
    <div
      style={TOOLBAR_STYLE}
      data-viewer-toolbar
      onClick={(e) => e.stopPropagation()}
      onPointerDown={(e) => e.stopPropagation()}
    >
      <ToolbarButton
        icon="grid-3x3"
        tooltip="Toggle Grid"
        active={showGrid}
        onClick={() => viewer.setShowGrid((v) => !v)}
        toggle
      />
      <ToolbarButton
        icon="axis-3d"
        tooltip="Toggle Axes"
        active={showAxes}
        onClick={() => viewer.setShowAxes((v) => !v)}
        toggle
      />
      <ToolbarButton
        icon="bar-chart-3"
        tooltip="Toggle Stats"
        active={showStats}
        onClick={() => viewer.devSettingsStore.actions.setShowStats(!showStats())}
        toggle
      />
      <ToolbarButton
        icon="crosshair"
        tooltip="Toggle Crosshair"
        active={showCrosshair}
        onClick={() => viewer.setShowOrbitOriginTool((v) => !v)}
        toggle
      />
      <ToolbarButton
        icon="camera"
        tooltip="Save Image"
        active={() => false}
        onClick={() => saveCanvasAsPng(viewport.canvas)}
      />
      <Show when={showTimelineToggle()}>
        <ToolbarButton
          icon="film"
          tooltip="Toggle Timeline"
          active={timelinePanelOpen}
          onClick={() => viewer.setTimelinePanelOpen((open) => !open)}
          toggle
        />
      </Show>
      <ToolbarButton
        icon="home"
        tooltip="Reset View"
        active={() => false}
        onClick={() => viewport.resetCameraView?.()}
      />

      <Show when={viewer.layer1SessionActive()}>
        <div
          style={{
            height: "1px",
            margin: "var(--viser-spacing-xxs, 2px) var(--viser-spacing-xs, 4px)",
            "background-color":
              "var(--vscode-editorWidget-border, rgba(255,255,255,0.1))",
          }}
        />
        <ToolbarButton
          icon="move"
          tooltip="Move (W)"
          active={() => viewer.layer1GizmoMode() === "translate"}
          onClick={() => viewer.setLayer1GizmoMode("translate")}
          toggle
        />
        <ToolbarButton
          icon="rotate-cw"
          tooltip="Rotate (E)"
          active={() => viewer.layer1GizmoMode() === "rotate"}
          onClick={() => viewer.setLayer1GizmoMode("rotate")}
          toggle
        />
        <ToolbarButton
          icon="maximize-2"
          tooltip="Scale (R)"
          active={() => viewer.layer1GizmoMode() === "scale"}
          onClick={() => viewer.setLayer1GizmoMode("scale")}
          toggle
        />
      </Show>
    </div>
  );
};

export const ViewerHelpers: Component = () => {
  const viewer = useViewer();
  const three = useThree();

  let gridHelper: THREE.GridHelper | null = null;
  let axesHelper: THREE.AxesHelper | null = null;

  onMount(() => {
    const scene = three.scene;
    if (!scene) return;

    gridHelper = new THREE.GridHelper(20, 20, 0x888888, 0x444444);
    gridHelper.material.transparent = true;
    (gridHelper.material as THREE.Material).opacity = 0.4;
    (gridHelper.material as THREE.Material).depthWrite = false;

    axesHelper = new THREE.AxesHelper(1.0);

    scene.add(gridHelper);
    scene.add(axesHelper);

    createEffect(() => {
      if (gridHelper) gridHelper.visible = viewer.showGrid();
    });
    createEffect(() => {
      if (axesHelper) axesHelper.visible = viewer.showAxes();
    });

    onCleanup(() => {
      if (gridHelper) {
        scene.remove(gridHelper);
        gridHelper.geometry.dispose();
        (gridHelper.material as THREE.Material).dispose();
      }
      if (axesHelper) {
        scene.remove(axesHelper);
        axesHelper.geometry.dispose();
        (axesHelper.material as THREE.Material).dispose();
      }
    });
  });

  return null;
};
