import {
  Component,
  createSignal,
  JSX,
  onCleanup,
  Show,
  splitProps,
  useContext,
} from "solid-js";
import { DropdownMenu } from "@kobalte/core/dropdown-menu";
import { GuiMenuMessage } from "../WebsocketMessages.ts";
import { GuiComponentContext } from "../solid-control-panel/GuiComponentContext.tsx";
import { buttonBase, htmlIconWrapper } from "./ComponentStyles.css.ts";
import { LucideIcon } from "../utils/LucideIcon.tsx";
import { useGuiActions, useGuiConfig } from "./hooks/index.ts";

import { LABEL_FONT_STYLE } from "./StyleConstants.ts";
import { iconNameToSvg } from "../utils/iconResolver.ts";

interface MenuTriggerButtonProps {
  isContextMenu: boolean;
  isTopPanel?: boolean;
  onCustomClick: (e: MouseEvent) => void;
  onClick?: (e: MouseEvent) => void;
  onContextMenu?: (e: MouseEvent) => void;
  title?: string;
  children?: JSX.Element;
  fullWidth?: boolean;
  size?: string;
  variant?: string;
  color?: string;
  style?: JSX.CSSProperties;
  disabled?: boolean;
  leftSection?: JSX.Element;
}

const MenuTriggerButton: Component<MenuTriggerButtonProps> = (props) => {
  // Use splitProps to safely extract our props while preserving reactivity
  // and passing through Kobalte's data-kb-*, aria-*, ref, etc.
  const [local, rest] = splitProps(props, [
    "isContextMenu",
    "onCustomClick",
    "onClick",
    "onContextMenu",
    "title",
    "children",
    "fullWidth",
    "size",
    "variant",
    "color",
    "style",
    "disabled",
    "leftSection",
    "isTopPanel",
  ]);

  // Use VS Code-style class for top panel menus
  const buttonClass = () => {
    if (local.isTopPanel) return "vscode-menu-trigger";
    if (local.fullWidth) return "w-full";
    return "";
  };

  return (
    <button
      {...rest}
      onClick={(e: MouseEvent) => {
        if (local.isContextMenu) {
          local.onCustomClick(e);
        } else {
          local.onClick?.(e);
        }
      }}
      onContextMenu={local.onContextMenu}
      title={local.title}
      disabled={local.disabled}
      class={buttonClass()}
      style={local.isTopPanel ? undefined : {
        height: local.style?.height || "var(--viser-component-button-height)",
        "min-height": local.style?.["min-height"],
        "padding-left": local.style?.["padding-left"],
        "padding-right": local.style?.["padding-right"],
        display: "inline-flex",
        "align-items": "center",
        gap: "var(--viser-spacing-xs)",
        ...LABEL_FONT_STYLE,
        ...local.style,
      }}
    >
      {local.leftSection && (
        <span style={{ display: "flex", "align-items": "center" }}>
          {local.leftSection}
        </span>
      )}
      {local.children}
    </button>
  );
};

const MenuComponent: Component<{ uuid: string }> = (props) => {
  const guiContext = useContext(GuiComponentContext)!;
  const { config, visible, disabled, label, hint } = useGuiConfig<
    GuiMenuMessage
  >(props.uuid);
  const { setValue } = useGuiActions();

  const [opened, setOpened] = createSignal(false);
  let hoverTimeoutId: number | undefined;
  let containerRef: HTMLDivElement | undefined;

  const iconHtml = () => { const n = config()?.props?._icon_name; return n ? iconNameToSvg(n) : null; };
  const menuTrigger = () => config()?.props?.menu_trigger;

  const isContextMenu = () => menuTrigger() === "context_menu";
  const isHoverMenu = () => menuTrigger() === "hover";
  const isTopPanel = () =>
    config()?.container_uuid === "top_panel_left" ||
    config()?.container_uuid === "top_panel_right";
  const isHorizontal = () => guiContext.orientation === "horizontal";
  const isInsideDropdownMenu = () => guiContext.insideDropdownMenu === true;
  const controlVariant = () => guiContext.controlVariant ?? "filled";
  const controlColor = () => guiContext.controlColor;

  // Cleanup timeout on unmount
  onCleanup(() => {
    if (hoverTimeoutId) {
      clearTimeout(hoverTimeoutId);
    }
  });

  // Handle hover menu open/close
  const handleMouseEnter = () => {
    if (isHoverMenu() && !disabled()) {
      if (hoverTimeoutId) clearTimeout(hoverTimeoutId);
      hoverTimeoutId = globalThis.setTimeout(() => {
        setOpened(true);
      }, 100); // Small delay to prevent accidental triggers
    }
  };

  const handleMouseLeave = () => {
    if (isHoverMenu()) {
      if (hoverTimeoutId) clearTimeout(hoverTimeoutId);
      hoverTimeoutId = globalThis.setTimeout(() => {
        setOpened(false);
      }, 150); // Delay to allow moving to menu content
    }
  };

  // Create a context override for dropdown content - VS Code menu style
  const dropdownContext = () => ({
    ...guiContext,
    orientation: "vertical" as const,
    controlSize: "compact-sm",
    controlVariant: "subtle" as const,
    controlColor: undefined,
    insideDropdownMenu: true,
  });

  // Render as a submenu when inside another dropdown menu
  if (isInsideDropdownMenu()) {
    return (
      <Show when={visible()}>
        <DropdownMenu.Sub gutter={-4}>
          <DropdownMenu.SubTrigger
            class="vscode-submenu-trigger"
            disabled={disabled()}
          >
            <Show when={iconHtml()}>
              <span
                class="vscode-menu-item-icon"
                innerHTML={iconHtml() ?? undefined}
              />
            </Show>
            <span class="vscode-menu-item-label">{label()}</span>
            <span class="vscode-menu-item-arrow">
              <LucideIcon name="chevron-right" size={12} stroke-width={2} />
            </span>
          </DropdownMenu.SubTrigger>
          <DropdownMenu.Portal>
            <DropdownMenu.SubContent class="vscode-submenu-content">
              <GuiComponentContext.Provider value={dropdownContext()}>
                <guiContext.GuiContainer containerUuid={props.uuid} />
              </GuiComponentContext.Provider>
            </DropdownMenu.SubContent>
          </DropdownMenu.Portal>
        </DropdownMenu.Sub>
      </Show>
    );
  }

  // Standard top-level menu rendering
  return (
    <Show when={visible()}>
      <div
        ref={containerRef}
        onMouseEnter={handleMouseEnter}
        onMouseLeave={handleMouseLeave}
        style={{
          "margin-left": isTopPanel() || isHorizontal()
            ? undefined
            : "var(--viser-spacing-sm)",
          "margin-right": isTopPanel() || isHorizontal()
            ? undefined
            : "var(--viser-spacing-sm)",
          "padding-bottom": isTopPanel() || isHorizontal()
            ? undefined
            : "var(--viser-spacing-xs)",
          display: isHorizontal() ? "flex" : undefined,
          "align-items": isHorizontal() ? "center" : undefined,
          height: isHorizontal() ? "100%" : undefined,
        }}
      >
        <DropdownMenu
          open={(isContextMenu() || isHoverMenu()) ? opened() : undefined}
          onOpenChange={(isContextMenu() || isHoverMenu())
            ? setOpened
            : undefined}
        >
          <Show
            when={isTopPanel()}
            fallback={
              <DropdownMenu.Trigger
                as={(triggerProps: any) => {
                  const { onClick: _triggerOnClick, ...restTriggerProps } =
                    triggerProps;
                  return (
                    <button
                      {...restTriggerProps}
                      class={buttonBase}
                      disabled={disabled()}
                      onClick={isContextMenu()
                        ? (e: MouseEvent) => {
                          e.preventDefault();
                          e.stopPropagation();
                          setValue(props.uuid, !config()?.value);
                        }
                        : undefined}
                      onContextMenu={isContextMenu()
                        ? (e: MouseEvent) => {
                          e.preventDefault();
                          setOpened(true);
                        }
                        : undefined}
                      style={{
                        width: isHorizontal() ? undefined : "100%",
                        height: isHorizontal()
                          ? "100%"
                          : "var(--viser-component-button-height)",
                        "min-height": isHorizontal() ? "unset" : undefined,
                        padding: isHorizontal()
                          ? "0 0.3em"
                          : "var(--viser-component-button-padding)",
                        "box-sizing": "border-box",
                        border: isHorizontal()
                          ? "0"
                          : controlVariant() === "outline"
                          ? "1px solid var(--vscode-button-border)"
                          : "1px solid var(--vscode-editorWidget-border)",
                        "border-radius": "var(--viser-radius-sm)",
                        "background-color": controlVariant() === "filled"
                          ? controlColor() ?? "var(--vscode-button-background)"
                          : controlVariant() === "subtle"
                          ? "transparent"
                          : "var(--vscode-button-secondaryBackground)",
                        color: controlVariant() === "filled"
                          ? "var(--vscode-button-foreground)"
                          : controlVariant() === "outline"
                          ? "var(--vscode-button-secondaryForeground)"
                          : controlColor() ?? "var(--vscode-foreground)",
                        opacity: disabled()
                          ? "var(--viser-opacity-dimmed)"
                          : undefined,
                        cursor: disabled() ? "not-allowed" : "pointer",
                        "pointer-events": disabled() ? "none" : "auto",
                        "font-size": "var(--viser-component-button-fontSize)",
                        display: "flex",
                        "align-items": "center",
                        "justify-content": "center",
                        gap: "var(--viser-spacing-sm)",
                        "white-space": "nowrap",
                        "text-overflow": "ellipsis",
                        overflow: "hidden",
                      }}
                    >
                      <Show when={iconHtml()}>
                        <span
                          class={htmlIconWrapper}
                          innerHTML={iconHtml() ?? undefined}
                        />
                      </Show>
                      {label()}
                    </button>
                  );
                }}
              />
            }
          >
            <DropdownMenu.Trigger
              class="vscode-menu-trigger"
              disabled={disabled()}
              onClick={isContextMenu()
                ? (e: MouseEvent) => {
                  e.preventDefault();
                  e.stopPropagation();
                  setValue(props.uuid, !config()?.value);
                }
                : undefined}
              onContextMenu={isContextMenu()
                ? (e: MouseEvent) => {
                  e.preventDefault();
                  setOpened(true);
                }
                : undefined}
            >
              <Show when={iconHtml()}>
                <span
                  class={htmlIconWrapper}
                  innerHTML={iconHtml() ?? undefined}
                />
              </Show>
              {label()}
            </DropdownMenu.Trigger>
          </Show>

          <DropdownMenu.Portal>
            <DropdownMenu.Content
              class="vscode-menu-content"
              onMouseEnter={handleMouseEnter}
              onMouseLeave={handleMouseLeave}
              style={{
                "min-width": isTopPanel()
                  ? "var(--viser-panel-menuMinWidthWide)"
                  : "var(--viser-panel-menuMinWidth)",
              }}
            >
              <GuiComponentContext.Provider value={dropdownContext()}>
                <guiContext.GuiContainer containerUuid={props.uuid} />
              </GuiComponentContext.Provider>
            </DropdownMenu.Content>
          </DropdownMenu.Portal>
        </DropdownMenu>
      </div>
    </Show>
  );
};

export default MenuComponent;
