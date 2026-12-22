/**
 * Viewer3DViewport - Native Layer 1 3D viewport component.
 */

import {
  type Component,
  createEffect,
  createMemo,
  createSignal,
  type JSX,
  onCleanup,
  onMount,
  Show,
} from "solid-js";
import * as THREE from "three";

import {
  useViewer,
  useViewerViewportMutable,
} from "../../session/ViewerContext.tsx";
import { Canvas, type ThreeState, useFrame, useThree } from "./three/index.ts";
import {
  bindThreeStateToViewerMutable,
  clearThreeStateFromViewerMutable,
} from "./three/viewerMutableBindings.ts";

import {
  projectDocumentViewportSettings,
  sameProjectedViewportSettings,
} from "../scene/documentSceneProjection.ts";
import { DocumentSceneLayer } from "./DocumentSceneLayer.tsx";
import { SynchronizedCameraControls } from "./CameraControls.tsx";
import { DEFAULT_VIEWPORT_CAMERA } from "./viewportCamera.ts";
import { DocumentViewportSettingsSync } from "./DocumentViewportSettingsSync.tsx";
import { OrbitOriginTool } from "./OrbitOriginTool.tsx";
import { WebGLStats } from "./WebGLStats.tsx";
import { ViewerHelpers, ViewerToolbar } from "./ViewerToolbar.tsx";
import { TimelineBar } from "../timeline/index.ts";
import { disposeTextureValue } from "./environmentRuntime.ts";
import HoverTooltip from "../../workbench/ui/HoverTooltip.tsx";
import { useUiDebugLabel } from "../../session/uiDebugLabel.ts";
import type { ViewLayout } from "../../workbench/viewLayout.ts";
import { t } from "../../workbench/locale.ts";

const ViewerCanvas: Component<{
  children?: JSX.Element;
  timelineLayout?: ViewLayout;
}> = (props) => {
  const viewer = useViewer();
  const viewport = useViewerViewportMutable();
  const debug = useUiDebugLabel();
  const settings = createMemo(
    () =>
      viewer.layer1SessionActive()
        ? projectDocumentViewportSettings({
          roots: viewer.documentStore.roots(),
          objects: viewer.documentStore.objects(),
          evaluatedValues: viewer.documentStore.evaluatedValues(),
          streamValues: viewer.documentStore.streamValues(),
        })
        : null,
    undefined,
    { equals: sameProjectedViewportSettings },
  );
  let canvasContainerRef: HTMLDivElement | undefined;
  let currentThreeState: Pick<ThreeState, "camera" | "gl" | "scene"> | null =
    null;
  const [renderFrame, setRenderFrame] = createSignal<
    ((state: ThreeState) => boolean) | undefined
  >(undefined);
  const setRenderFrameOverride = (
    callback: ((state: ThreeState) => boolean) | undefined,
  ) => {
    setRenderFrame(() => callback);
  };

  const handleCanvasCreated = (state: ThreeState) => {
    currentThreeState = state;
    bindThreeStateToViewerMutable({ viewport }, state);
  };

  onCleanup(() => {
    if (!currentThreeState) return;
    clearThreeStateFromViewerMutable({ viewport }, currentThreeState);
    currentThreeState = null;
  });

  return (
    <HoverTooltip text={debug.appendClientSuffix(t("3D Viewport"))} disabled={!viewer.devSettingsStore.state.showUiDebugLabels}>
      <div
        ref={canvasContainerRef}
        class="rvis-viewport3d"
        role="group"
        aria-label={t("3D viewport")}
        aria-description={[
          t("Use the arrow keys to orbit, plus or minus to zoom, and Shift-drag to pan. When the timeline is visible, Left and Right step frames instead."),
          viewer.layer1SessionActive() &&
          t("W, E and R select Translate, Rotate and Scale. B arms box selection. Escape cancels or returns to Select."),
        ].filter(Boolean).join(" ")}
        tabindex={0}
      >
        <Canvas
          camera={DEFAULT_VIEWPORT_CAMERA}
          gl={{ antialias: false, preserveDrawingBuffer: true }}
          pixelRatio={(dpr) => viewer.devSettingsStore.state.fixedDpr ?? Math.min(dpr || 1, 2)}
          style={{ width: "100%", height: "100%" }}
          renderFrame={(state) => renderFrame()?.(state) ?? false}
          shadows
          onCreated={handleCanvasCreated}
          onPointerDown={() => canvasContainerRef?.focus({ preventScroll: true })}
        >
          <BackgroundImage />
          <SceneContextSetter />
          <SynchronizedCameraControls activeCamera={settings()?.activeCamera ?? null} />
          <OrbitOriginTool />
          {props.children}
          <DocumentSceneLayer />
          <Show when={settings()}>
            {(current) => (
              <DocumentViewportSettingsSync
                settings={current()}
                setRenderFrame={setRenderFrameOverride}
              />
            )}
          </Show>
          <ViewerHelpers />
          <div class="rvis-viewport3d-overlay">
            <ViewerToolbar timelineLayout={props.timelineLayout} />
            <Show when={viewer.devSettingsStore.state.showStats}>
              <div class="rvis-viewport3d-stats-slot">
                <WebGLStats />
              </div>
            </Show>
          </div>
        </Canvas>
      </div>
    </HoverTooltip>
  );
};

const BackgroundImage: Component = () => {
  const viewport = useViewerViewportMutable();
  const three = useThree();
  let meshRef: THREE.Mesh | undefined;
  const lookdir = new THREE.Vector3();

  const shaders = createMemo(() => ({
    vert: `
      varying vec2 vUv;
      void main() {
        vUv = uv;
        gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.0);
      }
    `,
    frag: `
      #include <packing>
      precision highp float;
      precision highp int;

      varying vec2 vUv;
      uniform sampler2D colorMap;
      uniform sampler2D depthMap;
      uniform float cameraNear;
      uniform float cameraFar;
      uniform bool enabled;
      uniform bool hasDepth;

      float readDepth(sampler2D depthMap, vec2 coord) {
        vec4 rgbPacked = texture(depthMap, coord);
        float depth = rgbPacked.b * 0.00255 + rgbPacked.g * 0.6528 + rgbPacked.r * 167.1168;
        return depth;
      }

      void main() {
        if (!enabled) {
          discard;
        }
        vec4 color = texture(colorMap, vUv);
        gl_FragColor = vec4(color.rgb, 1.0);

        float bufDepth;
        if(hasDepth){
          float depth = readDepth(depthMap, vUv);
          bufDepth = viewZToPerspectiveDepth(-depth, cameraNear, cameraFar);
        } else {
          bufDepth = 1.0;
        }
        gl_FragDepth = bufDepth;
      }
    `,
  }));

  const backgroundMaterial = createMemo(() => {
    const shader = shaders();
    return new THREE.ShaderMaterial({
      fragmentShader: shader.frag,
      vertexShader: shader.vert,
      uniforms: {
        enabled: { value: false },
        depthMap: { value: null },
        colorMap: { value: null },
        cameraNear: { value: null },
        cameraFar: { value: null },
        hasDepth: { value: false },
      },
    });
  });

  createEffect(() => {
    viewport.backgroundMaterial = backgroundMaterial();
  });

  useFrame(() => {
    const camera = viewport.camera;
    if (!camera || !(camera instanceof THREE.PerspectiveCamera) || !meshRef) {
      return;
    }

    const material = backgroundMaterial();
    meshRef.visible = material.uniforms.enabled.value;
    if (!meshRef.visible) return;
    camera.getWorldDirection(lookdir);
    meshRef.position.copy(camera.position).addScaledVector(lookdir, 1.0);
    meshRef.quaternion.copy(camera.quaternion);

    const f = camera.getFocalLength();
    meshRef.scale.set(
      camera.getFilmWidth() / f,
      camera.getFilmHeight() / f,
      1.0,
    );

    material.uniforms.cameraNear.value = camera.near;
    material.uniforms.cameraFar.value = camera.far;
  });

  onMount(() => {
    if (!three?.scene) return;

    const geometry = new THREE.PlaneGeometry(1, 1);
    meshRef = new THREE.Mesh(geometry, backgroundMaterial());
    three.scene.add(meshRef);

    onCleanup(() => {
      if (viewport.backgroundMaterial === backgroundMaterial()) {
        viewport.backgroundMaterial = null;
      }
      disposeTextureValue(backgroundMaterial().uniforms.colorMap.value);
      disposeTextureValue(backgroundMaterial().uniforms.depthMap.value);
      backgroundMaterial().dispose();
      if (meshRef && three.scene) {
        three.scene.remove(meshRef);
        geometry.dispose();
      }
    });
  });

  return null;
};

const SceneContextSetter: Component = () => {
  const viewport = useViewerViewportMutable();
  const three = useThree();

  createEffect(() => {
    if (three) {
      viewport.scene = three.scene;
      viewport.camera = three.camera;
    }
  });

  return null;
};

export const Viewer3DViewport: Component<{ children?: JSX.Element }> = (
  props,
) => {
  const viewer = useViewer();
  const timelineLayout = createMemo(() => {
    const store = viewer.workbenchStore;
    if (store.viewKinds().timeline !== "custom") return;
    const layout = store.viewLayout();
    if (!layout.hasView("timeline") || layout.area("timeline") === "Floating") {
      return;
    }
    return layout;
  });
  const timelineOverlayOpen = () => {
    if (timelineLayout()) return false;
    const controller = viewer.timelineOverlayController();
    return controller !== null &&
      controller.visible() &&
      controller.duration() > 0 &&
      viewer.timelinePanelOpen();
  };
  const timelineSafeArea = () =>
    timelineOverlayOpen() ? "min(50%, clamp(8rem, 32vh, 16rem))" : "0px";

  return (
    <div
      style={{
        display: "flex",
        "flex-direction": "column",
        width: "100%",
        height: "100%",
      }}
    >
      <div
        style={{
          flex: "1",
          position: "relative",
          "min-width": "0",
          "min-height": "0",
          "--rvis-timeline-safe-area": timelineSafeArea(),
        }}
      >
        <style>{VIEWPORT_STYLES}</style>
        <ViewerCanvas timelineLayout={timelineLayout()}>
          {props.children}
        </ViewerCanvas>
        <Show when={timelineOverlayOpen()}>
          <TimelineBar {...viewer.timelineOverlayController()!} />
        </Show>
      </div>
    </div>
  );
};

const VIEWPORT_STYLES = `
  .rvis-viewport3d {
    position: relative;
    z-index: 0;
    height: calc(100% - var(--rvis-timeline-safe-area));
    overflow: hidden;
    container-type: size;
  }
  .rvis-viewport3d:focus-visible {
    outline: var(--border-indicator) solid var(--vscode-focusBorder);
    outline-offset: calc(-1 * var(--border-indicator));
  }
  .rvis-viewport3d > canvas.box-select {
    cursor: crosshair;
  }
  .rvis-viewport3d > .viewport-marquee {
    position: absolute;
    box-sizing: border-box;
    pointer-events: none;
    border: var(--border-width) solid var(--vscode-focusBorder);
    background: var(--vscode-editor-inactiveSelectionBackground);
  }
  .rvis-viewport3d-overlay {
    position: absolute;
    inset: var(--space-3);
    display: grid;
    grid-template-rows: auto minmax(0, 1fr);
    grid-template-columns: minmax(0, 1fr);
    gap: var(--space-2);
    pointer-events: none;
  }
  .rvis-viewport3d-tools,
  .rvis-viewport3d-stats {
    box-sizing: border-box;
    align-self: start;
    border: var(--border-width) solid var(--vscode-editorWidget-border);
    border-radius: var(--radius);
    background: var(--vscode-editorWidget-background);
    color: var(--vscode-editorWidget-foreground);
    user-select: none;
  }
  .rvis-viewport3d-tools {
    justify-self: start;
    max-inline-size: 100%;
    overflow: auto;
    overscroll-behavior: contain;
    scrollbar-width: thin;
    pointer-events: auto;
    display: flex;
    flex-wrap: wrap;
    align-items: center;
    gap: var(--space-1);
    padding: var(--space-1);
    max-block-size: min(
      calc(100cqh - 2 * var(--space-3)),
      calc(2 * var(--size-control) + var(--space-3))
    );
  }
  .rvis-viewport3d-tools > [role="group"] {
    display: flex;
    align-items: center;
    gap: var(--space-1);
  }
  .rvis-viewport3d-tools > [role="group"] + [role="group"]::before {
    content: "";
    height: var(--size-toolbar-separator);
    margin-inline: var(--space-1);
    border-inline-start: var(--border-width) solid var(--vscode-editorWidget-border);
  }
  .rvis-viewport3d-tools .workbench-icon-button {
    border-radius: var(--radius-s);
    gap: var(--space-2);
    font-size: var(--font-small);
    line-height: var(--line-control);
  }
  .rvis-viewport3d-tools .workbench-icon-button:has(.rvis-viewport3d-label) {
    width: auto;
    padding-inline: var(--space-2);
  }
  .rvis-viewport3d-tools button[aria-pressed="true"] {
    color: var(--vscode-editorWidget-foreground);
    background: var(--vscode-toolbar-activeBackground);
    box-shadow: inset 0 calc(-1 * var(--border-indicator)) var(--vscode-focusBorder);
  }
  .rvis-viewport3d-tools button[aria-pressed="true"]:hover {
    background: var(--vscode-toolbar-hoverBackground);
  }
  .rvis-viewport3d-transform button[aria-pressed="true"] {
    color: var(--vscode-button-foreground);
    background: var(--vscode-button-background);
    box-shadow: none;
  }
  .rvis-viewport3d-transform button[aria-pressed="true"]:hover {
    background: var(--vscode-button-hoverBackground);
  }
  .rvis-viewport3d-tools button:disabled {
    cursor: default;
    color: var(--vscode-disabledForeground);
    background: transparent;
    box-shadow: none;
  }
  .rvis-viewport3d-tools button:focus-visible {
    outline: var(--border-width) solid var(--vscode-focusBorder);
    outline-offset: var(--border-width);
  }
  .rvis-viewport3d-overlay:has(.rvis-viewport3d-stats-slot:only-child) {
    inset: 0;
    grid-template: minmax(0, 1fr) / minmax(0, 1fr);
  }
  .rvis-viewport3d-stats-slot {
    container: viewport-stats / size;
    display: grid;
    grid-template: minmax(0, 1fr) / minmax(0, 1fr);
    line-height: var(--line-tight);
  }
  .rvis-viewport3d-stats {
    --workbench-grid-em: var(--font-small);
    --stats-inset: var(--space-3);
    --stats-gap: var(--space-2);
    --stats-column-gap: var(--space-4);
    --stats-border: var(--workbench-border-width, var(--border-width));
    justify-self: end;
    /* Reserve a normal frame-rate readout, but let longer counters grow the panel. */
    inline-size: max-content;
    min-inline-size: min(calc(100% - 2 * var(--stats-inset)), calc(12 * var(--workbench-grid-em)));
    max-inline-size: calc(100% - 2 * var(--stats-inset));
    max-block-size: calc(100% - var(--stats-inset));
    margin: var(--stats-inset) var(--stats-inset) 0;
    padding: var(--stats-gap) var(--stats-inset);
    pointer-events: none;
    overflow: hidden;
    border-width: var(--stats-border);
    font-size: var(--workbench-grid-em);
    line-height: var(--line-tight);
    font-variant-numeric: tabular-nums;
  }
  .rvis-viewport3d-stats header,
  .rvis-viewport3d-stats dl > div {
    display: flex;
    flex-wrap: wrap;
    justify-content: space-between;
    column-gap: var(--stats-column-gap);
    white-space: nowrap;
  }
  .rvis-viewport3d-stats dl {
    margin: var(--stats-gap) 0 0;
    padding-block-start: var(--stats-gap);
    border-top: var(--stats-border) solid var(--vscode-editorWidget-border);
  }
  .rvis-viewport3d-stats dt {
    color: var(--vscode-descriptionForeground);
  }
  .rvis-viewport3d-stats dd {
    margin: 0;
    text-align: end;
  }
  @container (min-width: 34rem) or (max-height: 10rem) {
    .rvis-viewport3d-overlay {
      grid-template-columns: minmax(0, 1fr) auto;
      grid-template-rows: minmax(0, 1fr);
    }
    .rvis-viewport3d-overlay:has(.rvis-viewport3d-tools + .rvis-viewport3d-stats-slot) {
      grid-template-columns: auto minmax(calc(14 * var(--font-small)), 1fr);
    }
  }
  @container (max-height: 10rem) {
    .rvis-viewport3d-overlay {
      inset: var(--space-2);
    }
    .rvis-viewport3d-tools {
      max-block-size: 100%;
      align-content: start;
    }
  }
  @container (width < 18lh) and (max-height: 10rem) {
    .rvis-viewport3d-overlay:has(.rvis-viewport3d-tools + .rvis-viewport3d-stats-slot) {
      grid-template: repeat(2, minmax(0, 1fr)) / minmax(0, 1fr);
    }
  }
  /* Match the native panel using the space left after any floating controls. */
  @container viewport-stats (height < 10lh) or (width < 10lh) {
    .rvis-viewport3d-stats {
      --workbench-grid-em: var(--font-caption);
      --stats-inset: var(--space-2);
      --stats-gap: var(--space-1);
      --stats-column-gap: var(--space-2);
      line-height: var(--line-badge);
    }
  }
  @container viewport-stats (height < 7.5lh) or ((width < 8lh) and (height < 8.5lh)) {
    .rvis-viewport3d-stats dl:last-child {
      display: none;
    }
  }
  @container viewport-stats (height < 5.5lh) or ((width < 8lh) and (height < 6.5lh)) {
    .rvis-viewport3d-stats dl {
      display: none;
    }
  }
  @container viewport-stats (width < 6lh) or (height < 1.5lh) or ((width < 8lh) and (height < 2.5lh)) {
    .rvis-viewport3d-stats {
      display: none;
    }
  }
`;
