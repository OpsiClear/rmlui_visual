import { Component, onCleanup, Show, useContext } from "solid-js";

import { GuiButtonMessage } from "../WebsocketMessages.ts";
import { GuiComponentContext } from "../solid-control-panel/GuiComponentContext.tsx";
import { buttonBase, htmlIconWrapper } from "./ComponentStyles.css.ts";
import { toHexColor } from "./colorUtils.ts";
import { useGuiConfig } from "./hooks/index.ts";
import { ViserDisplayComponent } from "./common.tsx";
import { iconNameToSvg } from "../utils/iconResolver.ts";

const ButtonComponent: Component<{ uuid: string }> = (props) => {
  const context = useContext(GuiComponentContext)!;

  // Use hook for typed, fine-grained config access
  const { config, visible, disabled } = useGuiConfig<GuiButtonMessage>(
    props.uuid,
  );

  let activePointerId: number | null = null;
  let keyboardPressed = false;
  let cleanupPressListeners: (() => void) | null = null;

  const sendButtonValue = (value: boolean) => {
    if (!config()?.props?.has_click_listener) return;
    context.messageSender({
      type: "GuiUpdateMessage",
      uuid: props.uuid,
      updates: { value: value },
    });
  };

  const clearPressListeners = () => {
    cleanupPressListeners?.();
    cleanupPressListeners = null;
  };

  const releasePointerPress = () => {
    if (activePointerId === null) return;
    activePointerId = null;
    clearPressListeners();
    sendButtonValue(false);
  };

  const releaseKeyboardPress = () => {
    if (!keyboardPressed) return;
    keyboardPressed = false;
    sendButtonValue(false);
  };

  const beginPointerPress = (event: PointerEvent) => {
    if (event.button !== 0 || disabled() || activePointerId !== null) return;
    activePointerId = event.pointerId;
    const currentTarget = event.currentTarget as HTMLElement | null;
    currentTarget?.setPointerCapture?.(event.pointerId);
    sendButtonValue(true);

    const handlePointerEnd = (endEvent: PointerEvent) => {
      if (endEvent.pointerId === activePointerId) {
        releasePointerPress();
      }
    };
    const handleWindowBlur = () => releasePointerPress();

    globalThis.addEventListener("pointerup", handlePointerEnd, true);
    globalThis.addEventListener("pointercancel", handlePointerEnd, true);
    globalThis.addEventListener("blur", handleWindowBlur);
    cleanupPressListeners = () => {
      globalThis.removeEventListener("pointerup", handlePointerEnd, true);
      globalThis.removeEventListener("pointercancel", handlePointerEnd, true);
      globalThis.removeEventListener("blur", handleWindowBlur);
    };
  };

  const handleKeyboardPressStart = (event: KeyboardEvent) => {
    if (disabled() || keyboardPressed || event.repeat) return;
    if (event.key !== "Enter" && event.key !== " ") return;
    keyboardPressed = true;
    sendButtonValue(true);
  };

  const handleKeyboardPressEnd = (event: KeyboardEvent) => {
    if (event.key !== "Enter" && event.key !== " ") return;
    releaseKeyboardPress();
  };

  onCleanup(() => {
    releasePointerPress();
    releaseKeyboardPress();
    clearPressListeners();
  });

  const isHorizontal = () => context.orientation === "horizontal";
  const isDropdownMenuItem = () => context.insideDropdownMenu === true;
  const controlVariant = () => context.controlVariant ?? "filled";
  const controlColor = () =>
    context.controlColor ?? toHexColor(config()?.props?.color ?? null);
  const controlSize = () => context.controlSize ?? "sm";

  // VS Code-style menu item rendering
  if (isDropdownMenuItem()) {
    return (
      <Show when={visible()}>
        <button
          type="button"
          class="vscode-menu-item"
          onMouseDown={(e: MouseEvent) => {
            // Use onMouseDown instead of onClick because the Kobalte DropdownMenu
            // closes on click, potentially unmounting this component before onClick fires.
            // onMouseDown fires before the menu closes, ensuring the message is sent.
            if (e.button === 0) { // Left click only
              sendButtonValue(true);
              queueMicrotask(() => sendButtonValue(false));
            }
          }}
          disabled={disabled()}
        >
          <Show when={config()?.props?._icon_name != null}>
            <span
              class="vscode-menu-item-icon"
              innerHTML={iconNameToSvg(config()?.props?._icon_name ?? "") ?? ""}
            />
          </Show>
          <span class="vscode-menu-item-label">{config()?.props?.label}</span>
        </button>
      </Show>
    );
  }

  // Standard button rendering
  return (
    <Show when={visible()}>
      <Show
        when={!isHorizontal()}
        fallback={
          <div
            style={{
              display: "flex",
              "align-items": "center",
              height: "100%",
            }}
          >
            <button
              type="button"
              class={`${props.uuid} ${buttonBase}`}
              onPointerDown={beginPointerPress}
              onKeyDown={handleKeyboardPressStart}
              onKeyUp={handleKeyboardPressEnd}
              onBlur={() => {
                releasePointerPress();
                releaseKeyboardPress();
              }}
              disabled={disabled()}
              aria-disabled={disabled()}
              style={{
                height: "100%",
                "min-height": "unset",
                padding: "0 var(--viser-spacing-md)",
                "box-sizing": "border-box",
                border: "0",
                "border-radius": "var(--viser-radius-sm)",
                "background-color": controlVariant() === "filled"
                  ? controlColor() ?? "var(--vscode-button-background)"
                  : controlVariant() === "subtle"
                  ? "transparent"
                  : "var(--vscode-button-secondaryBackground)",
                color: disabled()
                  ? "var(--vscode-disabledForeground)"
                  : controlVariant() === "filled"
                  ? "var(--vscode-button-foreground)"
                  : controlVariant() === "outline"
                  ? "var(--vscode-button-secondaryForeground)"
                  : controlColor() ??
                    "var(--vscode-button-secondaryForeground)",
                opacity: disabled() && controlVariant() === "subtle" &&
                    context.controlColor
                  ? 0.6
                  : undefined,
                cursor: disabled() ? "not-allowed" : "pointer",
                "pointer-events": disabled() ? "none" : "auto",
                "font-size": controlSize() === "sm"
                  ? "var(--viser-component-button-fontSize)"
                  : "var(--viser-typography-fontSize-lg)",
                display: "flex",
                "align-items": "center",
                "justify-content": "center",
                gap: "var(--viser-spacing-sm)",
                "white-space": "nowrap",
                "text-overflow": "ellipsis",
                overflow: "hidden",
              }}
            >
              <Show when={config()?.props?._icon_name != null}>
                <div
                  class={htmlIconWrapper}
                  innerHTML={iconNameToSvg(config()?.props?._icon_name ?? "") ?? ""}
                />
              </Show>
              {config()?.props?.label}
            </button>
          </div>
        }
      >
        <ViserDisplayComponent>
          <button
            type="button"
            class={`${props.uuid} ${buttonBase}`}
            onPointerDown={beginPointerPress}
            onKeyDown={handleKeyboardPressStart}
            onKeyUp={handleKeyboardPressEnd}
            onBlur={() => {
              releasePointerPress();
              releaseKeyboardPress();
            }}
            disabled={disabled()}
            aria-disabled={disabled()}
            style={{
              width: "100%",
              height: "var(--viser-component-button-height)",
              padding: "var(--viser-component-button-padding)",
              "box-sizing": "border-box",
              border: controlVariant() === "outline"
                ? "1px solid var(--vscode-button-border, var(--vscode-contrastBorder, transparent))"
                : "1px solid var(--vscode-contrastBorder, transparent)",
              "border-radius": "var(--viser-radius-sm)",
              "background-color": controlVariant() === "filled"
                ? controlColor() ?? "var(--vscode-button-background)"
                : controlVariant() === "subtle"
                ? "transparent"
                : "var(--vscode-button-secondaryBackground)",
              color: disabled()
                ? "var(--vscode-disabledForeground)"
                : controlVariant() === "filled"
                ? "var(--vscode-button-foreground)"
                : controlVariant() === "outline"
                ? "var(--vscode-button-secondaryForeground)"
                : controlColor() ?? "var(--vscode-button-secondaryForeground)",
              // For disabled state, semantic color (disabledForeground) provides proper contrast
              // Only add minimal opacity for subtle variant with custom color to ensure visibility
              opacity: disabled() && controlVariant() === "subtle" &&
                  context.controlColor
                ? 0.6
                : undefined,
              cursor: disabled() ? "not-allowed" : "pointer",
              "pointer-events": disabled() ? "none" : "auto",
              "font-size": controlSize() === "sm"
                ? "var(--viser-component-button-fontSize)"
                : "var(--viser-typography-fontSize-lg)",
              display: "flex",
              "align-items": "center",
              "justify-content": "center",
              gap: "var(--viser-spacing-sm)",
              "white-space": "nowrap",
              "text-overflow": "ellipsis",
              overflow: "hidden",
            }}
          >
            <Show when={config()?.props?._icon_name != null}>
              <div
                class={htmlIconWrapper}
                innerHTML={iconNameToSvg(config()?.props?._icon_name ?? "") ?? ""}
              />
            </Show>
            {config()?.props?.label}
          </button>
        </ViserDisplayComponent>
      </Show>
    </Show>
  );
};

export default ButtonComponent;
