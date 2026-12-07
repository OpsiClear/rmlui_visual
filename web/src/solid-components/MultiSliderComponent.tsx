import {
  Component,
  createMemo,
  createSignal,
  Index,
  onCleanup,
  onMount,
  Show,
} from "solid-js";
import { inputBase, interactiveBase } from "./ComponentStyles.css.ts";
import { SHADOWS, SLIDER } from "./StyleConstants.ts";
import { sliderKeyboardOutcome } from "./sliderKeyboard.ts";
import { clearResetTimeout, scheduleResetTimeout } from "./timeoutUtils.ts";

interface MultiSliderProps {
  min: number;
  max: number;
  step?: number;
  value: number[];
  onChange: (value: number[]) => void;
  marks?: { value: number; label?: string | null }[] | null;
  fixedEndpoints?: boolean;
  minRange?: number;
  precision?: number;
  id?: string;
  class?: string;
  disabled?: boolean;
  pt?: string;
  pb?: string;
}

export const MultiSlider: Component<MultiSliderProps> = (props) => {
  const [activeThumb, setActiveThumb] = createSignal<number | null>(null);
  const [editingThumb, setEditingThumb] = createSignal<number | null>(null);
  let trackRef: HTMLDivElement | undefined;

  const getPercentage = (val: number) => {
    return ((val - props.min) / (props.max - props.min)) * 100;
  };

  const getValueFromPosition = (clientX: number) => {
    if (!trackRef) return props.min;
    const rect = trackRef.getBoundingClientRect();
    const percentage = Math.max(
      0,
      Math.min(1, (clientX - rect.left) / rect.width),
    );
    const rawValue = percentage * (props.max - props.min) + props.min;
    const step = props.step ?? 1;
    return Math.round(rawValue / step) * step;
  };

  const findClosestThumb = (targetValue: number) => {
    if (props.value.length === 0) return -1;
    let minDistance = Infinity;
    let closestIndex = 0;
    props.value.forEach((val, index) => {
      const distance = Math.abs(val - targetValue);
      if (distance < minDistance) {
        minDistance = distance;
        closestIndex = index;
      }
    });
    return closestIndex;
  };

  const clamp = (value: number, min: number, max: number) =>
    Math.max(min, Math.min(max, value));

  const updateValue = (newValue: number, thumbIndex: number) => {
    const newValues = [...props.value];
    newValues[thumbIndex] = clamp(newValue, props.min, props.max);
    const _minRange = props.minRange || props.step || 0;

    // Prevent overlapping with next thumb
    if (
      thumbIndex < newValues.length - 1 &&
      newValues[thumbIndex] > newValues[thumbIndex + 1] - _minRange
    ) {
      newValues[thumbIndex] = newValues[thumbIndex + 1] - _minRange;
    }

    // Prevent overlapping with previous thumb
    if (
      thumbIndex > 0 &&
      newValues[thumbIndex] < newValues[thumbIndex - 1] + _minRange
    ) {
      newValues[thumbIndex] = newValues[thumbIndex - 1] + _minRange;
    }

    // Respect fixed endpoints
    if (
      props.fixedEndpoints &&
      (thumbIndex === 0 || thumbIndex === newValues.length - 1)
    ) {
      return;
    }

    props.onChange(newValues);
  };

  const handleTrackMouseDown = (e: MouseEvent) => {
    if (props.disabled || props.value.length === 0) return;
    e.preventDefault();

    const targetValue = getValueFromPosition(e.clientX);
    const thumbIndex = findClosestThumb(targetValue);
    if (thumbIndex === -1) return;

    setActiveThumb(thumbIndex);
    updateValue(targetValue, thumbIndex);

    const handleMouseMove = (e: MouseEvent) => {
      const newValue = getValueFromPosition(e.clientX);
      updateValue(newValue, thumbIndex);
    };

    const handleMouseUp = () => {
      setActiveThumb(null);
      document.removeEventListener("mousemove", handleMouseMove);
      document.removeEventListener("mouseup", handleMouseUp);
    };

    document.addEventListener("mousemove", handleMouseMove);
    document.addEventListener("mouseup", handleMouseUp);
  };

  const handleThumbMouseDown = (e: MouseEvent, index: number) => {
    e.stopPropagation();
    if (props.disabled) return;
    e.preventDefault();

    setActiveThumb(index);

    const handleMouseMove = (e: MouseEvent) => {
      const newValue = getValueFromPosition(e.clientX);
      updateValue(newValue, index);
    };

    const handleMouseUp = () => {
      setActiveThumb(null);
      document.removeEventListener("mousemove", handleMouseMove);
      document.removeEventListener("mouseup", handleMouseUp);
    };

    document.addEventListener("mousemove", handleMouseMove);
    document.addEventListener("mouseup", handleMouseUp);
  };

  const handleInputChange = (index: number, value: string) => {
    const num = parseFloat(value);
    if (value !== "" && !isNaN(num)) {
      updateValue(num, index);
    }
  };

  const formatValue = (val: number) => val.toFixed(props.precision ?? 2);

  // Memoize the fill-segment iteration source so we don't re-allocate
  // (and force `<Index>` to re-key) on every render. `props.value` is a
  // primitive `number[]`; with `<For>` every value change re-keyed each
  // thumb, and the inline `.slice(0, -1)` made that worse by churning a
  // new array each pass. `<Index>` reuses DOM nodes by position so the
  // signal reads inside each row only invalidate that one row.
  const fillSegments = createMemo(() => props.value.slice(0, -1));

  /**
   * Keyboard a11y for each thumb. The neighbour-overlap clamping is
   * already handled by `updateValue`, so we only need to compute the
   * candidate "if there were no other thumbs" value and hand it off.
   */
  const handleThumbKeyDown = (e: KeyboardEvent, index: number) => {
    if (props.disabled) return;
    const current = props.value[index];
    if (current === undefined) return;
    const outcome = sliderKeyboardOutcome(e.key, {
      min: props.min,
      max: props.max,
      step: props.step,
      value: current,
    });
    if (!outcome) return;
    e.preventDefault();
    e.stopPropagation();
    updateValue(outcome.value, index);
  };

  return (
    <div
      id={props.id}
      class={props.class}
      style={{
        "padding-top": props.pt ?? "0",
        "padding-bottom": props.pb ?? "0",
        width: "100%",
      }}
    >
      {/* Outer wrapper - equal margins ensure track is centered with label */}
      <div
        style={{
          position: "relative",
          // Equal top/bottom margins center the track with the label
          "margin-top": props.marks
            ? "var(--viser-component-slider-marksMargin)"
            : "0",
          "margin-bottom": props.marks
            ? "var(--viser-component-slider-marksMargin)"
            : "0",
        }}
      >
        {/* Track container - this determines the centered height for label alignment */}
        <div
          class={undefined}
          style={{
            position: "relative",
            "padding-top":
              "var(--viser-component-slider-containerPaddingVertical)",
            "padding-bottom":
              "var(--viser-component-slider-containerPaddingVertical)",
          }}
        >
          {/* Track */}
          <div
            ref={trackRef}
            onMouseDown={handleTrackMouseDown}
            style={{
              height: SLIDER.trackHeight,
              "border-radius": SLIDER.thumbRadius,
              "background-color": "var(--vscode-scrollbarSlider-background)",
              position: "relative",
              cursor: props.disabled ? "not-allowed" : "pointer",
            }}
          >
            {/* Fill segments between thumbs */}
            <Index each={fillSegments()}>
              {(_, index) => {
                const startP = () => getPercentage(props.value[index]);
                const endP = () => getPercentage(props.value[index + 1]);
                return (
                  <div
                    style={{
                      position: "absolute",
                      left: `${startP()}%`,
                      width: `${endP() - startP()}%`,
                      height: "100%",
                      "background-color": "var(--vscode-focusBorder)",
                      "border-radius": SLIDER.thumbRadius,
                      "pointer-events": "none",
                    }}
                  />
                );
              }}
            </Index>

            {
              /* Thumbs with inline input on double-click. Use `<Index>`
                because the iteration source is a primitive number[] —
                with `<For>` every value mutation re-keys every thumb. */
            }
            <Index each={props.value}>
              {(val, index) => {
                const isEditing = () => editingThumb() === index;
                let inputRef: HTMLInputElement | undefined;
                const pct = () => getPercentage(val());

                return (
                  <div
                    style={{
                      position: "absolute",
                      left: `${pct()}%`,
                      top: "50%",
                      // At 0%: left edge aligns with bar start (translateX 0)
                      // At 100%: right edge aligns with bar end (translateX -100%)
                      transform: `translate(-${pct()}%, -50%)`,
                      "z-index": activeThumb() === index || isEditing()
                        ? "2"
                        : "1",
                    }}
                  >
                    {/* Thumb handle - hidden when editing */}
                    <Show when={!isEditing()}>
                      <div
                        class={interactiveBase}
                        role="slider"
                        tabindex={props.disabled ? -1 : 0}
                        aria-label={`Thumb ${index + 1}`}
                        aria-valuemin={props.min}
                        aria-valuemax={props.max}
                        aria-valuenow={val()}
                        aria-valuetext={formatValue(val())}
                        aria-disabled={props.disabled || undefined}
                        aria-orientation="horizontal"
                        onMouseDown={(e: MouseEvent) =>
                          handleThumbMouseDown(e, index)}
                        onKeyDown={(e: KeyboardEvent) =>
                          handleThumbKeyDown(e, index)}
                        onDblClick={(e) => {
                          e.stopPropagation();
                          e.preventDefault();
                          if (!props.disabled) {
                            setEditingThumb(index);
                          }
                        }}
                        style={{
                          width: SLIDER.thumbWidth,
                          height: SLIDER.thumbHeight,
                          "background-color": props.disabled
                            ? "var(--vscode-disabledForeground)"
                            : "var(--vscode-button-background)",
                          "border-radius": SLIDER.thumbRadius,
                          cursor: props.disabled ? "not-allowed" : "grab",
                          "box-shadow": activeThumb() === index
                            ? "0 0 0 2px var(--vscode-focusBorder)"
                            : SHADOWS.slider,
                          transition: "box-shadow 0.1s",
                        }}
                      />
                    </Show>

                    {/* Inline input - appears on top of handle on double-click */}
                    <Show when={isEditing()}>
                      {(() => {
                        // Local state for editing - only commits on Enter or blur
                        const [localValue, setLocalValue] = createSignal(
                          formatValue(val()),
                        );
                        let focusTimeoutId: number | undefined;

                        const commitValue = () => {
                          const num = parseFloat(localValue());
                          if (!isNaN(num)) {
                            handleInputChange(index, localValue());
                          }
                          setEditingThumb(null);
                        };

                        // Click outside handler - commit and close
                        const handleClickOutside = (e: MouseEvent) => {
                          if (
                            inputRef && !inputRef.contains(e.target as Node)
                          ) {
                            commitValue();
                          }
                        };

                        // Wheel handler - adjust value immediately
                        const handleWheel = (e: WheelEvent) => {
                          e.preventDefault();
                          const step = props.step ?? 0.01;
                          const delta = e.deltaY < 0 ? 1 : -1;
                          const currentValue = parseFloat(localValue()) ||
                            val();
                          const newValue = Math.max(
                            props.min,
                            Math.min(props.max, currentValue + delta * step),
                          );
                          setLocalValue(formatValue(newValue));
                          updateValue(newValue, index);
                        };

                        onMount(() => {
                          document.addEventListener(
                            "mousedown",
                            handleClickOutside,
                          );
                          // Focus and select the input after mount
                          focusTimeoutId = scheduleResetTimeout(
                            focusTimeoutId,
                            0,
                            window,
                            () => {
                              focusTimeoutId = undefined;
                              inputRef?.focus();
                              inputRef?.select();
                            },
                          );
                        });

                        onCleanup(() => {
                          document.removeEventListener(
                            "mousedown",
                            handleClickOutside,
                          );
                          clearResetTimeout(focusTimeoutId, window);
                        });

                        return (
                          <input
                            ref={inputRef}
                            class={inputBase}
                            type="number"
                            value={localValue()}
                            onInput={(e) =>
                              setLocalValue(e.currentTarget.value)}
                            onWheel={handleWheel}
                            min={props.min}
                            max={props.max}
                            step={props.step ?? 0.01}
                            onKeyDown={(e) => {
                              if (e.key === "Enter") {
                                commitValue();
                              } else if (e.key === "Escape") {
                                // Cancel without committing
                                setEditingThumb(null);
                              }
                            }}
                            style={{
                              width: SLIDER.inlineInputWidth,
                              padding: "0.125em 0.25em",
                              height: SLIDER.inlineInputHeight,
                              "font-size": SLIDER.inlineInputFontSize,
                              border: "1px solid var(--vscode-focusBorder)",
                              "border-radius": "var(--viser-radius-sm)",
                              "background-color":
                                "var(--vscode-input-background)",
                              color: "var(--vscode-input-foreground)",
                              "text-align": "center",
                              "box-sizing": "border-box",
                              "box-shadow": SHADOWS.sliderPopover,
                              transform: "translateX(-50%) translateX(4px)",
                            }}
                          />
                        );
                      })()}
                    </Show>
                  </div>
                );
              }}
            </Index>
          </div>
        </div>
        {/* End of track container */}

        {/* Marks - absolutely positioned in margin space below track container */}
        <Show when={props.marks}>
          <div
            style={{
              position: "absolute",
              left: "0",
              right: "0",
              top: "100%",
            }}
          >
            {props.marks?.map((mark) => {
              const pct = getPercentage(mark.value);
              const isFirst = pct <= 0;
              const isLast = pct >= 100;
              return (
                <span
                  style={{
                    position: "absolute",
                    left: isLast ? "auto" : `${pct}%`,
                    right: isLast ? "0" : "auto",
                    transform: isFirst || isLast ? "none" : "translateX(-50%)",
                    "font-size": SLIDER.markFontSize,
                    color: "var(--vscode-descriptionForeground)",
                    "white-space": "nowrap",
                    "user-select": "none",
                  }}
                >
                  {mark.label}
                </span>
              );
            })}
          </div>
        </Show>
      </div>
    </div>
  );
};
