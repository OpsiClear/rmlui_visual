/**
 * Shared State Message Handler
 *
 * Handles SharedStateUpdateMessage from the server.
 * Stores state in the reactive sharedStateStore; the transport shared-state
 * cache is kept as a compatibility view over that store.
 */

import type { MessageHandler, MessageHandlerContext } from "../types.ts";
import type {
  Message,
  SharedStateUpdateMessage,
} from "../../WebsocketMessages.ts";
import type { SharedStateStore } from "../../stores/index.ts";

/**
 * Shared state message handler.
 */
export const sharedStateHandler: MessageHandler<SharedStateUpdateMessage> = {
  handles: ["SharedStateUpdateMessage"],

  handle(
    message: SharedStateUpdateMessage,
    context: MessageHandlerContext,
  ): void {
    context.viewer.sharedStateStore.actions.setSnapshot(
      message.state_id,
      message.state,
    );
  },
};

/**
 * Propose a shared state change to the server.
 *
 * The server applies the change and broadcasts the authoritative
 * state to all clients.
 */
export function proposeSharedState(
  sendMessage: (msg: Message) => void,
  stateId: string,
  // deno-lint-ignore no-explicit-any
  updates: Record<string, any>,
  sharedStateStore?: SharedStateStore,
): void {
  // Optimistic local update - apply immediately before server round-trip.
  // Server echo will overwrite with authoritative state.
  if (sharedStateStore) {
    sharedStateStore.actions.mergeOptimistic(stateId, updates);
  }
  sendMessage({
    type: "SharedStateProposeMessage",
    state_id: stateId,
    updates,
  } as Message);
}

export default sharedStateHandler;
