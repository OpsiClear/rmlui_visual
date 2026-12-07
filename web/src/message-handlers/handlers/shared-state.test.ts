import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import { proposeSharedState, sharedStateHandler } from "./shared-state.ts";
import { createSharedStateStore } from "../../stores/sharedStateStore.ts";
import type { MessageHandlerContext } from "../types.ts";
import type { Message } from "../../WebsocketMessages.ts";

function createContext(): MessageHandlerContext {
  return {
    viewer: {
      sharedStateStore: createSharedStateStore(),
    },
  } as MessageHandlerContext;
}

Deno.test("sharedStateHandler updates and removes reactive shared state snapshots", () => {
  const context = createContext();

  sharedStateHandler.handle({
    type: "SharedStateUpdateMessage",
    state_id: "selection",
    state: {
      active: true,
      count: 3,
    },
  }, context);

  assertEquals(context.viewer.sharedStateStore.state.selection, {
    active: true,
    count: 3,
  });

  sharedStateHandler.handle({
    type: "SharedStateUpdateMessage",
    state_id: "selection",
    state: null,
  }, context);

  assertEquals(context.viewer.sharedStateStore.state.selection, undefined);
});

Deno.test("sharedStateHandler supports remove and recreate for the same state id", () => {
  const context = createContext();

  sharedStateHandler.handle({
    type: "SharedStateUpdateMessage",
    state_id: "selection",
    state: {
      active: true,
      count: 1,
    },
  }, context);
  sharedStateHandler.handle({
    type: "SharedStateUpdateMessage",
    state_id: "selection",
    state: null,
  }, context);
  sharedStateHandler.handle({
    type: "SharedStateUpdateMessage",
    state_id: "selection",
    state: {
      active: false,
      count: 7,
    },
  }, context);

  assertEquals(context.viewer.sharedStateStore.state.selection, {
    active: false,
    count: 7,
  });
});

Deno.test("proposeSharedState applies optimistic updates through sharedStateStore", () => {
  const sharedStateStore = createSharedStateStore();
  const sent: Message[] = [];

  sharedStateStore.actions.setSnapshot("selection", {
    active: true,
    count: 1,
  });

  proposeSharedState(
    (message) => sent.push(message),
    "selection",
    { count: 2 },
    sharedStateStore,
  );

  assertEquals(sharedStateStore.state.selection, {
    active: true,
    count: 2,
  });
  assertEquals(sent, [{
    type: "SharedStateProposeMessage",
    state_id: "selection",
    updates: { count: 2 },
  }]);
});

Deno.test("proposeSharedState does not add optimistic keys absent from the latest snapshot", () => {
  const sharedStateStore = createSharedStateStore();
  const sent: Message[] = [];

  sharedStateStore.actions.setSnapshot("selection", {
    active: true,
    count: 1,
  });

  proposeSharedState(
    (message) => sent.push(message),
    "selection",
    { count: 2, phantom: "client-only" },
    sharedStateStore,
  );

  assertEquals(sharedStateStore.state.selection, {
    active: true,
    count: 2,
  });
  assertEquals(sent, [{
    type: "SharedStateProposeMessage",
    state_id: "selection",
    updates: { count: 2, phantom: "client-only" },
  }]);
});

Deno.test("proposeSharedState does not create optimistic ghost state for unknown ids", () => {
  const sharedStateStore = createSharedStateStore();
  const sent: Message[] = [];

  proposeSharedState(
    (message) => sent.push(message),
    "selection",
    { count: 2 },
    sharedStateStore,
  );

  assertEquals(sharedStateStore.state.selection, undefined);
  assertEquals(sent, [{
    type: "SharedStateProposeMessage",
    state_id: "selection",
    updates: { count: 2 },
  }]);
});
