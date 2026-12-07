import { Component, createMemo, Show } from "solid-js";
import { ViserInputComponent } from "./common.tsx";
import { GuiCheckboxMessage } from "../WebsocketMessages.ts";
import {
  toggleInput,
  toggleSwitch,
  toggleThumb,
  toggleTrack,
} from "./ComponentStyles.css.ts";
import { useGuiActions, useGuiConfig } from "./hooks/index.ts";

const CheckboxComponent: Component<{ uuid: string }> = (props) => {
  const { visible, disabled, label, hint, controlLayout, value } = useGuiConfig<
    GuiCheckboxMessage
  >(props.uuid);
  const { setValue } = useGuiActions();

  const handleChange = (checked: boolean) => {
    setValue(props.uuid, checked);
  };

  const hasHint = createMemo(() => (hint() ?? null) !== null);
  const checkedValue = () => (value() as boolean) ?? false;

  // Wrap the entire switch in a <label> — clicking anywhere on the track
  // toggles the input it contains. The hidden input is the source of truth
  // for keyboard focus, screen-reader state, and form participation.
  //
  // The outer flex row anchors the toggle to the *right* edge of the input
  // cell (settings-row convention: "Setting name ……… [switch]") so the
  // toggle never floats in the middle of a wide cell.
  const switchInput = () => (
    <div
      style={{
        display: "flex",
        "align-items": "center",
        "justify-content": "flex-end",
        width: "100%",
      }}
    >
      <label
        class={toggleSwitch}
        aria-disabled={disabled() ? "true" : undefined}
      >
        <input
          class={toggleInput}
          type="checkbox"
          role="switch"
          id={props.uuid}
          checked={checkedValue()}
          aria-checked={checkedValue()}
          aria-label={label() || "Toggle"}
          aria-disabled={disabled() ? "true" : undefined}
          disabled={disabled()}
          onChange={(e) => handleChange(e.currentTarget.checked)}
        />
        <span class={toggleTrack} aria-hidden="true" />
        <span class={toggleThumb} aria-hidden="true" />
      </label>
    </div>
  );

  return (
    <Show when={visible()}>
      <ViserInputComponent
        uuid={props.uuid}
        label={label()}
        control_layout={controlLayout()}
        hint={hasHint() ? undefined : null}
      >
        {switchInput()}
      </ViserInputComponent>
    </Show>
  );
};

export default CheckboxComponent;
