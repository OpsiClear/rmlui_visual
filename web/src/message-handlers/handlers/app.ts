/**
 * App System Message Handler
 *
 * Handles app system messages:
 * - AppRegisterMessage
 * - AppEnableMessage
 * - AppConfigMessage
 */

import type { MessageHandler, MessageHandlerContext } from "../types.ts";
import type { Message } from "../../WebsocketMessages.ts";
import type { AppInfo } from "../../apps/types.ts";

/**
 * Message types handled by this handler.
 */
const APP_MESSAGE_TYPES = [
  "AppRegisterMessage",
  "AppEnableMessage",
  "AppConfigMessage",
] as const;

/**
 * App system message handler.
 *
 * Processes app registration, enable/disable, and configuration messages.
 */
export const appHandler: MessageHandler = {
  handles: APP_MESSAGE_TYPES,

  handle(message: Message, context: MessageHandlerContext): void {
    const { viewer } = context;

    switch (message.type) {
      case "AppRegisterMessage": {
        viewer.appRegistry.handleAppInfo(message.apps as AppInfo[]);
        return;
      }

      case "AppEnableMessage": {
        viewer.appRegistry.handleAppEnable(message.app_id, message.enabled);
        return;
      }

      case "AppConfigMessage": {
        const app = viewer.appRegistry.getApp(message.app_id);
        if (app) {
          app.setConfig(message.config);
        }
        return;
      }
    }
  },
};

export default appHandler;
