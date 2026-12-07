/**
 * ComparisonView - Multi-image comparison component.
 *
 * Supports multiple comparison modes:
 * - side_by_side: Images shown next to each other
 * - overlay: Images stacked with adjustable opacity
 * - swipe: Draggable divider revealing before/after
 * - grid: 2x2 grid of images
 */

import {
  Component,
  createMemo,
  createSignal,
  For,
  onCleanup,
  onMount,
  Show,
} from "solid-js";
import { ImageCanvas } from "./ImageCanvas.tsx";
import type { ComparisonMode, ImageInfo } from "../types.ts";

interface ComparisonViewProps {
  /** Images to compare */
  images: ImageInfo[];
  /** Comparison mode */
  mode: ComparisonMode;
  /** Overlay opacity (0-1) for overlay mode */
  overlayOpacity: number;
  /** Swipe position (0-1) for swipe mode */
  swipePosition: number;
  /** Whether to sync zoom/pan across images */
  syncZoom: boolean;
  /** Current zoom level */
  zoom: number;
  /** Current pan offset */
  pan: { x: number; y: number };
  /** Callback when zoom changes */
  onZoomChange?: (zoom: number) => void;
  /** Callback when pan changes */
  onPanChange?: (pan: { x: number; y: number }) => void;
  /** Callback when overlay opacity changes */
  onOverlayOpacityChange?: (opacity: number) => void;
  /** Callback when swipe position changes */
  onSwipePositionChange?: (position: number) => void;
  /** Labels for images */
  labels?: string[];
}

/**
 * Side-by-side comparison view.
 */
const SideBySideView: Component<{
  images: ImageInfo[];
  zoom: number;
  pan: { x: number; y: number };
  syncZoom: boolean;
  onZoomChange?: (zoom: number) => void;
  onPanChange?: (pan: { x: number; y: number }) => void;
  labels?: string[];
}> = (props) => {
  // Limit to 2 images for side-by-side
  const displayImages = createMemo(() => props.images.slice(0, 2));

  return (
    <div
      style={{
        display: "flex",
        width: "100%",
        height: "100%",
        gap: "2px",
      }}
    >
      <For each={displayImages()}>
        {(image, index) => (
          <div
            style={{
              flex: 1,
              position: "relative",
              overflow: "hidden",
              "border-right": index() === 0
                ? "1px solid var(--vscode-editorWidget-border)"
                : "none",
            }}
          >
            {/* Label */}
            <Show when={props.labels?.[index()]}>
              <div
                style={{
                  position: "absolute",
                  top: "8px",
                  left: "8px",
                  "z-index": 10,
                  padding: "2px 8px",
                  "background-color": "rgba(0, 0, 0, 0.6)",
                  color: "white",
                  "border-radius": "3px",
                  "font-size": "0.75rem",
                }}
              >
                {props.labels![index()]}
              </div>
            </Show>

            <ImageCanvas
              imageUrl={image.blobUrl}
              zoom={props.zoom}
              pan={props.pan}
              rotation={0}
              flipH={false}
              flipV={false}
              brightness={0}
              contrast={0}
              fitMode="fit"
              imageWidth={image.width}
              imageHeight={image.height}
              onZoomChange={props.syncZoom ? props.onZoomChange : undefined}
              onPanChange={props.syncZoom ? props.onPanChange : undefined}
              enableZoom
            />
          </div>
        )}
      </For>
    </div>
  );
};

/**
 * Overlay comparison view with opacity control.
 */
const OverlayView: Component<{
  images: ImageInfo[];
  opacity: number;
  zoom: number;
  pan: { x: number; y: number };
  onZoomChange?: (zoom: number) => void;
  onPanChange?: (pan: { x: number; y: number }) => void;
  onOpacityChange?: (opacity: number) => void;
  labels?: string[];
}> = (props) => {
  // Need at least 2 images
  const baseImage = createMemo(() => props.images[0]);
  const overlayImage = createMemo(() => props.images[1]);

  return (
    <div style={{ width: "100%", height: "100%", position: "relative" }}>
      {/* Base image */}
      <Show when={baseImage()}>
        <div style={{ position: "absolute", inset: 0 }}>
          <ImageCanvas
            imageUrl={baseImage()!.blobUrl}
            zoom={props.zoom}
            pan={props.pan}
            rotation={0}
            flipH={false}
            flipV={false}
            brightness={0}
            contrast={0}
            fitMode="fit"
            imageWidth={baseImage()!.width}
            imageHeight={baseImage()!.height}
            onZoomChange={props.onZoomChange}
            onPanChange={props.onPanChange}
            enableZoom
          />
        </div>
      </Show>

      {/* Overlay image with opacity */}
      <Show when={overlayImage()}>
        <div
          style={{
            position: "absolute",
            inset: 0,
            opacity: props.opacity,
            "pointer-events": "none",
          }}
        >
          <ImageCanvas
            imageUrl={overlayImage()!.blobUrl}
            zoom={props.zoom}
            pan={props.pan}
            rotation={0}
            flipH={false}
            flipV={false}
            brightness={0}
            contrast={0}
            fitMode="fit"
            imageWidth={overlayImage()!.width}
            imageHeight={overlayImage()!.height}
            enableZoom={false}
          />
        </div>
      </Show>

      {/* Labels */}
      <div
        style={{
          position: "absolute",
          top: "8px",
          left: "8px",
          "z-index": 10,
          display: "flex",
          gap: "8px",
        }}
      >
        <Show when={props.labels?.[0]}>
          <div
            style={{
              padding: "2px 8px",
              "background-color": "rgba(0, 0, 0, 0.6)",
              color: "white",
              "border-radius": "3px",
              "font-size": "0.75rem",
            }}
          >
            {props.labels![0]} (base)
          </div>
        </Show>
        <Show when={props.labels?.[1]}>
          <div
            style={{
              padding: "2px 8px",
              "background-color": "rgba(0, 0, 0, 0.6)",
              color: "white",
              "border-radius": "3px",
              "font-size": "0.75rem",
            }}
          >
            {props.labels![1]} ({(props.opacity * 100).toFixed(0)}%)
          </div>
        </Show>
      </div>

      {/* Opacity slider */}
      <div
        style={{
          position: "absolute",
          bottom: "16px",
          left: "50%",
          transform: "translateX(-50%)",
          "z-index": 10,
          display: "flex",
          "align-items": "center",
          gap: "8px",
          padding: "8px 16px",
          "background-color": "rgba(0, 0, 0, 0.7)",
          "border-radius": "6px",
        }}
      >
        <span style={{ color: "white", "font-size": "0.75rem" }}>Opacity</span>
        <input
          type="range"
          min="0"
          max="1"
          step="0.01"
          value={props.opacity}
          onInput={(e) =>
            props.onOpacityChange?.(parseFloat(e.currentTarget.value))}
          style={{ width: "120px" }}
        />
        <span style={{ color: "white", "font-size": "0.75rem", width: "40px" }}>
          {(props.opacity * 100).toFixed(0)}%
        </span>
      </div>
    </div>
  );
};

/**
 * Swipe comparison view with draggable divider.
 */
const SwipeView: Component<{
  images: ImageInfo[];
  position: number;
  zoom: number;
  pan: { x: number; y: number };
  onZoomChange?: (zoom: number) => void;
  onPanChange?: (pan: { x: number; y: number }) => void;
  onPositionChange?: (position: number) => void;
  labels?: string[];
}> = (props) => {
  let containerRef: HTMLDivElement | undefined;
  const [isDragging, setIsDragging] = createSignal(false);

  const beforeImage = createMemo(() => props.images[0]);
  const afterImage = createMemo(() => props.images[1]);

  const handleMouseDown = (e: MouseEvent) => {
    e.preventDefault();
    setIsDragging(true);
  };

  const handleMouseMove = (e: MouseEvent) => {
    if (!isDragging() || !containerRef) return;

    const rect = containerRef.getBoundingClientRect();
    const x = e.clientX - rect.left;
    const position = Math.max(0, Math.min(1, x / rect.width));
    props.onPositionChange?.(position);
  };

  const handleMouseUp = () => {
    setIsDragging(false);
  };

  onMount(() => {
    document.addEventListener("mousemove", handleMouseMove);
    document.addEventListener("mouseup", handleMouseUp);
  });

  onCleanup(() => {
    document.removeEventListener("mousemove", handleMouseMove);
    document.removeEventListener("mouseup", handleMouseUp);
  });

  return (
    <div
      ref={containerRef}
      style={{
        width: "100%",
        height: "100%",
        position: "relative",
        overflow: "hidden",
        cursor: isDragging() ? "ew-resize" : "default",
      }}
    >
      {/* After image (full) */}
      <Show when={afterImage()}>
        <div style={{ position: "absolute", inset: 0 }}>
          <ImageCanvas
            imageUrl={afterImage()!.blobUrl}
            zoom={props.zoom}
            pan={props.pan}
            rotation={0}
            flipH={false}
            flipV={false}
            brightness={0}
            contrast={0}
            fitMode="fit"
            imageWidth={afterImage()!.width}
            imageHeight={afterImage()!.height}
            onZoomChange={props.onZoomChange}
            onPanChange={props.onPanChange}
            enableZoom
          />
        </div>
      </Show>

      {/* Before image (clipped) */}
      <Show when={beforeImage()}>
        <div
          style={{
            position: "absolute",
            inset: 0,
            "clip-path": `inset(0 ${(1 - props.position) * 100}% 0 0)`,
          }}
        >
          <ImageCanvas
            imageUrl={beforeImage()!.blobUrl}
            zoom={props.zoom}
            pan={props.pan}
            rotation={0}
            flipH={false}
            flipV={false}
            brightness={0}
            contrast={0}
            fitMode="fit"
            imageWidth={beforeImage()!.width}
            imageHeight={beforeImage()!.height}
            enableZoom={false}
          />
        </div>
      </Show>

      {/* Divider line */}
      <div
        style={{
          position: "absolute",
          top: 0,
          bottom: 0,
          left: `${props.position * 100}%`,
          width: "2px",
          "background-color": "white",
          "box-shadow": "0 0 4px rgba(0,0,0,0.5)",
          cursor: "ew-resize",
          "z-index": 20,
        }}
        onMouseDown={handleMouseDown}
      >
        {/* Handle */}
        <div
          style={{
            position: "absolute",
            top: "50%",
            left: "50%",
            transform: "translate(-50%, -50%)",
            width: "32px",
            height: "32px",
            "background-color": "white",
            "border-radius": "50%",
            "box-shadow": "0 2px 8px rgba(0,0,0,0.3)",
            display: "flex",
            "align-items": "center",
            "justify-content": "center",
            cursor: "ew-resize",
          }}
        >
          <span style={{ color: "#333", "font-size": "14px" }}>||</span>
        </div>
      </div>

      {/* Labels */}
      <Show when={props.labels?.[0]}>
        <div
          style={{
            position: "absolute",
            top: "8px",
            left: "8px",
            "z-index": 10,
            padding: "2px 8px",
            "background-color": "rgba(0, 0, 0, 0.6)",
            color: "white",
            "border-radius": "3px",
            "font-size": "0.75rem",
          }}
        >
          {props.labels![0]}
        </div>
      </Show>
      <Show when={props.labels?.[1]}>
        <div
          style={{
            position: "absolute",
            top: "8px",
            right: "8px",
            "z-index": 10,
            padding: "2px 8px",
            "background-color": "rgba(0, 0, 0, 0.6)",
            color: "white",
            "border-radius": "3px",
            "font-size": "0.75rem",
          }}
        >
          {props.labels![1]}
        </div>
      </Show>
    </div>
  );
};

/**
 * Grid comparison view (2x2).
 */
const GridView: Component<{
  images: ImageInfo[];
  zoom: number;
  pan: { x: number; y: number };
  syncZoom: boolean;
  onZoomChange?: (zoom: number) => void;
  onPanChange?: (pan: { x: number; y: number }) => void;
  labels?: string[];
}> = (props) => {
  // Limit to 4 images for grid
  const displayImages = createMemo(() => props.images.slice(0, 4));

  return (
    <div
      style={{
        display: "grid",
        "grid-template-columns": "1fr 1fr",
        "grid-template-rows": "1fr 1fr",
        width: "100%",
        height: "100%",
        gap: "2px",
      }}
    >
      <For each={displayImages()}>
        {(image, index) => (
          <div style={{ position: "relative", overflow: "hidden" }}>
            {/* Label */}
            <Show when={props.labels?.[index()]}>
              <div
                style={{
                  position: "absolute",
                  top: "4px",
                  left: "4px",
                  "z-index": 10,
                  padding: "2px 6px",
                  "background-color": "rgba(0, 0, 0, 0.6)",
                  color: "white",
                  "border-radius": "2px",
                  "font-size": "0.7rem",
                }}
              >
                {props.labels![index()]}
              </div>
            </Show>

            <ImageCanvas
              imageUrl={image.blobUrl}
              zoom={props.zoom}
              pan={props.pan}
              rotation={0}
              flipH={false}
              flipV={false}
              brightness={0}
              contrast={0}
              fitMode="fit"
              imageWidth={image.width}
              imageHeight={image.height}
              onZoomChange={props.syncZoom ? props.onZoomChange : undefined}
              onPanChange={props.syncZoom ? props.onPanChange : undefined}
              enableZoom
            />
          </div>
        )}
      </For>
    </div>
  );
};

/**
 * Main ComparisonView component.
 */
export const ComparisonView: Component<ComparisonViewProps> = (props) => {
  // Generate labels from image names if not provided
  const labels = createMemo(() => {
    if (props.labels && props.labels.length > 0) return props.labels;
    return props.images.map((img) => img.name);
  });

  return (
    <div style={{ width: "100%", height: "100%" }}>
      <Show when={props.mode === "side_by_side"}>
        <SideBySideView
          images={props.images}
          zoom={props.zoom}
          pan={props.pan}
          syncZoom={props.syncZoom}
          onZoomChange={props.onZoomChange}
          onPanChange={props.onPanChange}
          labels={labels()}
        />
      </Show>

      <Show when={props.mode === "overlay"}>
        <OverlayView
          images={props.images}
          opacity={props.overlayOpacity}
          zoom={props.zoom}
          pan={props.pan}
          onZoomChange={props.onZoomChange}
          onPanChange={props.onPanChange}
          onOpacityChange={props.onOverlayOpacityChange}
          labels={labels()}
        />
      </Show>

      <Show when={props.mode === "swipe"}>
        <SwipeView
          images={props.images}
          position={props.swipePosition}
          zoom={props.zoom}
          pan={props.pan}
          onZoomChange={props.onZoomChange}
          onPanChange={props.onPanChange}
          onPositionChange={props.onSwipePositionChange}
          labels={labels()}
        />
      </Show>

      <Show when={props.mode === "grid"}>
        <GridView
          images={props.images}
          zoom={props.zoom}
          pan={props.pan}
          syncZoom={props.syncZoom}
          onZoomChange={props.onZoomChange}
          onPanChange={props.onPanChange}
          labels={labels()}
        />
      </Show>
    </div>
  );
};

export default ComparisonView;
