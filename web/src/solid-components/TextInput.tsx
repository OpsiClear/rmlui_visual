import { Component, createEffect, createSignal, Show } from "solid-js";
import { ViserInputComponent } from "./common.tsx";
import { GuiTextMessage } from "../WebsocketMessages.ts";
import { formControlBase } from "./ComponentStyles.css.ts";
import { useMessageSender } from "../context/ViewerContext.tsx";
import { useGuiActions, useGuiConfig } from "./hooks/index.ts";
import { syncTextInputElements } from "./uncontrolledInputSync.ts";

const TextInputComponent: Component<{ uuid: string }> = (props) => {
  const sendMessage = useMessageSender();

  // Use hooks for config and actions
  const { config, visible, disabled, label, hint, controlLayout, value } =
    useGuiConfig<GuiTextMessage>(props.uuid);
  const { setValue } = useGuiActions();

  // Refs for UNCONTROLLED inputs - critical for preserving cursor/selection
  let inputRef: HTMLInputElement | undefined;
  let textareaRef: HTMLTextAreaElement | undefined;

  // Track focus state to know when to sync from store
  const [isFocused, setIsFocused] = createSignal(false);

  // Sync store value to whichever uncontrolled field is currently mounted.
  // This covers initially hidden controls and multiline toggles without
  // clobbering cursor state while the user is editing.
  createEffect(() => {
    syncTextInputElements({
      inputElement: inputRef,
      isFocused: isFocused(),
      isMultiline: !!config()?.props?.multiline,
      textareaElement: textareaRef,
      value: (value() as string) ?? "",
      visible: visible(),
    });
  });

  const handleInput = (e: InputEvent) => {
    const target = e.currentTarget as HTMLInputElement | HTMLTextAreaElement;
    setValue(props.uuid, target.value);
  };

  const handleFocus = () => {
    setIsFocused(true);
    if (config()?.props?.has_focus_listener) {
      sendMessage({
        type: "GuiFocusMessage",
        uuid: props.uuid,
      });
    }
  };

  const handleBlur = () => {
    setIsFocused(false);
    if (config()?.props?.has_blur_listener) {
      sendMessage({
        type: "GuiBlurMessage",
        uuid: props.uuid,
      });
    }
  };

  return (
    <Show when={visible()}>
      <ViserInputComponent
        uuid={props.uuid}
        hint={hint()}
        label={label()}
        control_layout={controlLayout()}
      >
        <Show
          when={config()?.props?.multiline}
          fallback={
            <input
              ref={inputRef}
              id={props.uuid}
              type="text"
              class={formControlBase}
              aria-label={label() || "Text"}
              aria-disabled={disabled() ? "true" : undefined}
              onInput={handleInput}
              onFocus={handleFocus}
              onBlur={handleBlur}
              disabled={disabled()}
            />
          }
        >
          <textarea
            ref={textareaRef}
            id={props.uuid}
            class={formControlBase}
            aria-label={label() || "Text"}
            aria-disabled={disabled() ? "true" : undefined}
            aria-multiline="true"
            onInput={handleInput}
            onFocus={handleFocus}
            onBlur={handleBlur}
            disabled={disabled()}
            // Multiline overrides the single-line height: it grows from a
            // 3-line minimum to a 9-line maximum, with a vertical resize
            // grip so users can drag the textarea taller when needed.
            style={{
              "height": "auto",
              "min-height": "var(--viser-component-textarea-minHeight)",
              "max-height": "var(--viser-component-textarea-maxHeight)",
              "resize": "vertical" as const,
            }}
          />
        </Show>
      </ViserInputComponent>
    </Show>
  );
};

export default TextInputComponent;
