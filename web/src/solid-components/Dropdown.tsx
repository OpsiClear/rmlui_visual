import { Component, createMemo, createSignal, onCleanup, Show } from "solid-js";
import { Select } from "@kobalte/core/select";
import { LucideIcon } from "../utils/LucideIcon.tsx";
import { ViserInputComponent } from "./common.tsx";
import { GuiDropdownMessage } from "../WebsocketMessages.ts";
import { inputBase } from "./ComponentStyles.css.ts";
import { useGuiActions, useGuiConfig } from "./hooks/index.ts";
import { clearResetTimeout, scheduleResetTimeout } from "./timeoutUtils.ts";
import { deriveInputAria } from "./ariaAttributes.ts";

const DropdownComponent: Component<{ uuid: string }> = (props) => {
  // Use hooks for config and actions
  const { config, visible, disabled, label, hint, controlLayout, value } =
    useGuiConfig<GuiDropdownMessage>(props.uuid);
  const { setValue } = useGuiActions();

  // Search state for filtering
  const [searchQuery, setSearchQuery] = createSignal("");
  let searchInputRef: HTMLInputElement | undefined;
  let searchFocusTimeoutId: number | undefined;

  // Filtered options based on search query
  const filteredOptions = createMemo(() => {
    const query = searchQuery().toLowerCase().trim();
    const options = config()?.props?.options ?? [];
    // Filter out any empty/falsy options first
    const validOptions = options.filter((option) => option && option.trim());
    if (!query || !config()?.props?.searchable) {
      return validOptions;
    }
    return validOptions.filter((option) =>
      option.toLowerCase().includes(query)
    );
  });

  const handleChange = (newValue: string | null) => {
    if (newValue !== null) {
      setValue(props.uuid, newValue);
    }
  };

  // Reset search when dropdown closes and auto-focus when opened
  const handleOpenChange = (isOpen: boolean) => {
    if (!isOpen) {
      setSearchQuery("");
      clearResetTimeout(searchFocusTimeoutId, window);
      searchFocusTimeoutId = undefined;
    } else if (config()?.props?.searchable && searchInputRef) {
      // Auto-focus search input when dropdown opens
      searchFocusTimeoutId = scheduleResetTimeout(
        searchFocusTimeoutId,
        0,
        window,
        () => {
          searchFocusTimeoutId = undefined;
          searchInputRef?.focus();
        },
      );
    }
  };

  onCleanup(() => {
    clearResetTimeout(searchFocusTimeoutId, window);
  });

  // Dropdown item styles are handled by component-styles.css using [data-kb-select-item] selectors

  return (
    <Show when={visible()}>
      <ViserInputComponent
        uuid={props.uuid}
        hint={hint()}
        label={label()}
        control_layout={controlLayout()}
      >
        <Select
          value={(value() as string) ?? ""}
          onChange={handleChange}
          onOpenChange={handleOpenChange}
          disabled={disabled()}
          options={filteredOptions()}
          placeholder="Select option..."
          itemComponent={(itemProps) => {
            // Don't render empty items
            if (!itemProps.item.rawValue) return null;
            return (
              <Select.Item item={itemProps.item} class="viser-select-item">
                <Select.ItemLabel class="viser-select-item-label">
                  {itemProps.item.rawValue}
                </Select.ItemLabel>
                <Select.ItemIndicator class="viser-select-item-indicator">
                  <LucideIcon name="check" size={16} stroke-width={2} />
                </Select.ItemIndicator>
              </Select.Item>
            );
          }}
        >
          <Select.Trigger
            id={props.uuid}
            class={`kobalte-select-trigger ${inputBase}`}
            aria-label={deriveInputAria({
              label: label(),
              disabled: disabled(),
              fallback: "Dropdown",
            }).ariaLabel}
            aria-disabled={deriveInputAria({
              label: label(),
              disabled: disabled(),
              fallback: "Dropdown",
            }).ariaDisabled}
            style={{
              "border-radius": "var(--viser-radius-sm)",
              padding: "var(--viser-component-input-padding)",
              "letter-spacing":
                "var(--viser-component-typography-letterSpacingTight)",
              height: "var(--viser-component-input-height)",
              width: "100%",
              border: "1px solid var(--vscode-dropdown-border)",
              background: "var(--vscode-dropdown-background)",
              color: "var(--vscode-dropdown-foreground)",
              cursor: "pointer",
              display: "flex",
              "align-items": "center",
              "justify-content": "space-between",
              "box-sizing": "border-box",
            }}
          >
            <Select.Value<string>>
              {(state) => state.selectedOption()}
            </Select.Value>
            <Select.Icon>
              <LucideIcon name="chevron-down" size={12} stroke-width={2} />
            </Select.Icon>
          </Select.Trigger>
          <Select.Portal>
            <Select.Content
              class="kobalte-select-content"
              style={{
                display: "flex",
                "flex-direction": "column",
                padding: "0",
              }}
            >
              <Show when={config()?.props?.searchable}>
                <div
                  style={{
                    padding: "var(--viser-spacing-xs)",
                    "border-bottom": "1px solid var(--vscode-dropdown-border)",
                  }}
                >
                  <input
                    ref={searchInputRef}
                    type="text"
                    placeholder="Search..."
                    aria-label="Filter dropdown options"
                    value={searchQuery()}
                    onInput={(e) => setSearchQuery(e.currentTarget.value)}
                    onClick={(e) => e.stopPropagation()}
                    onKeyDown={(e) => e.stopPropagation()}
                    class={inputBase}
                    style={{
                      width: "100%",
                      padding:
                        "var(--viser-spacing-xs) var(--viser-spacing-sm)",
                      "border-radius": "var(--viser-radius-sm)",
                      border: "1px solid var(--vscode-dropdown-border)",
                      background: "var(--vscode-input-background)",
                      color: "var(--vscode-input-foreground)",
                      "font-size": "var(--viser-typography-fontSize-sm)",
                      outline: "none",
                      "box-sizing": "border-box",
                    }}
                  />
                </div>
              </Show>
              <Show
                when={filteredOptions().length > 0}
                fallback={
                  <Show
                    when={config()?.props?.searchable && searchQuery().trim()}
                  >
                    <div
                      style={{
                        padding:
                          "var(--viser-spacing-sm) var(--viser-spacing-md)",
                        color: "var(--vscode-descriptionForeground)",
                        "font-size": "var(--viser-typography-fontSize-sm)",
                        "text-align": "center",
                      }}
                    >
                      No results found
                    </div>
                  </Show>
                }
              >
                <Select.Listbox class="viser-dropdown-listbox-reset" />
              </Show>
            </Select.Content>
          </Select.Portal>
        </Select>
      </ViserInputComponent>
    </Show>
  );
};

export default DropdownComponent;
