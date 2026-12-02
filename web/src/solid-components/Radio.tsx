import { Component, createMemo, createUniqueId, For, Show } from "solid-js";
import { ViserInputComponent } from "./common.tsx";
import { GuiRadioMessage } from "../WebsocketMessages.ts";
import {
  buttonBase,
  radioDial,
  radioDot,
  radioInput,
  radioLabel,
  radioWrapper,
  segmentedButton,
} from "./ComponentStyles.css.ts";
import { useGuiActions, useGuiConfig } from "./hooks/index.ts";

const RadioComponent: Component<{ uuid: string }> = (props) => {
  // Use hooks for config and actions
  const { config, visible, disabled, label, hint, controlLayout } =
    useGuiConfig<GuiRadioMessage>(props.uuid);
  const { setValue } = useGuiActions();

  const options = createMemo(() => config()?.props?.options ?? []);
  const variant = () => config()?.props?.variant;
  const orientation = () => config()?.props?.orientation;
  const groupName = createUniqueId();

  const selectedValue = createMemo(() => {
    const current = config()?.value;
    const opts = options();
    if (typeof current === "string" && opts.includes(current)) return current;
    return opts[0] ?? "";
  });

  const handleChange = (value: unknown) => {
    if (typeof value !== "string") return;
    if (!options().includes(value)) return;
    setValue(props.uuid, value);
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
          when={variant() === "segmented"}
          fallback={
            <div
              role="radiogroup"
              aria-label={label() || "Options"}
              aria-disabled={disabled() ? "true" : undefined}
            >
              <div
                style={{
                  "margin-top": "var(--viser-spacing-xs)",
                  display: "flex",
                  gap: "var(--viser-spacing-sm)",
                  "flex-direction": orientation() === "horizontal"
                    ? "row"
                    : "column",
                }}
              >
                <For each={options()}>
                  {(option) => (
                    <label
                      class={radioWrapper}
                      aria-disabled={disabled() ? "true" : undefined}
                    >
                      <input
                        class={radioInput}
                        type="radio"
                        name={groupName}
                        value={option}
                        checked={selectedValue() === option}
                        disabled={disabled()}
                        aria-label={option}
                        onChange={() => handleChange(option)}
                      />
                      <span class={radioDial} aria-hidden="true">
                        <span class={radioDot} />
                      </span>
                      <span class={radioLabel}>{option}</span>
                    </label>
                  )}
                </For>
              </div>
            </div>
          }
        >
          <div
            role="radiogroup"
            aria-label={label() || "Options"}
            aria-disabled={disabled() ? "true" : undefined}
            style={{
              display: "flex",
              "border-radius": "var(--viser-radius-sm)",
              "background-color": "var(--vscode-input-background)",
              padding: "var(--viser-spacing-xs)",
              gap: "var(--viser-spacing-xs)",
              "flex-direction": orientation() === "horizontal"
                ? "row"
                : "column",
            }}
          >
            <For each={options()}>
              {(option) => (
                <button
                  type="button"
                  role="radio"
                  aria-checked={selectedValue() === option}
                  aria-label={option}
                  class={`${buttonBase} ${segmentedButton}`}
                  onClick={() => handleChange(option)}
                  disabled={disabled()}
                  style={{
                    "flex": "1",
                    padding: "var(--viser-spacing-xs) var(--viser-spacing-sm)",
                    border: "none",
                    "border-radius": "var(--viser-radius-xs)",
                    "background-color": selectedValue() === option
                      ? "var(--vscode-button-background)"
                      : "transparent",
                    color: selectedValue() === option
                      ? "var(--vscode-button-foreground)"
                      : "var(--vscode-foreground)",
                    cursor: disabled() ? "not-allowed" : "pointer",
                    "pointer-events": disabled() ? "none" : "auto",
                    "font-size": "var(--viser-typography-fontSize-sm)",
                    "font-weight": "var(--viser-typography-fontWeight-normal)",
                    transition: "background-color 0.15s ease, color 0.15s ease",
                    opacity: disabled()
                      ? "var(--viser-opacity-disabled)"
                      : undefined,
                  }}
                >
                  {option}
                </button>
              )}
            </For>
          </div>
        </Show>
      </ViserInputComponent>
    </Show>
  );
};

export default RadioComponent;
