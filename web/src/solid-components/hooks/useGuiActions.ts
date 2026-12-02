/**
 * useGuiActions - Hook for GUI component actions.
 *
 * Provides access to setValue, messageSender, and context styling options.
 * Combines the most commonly needed actions from GuiComponentContext.
 *
 * Usage:
 * ```typescript
 * const { setValue, sendMessage, orientation, folderDepth } = useGuiActions();
 *
 * const handleChange = (newValue: boolean) => {
 *   setValue(props.uuid, newValue);
 * };
 * ```
 */

import { useContext } from "solid-js";
import {
  GuiComponentContext,
  type GuiStylingContextProps,
} from "../../solid-control-panel/GuiComponentContext.tsx";
import type { Message } from "../../WebsocketMessages.ts";

/**
 * Actions and styling context for GUI components.
 */
export interface GuiActionsResult extends GuiStylingContextProps {
  /** Set a component's value (updates store and sends message) */
  setValue: (uuid: string, value: unknown) => void;
  /** Send a raw message to the server */
  sendMessage: (message: Message) => void;
  /** Current folder nesting depth */
  folderDepth: number;
  /** Whether inside a dropdown menu (affects rendering style) */
  insideDropdownMenu: boolean;
}

/**
 * Hook for accessing GUI component actions and styling context.
 *
 * @returns Actions (setValue, sendMessage) and styling context
 */
export function useGuiActions(): GuiActionsResult {
  const context = useContext(GuiComponentContext);

  if (!context) {
    throw new Error(
      "useGuiActions must be used within GuiComponentContext.Provider",
    );
  }

  return {
    setValue: context.setValue,
    sendMessage: context.messageSender,
    folderDepth: context.folderDepth,
    orientation: context.orientation,
    controlSize: context.controlSize,
    controlVariant: context.controlVariant,
    controlColor: context.controlColor,
    insideDropdownMenu: context.insideDropdownMenu ?? false,
  };
}
