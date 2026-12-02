/**
 * Drop-down trigger + section tree for picking the active animation binding.
 *
 * Renders inside the playback toolbar when {@link TimelineController.bindingOptions}
 * is set. Sections collapse expand inline using the controller's section data.
 */

import { type Component, For, Show } from "solid-js";
import { DropdownMenu } from "@kobalte/core/dropdown-menu";

import { COLORS, SIZES } from "../../solid-components/StyleConstants.ts";
import { toolbarButton } from "../../solid-components/ComponentStyles.css.ts";
import { LucideIcon } from "../../utils/LucideIcon.tsx";
import { useTimelineBarContext } from "./TimelineBarContext.ts";

export const BindingTreeDropdown: Component = () => {
  const ctx = useTimelineBarContext();
  const props = ctx.props;
  return (
    <DropdownMenu
      open={ctx.bindingMenuOpen()}
      onOpenChange={ctx.setBindingMenuOpen}
    >
      <DropdownMenu.Trigger
        as="button"
        class={toolbarButton}
        data-active={ctx.bindingMenuOpen() || undefined}
        aria-label="Select animation target"
        style={{
          width: "auto",
          "max-width": "18rem",
          gap: "0.35rem",
          padding: "0 0.55rem",
          border: `1px solid ${COLORS.border}`,
          "background-color":
            "color-mix(in srgb, var(--vscode-editorWidget-border) 10%, transparent)",
          color: COLORS.textDimmed,
          "font-size": SIZES.fontXs,
          "font-family": "var(--viser-typography-fontFamily-mono)",
        }}
        title={props.activeBindingLabel?.() ?? undefined}
      >
        <span
          style={{
            "min-width": "0",
            overflow: "hidden",
            "text-overflow": "ellipsis",
            "white-space": "nowrap",
          }}
        >
          {props.activeBindingLabel?.()}
        </span>
        <LucideIcon name="chevron-down" size={12} />
      </DropdownMenu.Trigger>

      <DropdownMenu.Portal>
        <DropdownMenu.Content
          class="vscode-menu-content"
          style={{
            "min-width": "220px",
          }}
        >
          <Show
            when={(props.bindingSections?.().length ?? 0) > 0}
            fallback={
              <For each={props.bindingOptions?.() ?? []}>
                {(option) => (
                  <DropdownMenu.Item
                    class="vscode-menu-item"
                    onSelect={() => {
                      props.selectBindingOption?.(option.id);
                      ctx.setBindingMenuOpen(false);
                    }}
                  >
                    <span
                      class="vscode-menu-item-icon"
                      style={{
                        width: "var(--viser-component-toolbar-iconSize)",
                        display: "flex",
                        "justify-content": "center",
                      }}
                    >
                      <Show
                        when={props.selectedBindingOptionId?.() === option.id}
                      >
                        <LucideIcon name="check" size={14} />
                      </Show>
                    </span>
                    <span class="vscode-menu-item-label">
                      {option.label}
                    </span>
                  </DropdownMenu.Item>
                )}
              </For>
            }
          >
            <For each={props.bindingSections?.() ?? []}>
              {(section, index) => (
                <>
                  <Show when={index() > 0}>
                    <div class="vscode-menu-separator" />
                  </Show>
                  <div
                    style={{
                      padding: "0.3rem 0.55rem 0.15rem",
                      color: COLORS.textDimmed,
                      "font-size": "0.66rem",
                      "font-weight": "600",
                      "letter-spacing": "0.04em",
                      "text-transform": "uppercase",
                    }}
                  >
                    {section.label}
                  </div>
                  <For each={section.items}>
                    {(item) => (
                      <DropdownMenu.Item
                        class="vscode-menu-item"
                        disabled={!item.selectable}
                        onSelect={() => {
                          if (!item.selectable) {
                            return;
                          }
                          props.selectBindingOption?.(item.id);
                          ctx.setBindingMenuOpen(false);
                        }}
                      >
                        <span
                          class="vscode-menu-item-icon"
                          style={{
                            width: "var(--viser-component-toolbar-iconSize)",
                            display: "flex",
                            "justify-content": "center",
                          }}
                        >
                          <Show
                            when={item.selectable &&
                              props.selectedBindingOptionId?.() === item.id}
                          >
                            <LucideIcon name="check" size={14} />
                          </Show>
                        </span>
                        <span class="vscode-menu-item-label">
                          {item.label}
                        </span>
                      </DropdownMenu.Item>
                    )}
                  </For>
                </>
              )}
            </For>
          </Show>
        </DropdownMenu.Content>
      </DropdownMenu.Portal>
    </DropdownMenu>
  );
};
