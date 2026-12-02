/**
 * ToolbarIconButton - A compact icon button for toolbars.
 *
 * Features:
 * - 28x28px icon button
 * - Active/disabled states
 * - Tooltip support
 * - Click handler sends GuiUpdateMessage
 */

import { Component, createMemo, Show, useContext } from "solid-js";
import { GuiToolbarIconButtonMessage } from "../WebsocketMessages.ts";
import { GuiComponentContext } from "../solid-control-panel/GuiComponentContext.tsx";
import { useGuiConfig } from "./hooks/index.ts";
import { toHexColor } from "./colorUtils.ts";
import { htmlIconWrapper, toolbarButton } from "./ComponentStyles.css.ts";
import { iconNameToSvg } from "../utils/iconResolver.ts";
import HoverTooltip from "./HoverTooltip.tsx";

const ToolbarIconButton: Component<{ uuid: string }> = (props) => {
  const context = useContext(GuiComponentContext)!;

  // Use hook for typed, fine-grained config access
  const { config, visible, disabled } = useGuiConfig<
    GuiToolbarIconButtonMessage
  >(props.uuid);

  const active = createMemo(() => config()?.props?.active ?? false);
  const hint = createMemo(() => config()?.props?.hint ?? null);
  const iconColor = createMemo(() =>
    toHexColor(config()?.props?.color ?? null)
  );
  const handleClick = () => {
    if (disabled()) return;
    if (!config()?.props?.has_click_listener) return;
    context.messageSender({
      type: "GuiUpdateMessage",
      uuid: props.uuid,
      updates: { value: true },
    });
  };

  const button = (
    <HoverTooltip text={hint() ?? ""} popup>
      <button
        type="button"
        class={toolbarButton}
        onClick={handleClick}
        disabled={disabled()}
        aria-label={hint() ?? undefined}
        aria-pressed={active()}
        data-active={active() || undefined}
        style={{
          color: disabled() ? "var(--vscode-disabledForeground)" : iconColor() ??
            "var(--vscode-icon-foreground, var(--vscode-foreground))",
        }}
      >
        <div
          class={htmlIconWrapper}
          innerHTML={iconNameToSvg(config()?.props?._icon_name ?? "") ?? ""}
          style={{
            width: "var(--viser-component-toolbar-iconSize)",
            height: "var(--viser-component-toolbar-iconSize)",
            display: "flex",
            "align-items": "center",
            "justify-content": "center",
          }}
        />
      </button>
    </HoverTooltip>
  );

  return (
    <Show when={visible()}>
      {button}
    </Show>
  );
};

export default ToolbarIconButton;
