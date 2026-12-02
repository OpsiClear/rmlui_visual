import { Component, createMemo, Show } from "solid-js";

import { GuiToggleButtonMessage } from "../WebsocketMessages.ts";
import {
  htmlIconWrapper,
  stickyToggleButton,
} from "./ComponentStyles.css.ts";
import { toHexColor } from "./colorUtils.ts";
import { useGuiActions, useGuiConfig } from "./hooks/index.ts";
import { ViserDisplayComponent } from "./common.tsx";
import { iconNameToSvg } from "../utils/iconResolver.ts";

const ToggleButtonComponent: Component<{ uuid: string }> = (props) => {
  const { config, visible, disabled, value } = useGuiConfig<
    GuiToggleButtonMessage
  >(props.uuid);
  const { setValue } = useGuiActions();

  const handleClick = () => {
    setValue(props.uuid, !(value() as boolean));
  };

  const isOn = () => (value() as boolean) ?? false;

  // Pass any custom Python-side color through as a CSS variable; the
  // pressed-state selector in `stickyToggleButton` reads it via `var()`.
  const customColor = createMemo(() =>
    toHexColor(config()?.props?.color ?? null)
  );

  return (
    <Show when={visible()}>
      <ViserDisplayComponent>
        <button
          type="button"
          class={`${props.uuid} ${stickyToggleButton}`}
          onClick={handleClick}
          disabled={disabled()}
          aria-pressed={isOn() ? "true" : "false"}
          style={customColor()
            ? { "--toggleButton-color": customColor() ?? "" }
            : undefined}
        >
          <Show when={config()?.props?._icon_name != null}>
            <div
              class={htmlIconWrapper}
              innerHTML={iconNameToSvg(config()?.props?._icon_name ?? "") ?? ""}
            />
          </Show>
          {config()?.props?.label}
        </button>
      </ViserDisplayComponent>
    </Show>
  );
};

export default ToggleButtonComponent;
