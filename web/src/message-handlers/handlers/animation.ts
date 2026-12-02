/**
 * Animation Message Handler
 *
 * Handles animation registry and document snapshot messages.
 */

import type { Message } from "../../WebsocketMessages.ts";
import type { MessageHandler } from "../types.ts";

const ANIMATION_MESSAGE_TYPES = [
  "AnimationRegistryMessage",
  "AnimationSequenceLibraryMessage",
  "AnimationDocumentMessage",
] as const;

export const animationHandler: MessageHandler = {
  handles: ANIMATION_MESSAGE_TYPES,

  handle(message: Message, context): void {
    const { animationStore } = context.viewer;

    switch (message.type) {
      case "AnimationRegistryMessage": {
        animationStore.actions.setRegistry([...message.specs]);
        return;
      }

      case "AnimationSequenceLibraryMessage": {
        animationStore.actions.setSequenceLibrary(
          [...message.assets],
          [...message.camera_bundles],
        );
        return;
      }

      case "AnimationDocumentMessage": {
        animationStore.actions.setDocument(message.scene_id, message.document);
        return;
      }
    }
  },
};

export default animationHandler;
