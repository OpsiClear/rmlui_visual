/**
 * ToolbarButton - Reusable toolbar button component with consistent styling.
 *
 * Used in the SidebarPanel.Handle row for action buttons like Share, Settings, etc.
 */

import { JSX, Show } from "solid-js";
import { WorkbenchIcon } from "../icons/WorkbenchIcon.tsx";
import { isValidIconName } from "../icons/iconNames.ts";
import { iconNameToSvg } from "../utils/iconResolver.ts";
import HoverTooltip from "../solid-components/HoverTooltip.tsx";
import { useUiDebugLabel } from "../solid-components/uiDebugLabel.ts";

export interface ToolbarButtonProps {
  /** Icon element to display, HTML string, or null for no icon */
  icon: JSX.Element | string | null;
  iconName?: string;
  /** Tooltip text shown on hover */
  tooltip: string;
  /** Click handler */
  onClick: (event: MouseEvent) => void;
  /** Whether the button is disabled */
  disabled?: boolean;
  /** Custom styles to apply */
  style?: JSX.CSSProperties;
  /** Whether the button is currently active/toggled */
  active?: boolean;
  /** Widget ID — server #id or absent for client-only [ui] buttons */
  widgetId?: string;
}

/**
 * Consistent toolbar button styling for the sidebar panel header.
 */
export function ToolbarButton(props: ToolbarButtonProps) {
  const debug = useUiDebugLabel();
  const tooltipText = () =>
    debug.withSuffix(
      props.tooltip,
      debug.suffixForWidget(props.widgetId),
    );

  return (
    <HoverTooltip text={tooltipText()} popup>
      <button
        type="button"
        class="workbench-icon-button"
        classList={{ selected: props.active }}
        disabled={props.disabled}
        onClick={(evt) => {
          evt.stopPropagation();
          props.onClick(evt);
        }}
        aria-label={props.tooltip}
        style={props.style}
      >
        <Show
          when={props.iconName}
          fallback={
            <Show
              when={typeof props.icon === "string"}
              fallback={<div class="toolbar-button-icon">{props.icon}</div>}
            >
              <div
                class="toolbar-button-icon"
                innerHTML={props.icon as string}
              />
            </Show>
          }
        >
          {(name) => (
            <Show
              when={isValidIconName(name())}
              fallback={
                <span
                  class="toolbar-button-icon"
                  aria-hidden="true"
                  innerHTML={iconNameToSvg(name()) ?? ""}
                />
              }
            >
              <WorkbenchIcon name={name()} />
            </Show>
          )}
        </Show>
      </button>
    </HoverTooltip>
  );
}

export default ToolbarButton;
