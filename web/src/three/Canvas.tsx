/// <reference path="../vite-env.d.ts" />
import { createSignal, type JSX, onCleanup, onMount, Show } from "solid-js";
import * as THREE from "three";
import { ThreeContext, type ThreeState } from "./ThreeContext.tsx";
import { Object3DContext } from "./Object3DContext.tsx";
import { executeFrameCallbacks } from "./useFrame.ts";
import { createFrameLoop } from "./frameLoop.ts";
import { disposeObject3DResources } from "./disposal.ts";
import { LogCategory, logger } from "../utils/logger.ts";

export interface CanvasProps {
  children?: JSX.Element;
  style?: JSX.CSSProperties;
  onCreated?: (state: ThreeState) => void;
  renderFrame?: (state: ThreeState) => boolean;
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
  let animationFrameId: number | undefined;
  let bootstrapSizeRafId: number | undefined;
  let resizeObserver: ResizeObserver | undefined;

  const [state, setState] = createSignal<ThreeState | undefined>();

  onMount(() => {
    if (!canvasRef) return;

    // Create Three.js objects
    const scene = new THREE.Scene();
    const clock = new THREE.Clock();

    // Create camera with defaults
    const camera = new THREE.PerspectiveCamera(
      props.camera?.fov ?? 75,
      canvasRef.clientWidth / canvasRef.clientHeight,
      props.camera?.near ?? 0.1,
      props.camera?.far ?? 1000,
    );

    if (props.camera?.position) {
      camera.position.set(...props.camera.position);
    }

    // Create renderer
    const gl = new THREE.WebGLRenderer({
      canvas: canvasRef,
      antialias: props.gl?.antialias ?? true,
      alpha: props.gl?.alpha ?? true,
      preserveDrawingBuffer: props.gl?.preserveDrawingBuffer ?? false,
    });

    gl.setPixelRatio(globalThis.devicePixelRatio);

    // Set clear color - use transparent to allow CSS background to show through
    gl.setClearColor(0x000000, 0);

    // Wait for valid dimensions before setting size (CSS layout may not be complete yet)
    const initializeSize = () => {
      const width = canvasRef!.clientWidth;
      const height = canvasRef!.clientHeight;
      if (width > 0 && height > 0) {
        bootstrapSizeRafId = undefined;
        // Use false for updateStyle to preserve CSS width/height: 100%
        // This allows the canvas to properly respond to grid layout changes
        gl.setSize(width, height, false);
        camera.aspect = width / height;
        camera.updateProjectionMatrix();
      } else {
        // CSS layout not complete, retry on next frame
        bootstrapSizeRafId = requestAnimationFrame(initializeSize);
      }
    };
    initializeSize();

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
        width: canvasRef.clientWidth,
        height: canvasRef.clientHeight,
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
    const canvasContainer = canvasRef.parentElement;

    resizeObserver = new ResizeObserver((entries) => {
      const entry = entries[0];
      if (!entry) return;

      const { width, height } = entry.contentRect;
      if (width <= 0 || height <= 0) return;

      camera.aspect = width / height;
      camera.updateProjectionMatrix();
      gl.setSize(width, height, false);

      setState((prev) =>
        prev
          ? {
            ...prev,
            size: { width, height },
          }
          : undefined
      );
    });

    resizeObserver.observe(canvasContainer || canvasRef);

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

      animationFrameId = requestAnimationFrame(animate);
    };

    animate();
  });

  onCleanup(() => {
    // Cancel animation frame
    if (animationFrameId !== undefined) {
      cancelAnimationFrame(animationFrameId);
    }
    if (bootstrapSizeRafId !== undefined) {
      cancelAnimationFrame(bootstrapSizeRafId);
    }

    // Disconnect resize observer
    if (resizeObserver) {
      resizeObserver.disconnect();
    }

    // Dispose Three.js objects
    const currentState = state();
    if (currentState) {
      currentState.frameLoop.clear();
      currentState.gl.dispose();
      disposeObject3DResources(currentState.scene);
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
            <Object3DContext.Provider value={threeState().scene}>
              {props.children}
            </Object3DContext.Provider>
          </ThreeContext.Provider>
        )}
      </Show>
    </>
  );
}
