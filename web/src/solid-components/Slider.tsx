import { Component, createSignal, onCleanup, onMount, Show } from "solid-js";
import { GuiSliderMessage } from "../WebsocketMessages.ts";
import { ViserInputComponent } from "./common.tsx";
import { inputBase, interactiveBase } from "./ComponentStyles.css.ts";
import { useMessageSender } from "../context/ViewerContext.tsx";
import { SHADOWS, SLIDER } from "./StyleConstants.ts";
import { useGuiActions, useGuiConfig } from "./hooks/index.ts";
import { sliderKeyboardOutcome } from "./sliderKeyboard.ts";
import { clearResetTimeout, scheduleResetTimeout } from "./timeoutUtils.ts";

const SliderComponent: Component<{ uuid: string }> = (props) => {
  const sendMessage = useMessageSender();
  const { config, visible, disabled, label, hint, controlLayout } =
    useGuiConfig<GuiSliderMessage>(props.uuid);
  const { setValue } = useGuiActions();

  const [isDragging, setIsDragging] = createSignal(false);
  const [isEditing, setIsEditing] = createSignal(false);
  let trackRef: HTMLDivElement | undefined;
  let inputRef: HTMLInputElement | undefined;

  const updateValue = (value: number) => {
    setValue(props.uuid, value);
  };

  const marks = () => {
    const c = config();
    if (!c) return [];
    if (c.props._marks === null) {
      return [
        { value: c.props.min, label: formatNumber(c.props.min) },
        { value: c.props.max, label: formatNumber(c.props.max) },
      ];
    }
    return c.props._marks;
  };

  const formatNumber = (n: number) => n.toFixed(6).replace(/\.?0+$/, "");
  const formatValue = (val: number) =>
    val.toFixed(config()?.props?.precision ?? 2);

  const getPercentage = (val: number) => {
    const c = config();
    if (!c) return 0;
    return ((val - c.props.min) / (c.props.max - c.props.min)) * 100;
  };

  const getValueFromPosition = (clientX: number) => {
    const c = config();
    if (!trackRef || !c) return c?.value ?? 0;
    const rect = trackRef.getBoundingClientRect();
    const percentage = Math.max(
      0,
      Math.min(1, (clientX - rect.left) / rect.width),
    );
    const rawValue = percentage * (c.props.max - c.props.min) + c.props.min;
    const step = c.props.step ?? 0.01;
    return Math.round(rawValue / step) * step;
  };

  const handleMouseDown = (e: MouseEvent) => {
    const c = config();
    if (!c || disabled()) return;
    e.preventDefault();
    setIsDragging(true);

    // Send drag start message (only if Python has registered a drag callback)
    if (config()?.props?.has_drag_listener) {
      sendMessage({
        type: "GuiDragStartMessage",
        uuid: props.uuid,
      });
    }

    const newValue = getValueFromPosition(e.clientX);
    updateValue(Math.max(c.props.min, Math.min(c.props.max, newValue)));

    const handleMouseMove = (e: MouseEvent) => {
      const c = config();
      if (!c) return;
      const newValue = getValueFromPosition(e.clientX);
      updateValue(Math.max(c.props.min, Math.min(c.props.max, newValue)));
    };

    const handleMouseUp = () => {
      setIsDragging(false);

      // Send drag end message (only if Python has registered a drag callback)
      if (config()?.props?.has_drag_listener) {
        sendMessage({
          type: "GuiDragEndMessage",
          uuid: props.uuid,
        });
      }

      document.removeEventListener("mousemove", handleMouseMove);
      document.removeEventListener("mouseup", handleMouseUp);
    };

    document.addEventListener("mousemove", handleMouseMove);
    document.addEventListener("mouseup", handleMouseUp);
  };

  const fillPercent = () => getPercentage(config()?.value ?? 0);

  // `hasInteracted` tracks whether the user has actually moved the value
  // via the keyboard since the thumb received focus. We defer
  // `GuiDragStartMessage` to the first such key press (and only fire
  // `GuiDragEndMessage` on blur if it was paired with one) so Python
  // callbacks aren't spammed by Tab navigation that never changes value.
  const [hasInteracted, setHasInteracted] = createSignal(false);

  /**
   * Keyboard a11y on the thumb. Standard ARIA slider keys map to value
   * changes; we also fire the same `GuiDragStartMessage` /
   * `GuiDragEndMessage` pair the mouse path uses so keyboard users get
   * `on_drag_start` / `on_drag_end` callbacks on the Python side — but
   * only on the *first* interacting key press, not on every focus.
   */
  const handleKeyDown = (e: KeyboardEvent) => {
    const c = config();
    if (!c || disabled()) return;
    const outcome = sliderKeyboardOutcome(e.key, {
      min: c.props.min,
      max: c.props.max,
      step: c.props.step,
      value: c.value,
    });
    if (!outcome) return;
    e.preventDefault();
    e.stopPropagation();
    // Fire drag-start on the first interacting key only; subsequent key
    // presses while focused continue the same conceptual "drag".
    if (!hasInteracted()) {
      setHasInteracted(true);
      if (config()?.props?.has_drag_listener) {
        sendMessage({ type: "GuiDragStartMessage", uuid: props.uuid });
      }
    }
    updateValue(outcome.value);
  };

  /**
   * Focus alone is no longer treated as the start of a drag — wait for an
   * actual value-changing key press. This keeps `on_drag_start` callbacks
   * silent when the user just Tabs past the slider.
   */
  const handleFocus = () => {
    if (disabled()) return;
    setHasInteracted(false);
  };

  /**
   * Pair with {@link handleKeyDown} — only fire drag-end if a key press
   * actually drove a value change while focused. Reset the latch so the
   * next focus starts fresh.
   */
  const handleBlur = () => {
    if (hasInteracted() && config()?.props?.has_drag_listener) {
      sendMessage({ type: "GuiDragEndMessage", uuid: props.uuid });
    }
    setHasInteracted(false);
  };

  const ariaValueText = () => {
    const c = config();
    if (!c) return undefined;
    return formatValue(c.value);
  };

  return (
    <Show when={visible()}>
      <ViserInputComponent
        uuid={props.uuid}
        hint={hint()}
        label={label()}
        control_layout={controlLayout()}
      >
        {/* Outer wrapper - equal margins ensure track is centered with label */}
        <div
          style={{
            width: "100%",
            position: "relative",
            // Equal top/bottom margins center the track with the label
            "margin-top": marks().length > 0
              ? "var(--viser-component-slider-marksMargin)"
              : "0",
            "margin-bottom": marks().length > 0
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
              onMouseDown={handleMouseDown}
              style={{
                height: SLIDER.trackHeight,
                "border-radius": SLIDER.thumbRadius,
                "background-color": "var(--vscode-scrollbarSlider-background)",
                position: "relative",
                cursor: disabled() ? "not-allowed" : "pointer",
              }}
            >
              {/* Fill */}
              <div
                style={{
                  position: "absolute",
                  left: "0",
                  top: "0",
                  height: "100%",
                  width: `${fillPercent()}%`,
                  "background-color": "var(--vscode-focusBorder)",
                  "border-radius": SLIDER.thumbRadius,
                  "pointer-events": "none",
                }}
              />

              {/* Thumb with inline input on double-click */}
              <div
                style={{
                  position: "absolute",
                  left: `${fillPercent()}%`,
                  top: "50%",
                  // At 0%: left edge aligns with bar start (translateX 0)
                  // At 100%: right edge aligns with bar end (translateX -100%)
                  transform: `translate(-${fillPercent()}%, -50%)`,
                  "z-index": isDragging() || isEditing() ? "2" : "1",
                }}
              >
                {/* Thumb handle - hidden when editing */}
                <Show when={!isEditing()}>
                  <div
                    class={interactiveBase}
                    role="slider"
                    tabindex={disabled() ? -1 : 0}
                    aria-label={label() || "Slider"}
                    aria-valuemin={config()?.props?.min}
                    aria-valuemax={config()?.props?.max}
                    aria-valuenow={config()?.value}
                    aria-valuetext={ariaValueText()}
                    aria-disabled={disabled() || undefined}
                    aria-orientation="horizontal"
                    onMouseDown={(e: MouseEvent) => {
                      e.stopPropagation();
                      handleMouseDown(e);
                    }}
                    onKeyDown={handleKeyDown}
                    onFocus={handleFocus}
                    onBlur={handleBlur}
                    onDblClick={(e) => {
                      e.stopPropagation();
                      e.preventDefault();
                      if (!disabled()) {
                        setIsEditing(true);
                      }
                    }}
                    style={{
                      width: SLIDER.thumbWidth,
                      height: SLIDER.thumbHeight,
                      "background-color": disabled()
                        ? "var(--vscode-disabledForeground)"
                        : "var(--vscode-button-background)",
                      "border-radius": SLIDER.thumbRadius,
                      cursor: disabled() ? "not-allowed" : "grab",
                      "box-shadow": isDragging()
                        ? "0 0 0 2px var(--vscode-focusBorder)"
                        : SHADOWS.slider,
                      transition: "box-shadow 0.1s",
                      outline: "none",
                    }}
                  />
                </Show>

                {/* Inline input - appears on top of handle on double-click */}
                <Show when={isEditing()}>
                  {(() => {
                    // Local state for editing - only commits on Enter or blur
                    const [localValue, setLocalValue] = createSignal(
                      formatValue(config()?.value ?? 0),
                    );
                    let focusTimeoutId: number | undefined;

                    const commitValue = () => {
                      const c = config();
                      if (!c) return;
                      const num = parseFloat(localValue());
                      if (!isNaN(num)) {
                        const clampedValue = Math.max(
                          c.props.min,
                          Math.min(c.props.max, num),
                        );
                        updateValue(clampedValue);
                      }
                      setIsEditing(false);
                    };

                    // Click outside handler - commit and close
                    const handleClickOutside = (e: MouseEvent) => {
                      if (inputRef && !inputRef.contains(e.target as Node)) {
                        commitValue();
                      }
                    };

                    // Wheel handler - adjust value immediately
                    const handleWheel = (e: WheelEvent) => {
                      const c = config();
                      if (!c) return;
                      e.preventDefault();
                      const step = c.props.step ?? 0.01;
                      const delta = e.deltaY < 0 ? 1 : -1;
                      const currentValue = parseFloat(localValue()) || c.value;
                      const newValue = Math.max(
                        c.props.min,
                        Math.min(c.props.max, currentValue + delta * step),
                      );
                      setLocalValue(formatValue(newValue));
                      updateValue(newValue);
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
                        onInput={(e) => setLocalValue(e.currentTarget.value)}
                        onWheel={handleWheel}
                        min={config()?.props?.min}
                        max={config()?.props?.max}
                        step={config()?.props?.step ?? 0.01}
                        onKeyDown={(e) => {
                          if (e.key === "Enter") {
                            commitValue();
                          } else if (e.key === "Escape") {
                            // Cancel without committing
                            setIsEditing(false);
                          }
                        }}
                        style={{
                          width: SLIDER.inlineInputWidth,
                          padding: "0.125em 0.25em",
                          height: SLIDER.inlineInputHeight,
                          "font-size": SLIDER.inlineInputFontSize,
                          border: "1px solid var(--vscode-focusBorder)",
                          "border-radius": "var(--viser-radius-sm)",
                          "background-color": "var(--vscode-input-background)",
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
            </div>
          </div>
          {/* End of track container */}

          {/* Marks - absolutely positioned in margin space below track container */}
          <Show when={marks().length > 0}>
            <div
              style={{
                position: "absolute",
                left: "0",
                right: "0",
                top: "100%",
              }}
            >
              {marks().map((mark) => {
                const pct = getPercentage(mark.value);
                const isFirst = pct <= 0;
                const isLast = pct >= 100;
                return (
                  <span
                    style={{
                      position: "absolute",
                      left: isLast ? "auto" : `${pct}%`,
                      right: isLast ? "0" : "auto",
                      transform: isFirst || isLast
                        ? "none"
                        : "translateX(-50%)",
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
      </ViserInputComponent>
    </Show>
  );
};

export default SliderComponent;
