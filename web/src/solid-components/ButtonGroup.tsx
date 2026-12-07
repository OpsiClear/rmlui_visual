import { Component, For, Show } from "solid-js";

import { ViserInputComponent } from "./common.tsx";
import { GuiButtonGroupMessage } from "../WebsocketMessages.ts";
import {
  buttonBase,
  buttonGroupContainer,
  buttonGroupItem,
} from "./ComponentStyles.css.ts";
import { useGuiActions, useGuiConfig } from "./hooks/index.ts";

const ButtonGroupComponent: Component<{ uuid: string }> = (props) => {
  const { config, visible, disabled, hint, label, value } = useGuiConfig<
    GuiButtonGroupMessage
  >(props.uuid);
  const { setValue } = useGuiActions();

  const handleClick = (option: string) => {
    setValue(props.uuid, option);
  };

  // Default to vertical layout for button groups (label on top) unless explicitly set
  const controlLayout = () => config()?.props?.control_layout ?? "vertical";

  return (
    <Show when={visible()}>
      <ViserInputComponent
        uuid={props.uuid}
        hint={hint()}
        label={label()}
        control_layout={controlLayout()}
      >
        <div class={buttonGroupContainer}>
          <For each={config()?.props?.options ?? []}>
            {(option) => {
              const isSelected = () => value() === option;

              return (
                <button
                  type="button"
                  class={`${buttonBase} ${buttonGroupItem}`}
                  onClick={() => handleClick(option)}
                  disabled={disabled()}
                  aria-disabled={disabled()}
                  title={option}
                  style={{
                    // Buttons size to their content's natural width and
                    // grow to share whatever slack remains on their row.
                    // `flex-basis: auto` keeps each button no smaller than
                    // its label, so wrapping happens row-by-row with no
                    // empty cells. The 1px gap between cells (showing the
                    // container's background) acts as a uniform divider.
                    "flex-grow": "1",
                    "flex-basis": "auto",
                    "min-height": "var(--viser-component-button-height)",
                    padding: "0 var(--viser-spacing-md)",
                    "font-size": "var(--viser-component-button-fontSize)",
                    border: "none",
                    "border-radius": "0",
                    "background-color": isSelected()
                      ? "var(--vscode-button-secondaryBackground)"
                      : "var(--vscode-editor-background)",
                    color: isSelected()
                      ? "var(--vscode-button-secondaryForeground)"
                      : "var(--vscode-foreground)",
                    cursor: disabled() ? "not-allowed" : "pointer",
                    "pointer-events": disabled() ? "none" : "auto",
                    opacity: disabled() ? "var(--viser-opacity-disabled)" : 1,
                    transition: "background-color 0.15s ease, color 0.15s ease",
                    "box-sizing": "border-box",
                    display: "flex",
                    "align-items": "center",
                    "justify-content": "center",
                    "white-space": "nowrap",
                  }}
                >
                  {option}
                </button>
              );
            }}
          </For>
        </div>
      </ViserInputComponent>
    </Show>
  );
};

export default ButtonGroupComponent;
