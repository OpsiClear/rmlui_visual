/**
 * System Message Handler
 *
 * Handles system and interaction messages:
 * - ShareUrlUpdated
 * - GetRenderRequestMessage
 * - RunJavascriptMessage
 * - NotificationMessage
 * - RemoveNotificationMessage
 * - ResetGuiMessage
 * - ScenePointerEnableMessage
 * - KeyboardEnableMessage
 */

import type { MessageHandler, MessageHandlerContext } from "../types.ts";
import type { Message } from "../../WebsocketMessages.ts";
import { createLegacySystemRuntimeOwner } from "../legacyRuntimeOwners.ts";

/**
 * Message types handled by this handler.
 */
const SYSTEM_MESSAGE_TYPES = [
  "ShareUrlUpdated",
  "GetRenderRequestMessage",
  "RunJavascriptMessage",
  "NotificationMessage",
  "RemoveNotificationMessage",
  "ScenePointerEnableMessage",
  "KeyboardEnableMessage",
] as const;

/**
 * System message handler.
 *
 * Processes system-level messages including render requests,
 * notifications, and interaction state updates.
 */
export const systemHandler: MessageHandler = {
  handles: SYSTEM_MESSAGE_TYPES,

  handle(message: Message, context: MessageHandlerContext): void {
    // Per-viewer notification surface — read off the handler context's
    // viewer instead of a module-level singleton (R2-W7.8).
    const systemOwner = createLegacySystemRuntimeOwner(context, {
      getNotificationStore: () => context.viewer.notifications,
    });

    switch (message.type) {
      case "ShareUrlUpdated": {
        systemOwner.setShareUrl(message.share_url);
        return;
      }

      case "GetRenderRequestMessage": {
        systemOwner.triggerRenderRequest(message);
        return;
      }

      case "RunJavascriptMessage": {
        systemOwner.executeJavascript(message.source);
        return;
      }

      case "NotificationMessage": {
        systemOwner.showOrUpdateNotification(message);
        return;
      }

      case "RemoveNotificationMessage": {
        systemOwner.removeNotification(message);
        return;
      }

      case "ScenePointerEnableMessage": {
        systemOwner.configureScenePointer(message);
        return;
      }

      case "KeyboardEnableMessage": {
        systemOwner.configureKeyboard(message);
        return;
      }
    }
  },
};

export default systemHandler;
