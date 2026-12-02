import { Component, Show } from "solid-js";
import { GuiLabelMessage } from "../WebsocketMessages.ts";
import { toHexColor } from "./colorUtils.ts";
import { ViserDisplayComponent } from "./common.tsx";
import { useGuiConfig } from "./hooks/index.ts";
import { iconNameToSvg } from "../utils/iconResolver.ts";

const LabelComponent: Component<{ uuid: string }> = (props) => {
  const { config, visible, value } = useGuiConfig<GuiLabelMessage>(props.uuid);

  const color = () => toHexColor(config()?.props?.color ?? null) ?? "inherit";
  const iconHtml = () => { const n = config()?.props?._icon_name; return n ? iconNameToSvg(n) : null; };

  return (
    <Show when={visible()}>
      <ViserDisplayComponent>
        <div
          style={{
            display: "flex",
            "align-items": "center",
            gap: "var(--viser-spacing-xs)",
            color: color(),
            "white-space": "nowrap",
            "font-size": "var(--viser-typography-fontSize-sm)",
          }}
        >
          <Show when={iconHtml()}>
            <div
              style={{
                display: "flex",
                "align-items": "center",
                width: "var(--viser-component-icon-inline)",
                height: "var(--viser-component-icon-inline)",
              }}
              innerHTML={iconHtml() ?? undefined}
            />
          </Show>
          {value() as string}
        </div>
      </ViserDisplayComponent>
    </Show>
  );
};

export default LabelComponent;
