/**
 * Timeline Message Handler
 *
 * Handles timeline configuration and playback state messages.
 */

import type { MessageHandler, MessageHandlerContext } from "../types.ts";
import type { Message } from "../../WebsocketMessages.ts";

/**
 * Message types handled by this handler.
 */
const TIMELINE_MESSAGE_TYPES = [
  "TimelineConfigMessage",
  "TimelinePlaybackStateMessage",
  "TimelineRemoveMessage",
] as const;

/**
 * Timeline message handler.
 */
export const timelineHandler: MessageHandler = {
  handles: TIMELINE_MESSAGE_TYPES,

  handle(message: Message, context: MessageHandlerContext): void {
    const { timelineStore } = context.viewer;

    switch (message.type) {
      case "TimelineConfigMessage": {
        timelineStore.actions.configure({
          duration: message.duration,
          fps: message.fps,
          loop: message.loop,
          speed: message.speed,
          visible: message.visible,
          editorMode: message.editor_mode,
        });
        return;
      }

      case "TimelinePlaybackStateMessage": {
        timelineStore.actions.updatePlayback(
          message.playing,
          message.time,
          message.speed,
        );
        return;
      }

      case "TimelineRemoveMessage": {
        timelineStore.actions.remove();
        return;
      }
    }
  },
};

export default timelineHandler;
