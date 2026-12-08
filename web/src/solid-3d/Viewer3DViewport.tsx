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
} from "../context/ViewerContext.tsx";
import { Canvas, type ThreeState, useFrame, useThree } from "../three/index.ts";
import {
  bindThreeStateToViewerMutable,
  clearThreeStateFromViewerMutable,
} from "../three/viewerMutableBindings.ts";

import { DocumentSceneLayer } from "./DocumentSceneLayer.tsx";
import { SynchronizedCameraControls } from "./CameraControls.tsx";
import { DocumentViewportSettingsSync } from "./DocumentViewportSettingsSync.tsx";
import { OrbitOriginTool } from "./OrbitOriginTool.tsx";
import { WebGLStats } from "./WebGLStats.tsx";
import { ViewerHelpers, ViewerToolbar } from "./ViewerToolbar.tsx";
import { TimelineBar } from "./timeline/index.ts";
import { disposeTextureValue } from "./environmentRuntime.ts";
import HoverTooltip from "../solid-components/HoverTooltip.tsx";
import { useUiDebugLabel } from "../solid-components/uiDebugLabel.ts";

const ViewerCanvas: Component<{ children?: JSX.Element }> = (props) => {
  const viewer = useViewer();
  const viewport = useViewerViewportMutable();
  const debug = useUiDebugLabel();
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

  createEffect(() => {
    const fixedDpr = viewer.devSettingsStore.state.fixedDpr;
    const gl = viewport.gl;
    if (!gl) return;
    gl.setPixelRatio(
      fixedDpr ?? Math.min(globalThis.devicePixelRatio || 1, 2),
    );
  });

  onCleanup(() => {
    if (!currentThreeState) return;
    clearThreeStateFromViewerMutable({ viewport }, currentThreeState);
    currentThreeState = null;
  });

  return (
    <HoverTooltip text={debug.appendClientSuffix("3D Viewport")}>
      <div
        ref={canvasContainerRef}
        tabindex={0}
        style={{
          position: "relative",
          "z-index": "0",
          width: "100%",
          height: "100%",
          "box-sizing": "border-box",
          "padding-bottom": "var(--viser-timeline-safe-area, 0px)",
          outline: "none",
        }}
      >
        <Canvas
          camera={{ position: [-3.0, 3.0, -3.0], near: 0.01, far: 1000.0 }}
          gl={{ preserveDrawingBuffer: true }}
          style={{ width: "100%", height: "100%" }}
          renderFrame={(state) => renderFrame()?.(state) ?? false}
          shadows
          onCreated={handleCanvasCreated}
        >
          <BackgroundImage />
          <SceneContextSetter />
          <SynchronizedCameraControls />
          <OrbitOriginTool />
          {props.children}
          <DocumentSceneLayer />
          <Show when={viewer.layer1SessionActive()}>
            <DocumentViewportSettingsSync
              setRenderFrame={setRenderFrameOverride}
            />
          </Show>
          <ViewerHelpers />
        </Canvas>
        <WebGLStats />
        <ViewerToolbar />
      </div>
    </HoverTooltip>
  );
};

const BackgroundImage: Component = () => {
  const viewport = useViewerViewportMutable();
  const three = useThree();
  let meshRef: THREE.Mesh | undefined;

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

    const lookdir = camera.getWorldDirection(new THREE.Vector3());
    meshRef.position.copy(camera.position).addScaledVector(lookdir, 1.0);
    meshRef.quaternion.copy(camera.quaternion);

    const f = camera.getFocalLength();
    meshRef.scale.set(
      camera.getFilmWidth() / f,
      camera.getFilmHeight() / f,
      1.0,
    );

    const material = backgroundMaterial();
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
  const timelineOverlayOpen = () => {
    const controller = viewer.timelineOverlayController();
    return controller !== null &&
      controller.visible() &&
      controller.duration() > 0 &&
      viewer.timelinePanelOpen();
  };
  const timelineSafeArea = () =>
    timelineOverlayOpen() ? "clamp(8rem, 32vh, 16rem)" : "0px";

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
          "--viser-timeline-safe-area": timelineSafeArea(),
        }}
      >
        <ViewerCanvas>{props.children}</ViewerCanvas>
        <Show when={timelineOverlayOpen()}>
          <TimelineBar {...viewer.timelineOverlayController()!} />
        </Show>
      </div>
    </div>
  );
};
