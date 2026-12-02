/**
 * ImageCanvas - Core image display component with zoom/pan support.
 *
 * Uses CSS transforms for smooth performance:
 * - Mouse drag for panning
 * - Wheel for zoom (toward cursor position)
 * - CSS filter for real-time brightness/contrast preview
 */

import {
  Component,
  createEffect,
  createMemo,
  createSignal,
  onCleanup,
  onMount,
  Show,
} from "solid-js";

interface ImageCanvasProps {
  /** URL of the image to display */
  imageUrl: string | null;
  /** Zoom level (1.0 = fit to screen) */
  zoom: number;
  /** Pan offset in pixels */
  pan: { x: number; y: number };
  /** Rotation in degrees (0, 90, 180, 270) */
  rotation: number;
  /** Horizontal flip */
  flipH: boolean;
  /** Vertical flip */
  flipV: boolean;
  /** Brightness adjustment (-100 to 100) */
  brightness: number;
  /** Contrast adjustment (-100 to 100) */
  contrast: number;
  /** Fit mode */
  fitMode: "fit" | "actual" | "fill";
  /** Image dimensions from server (used before image loads) */
  imageWidth?: number;
  imageHeight?: number;
  /** Callback when zoom changes */
  onZoomChange?: (zoom: number) => void;
  /** Callback when pan changes */
  onPanChange?: (pan: { x: number; y: number }) => void;
  /** Whether zoom/pan is enabled */
  enableZoom?: boolean;
}

export const ImageCanvas: Component<ImageCanvasProps> = (props) => {
  let containerRef: HTMLDivElement | undefined;
  let imageRef: HTMLImageElement | undefined;

  // Drag state
  const [isDragging, setIsDragging] = createSignal(false);
  let dragStart = { x: 0, y: 0 };
  let panStart = { x: 0, y: 0 };

  // Image loaded state
  const [imageLoaded, setImageLoaded] = createSignal(false);
  // Track URL to detect changes and reset loaded state
  let currentLoadingUrl = "";

  // Container dimensions (tracked via ResizeObserver)
  const [containerSize, setContainerSize] = createSignal({
    width: 0,
    height: 0,
  });

  // Actual image dimensions (from loaded image)
  const [naturalSize, setNaturalSize] = createSignal({ width: 0, height: 0 });

  // Calculate base scale (fit-to-screen scale factor)
  // zoom=1 means image fits within container, zoom=2 means 2x that size
  const baseScale = createMemo(() => {
    const container = containerSize();
    const image = naturalSize();

    // Use props dimensions as fallback before image loads
    const imgW = image.width || props.imageWidth || 1;
    const imgH = image.height || props.imageHeight || 1;

    if (container.width === 0 || container.height === 0) {
      return 1;
    }

    // Account for rotation (90/270 swaps width/height)
    const isRotated = props.rotation === 90 || props.rotation === 270;
    const effectiveImgW = isRotated ? imgH : imgW;
    const effectiveImgH = isRotated ? imgW : imgH;

    // Fit mode determines how we calculate the scale
    if (props.fitMode === "actual") {
      return 1; // 1:1 pixel mapping
    } else if (props.fitMode === "fill") {
      // Fill: scale to cover the container (may crop)
      return Math.max(
        container.width / effectiveImgW,
        container.height / effectiveImgH,
      );
    } else {
      // Fit: scale to fit within container (no crop)
      return Math.min(
        container.width / effectiveImgW,
        container.height / effectiveImgH,
      );
    }
  });

  // Reset loaded state when URL changes (prevents race conditions)
  createEffect(() => {
    const url = props.imageUrl;
    if (url !== currentLoadingUrl) {
      currentLoadingUrl = url ?? "";
      setImageLoaded(false);
    }
  });

  // CSS transform string
  // Combines: centering + pan offset + scale (baseScale * zoom) + rotation + flip
  const transform = createMemo(() => {
    const effectiveScale = baseScale() * props.zoom;
    const scaleX = props.flipH ? -effectiveScale : effectiveScale;
    const scaleY = props.flipV ? -effectiveScale : effectiveScale;
    return `translate(calc(-50% + ${props.pan.x}px), calc(-50% + ${props.pan.y}px)) scale(${scaleX}, ${scaleY}) rotate(${props.rotation}deg)`;
  });

  // CSS filter string for brightness/contrast preview
  const cssFilter = createMemo(() => {
    const filters: string[] = [];
    if (props.brightness !== 0) {
      filters.push(`brightness(${1 + props.brightness / 100})`);
    }
    if (props.contrast !== 0) {
      filters.push(`contrast(${1 + props.contrast / 100})`);
    }
    return filters.length > 0 ? filters.join(" ") : "none";
  });

  // Handle mouse down for panning
  const handleMouseDown = (e: MouseEvent) => {
    if (!props.enableZoom) return;
    if (e.button !== 0) return; // Only left click

    setIsDragging(true);
    dragStart = { x: e.clientX, y: e.clientY };
    panStart = { x: props.pan.x, y: props.pan.y };

    e.preventDefault();
  };

  // Handle mouse move for panning
  const handleMouseMove = (e: MouseEvent) => {
    if (!isDragging()) return;

    const dx = e.clientX - dragStart.x;
    const dy = e.clientY - dragStart.y;

    props.onPanChange?.({
      x: panStart.x + dx,
      y: panStart.y + dy,
    });
  };

  // Handle mouse up
  const handleMouseUp = () => {
    setIsDragging(false);
  };

  // Handle wheel for zoom
  const handleWheel = (e: WheelEvent) => {
    if (!props.enableZoom) return;
    if (!containerRef) return;

    e.preventDefault();

    const delta = e.deltaY > 0 ? 0.9 : 1.1;
    const rect = containerRef.getBoundingClientRect();
    const mouseX = e.clientX - rect.left - rect.width / 2;
    const mouseY = e.clientY - rect.top - rect.height / 2;

    // Zoom toward mouse position
    const newZoom = Math.max(0.1, Math.min(10, props.zoom * delta));
    const zoomRatio = newZoom / props.zoom;
    const newPanX = mouseX - (mouseX - props.pan.x) * zoomRatio;
    const newPanY = mouseY - (mouseY - props.pan.y) * zoomRatio;

    props.onZoomChange?.(newZoom);
    props.onPanChange?.({ x: newPanX, y: newPanY });
  };

  // Handle double click to reset zoom
  const handleDoubleClick = () => {
    if (!props.enableZoom) return;
    props.onZoomChange?.(1);
    props.onPanChange?.({ x: 0, y: 0 });
  };

  // Add global mouse event listeners for dragging + ResizeObserver for container
  let resizeObserver: ResizeObserver | null = null;

  onMount(() => {
    document.addEventListener("mousemove", handleMouseMove);
    document.addEventListener("mouseup", handleMouseUp);

    // Track container size
    if (containerRef) {
      resizeObserver = new ResizeObserver((entries) => {
        for (const entry of entries) {
          const { width, height } = entry.contentRect;
          setContainerSize({ width, height });
        }
      });
      resizeObserver.observe(containerRef);

      // Initialize with current size
      const rect = containerRef.getBoundingClientRect();
      setContainerSize({ width: rect.width, height: rect.height });
    }
  });

  onCleanup(() => {
    document.removeEventListener("mousemove", handleMouseMove);
    document.removeEventListener("mouseup", handleMouseUp);
    resizeObserver?.disconnect();
  });

  // Handle image load - capture natural dimensions
  const handleImageLoad = () => {
    if (imageRef) {
      setNaturalSize({
        width: imageRef.naturalWidth,
        height: imageRef.naturalHeight,
      });
    }
    setImageLoaded(true);
  };

  return (
    <div
      ref={containerRef}
      style={{
        position: "relative",
        width: "100%",
        height: "100%",
        overflow: "hidden",
        "background-color": "var(--vscode-editor-background)",
        cursor: props.enableZoom
          ? isDragging() ? "grabbing" : "grab"
          : "default",
        "user-select": "none",
      }}
      onMouseDown={handleMouseDown}
      onWheel={handleWheel}
      onDblClick={handleDoubleClick}
    >
      {/* Checkerboard background for transparency */}
      <div
        style={{
          position: "absolute",
          inset: 0,
          "background-image": `
            linear-gradient(45deg, #808080 25%, transparent 25%),
            linear-gradient(-45deg, #808080 25%, transparent 25%),
            linear-gradient(45deg, transparent 75%, #808080 75%),
            linear-gradient(-45deg, transparent 75%, #808080 75%)
          `,
          "background-size": "20px 20px",
          "background-position": "0 0, 0 10px, 10px -10px, -10px 0px",
          opacity: 0.1,
        }}
      />

      {/* Loading placeholder */}
      <Show when={!imageLoaded() && props.imageUrl}>
        <div
          style={{
            position: "absolute",
            inset: 0,
            display: "flex",
            "align-items": "center",
            "justify-content": "center",
            color: "var(--vscode-descriptionForeground)",
          }}
        >
          Loading...
        </div>
      </Show>

      {/* Image */}
      <Show when={props.imageUrl}>
        <img
          ref={imageRef}
          src={props.imageUrl!}
          alt=""
          style={{
            position: "absolute",
            left: "50%",
            top: "50%",
            transform: transform(),
            "transform-origin": "center",
            filter: cssFilter(),
            "user-select": "none",
            "pointer-events": "none",
            // No max-width/height - scaling is handled entirely by transform
            opacity: imageLoaded() ? 1 : 0,
            transition: "opacity 0.2s ease",
            // GPU acceleration hints for smoother transforms
            "will-change": "transform, filter",
            "backface-visibility": "hidden",
          }}
          draggable={false}
          onLoad={handleImageLoad}
        />
      </Show>

      {/* No image placeholder */}
      <Show when={!props.imageUrl}>
        <div
          style={{
            position: "absolute",
            inset: 0,
            display: "flex",
            "align-items": "center",
            "justify-content": "center",
            color: "var(--vscode-descriptionForeground)",
            "flex-direction": "column",
            gap: "0.5rem",
          }}
        >
          <span style={{ "font-size": "2rem", opacity: 0.5 }}>
            [No Image]
          </span>
          <span style={{ "font-size": "0.875rem" }}>
            Use viewer.show() to display an image
          </span>
        </div>
      </Show>

      {/* Zoom indicator - shows effective scale as percentage */}
      <Show when={props.enableZoom && props.zoom !== 1}>
        <div
          style={{
            position: "absolute",
            bottom: "0.5rem",
            right: "0.5rem",
            padding: "0.25rem 0.5rem",
            "background-color": "var(--vscode-badge-background)",
            color: "var(--vscode-badge-foreground)",
            "border-radius": "3px",
            "font-size": "0.75rem",
            "font-family": "monospace",
          }}
        >
          {(baseScale() * props.zoom * 100).toFixed(0)}%
        </div>
      </Show>
    </div>
  );
};

export default ImageCanvas;
