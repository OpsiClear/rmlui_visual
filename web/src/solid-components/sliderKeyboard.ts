/**
 * Slider keyboard a11y helpers (no UI dependencies).
 *
 * The custom slider in `Slider.tsx` and `MultiSliderComponent.tsx` is a
 * styled `<div>` thumb on a `<div>` track — it does not get keyboard
 * support from the browser the way a native `<input type="range">` would.
 * This module provides a pure function that maps a `KeyboardEvent.key`
 * plus the slider's bounds to either a new value or a sentinel that says
 * "this key isn't ours, let the browser handle it".
 *
 * Standard ARIA slider keyboard interactions implemented:
 *   - ArrowLeft / ArrowDown  → value -= step
 *   - ArrowRight / ArrowUp   → value += step
 *   - Home                   → min
 *   - End                    → max
 *   - PageDown               → value -= step * 10 (clamped)
 *   - PageUp                 → value += step * 10 (clamped)
 *
 * See https://www.w3.org/WAI/ARIA/apg/patterns/slider/#keyboardinteraction
 */

export interface SliderKeyboardBounds {
  /** Inclusive minimum value of the slider. */
  min: number;
  /** Inclusive maximum value of the slider. */
  max: number;
  /** Step size; defaults to 0.01 to match the legacy slider behaviour. */
  step?: number;
  /** Current slider value. */
  value: number;
}

export interface SliderKeyboardOutcome {
  /** New slider value to commit. */
  value: number;
  /** Whether the keydown event should be `preventDefault`-ed. */
  preventDefault: true;
}

/** Result of {@link sliderKeyboardOutcome} when the key is not a slider key. */
export type SliderKeyboardResult = SliderKeyboardOutcome | null;

const PAGE_STEP_MULTIPLIER = 10;

function clamp(value: number, min: number, max: number): number {
  return Math.max(min, Math.min(max, value));
}

/**
 * Round a stepped value to the nearest multiple of `step` so floating
 * point arithmetic doesn't drift. Mirrors the rounding the pointer-based
 * slider already applies via `Math.round(raw / step) * step`.
 */
function snapToStep(value: number, step: number): number {
  if (step <= 0) return value;
  return Math.round(value / step) * step;
}

/**
 * Map a keyboard key to a slider outcome. Returns `null` for keys that
 * the slider does not handle — callers should not call `preventDefault`
 * in that case so browser shortcuts and global hotkeys keep working.
 */
export function sliderKeyboardOutcome(
  key: string,
  bounds: SliderKeyboardBounds,
): SliderKeyboardResult {
  const { min, max, value } = bounds;
  const step = bounds.step ?? 0.01;
  const pageStep = step * PAGE_STEP_MULTIPLIER;

  let next: number;
  switch (key) {
    case "ArrowLeft":
    case "ArrowDown":
      next = snapToStep(value - step, step);
      break;
    case "ArrowRight":
    case "ArrowUp":
      next = snapToStep(value + step, step);
      break;
    case "PageDown":
      next = snapToStep(value - pageStep, step);
      break;
    case "PageUp":
      next = snapToStep(value + pageStep, step);
      break;
    case "Home":
      next = min;
      break;
    case "End":
      next = max;
      break;
    default:
      return null;
  }

  return {
    value: clamp(next, min, max),
    preventDefault: true,
  };
}
