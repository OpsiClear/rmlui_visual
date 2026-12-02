/**
 * ToolbarDropdown - A dropdown menu for toolbars.
 *
 * Features:
 * - Icon button with chevron that opens a dropdown menu
 * - Selection sends GuiUpdateMessage
 * - Tooltip support
 */

import { Component, createMemo, createSignal, For, Show } from "solid-js";
import { DropdownMenu } from "@kobalte/core/dropdown-menu";
import { GuiToolbarDropdownMessage } from "../WebsocketMessages.ts";
import { useGuiActions, useGuiConfig } from "./hooks/index.ts";
import { htmlIconWrapper, toolbarButton } from "./ComponentStyles.css.ts";
import { LucideIcon } from "../utils/LucideIcon.tsx";
import { iconNameToSvg } from "../utils/iconResolver.ts";
import HoverTooltip from "./HoverTooltip.tsx";
import { deriveInputAria } from "./ariaAttributes.ts";

const ToolbarDropdown: Component<{ uuid: string }> = (props) => {
  const [isOpen, setIsOpen] = createSignal(false);

  const { config, visible, disabled } = useGuiConfig<GuiToolbarDropdownMessage>(
    props.uuid,
  );
  const { setValue } = useGuiActions();

  const options = createMemo(() => config()?.props?.options ?? []);
  const value = createMemo(() => config()?.value ?? "");

  // Derive the announceable name for the trigger. Toolbar dropdowns have no
  // visible label, so we fall back to the hint (if any) and then to a
  // generic "Menu" string so AT users still have an anchor.
  const triggerAria = createMemo(() =>
    deriveInputAria({
      label: config()?.props?.hint ?? undefined,
      disabled: disabled(),
      fallback: "Menu",
    })
  );

  const handleSelect = (option: string) => {
    setValue(props.uuid, option);
    setIsOpen(false);
  };

  return (
    <Show when={visible()}>
      <DropdownMenu open={isOpen()} onOpenChange={setIsOpen}>
        <HoverTooltip text={config()?.props?.hint ?? ""} popup>
          <DropdownMenu.Trigger
            as="button"
            class={toolbarButton}
            disabled={disabled()}
            data-active={isOpen() || undefined}
            aria-label={triggerAria().ariaLabel}
            aria-disabled={triggerAria().ariaDisabled}
            style={{
              width: "auto",
              gap: "var(--viser-component-toolbar-buttonPadding)",
              color: disabled()
                ? "var(--vscode-disabledForeground)"
                : "var(--vscode-icon-foreground, var(--vscode-foreground))",
            }}
          >
            <div
              class={htmlIconWrapper}
              innerHTML={iconNameToSvg(config()?.props?._icon_name ?? "") ??
                ""}
              style={{
                width: "var(--viser-component-toolbar-iconSize)",
                height: "var(--viser-component-toolbar-iconSize)",
                display: "flex",
                "align-items": "center",
                "justify-content": "center",
              }}
            />
            <span style={{ opacity: 0.7, display: "inline-flex" }}>
              <LucideIcon name="chevron-down" size={12} />
            </span>
          </DropdownMenu.Trigger>
        </HoverTooltip>

        {/* Dropdown content */}
        <DropdownMenu.Portal>
          <DropdownMenu.Content
            class="vscode-menu-content"
            style={{
              "min-width": "120px",
            }}
          >
            <For each={options()}>
              {(option) => (
                <DropdownMenu.Item
                  class="vscode-menu-item"
                  onSelect={() => handleSelect(option)}
                >
                  <span
                    style={{
                      width: "var(--viser-component-toolbar-iconSize)",
                      display: "flex",
                      "justify-content": "center",
                    }}
                  >
                    <Show when={value() === option}>
                      <LucideIcon name="check" size={14} />
                    </Show>
                  </span>
                  <span class="vscode-menu-item-label">{option}</span>
                </DropdownMenu.Item>
              )}
            </For>
          </DropdownMenu.Content>
        </DropdownMenu.Portal>
      </DropdownMenu>
    </Show>
  );
};

export default ToolbarDropdown;
