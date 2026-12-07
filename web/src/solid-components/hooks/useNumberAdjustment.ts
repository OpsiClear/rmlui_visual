/**
 * Shared hook for number adjustment logic.
 * Eliminates duplication across NumberInput, Slider, and Vector components.
 */

/**
 * Options for single-value number adjustment (NumberInput, Slider).
 */
export interface UseNumberAdjustmentOptions {
  getValue: () => number;
  setValue: (value: number) => void;
  step: number;
  min: number | null;
  max: number | null;
  precision?: number;
}

/**
 * Options for indexed number adjustment (Vector components).
 */
export interface UseIndexedNumberAdjustmentOptions {
  getValue: (index: number) => number;
  setValue: (index: number, value: number) => void;
  step: number;
  getMin: (index: number) => number | null;
  getMax: (index: number) => number | null;
  precision?: number;
}

/**
 * Clamps a value between min and max, applying precision if specified.
 */
function clampAndRound(
  value: number,
  min: number | null,
  max: number | null,
  precision?: number,
): number {
  let result = value;
  if (min !== null && result < min) result = min;
  if (max !== null && result > max) result = max;
  if (precision !== undefined) {
    result = parseFloat(result.toFixed(precision));
  }
  return result;
}

/**
 * Hook for single-value number adjustment.
 * Used by NumberInput and Slider components.
 */
export function useNumberAdjustment(options: UseNumberAdjustmentOptions) {
  const adjustValue = (delta: number) => {
    const currentValue = options.getValue();
    const newValue = currentValue + delta * options.step;
    const finalValue = clampAndRound(
      newValue,
      options.min,
      options.max,
      options.precision,
    );
    options.setValue(finalValue);
  };

  const handleKeyDown = (e: KeyboardEvent) => {
    if (e.key === "ArrowUp" || e.key === "ArrowDown") {
      e.preventDefault();
      adjustValue(e.key === "ArrowUp" ? 1 : -1);
    }
  };

  const handleWheel = (e: WheelEvent) => {
    if (document.activeElement !== e.currentTarget) return;
    e.preventDefault();
    const delta = e.deltaY < 0 ? 1 : -1;
    adjustValue(delta);
  };

  return { adjustValue, handleKeyDown, handleWheel };
}

/**
 * Hook for indexed number adjustment.
 * Used by Vector2 and Vector3 components where each dimension is adjusted independently.
 */
export function useIndexedNumberAdjustment(
  options: UseIndexedNumberAdjustmentOptions,
) {
  const adjustValue = (index: number, delta: number) => {
    const currentValue = options.getValue(index);
    const newValue = currentValue + delta * options.step;
    const min = options.getMin(index);
    const max = options.getMax(index);
    const finalValue = clampAndRound(newValue, min, max, options.precision);
    options.setValue(index, finalValue);
  };

  const handleKeyDown = (e: KeyboardEvent, index: number) => {
    if (e.key === "ArrowUp" || e.key === "ArrowDown") {
      e.preventDefault();
      adjustValue(index, e.key === "ArrowUp" ? 1 : -1);
    }
  };

  const handleWheel = (e: WheelEvent, index: number) => {
    if (document.activeElement !== e.currentTarget) return;
    e.preventDefault();
    const delta = e.deltaY < 0 ? 1 : -1;
    adjustValue(index, delta);
  };

  return { adjustValue, handleKeyDown, handleWheel };
}
