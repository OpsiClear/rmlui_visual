/**
 * Hook for drag-to-apply "painting" mode.
 * Used in Scene Tree for dragging visibility toggles across multiple nodes.
 */
import { Accessor, createSignal, onCleanup, onMount } from "solid-js";

export interface UsePaintingModeOptions<T> {
  /** Callback when a value should be applied to a node */
  onApply: (nodeId: string, value: T) => void;
  /** Whether painting is disabled */
  disabled?: boolean;
}

export interface PaintingModeResult<T> {
  /** Whether painting mode is currently active */
  isPainting: Accessor<boolean>;
  /** The value being painted (null when not painting) */
  paintValue: Accessor<T | null>;
  /** Start painting with a specific value */
  startPainting: (value: T) => void;
  /** Stop painting */
  stopPainting: () => void;
  /** Handler for mousedown on a paintable element */
  handlePaintMouseDown: (nodeId: string, value: T) => void;
  /** Handler for mouseenter on a paintable element (applies value if painting) */
  handlePaintMouseEnter: (nodeId: string) => void;
}

/**
 * Hook for implementing drag-to-paint behavior.
 *
 * Usage:
 *   const { isPainting, handlePaintMouseDown, handlePaintMouseEnter } = usePaintingMode({
 *     onApply: (nodeId, value) => updateVisibility(nodeId, value)
 *   });
 *
 *   <div
 *     onMouseDown={() => handlePaintMouseDown(nodeId, !currentValue)}
 *     onMouseEnter={() => handlePaintMouseEnter(nodeId)}
 *   >
 *     <VisibilityIcon />
 *   </div>
 */
export function usePaintingMode<T>(
  options: UsePaintingModeOptions<T>,
): PaintingModeResult<T> {
  const [isPainting, setIsPainting] = createSignal(false);
  const [paintValue, setPaintValue] = createSignal<T | null>(null);

  // Global mouseup handler to stop painting
  const handleGlobalMouseUp = () => {
    if (isPainting()) {
      setIsPainting(false);
      setPaintValue(null);
    }
  };

  onMount(() => {
    document.addEventListener("mouseup", handleGlobalMouseUp);
  });

  onCleanup(() => {
    document.removeEventListener("mouseup", handleGlobalMouseUp);
  });

  const startPainting = (value: T): void => {
    if (options.disabled) return;
    setIsPainting(true);
    setPaintValue(() => value);
  };

  const stopPainting = (): void => {
    setIsPainting(false);
    setPaintValue(null);
  };

  const handlePaintMouseDown = (nodeId: string, value: T): void => {
    if (options.disabled) return;

    // Start painting and apply to the initial node
    startPainting(value);
    options.onApply(nodeId, value);
  };

  const handlePaintMouseEnter = (nodeId: string): void => {
    if (options.disabled) return;

    // Apply value if currently painting
    if (isPainting()) {
      const value = paintValue();
      if (value !== null) {
        options.onApply(nodeId, value);
      }
    }
  };

  return {
    isPainting,
    paintValue: paintValue as Accessor<T | null>,
    startPainting,
    stopPainting,
    handlePaintMouseDown,
    handlePaintMouseEnter,
  };
}
