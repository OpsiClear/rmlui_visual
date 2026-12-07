import type { GuiComponentMessage as ControlPanelGuiComponentMessage } from "../apps/core/controlPanelModel.ts";
import {
  type GuiUpdateMessage,
  isGuiComponentMessage,
  type Message,
} from "../WebsocketMessages.ts";

export interface BatchedGuiOperations {
  addConfigs: ControlPanelGuiComponentMessage[];
  updates: Array<{ id: string; updates: { [key: string]: unknown } }>;
  otherMessages: Message[];
}

/**
 * GUI and UI-control messages are handled immediately rather than being deferred
 * behind scene batches. Some of them can still be grouped to reduce store churn.
 */
export function isImmediateGuiMessage(msg: Message): boolean {
  return (
    isGuiComponentMessage(msg) ||
    msg.type === "GuiUpdateMessage" ||
    msg.type === "GuiRemoveMessage" ||
    msg.type === "GuiModalMessage" ||
    msg.type === "GuiCloseModalMessage" ||
    msg.type === "GuiRemoveToolbarButtonMessage" ||
    msg.type === "ThemeConfigurationMessage" ||
    msg.type === "ShareUrlUpdated" ||
    msg.type === "SetGuiPanelLabelMessage" ||
    msg.type === "NotificationMessage" ||
    msg.type === "RemoveNotificationMessage" ||
    msg.type === "RunJavascriptMessage" ||
    msg.type === "ResetGuiMessage" ||
    msg.type === "ScenePointerEnableMessage" ||
    msg.type === "KeyboardEnableMessage" ||
    msg.type === "ImageViewerShowMessage" ||
    msg.type === "ImageViewerUpdateMessage" ||
    msg.type === "ImageViewerRemoveMessage" ||
    msg.type === "ImageViewerSetActiveMessage" ||
    msg.type === "ImageViewerCompareMessage" ||
    msg.type === "ImageViewerHistogramMessage" ||
    msg.type === "ImageViewerConfigMessage" ||
    msg.type === "ImageViewerZoomMessage"
  );
}

export function categorizeGuiMessages(
  messages: readonly Message[],
): BatchedGuiOperations {
  const result: BatchedGuiOperations = {
    addConfigs: [],
    updates: [],
    otherMessages: [],
  };

  for (const msg of messages) {
    if (isGuiComponentMessage(msg) && msg.type !== "GuiToolbarButtonMessage") {
      result.addConfigs.push(msg);
      continue;
    }

    if (msg.type === "GuiUpdateMessage") {
      const updateMsg: GuiUpdateMessage = msg;
      result.updates.push({ id: updateMsg.uuid, updates: updateMsg.updates });
      continue;
    }

    result.otherMessages.push(msg);
  }

  return result;
}
