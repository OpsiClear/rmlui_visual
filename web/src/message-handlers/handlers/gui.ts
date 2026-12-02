/**
 * GUI Message Handler
 *
 * Handles all GUI-related messages:
 * - GuiComponentMessage (via isGuiComponentMessage)
 * - GuiToolbarButtonMessage
 * - GuiRemoveToolbarButtonMessage
 * - GuiUpdateMessage
 * - GuiRemoveMessage
 * - GuiModalMessage
 * - GuiCloseModalMessage
 * - SetGuiPanelLabelMessage
 * - ThemeConfigurationMessage
 */

import type { MessageHandler, MessageHandlerContext } from "../types.ts";
import type {
  FileEditorOpenMessage,
  GuiLogClearMessage,
  GuiLogUpdateMessage,
  GuiRemoveToolbarButtonMessage,
  GuiToolbarButtonMessage,
  GuiUpdateMessage,
  Message,
} from "../../WebsocketMessages.ts";
import { createLegacyGuiAuxRuntimeOwner } from "../guiRuntimeOwners.ts";

/**
 * Message types handled by this handler.
 * Note: GuiComponentMessage types are handled via isGuiComponentMessage check.
 */
const GUI_MESSAGE_TYPES = [
  "GuiToolbarButtonMessage",
  "GuiRemoveToolbarButtonMessage",
  "FileEditorOpenMessage",
  "GuiLogUpdateMessage",
  "GuiLogClearMessage",
] as const;

/**
 * GUI message handler.
 *
 * Processes GUI control messages to update UI components,
 * modals, themes, and toolbar buttons.
 */
export const guiHandler: MessageHandler = {
  handles: GUI_MESSAGE_TYPES,

  handle(message: Message, context: MessageHandlerContext): void {
    const { controlPanelActions } = context;
    const guiAuxRuntimeOwner = createLegacyGuiAuxRuntimeOwner(context);

    // Handle toolbar buttons specially - they go to the toolbar store
    if (message.type === "GuiToolbarButtonMessage") {
      guiAuxRuntimeOwner.registerToolbarButton(
        message as GuiToolbarButtonMessage,
      );
      return;
    }

    // Handle toolbar button removal
    if (message.type === "GuiRemoveToolbarButtonMessage") {
      guiAuxRuntimeOwner.removeToolbarButton(
        message as GuiRemoveToolbarButtonMessage,
      );
      return;
    }

    // Handle toolbar button updates (value changes from server)
    if (message.type === "GuiUpdateMessage") {
      const msg: GuiUpdateMessage = message;

      if (guiAuxRuntimeOwner.updateToolbarButton(msg)) {
        return;
      }

      // Regular GUI component update
      controlPanelActions.updateGuiProps(msg.uuid, msg.updates);
      return;
    }

    switch (message.type) {
      case "FileEditorOpenMessage": {
        guiAuxRuntimeOwner.openFileEditor(message as FileEditorOpenMessage);
        return;
      }

      case "GuiLogUpdateMessage": {
        guiAuxRuntimeOwner.appendLog(message as GuiLogUpdateMessage);
        return;
      }

      case "GuiLogClearMessage": {
        guiAuxRuntimeOwner.clearLog(message as GuiLogClearMessage);
        return;
      }

      default:
        // Should not reach here if handles array is correct
        break;
    }
  },
};

export default guiHandler;
