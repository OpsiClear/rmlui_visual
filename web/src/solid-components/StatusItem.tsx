import { Component, Show } from "solid-js";

import { GuiStatusMessage } from "../WebsocketMessages.ts";
import { statusButton } from "./ComponentStyles.css.ts";
import { useGuiActions, useGuiConfig } from "./hooks/index.ts";
import { iconNameToSvg } from "../utils/iconResolver.ts";

// Consistent font styling matching "Connected" text
const LABEL_FONT_STYLE = {
  "font-size": "inherit",
  "font-weight": "inherit",
  "letter-spacing": "var(--viser-component-typography-letterSpacingTight)",
};

const StatusItemComponent: Component<{ uuid: string }> = (props) => {
  const { config, visible, disabled, label, hint } = useGuiConfig<
    GuiStatusMessage
  >(props.uuid);
  const { sendMessage } = useGuiActions();

  const iconHtml = () => { const n = config()?.props?._icon_name; return n ? iconNameToSvg(n) : null; };

  const handleClick = () => {
    if (!config()?.props?.has_click_listener) return;
    sendMessage({
      type: "GuiUpdateMessage",
      uuid: props.uuid,
      updates: { value: true },
    });
  };

  return (
    <Show when={visible()}>
      <div
        style={{
          display: "flex",
          "align-items": "center",
          height: "100%",
        }}
      >
        <button
          type="button"
          class={statusButton}
          id={props.uuid ?? ""}
          onClick={handleClick}
          aria-disabled={disabled()}
          style={{
            height: "100%",
            "min-height": "unset",
            "padding-left": "var(--viser-spacing-sm)",
            "padding-right": "var(--viser-spacing-sm)",
            border: "0",
            opacity: disabled() ? "var(--viser-opacity-disabled)" : "1",
            cursor: disabled() ? "default" : "pointer",
            color: "var(--vscode-statusBar-foreground)",
            "border-radius": "0",
            display: "flex",
            "align-items": "center",
            gap: "var(--viser-spacing-xs)",
            ...LABEL_FONT_STYLE,
          }}
          disabled={disabled()}
        >
          <Show when={iconHtml()}>
            <span
              class="status-bar-item"
              innerHTML={iconHtml() ?? undefined}
              style={{
                width: "var(--viser-component-statusBar-iconSize)",
                height: "var(--viser-component-statusBar-iconSize)",
                display: "inline-flex",
                "align-items": "center",
                "justify-content": "center",
                "flex-shrink": "0",
                "line-height": "1",
              }}
            />
          </Show>
          <span style={{ "line-height": "1" }}>{label()}</span>
        </button>
      </div>
    </Show>
  );
};

export default StatusItemComponent;
