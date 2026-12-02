import { Component, createEffect, createSignal, Show } from "solid-js";
import { GuiNumberMessage } from "../WebsocketMessages.ts";
import { ViserInputComponent } from "./common.tsx";
import { formControlBase } from "./ComponentStyles.css.ts";
import { useNumberAdjustment } from "./hooks/useNumberAdjustment.ts";
import { useMessageSender } from "../context/ViewerContext.tsx";
import { useGuiActions, useGuiConfig } from "./hooks/index.ts";
import { syncSingleInputValue } from "./uncontrolledInputSync.ts";
import { deriveInputAria } from "./ariaAttributes.ts";

const NumberInputComponent: Component<{ uuid: string }> = (props) => {
  const sendMessage = useMessageSender();

  // Use hooks for config and actions
  const { config, visible, disabled, label, hint, controlLayout, value } =
    useGuiConfig<GuiNumberMessage>(props.uuid);
  const { setValue } = useGuiActions();

  // Ref for UNCONTROLLED input - critical for preserving cursor/selection
  let inputRef: HTMLInputElement | undefined;

  const [isFocused, setIsFocused] = createSignal(false);

  // Helper to get current input value
  const getInputValue = () =>
    inputRef?.value ?? String((value() as number) ?? 0);

  // Sync the mounted uncontrolled field when it becomes visible or when the
  // store changes, but do not clobber active edits.
  createEffect(() => {
    syncSingleInputValue({
      inputElement: inputRef,
      isFocused: isFocused(),
      value: String((value() as number) ?? 0),
      visible: visible(),
    });
  });

  const handleInput = (e: InputEvent) => {
    const c = config();
    if (!c) return;

    const target = e.currentTarget as HTMLInputElement;
    const inputValue = target.value;
    const numValue = parseFloat(inputValue);

    if (inputValue !== "" && !isNaN(numValue)) {
      let finalValue = numValue;

      // Apply min/max constraints
      if (c.props.min !== null && finalValue < c.props.min) {
        finalValue = c.props.min;
      }
      if (c.props.max !== null && finalValue > c.props.max) {
        finalValue = c.props.max;
      }

      // Apply precision
      if (c.props.precision !== undefined) {
        finalValue = parseFloat(finalValue.toFixed(c.props.precision));
      }

      setValue(props.uuid, finalValue);
    }
  };

  const { handleKeyDown, handleWheel } = useNumberAdjustment({
    getValue: () => parseFloat(getInputValue()) || 0,
    setValue: (val) => {
      if (inputRef) inputRef.value = String(val);
      setValue(props.uuid, val);
    },
    step: config()?.props?.step || 1,
    min: config()?.props?.min ?? null,
    max: config()?.props?.max ?? null,
    precision: config()?.props?.precision,
  });

  return (
    <Show when={visible()}>
      <ViserInputComponent
        uuid={props.uuid}
        hint={hint()}
        label={label()}
        control_layout={controlLayout()}
      >
        <input
          ref={inputRef}
          id={props.uuid}
          class={formControlBase}
          type="number"
          step={config()?.props?.step || 1}
          min={config()?.props?.min ?? undefined}
          max={config()?.props?.max ?? undefined}
          aria-label={deriveInputAria({
            label: label(),
            disabled: disabled(),
            fallback: "Number",
          }).ariaLabel}
          aria-disabled={deriveInputAria({
            label: label(),
            disabled: disabled(),
            fallback: "Number",
          }).ariaDisabled}
          onInput={handleInput}
          onKeyDown={handleKeyDown}
          onWheel={handleWheel}
          onFocus={() => {
            setIsFocused(true);
            if (config()?.props?.has_focus_listener) {
              sendMessage({
                type: "GuiFocusMessage",
                uuid: props.uuid,
              });
            }
          }}
          onBlur={() => {
            setIsFocused(false);
            if (config()?.props?.has_blur_listener) {
              sendMessage({
                type: "GuiBlurMessage",
                uuid: props.uuid,
              });
            }
          }}
          disabled={disabled()}
          // Number inputs reserve a minimum width so the spinner stays
          // legible even when the surrounding column is very narrow.
          style={{
            "min-width": "var(--viser-component-input-numberMinWidth)",
          }}
        />
      </ViserInputComponent>
    </Show>
  );
};

export default NumberInputComponent;
