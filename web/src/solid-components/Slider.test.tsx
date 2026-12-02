import {
  assertEquals,
  assertStrictEquals,
} from "https://deno.land/std@0.224.0/assert/mod.ts";

import { sliderKeyboardOutcome } from "./sliderKeyboard.ts";

/**
 * The slider thumb is a styled `<div>`, so it does not get keyboard
 * support from the browser. These tests cover the pure key→value mapping
 * that `Slider.tsx` and `MultiSliderComponent.tsx` both wire into their
 * `onKeyDown` handler. Verifying it here lets us regress-proof the a11y
 * fix without spinning up a JSDOM-style component renderer.
 *
 * Standard ARIA slider keyboard pattern (per W3C APG): ArrowLeft/Down
 * decrement by step, ArrowRight/Up increment by step, Home jumps to
 * min, End jumps to max, PageDown/Up step by `step * 10` (clamped).
 */

Deno.test("ArrowRight / ArrowUp increment by step and clamp at max", () => {
  const bounds = { min: 0, max: 10, step: 1, value: 5 };

  const right = sliderKeyboardOutcome("ArrowRight", bounds);
  assertEquals(right?.value, 6);
  assertEquals(right?.preventDefault, true);

  const up = sliderKeyboardOutcome("ArrowUp", bounds);
  assertEquals(up?.value, 6);

  // Clamp at max.
  const atMax = sliderKeyboardOutcome("ArrowRight", { ...bounds, value: 10 });
  assertEquals(atMax?.value, 10);
});

Deno.test("ArrowLeft / ArrowDown decrement by step and clamp at min", () => {
  const bounds = { min: 0, max: 10, step: 1, value: 5 };

  const left = sliderKeyboardOutcome("ArrowLeft", bounds);
  assertEquals(left?.value, 4);

  const down = sliderKeyboardOutcome("ArrowDown", bounds);
  assertEquals(down?.value, 4);

  // Clamp at min.
  const atMin = sliderKeyboardOutcome("ArrowLeft", { ...bounds, value: 0 });
  assertEquals(atMin?.value, 0);
});

Deno.test("Home / End jump to min / max", () => {
  const bounds = { min: 0, max: 10, step: 1, value: 5 };
  assertEquals(sliderKeyboardOutcome("Home", bounds)?.value, 0);
  assertEquals(sliderKeyboardOutcome("End", bounds)?.value, 10);
});

Deno.test(
  "PageUp / PageDown step by step*10 and clamp inside [min, max]",
  () => {
    const bounds = { min: 0, max: 10, step: 1, value: 5 };

    // value 5 + 1*10 = 15 → clamped to 10
    assertEquals(sliderKeyboardOutcome("PageUp", bounds)?.value, 10);
    // value 5 - 1*10 = -5 → clamped to 0
    assertEquals(sliderKeyboardOutcome("PageDown", bounds)?.value, 0);

    // With finer step the page advance should not be clamped.
    const fine = { min: 0, max: 100, step: 1, value: 50 };
    assertEquals(sliderKeyboardOutcome("PageUp", fine)?.value, 60);
    assertEquals(sliderKeyboardOutcome("PageDown", fine)?.value, 40);
  },
);

Deno.test("Unknown keys return null so the browser handles them", () => {
  const bounds = { min: 0, max: 10, step: 1, value: 5 };
  assertStrictEquals(sliderKeyboardOutcome("Tab", bounds), null);
  assertStrictEquals(sliderKeyboardOutcome("Enter", bounds), null);
  assertStrictEquals(sliderKeyboardOutcome("Space", bounds), null);
  assertStrictEquals(sliderKeyboardOutcome("a", bounds), null);
});

Deno.test("Default step (0.01) applies when not specified", () => {
  const bounds = { min: 0, max: 1, value: 0.5 };
  const right = sliderKeyboardOutcome("ArrowRight", bounds);
  // 0.5 + 0.01 = 0.51, snapped to step grid.
  assertEquals(right?.value !== undefined, true);
  // Floating point: 0.51 within rounding tolerance.
  const delta = Math.abs((right?.value ?? 0) - 0.51);
  assertEquals(delta < 1e-9, true);
});

Deno.test("Stepping snaps the result back onto the step grid", () => {
  // value drifted off-grid (e.g. from an inline edit). ArrowRight should
  // pull it back onto the nearest step.
  const bounds = { min: 0, max: 10, step: 1, value: 4.7 };
  const right = sliderKeyboardOutcome("ArrowRight", bounds);
  assertEquals(right?.value, 6);
  const left = sliderKeyboardOutcome("ArrowLeft", bounds);
  assertEquals(left?.value, 4);
});

// ============================================================================
// test_drag_start_fires_on_first_keypress_not_focus (R2-W3.8) — model test.
// ----------------------------------------------------------------------------
// `Slider.tsx` defers `GuiDragStartMessage` to the first value-changing key
// press after focus (instead of firing on focus itself). The corresponding
// `GuiDragEndMessage` only fires on blur when at least one key press
// happened. The Solid component itself plumbs context + signals, but the
// behaviour-under-test is a small state machine: a `hasInteracted` latch
// gated by `sliderKeyboardOutcome` returning a non-null outcome.
//
// We replicate the state machine here and exercise the focus → blur and
// focus → keypress → blur paths.
// ============================================================================

interface DragLifecycleMessage {
  type: "drag_start" | "drag_end";
}

class SliderDragLifecycleModel {
  // Mirrors the `hasInteracted` signal in Slider.tsx — see W3.8 fix.
  private hasInteracted = false;
  public readonly messages: DragLifecycleMessage[] = [];

  onFocus(): void {
    this.hasInteracted = false;
  }

  onKey(key: string): void {
    const bounds = { min: 0, max: 10, step: 1, value: 5 };
    const outcome = sliderKeyboardOutcome(key, bounds);
    if (!outcome) return; // Non-value-changing key (e.g. Tab).
    if (!this.hasInteracted) {
      this.hasInteracted = true;
      this.messages.push({ type: "drag_start" });
    }
  }

  onBlur(): void {
    if (this.hasInteracted) {
      this.messages.push({ type: "drag_end" });
    }
    this.hasInteracted = false;
  }
}

Deno.test(
  "test_drag_start_fires_on_first_keypress_not_focus (R2-W3.8)",
  () => {
    const model = new SliderDragLifecycleModel();

    // Focus alone must NOT fire drag-start any more — that was the
    // pre-W3.8 behaviour that noisily called user `on_drag_start`
    // callbacks every time someone Tab-ed onto the slider.
    model.onFocus();
    assertEquals(model.messages.length, 0);

    // First value-changing key press fires drag-start exactly once.
    model.onKey("ArrowRight");
    assertEquals(model.messages.length, 1);
    assertEquals(model.messages[0].type, "drag_start");

    // Subsequent key presses continue the same conceptual drag — no new
    // drag-start.
    model.onKey("ArrowRight");
    model.onKey("ArrowLeft");
    assertEquals(model.messages.length, 1);

    // Blur with at least one keypress fires drag-end and resets the
    // latch so the next focus starts fresh.
    model.onBlur();
    assertEquals(model.messages.length, 2);
    assertEquals(model.messages[1].type, "drag_end");
  },
);

Deno.test(
  "Focus → blur with no keypress fires NO drag messages (R2-W3.8)",
  () => {
    // The "noisy callbacks" scenario from the audit: user Tab-s onto the
    // slider, decides not to change it, Tab-s away. Python should hear
    // nothing at all from the drag-listener path.
    const model = new SliderDragLifecycleModel();
    model.onFocus();
    model.onBlur();
    assertEquals(model.messages.length, 0);
  },
);

Deno.test(
  "Non-value keys between focus and blur do not arm drag-start (R2-W3.8)",
  () => {
    // Tab/Enter/Space don't drive a value change on the slider thumb (per
    // sliderKeyboardOutcome returning null). They should NOT arm the
    // drag-start latch.
    const model = new SliderDragLifecycleModel();
    model.onFocus();
    model.onKey("Tab");
    model.onKey("Enter");
    model.onBlur();
    assertEquals(model.messages.length, 0);
  },
);
