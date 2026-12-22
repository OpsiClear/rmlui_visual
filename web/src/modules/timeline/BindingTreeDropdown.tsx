/**
 * Drop-down trigger + section tree for picking the active animation binding.
 *
 * Renders inside the playback toolbar when {@link TimelineController.bindingOptions}
 * is set. Sections collapse expand inline using the controller's section data.
 */

import { type Component, For, Show } from "solid-js";
import { DropdownMenu } from "@kobalte/core/dropdown-menu";

import { COLORS } from "../../workbench/ui/StyleConstants.ts";
import { t } from "../../workbench/locale.ts";
import { WorkbenchIcon } from "../../icons/WorkbenchIcon.tsx";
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
        class="rvis-toolbar-button rvis-timeline-picker rvis-timeline-target"
        data-active={ctx.bindingMenuOpen() || undefined}
        aria-label={t("Select animation target")}
        title={props.activeBindingLabel?.() ?? undefined}
      >
        <span>{props.activeBindingLabel?.() ?? t("Select target")}</span>
        <WorkbenchIcon name="expand_more" size="sm" />
      </DropdownMenu.Trigger>

      <DropdownMenu.Portal mount={ctx.ownerDocument().body}>
        <DropdownMenu.Content class="vscode-menu-content rvis-timeline-menu">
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
                        width: "var(--rvis-component-toolbar-iconSize)",
                        display: "flex",
                        "justify-content": "center",
                      }}
                    >
                      <Show
                        when={props.selectedBindingOptionId?.() === option.id}
                      >
                        <WorkbenchIcon name="check" size="sm" />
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
                      padding: "var(--space-2) var(--space-3)",
                      color: COLORS.textDimmed,
                      "font-size": "var(--font-small)",
                      "font-weight": "600",
                      "overflow-wrap": "anywhere",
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
                            width: "var(--rvis-component-toolbar-iconSize)",
                            display: "flex",
                            "justify-content": "center",
                          }}
                        >
                          <Show
                            when={item.selectable &&
                              props.selectedBindingOptionId?.() === item.id}
                          >
                            <WorkbenchIcon name="check" size="sm" />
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
