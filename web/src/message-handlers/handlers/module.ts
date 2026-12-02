/**
 * Module System Message Handler
 *
 * Handles module system messages:
 * - ModuleStateUpdateMessage
 * - ModuleRegisterMessage
 * - ModuleEnableMessage
 */

import type { MessageHandler, MessageHandlerContext } from "../types.ts";
import type { Message } from "../../WebsocketMessages.ts";
import type { ModuleInfo } from "../../modules/types.ts";

/**
 * Message types handled by this handler.
 */
const MODULE_MESSAGE_TYPES = [
  "ModuleStateUpdateMessage",
  "ModuleRegisterMessage",
  "ModuleEnableMessage",
] as const;

/**
 * Module system message handler.
 *
 * Processes module registration, state updates, and enable/disable messages.
 */
export const moduleHandler: MessageHandler = {
  handles: MODULE_MESSAGE_TYPES,

  handle(message: Message, context: MessageHandlerContext): void {
    const { viewer } = context;

    switch (message.type) {
      case "ModuleStateUpdateMessage": {
        viewer.moduleRegistry.handleStateUpdate(
          message.module_id,
          message.state,
        );
        return;
      }

      case "ModuleRegisterMessage": {
        viewer.moduleRegistry.handleModuleRegister(
          message.modules as ModuleInfo[],
        );
        return;
      }

      case "ModuleEnableMessage": {
        viewer.moduleRegistry.handleModuleEnable(
          message.module_id,
          message.enabled,
        );
        return;
      }
    }
  },
};

export default moduleHandler;
