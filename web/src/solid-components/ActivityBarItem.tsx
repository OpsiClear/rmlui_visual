import { Component, Show, useContext } from "solid-js";
import { GuiActivityBarItemMessage } from "../WebsocketMessages.ts";
import { GuiComponentContext } from "../solid-control-panel/GuiComponentContext.tsx";
import { activityBarIcon, interactiveBase } from "./ComponentStyles.css.ts";
import { useGuiActions, useGuiConfig } from "./hooks/index.ts";
import { iconNameToSvg } from "../utils/iconResolver.ts";
import HoverTooltip from "./HoverTooltip.tsx";

const ActivityBarItemComponent: Component<{ uuid: string }> = (props) => {
  const guiContext = useContext(GuiComponentContext)!;
  const { config, visible, disabled, hint } = useGuiConfig<
    GuiActivityBarItemMessage
  >(props.uuid);
  const { sendMessage } = useGuiActions();

  const iconHtml = () => {
    const name = config()?.props?._icon_name;
    return name ? iconNameToSvg(name) : null;
  };
  const active = () => config()?.props?.active;
  const linkedContainerUuid = () => config()?.props?.linked_container_uuid;
  // Determine if this item is active.
  // If linked_container_uuid is set, check if it matches the active container.
  // Otherwise, fall back to the 'active' prop (legacy behavior).
  const isSelected = () =>
    linkedContainerUuid()
      ? guiContext.leftPanelActiveContainerUuid() === linkedContainerUuid()
      : active();

  const isActive = () => isSelected() && guiContext.leftPanelVisible();

  const handleClick = () => {
    // If linked to a container, update the local state.
    if (linkedContainerUuid()) {
      if (guiContext.leftPanelActiveContainerUuid() === linkedContainerUuid()) {
        // Toggle visibility if clicking the already selected tab
        guiContext.setLeftPanelVisible(!guiContext.leftPanelVisible());
      } else {
        // Switch tab and ensure visible
        guiContext.setLeftPanelActiveContainerUuid(linkedContainerUuid()!);
        guiContext.setLeftPanelVisible(true);
      }
    }

    // Only send to server when Python has registered a click callback.
    if (config()?.props?.has_click_listener) {
      sendMessage({
        type: "GuiUpdateMessage",
        uuid: props.uuid,
        updates: { value: true },
      });
    }
  };

  const buttonContent = (
    <HoverTooltip text={hint() ?? ""} popup>
      <div class="activity-bar-item-wrapper">
        {/* Active indicator bar on the left */}
        <div
          class={`activity-bar-indicator ${isActive() ? "active" : ""}`}
        />
        <button
          type="button"
          id={props.uuid}
          class={`activity-bar-button ${
            isActive() ? "active" : ""
          } ${interactiveBase}`}
          disabled={disabled()}
          onClick={handleClick}
          aria-label={hint() ?? undefined}
          aria-pressed={isActive()}
        >
          <div
            class={`activity-bar-icon ${activityBarIcon}`}
            innerHTML={iconHtml() ?? undefined}
          />
        </button>
      </div>
    </HoverTooltip>
  );

  return (
    <Show when={visible()}>
      {buttonContent}
    </Show>
  );
};

export default ActivityBarItemComponent;
