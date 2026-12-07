/**
 * ViewerToolbar — Floating vertical toolbar on the 3D canvas.
 *
 * Positioned at the top-left of the ViewerCanvas div. Provides quick
 * access to 3D viewer tools and a scene tree flyout popup.
 */

import * as THREE from "three";
import {
  Component,
  createEffect,
  createSignal,
  For,
  onCleanup,
  onMount,
  Show,
} from "solid-js";
import { useThree } from "../three/useThree.ts";
import { computeT_threeworld_world } from "../SolidWorldTransformUtils.ts";
import { LucideIcon } from "../utils/LucideIcon.tsx";
import HoverTooltip from "../solid-components/HoverTooltip.tsx";
import { toolbarButton } from "../solid-components/ComponentStyles.css.ts";
import {
  useViewer,
  useViewerViewportMutable,
} from "../context/ViewerContext.tsx";
import { useComposedApp } from "../apps/hooks/useAppState.ts";
import type { Viewer3DComposition } from "../apps/core/viewer3d.ts";
import SceneTreeTable from "../solid-control-panel/SceneTreeTable.tsx";

/** Save the canvas as a PNG file. */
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
    // The global `showSaveFilePicker` is declared in src/vite-env.d.ts.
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

// ============================================================================
// Styles
// ============================================================================

// The toolbar sits on the LEFT edge of the canvas so it never collides
// with the right panel's collapse / resize handle. Flyouts open to the
// right (into the canvas) for the same reason.
//
// Colors fall through editorWidget → editor.* so light themes that don't
// override editorWidget land on a light bg with proper foreground contrast,
// instead of the previous dark-only hardcoded fallbacks.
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

const FLYOUT_STYLE = {
  position: "absolute",
  left: "calc(100% + 6px)",
  top: "0",
  width: "260px",
  "max-height": "60vh",
  "overflow-y": "auto",
  color:
    "var(--vscode-editorWidget-foreground, var(--vscode-editor-foreground))",
  "background-color":
    "var(--vscode-editorWidget-background, var(--vscode-editor-background))",
  border:
    "1px solid var(--vscode-editorWidget-border, var(--vscode-editorWidget-foreground))",
  "border-radius": "var(--viser-radius-sm, 6px)",
  "box-shadow": "var(--viser-shadow-dropdown, 0 4px 16px rgba(0,0,0,0.18))",
  "z-index": "300",
  "pointer-events": "auto",
} as const;

// ============================================================================
// ToolbarButton helper
// ============================================================================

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
        // Inherit the toolbar wrapper's themed foreground (which itself
        // resolves through editorWidget → editor.foreground) so the icon
        // is readable on both dark and light themes.
        style={{ color: "inherit" }}
      >
        <LucideIcon name={props.icon} size={16} />
      </button>
    </HoverTooltip>
  );
};

// ============================================================================
// ViewerToolbar
// ============================================================================

export const ViewerToolbar: Component = () => {
  const viewer = useViewer();
  const viewport = useViewerViewportMutable();
  const [sceneTreeOpen, setSceneTreeOpen] = createSignal(false);
  const [sceneManagerOpen, setSceneManagerOpen] = createSignal(false);

  // Access Viewer3D client state for grid/axes toggles.
  const viewer3dApp = useComposedApp<Viewer3DComposition>("viewer3d");
  const getClientStore = () => viewer3dApp()?.clientState;

  const showGrid = () => getClientStore()?.state.showGrid ?? true;
  const showAxes = () => getClientStore()?.state.showAxes ?? true;
  const showStats = () => viewer.devSettingsStore.state.showStats;
  const showCrosshair = () => viewer.showOrbitOriginTool();
  const showTimelineToggle = () =>
    viewer.timelineOverlayController() !== null &&
    viewer.timelineOverlayController()!.visible();
  const timelinePanelOpen = () => viewer.timelinePanelOpen();

  const toggleGrid = () => {
    getClientStore()?.set("showGrid", !showGrid());
  };
  const toggleAxes = () => {
    getClientStore()?.set("showAxes", !showAxes());
  };
  const toggleStats = () => {
    viewer.devSettingsStore.actions.setShowStats(!showStats());
  };
  const toggleCrosshair = () => {
    viewer.setShowOrbitOriginTool((v) => !v);
  };

  // Close flyout when clicking outside.
  const handleDocClick = (e: MouseEvent) => {
    const target = e.target as HTMLElement;
    if (!target.closest("[data-viewer-toolbar]")) {
      setSceneTreeOpen(false);
    }
  };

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
        onClick={toggleGrid}
        toggle
      />
      <ToolbarButton
        icon="axis-3d"
        tooltip="Toggle Axes"
        active={showAxes}
        onClick={toggleAxes}
        toggle
      />
      <ToolbarButton
        icon="bar-chart-3"
        tooltip="Toggle Stats"
        active={showStats}
        onClick={toggleStats}
        toggle
      />
      <ToolbarButton
        icon="crosshair"
        tooltip="Toggle Crosshair"
        active={showCrosshair}
        onClick={toggleCrosshair}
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

      {/* Separator */}
      <div
        style={{
          height: "1px",
          margin: "var(--viser-spacing-xxs, 2px) var(--viser-spacing-xs, 4px)",
          "background-color":
            "var(--vscode-editorWidget-border, rgba(255,255,255,0.1))",
        }}
      />

      {/* Scene Tree toggle */}
      <ToolbarButton
        icon="list-tree"
        tooltip="Scene Tree"
        active={sceneTreeOpen}
        onClick={() => {
          const opening = !sceneTreeOpen();
          setSceneTreeOpen(opening);
          if (opening) {
            document.addEventListener("click", handleDocClick, { once: true });
          }
        }}
      />

      {/* Scene Tree flyout */}
      <Show when={sceneTreeOpen()}>
        <div style={FLYOUT_STYLE} data-viewer-toolbar>
          <div
            style={{
              padding: "6px 10px",
              "font-size": "11px",
              "font-weight": "600",
              "letter-spacing": "0.05em",
              "text-transform": "uppercase",
              color: "var(--vscode-descriptionForeground, #888)",
              "border-bottom":
                "1px solid var(--vscode-editorWidget-border, rgba(255,255,255,0.1))",
            }}
          >
            Scene Tree
          </div>
          <SceneTreeTable />
        </div>
      </Show>

      {/* Scene Manager — only show button when multiple scenes exist */}
      <Show when={viewer.sceneManager.scenes().length > 1}>
        <ToolbarButton
          icon="layers"
          tooltip="Scene Manager"
          active={sceneManagerOpen}
          onClick={() => {
            const opening = !sceneManagerOpen();
            setSceneManagerOpen(opening);
            if (opening) {
              setSceneTreeOpen(false);
              document.addEventListener("click", (e: MouseEvent) => {
                const target = e.target as HTMLElement;
                if (!target.closest("[data-viewer-toolbar]")) {
                  setSceneManagerOpen(false);
                }
              }, { once: true });
            }
          }}
        />

        {/* Scene Manager flyout */}
        <Show when={sceneManagerOpen()}>
          <div style={FLYOUT_STYLE} data-viewer-toolbar>
            <div
              style={{
                padding: "6px 10px",
                "font-size": "11px",
                "font-weight": "600",
                "letter-spacing": "0.05em",
                "text-transform": "uppercase",
                color: "var(--vscode-descriptionForeground, #888)",
                "border-bottom":
                  "1px solid var(--vscode-editorWidget-border, rgba(255,255,255,0.1))",
              }}
            >
              Scenes
            </div>
            <SceneManagerPanel />
          </div>
        </Show>
      </Show>
    </div>
  );
};

// ============================================================================
// SceneManagerPanel — Lists all scenes with visibility toggle and delete.
// ============================================================================

const SceneManagerPanel: Component = () => {
  const sm = useViewer().sceneManager;

  return (
    <div style={{ "max-height": "50vh", "overflow-y": "auto" }}>
      <For each={sm.scenes()}>
        {(scene) => {
          const visible = () => !sm.hiddenIds().has(scene.id);
          const active = () => sm.activeSceneId() === scene.id;

          return (
            <div
              style={{
                display: "flex",
                "align-items": "center",
                gap: "6px",
                padding: "4px 10px",
                "font-size": "12px",
                cursor: "pointer",
                "background-color": active()
                  ? "var(--vscode-list-activeSelectionBackground, rgba(255,255,255,0.08))"
                  : "transparent",
              }}
              onClick={() => {
                if (!visible()) sm.toggleVisibility(scene.id);
                sm.setActiveSceneId(scene.id);
              }}
            >
              <HoverTooltip
                text={visible() ? "Hide from tabs" : "Show in tabs"}
                popup
              >
                <button
                  type="button"
                  style={{
                    display: "flex",
                    "align-items": "center",
                    "justify-content": "center",
                    width: "20px",
                    height: "20px",
                    border: "none",
                    background: "transparent",
                    color:
                      "var(--vscode-foreground, var(--vscode-editor-foreground))",
                    cursor: "pointer",
                    "border-radius": "3px",
                    padding: "0",
                    opacity: visible() ? "0.9" : "0.35",
                  }}
                  onClick={(e) => {
                    e.stopPropagation();
                    sm.toggleVisibility(scene.id);
                  }}
                >
                  {visible()
                    ? <LucideIcon name="eye" size={14} />
                    : <LucideIcon name="eye-off" size={14} />}
                </button>
              </HoverTooltip>

              <span
                style={{
                  flex: "1",
                  overflow: "hidden",
                  "text-overflow": "ellipsis",
                  opacity: visible() ? "1" : "0.5",
                }}
              >
                {scene.label}
              </span>
            </div>
          );
        }}
      </For>
    </div>
  );
};

// ============================================================================
// ViewerHelpers — Client-side grid and axes rendered in Three.js scene.
// Must be placed inside <Canvas> to access ThreeContext.
// ============================================================================

export const ViewerHelpers: Component = () => {
  const viewer = useViewer();
  const three = useThree();

  const viewer3dApp = useComposedApp<Viewer3DComposition>("viewer3d");
  const getClientStore = () => viewer3dApp()?.clientState;

  const showGrid = () => getClientStore()?.state.showGrid ?? true;
  const showAxes = () => getClientStore()?.state.showAxes ?? true;

  let gridHelper: THREE.GridHelper | null = null;
  let axesHelper: THREE.AxesHelper | null = null;

  // Use onMount to ensure Three.js context is fully ready
  // (matches OrbitOriginTool lifecycle pattern).
  onMount(() => {
    const scene = three.scene;
    if (!scene) return;

    // Create grid helper
    gridHelper = new THREE.GridHelper(20, 20, 0x888888, 0x444444);
    gridHelper.material.transparent = true;
    (gridHelper.material as THREE.Material).opacity = 0.4;
    (gridHelper.material as THREE.Material).depthWrite = false;

    // Create axes helper
    axesHelper = new THREE.AxesHelper(1.0);

    scene.add(gridHelper);
    scene.add(axesHelper);

    // Reactively update the world transform when the root node arrives.
    createEffect(() => {
      const rootNode = viewer.sceneTreeStore.domainState[""];
      if (!rootNode || !gridHelper || !axesHelper) return;

      const T = computeT_threeworld_world(viewer);
      const quat = new THREE.Quaternion().setFromRotationMatrix(T);
      gridHelper.quaternion.copy(quat);
      axesHelper.quaternion.copy(quat);
    });

    // Reactively toggle visibility.
    createEffect(() => {
      if (gridHelper) gridHelper.visible = showGrid();
    });
    createEffect(() => {
      if (axesHelper) axesHelper.visible = showAxes();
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
