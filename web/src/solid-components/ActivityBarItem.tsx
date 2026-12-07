import { Component, Show, useContext } from "solid-js";
import { GuiActivityBarItemMessage } from "../WebsocketMessages.ts";
import { GuiComponentContext } from "../solid-control-panel/GuiComponentContext.tsx";
import { WorkbenchIcon } from "../icons/WorkbenchIcon.tsx";
import { isValidIconName } from "../icons/iconNames.ts";
import { useGuiActions, useGuiConfig } from "./hooks/index.ts";
import { iconNameToSvg } from "../utils/iconResolver.ts";
import HoverTooltip from "./HoverTooltip.tsx";

const ActivityBarItemComponent: Component<{ uuid: string }> = (props) => {
  const guiContext = useContext(GuiComponentContext)!;
  const { config, visible, disabled, hint } = useGuiConfig<
    GuiActivityBarItemMessage
  >(props.uuid);
  const { sendMessage } = useGuiActions();

  const iconName = () => config()?.props?._icon_name ?? "";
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

  return (
    <Show when={visible()}>
      <HoverTooltip text={hint() ?? ""} popup>
        <button
          type="button"
          id={props.uuid}
          class="workbench-activity-item"
          classList={{ active: isActive() }}
          disabled={disabled()}
          onClick={handleClick}
          aria-label={hint() ?? undefined}
          aria-pressed={isActive()}
        >
          <span class="workbench-activity-indicator" />
          <Show
            when={isValidIconName(iconName())}
            fallback={
              <span
                class="workbench-activity-svg"
                aria-hidden="true"
                innerHTML={iconNameToSvg(iconName()) ?? ""}
              />
            }
          >
            <WorkbenchIcon name={iconName()} size="lg" />
          </Show>
        </button>
      </HoverTooltip>
    </Show>
  );
};

export default ActivityBarItemComponent;
