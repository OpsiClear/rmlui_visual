/// <reference path="../../../vite-env.d.ts" />
import { createEffect, createMemo, createSignal, type JSX, on, onCleanup, onMount, Show } from "solid-js";
import * as THREE from "three";
import { ThreeContext, type ThreeState } from "./ThreeContext.tsx";
import { executeFrameCallbacks } from "./useFrame.ts";
import { createFrameLoop } from "./frameLoop.ts";
import { disposeObject3DResources } from "./disposal.ts";
import { LogCategory, logger } from "../../../utils/logger.ts";
import { onEditorWindow } from "../../../workbench/editorDocuments.ts";

export interface CanvasProps {
  children?: JSX.Element;
  style?: JSX.CSSProperties;
  onCreated?: (state: ThreeState) => void;
  renderFrame?: (state: ThreeState) => boolean;
  pixelRatio?: (devicePixelRatio: number) => number;
  camera?: {
    position?: [number, number, number];
    fov?: number;
    near?: number;
    far?: number;
  };
  gl?: {
    preserveDrawingBuffer?: boolean;
    antialias?: boolean;
    alpha?: boolean;
  };
  shadows?: boolean;
  onPointerDown?: (e: PointerEvent) => void;
  onPointerMove?: (e: PointerEvent) => void;
  onPointerUp?: (e: PointerEvent) => void;
  onPointerCancel?: (e: PointerEvent) => void;
  onClick?: (e: MouseEvent) => void;
  onDblClick?: (e: MouseEvent) => void;
  onContextMenu?: (e: MouseEvent) => void;
}

/**
 * Canvas component that sets up Three.js rendering context.
 * Provides ThreeContext to all children and manages the animation loop.
 */
export function Canvas(props: CanvasProps) {
  let canvasRef: HTMLCanvasElement | undefined;

  const [state, setState] = createSignal<ThreeState | undefined>();
  const [surfaceWindow, setSurfaceWindow] = createSignal<Window & typeof globalThis>();
  onMount(() => {
    if (!canvasRef) return;
    onCleanup(onEditorWindow(canvasRef, (view) => {
      setSurfaceWindow(view);
      return () => setSurfaceWindow(undefined);
    }));
  });

  // Initialize WebGL on first connection only. Moving the canvas should switch
  // frame clocks and sizing, not rebuild the scene or camera controls.
  const attached = createMemo<boolean>((started) => started || !!surfaceWindow(), false);
  createEffect(on(attached, (ready) => {
    if (!ready || !canvasRef) return;
    const canvas = canvasRef;

    // Create Three.js objects
    const scene = new THREE.Scene();
    const clock = new THREE.Clock();

    // Create camera with defaults
    const camera = new THREE.PerspectiveCamera(
      props.camera?.fov ?? 75,
      canvas.clientHeight ? canvas.clientWidth / canvas.clientHeight : 1,
      props.camera?.near ?? 0.1,
      props.camera?.far ?? 1000,
    );

    if (props.camera?.position) {
      camera.position.set(...props.camera.position);
    }

    // Create renderer
    const gl = new THREE.WebGLRenderer({
      canvas,
      antialias: props.gl?.antialias ?? true,
      alpha: props.gl?.alpha ?? true,
      preserveDrawingBuffer: props.gl?.preserveDrawingBuffer ?? false,
    });

    createEffect(() => {
      const view = surfaceWindow();
      if (!view) return;
      let stopDprMedia: (() => void) | undefined;
      const syncDpr = () => {
        stopDprMedia?.();
        const dpr = view.devicePixelRatio || 1;
        const ratio = props.pixelRatio?.(dpr) ?? dpr;
        if (ratio !== gl.getPixelRatio()) gl.setPixelRatio(ratio);
        const media = view.matchMedia?.(`(resolution: ${dpr}dppx)`);
        if (media) {
          media.addEventListener("change", syncDpr, { once: true });
          stopDprMedia = () => media.removeEventListener("change", syncDpr);
        } else {
          stopDprMedia = undefined;
        }
      };
      syncDpr();
      view.addEventListener("resize", syncDpr);
      onCleanup(() => {
        stopDprMedia?.();
        view.removeEventListener("resize", syncDpr);
      });
    });

    // Set clear color - use transparent to allow CSS background to show through
    gl.setClearColor(0x000000, 0);

    // A parked editor gets its first nonzero size from the container observer.
    if (canvas.clientWidth && canvas.clientHeight) {
      gl.setSize(canvas.clientWidth, canvas.clientHeight, false);
    }

    // Enable shadows if requested
    if (props.shadows) {
      gl.shadowMap.enabled = true;
      gl.shadowMap.type = THREE.PCFSoftShadowMap;
    }

    // Initialize state
    const frameLoop = createFrameLoop<ThreeState>();
    const initialState: ThreeState = {
      gl,
      scene,
      camera,
      size: {
        width: canvas.clientWidth,
        height: canvas.clientHeight,
      },
      clock,
      frameLoop,
    };

    setState(initialState);

    // Call onCreated callback
    if (props.onCreated) {
      props.onCreated(initialState);
    }

    // Set up resize observer on the canvas PARENT (container)
    // Important: We observe the parent, not the canvas itself, because
    // gl.setSize() sets explicit pixel dimensions on the canvas which would
    // prevent the ResizeObserver from detecting container size changes.
    const canvasContainer = canvas.parentElement ?? canvas;
    const [visible, setVisible] = createSignal(true);
    const resized: ResizeObserverCallback = (entries) => {
      const entry = entries[0];
      if (!entry) return;

      const { width, height } = entry.contentRect;
      if (width <= 0 || height <= 0) {
        setVisible(false);
        return;
      }
      setVisible(true);

      camera.aspect = width / height;
      camera.updateProjectionMatrix();
      gl.setSize(width, height, false);

      setState((prev) =>
        prev
          ? prev.size.width === width && prev.size.height === height
            ? prev
            : {
              ...prev,
              size: { width, height },
            }
          : undefined
      );
    };

    let frameCallbacksHealthy = true;
    let renderOverrideHealthy = true;
    let rendererHealthy = true;

    // Animation loop
    const animate = () => {
      const currentState = state();
      if (!currentState) return;

      const delta = clock.getDelta();

      // Execute all registered frame callbacks
      let frameCallbacksFailed = false;
      executeFrameCallbacks(delta, currentState, ({ error, priority }) => {
        frameCallbacksFailed = true;
        if (frameCallbacksHealthy) {
          logger.error(
            LogCategory.THREE,
            `[Canvas] Frame callback failed at priority ${priority}; continuing render loop`,
            error,
          );
        }
      });
      frameCallbacksHealthy = !frameCallbacksFailed;

      // Allow callers to override the final render path (for post-processing).
      let handledByOverride = false;
      try {
        handledByOverride = props.renderFrame?.(currentState) ?? false;
        renderOverrideHealthy = true;
      } catch (error) {
        if (renderOverrideHealthy) {
          logger.error(
            LogCategory.THREE,
            "[Canvas] Custom renderFrame override failed; falling back to direct renderer output",
            error,
          );
        }
        renderOverrideHealthy = false;
      }

      if (!handledByOverride) {
        try {
          gl.render(scene, camera);
          rendererHealthy = true;
        } catch (error) {
          if (rendererHealthy) {
            logger.error(
              LogCategory.THREE,
              "[Canvas] Renderer frame failed; keeping animation loop alive",
              error,
            );
          }
          rendererHealthy = false;
        }
      }
    };

    createEffect(() => {
      const view = surfaceWindow();
      if (!view) return;
      const observer = new view.ResizeObserver(resized);
      observer.observe(canvasContainer);
      onCleanup(() => {
        observer.disconnect();
      });
    });

    createEffect(() => {
      const view = surfaceWindow();
      if (!view || !visible()) return;
      const tick = () => {
        frame = view.requestAnimationFrame(tick);
        animate();
      };
      let frame = view.requestAnimationFrame(tick);
      onCleanup(() => {
        view.cancelAnimationFrame(frame);
      });
    });
  }));

  onCleanup(() => {
    // Dispose Three.js objects
    const currentState = state();
    if (currentState) {
      currentState.frameLoop.clear();
      disposeObject3DResources(currentState.scene);
      currentState.gl.dispose();
    }
  });

  return (
    <>
      <canvas
        ref={canvasRef}
        style={{
          display: "block",
          width: "100%",
          height: "100%",
          ...props.style,
        }}
        onPointerDown={props.onPointerDown}
        onPointerMove={props.onPointerMove}
        onPointerUp={props.onPointerUp}
        onPointerCancel={props.onPointerCancel}
        onClick={props.onClick}
        onDblClick={props.onDblClick}
        onContextMenu={props.onContextMenu}
      />
      <Show when={state()}>
        {(threeState) => (
          <ThreeContext.Provider value={threeState()}>
            {props.children}
          </ThreeContext.Provider>
        )}
      </Show>
    </>
  );
}
