/**
 * Camera Message Handler
 *
 * Handles all camera-related messages:
 * - SetCameraLookAtMessage
 * - SetCameraUpDirectionMessage
 * - SetCameraPositionMessage
 * - SetCameraFovMessage
 * - SetCameraNearMessage
 * - SetCameraFarMessage
 */

import type { MessageHandler, MessageHandlerContext } from "../types.ts";
import type {
  Message,
  SetCameraFarMessage,
  SetCameraFovMessage,
  SetCameraLookAtMessage,
  SetCameraNearMessage,
  SetCameraPositionMessage,
  SetCameraUpDirectionMessage,
} from "../../WebsocketMessages.ts";
import { createLegacyCameraRuntimeOwner } from "../cameraRuntimeOwners.ts";

/**
 * Message types handled by this handler.
 */
const CAMERA_MESSAGE_TYPES = [
  "SetCameraLookAtMessage",
  "SetCameraUpDirectionMessage",
  "SetCameraPositionMessage",
  "SetCameraFovMessage",
  "SetCameraNearMessage",
  "SetCameraFarMessage",
  "CameraCallbackEnableMessage",
] as const;

/**
 * Camera message handler.
 *
 * Processes camera control messages to update the viewer's camera position,
 * orientation, and projection parameters.
 */
export const cameraHandler: MessageHandler = {
  handles: CAMERA_MESSAGE_TYPES,

  handle(message: Message, context: MessageHandlerContext): void {
    const cameraRuntimeOwner = createLegacyCameraRuntimeOwner(context);

    switch (message.type) {
      case "SetCameraLookAtMessage": {
        cameraRuntimeOwner.setLookAt(message as SetCameraLookAtMessage);
        return;
      }

      case "SetCameraUpDirectionMessage": {
        cameraRuntimeOwner.setUpDirection(
          message as SetCameraUpDirectionMessage,
        );
        return;
      }

      case "SetCameraPositionMessage": {
        cameraRuntimeOwner.setPosition(message as SetCameraPositionMessage);
        return;
      }

      case "SetCameraFovMessage": {
        cameraRuntimeOwner.setFov(message as SetCameraFovMessage);
        return;
      }

      case "SetCameraNearMessage": {
        cameraRuntimeOwner.setNear(message as SetCameraNearMessage);
        return;
      }

      case "SetCameraFarMessage": {
        cameraRuntimeOwner.setFar(message as SetCameraFarMessage);
        return;
      }

      case "CameraCallbackEnableMessage": {
        // Currently a no-op: camera always streams.
        // The server gates callback dispatch instead.
        return;
      }
    }
  },
};

export default cameraHandler;
