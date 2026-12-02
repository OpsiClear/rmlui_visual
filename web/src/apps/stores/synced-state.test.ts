import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import { createSyncedStateStore } from "./synced-state.ts";

Deno.test("createSyncedStateStore sends immediate client updates", () => {
  const sent: unknown[] = [];
  const store = createSyncedStateStore(
    {
      initial: {
        value: 0,
      },
      toServer: (state) => ({
        type: "SetValueMessage",
        value: state.value,
      }),
      handlers: {
        ServerSetValueMessage: (state, msg: { value: number }) => {
          state.value = msg.value;
        },
      },
    },
    (message) => {
      sent.push(message);
    },
  );

  store.setFromClient({ value: 4 });

  assertEquals(store.state.value, 4);
  assertEquals(sent, [{ type: "SetValueMessage", value: 4 }]);
});

Deno.test("createSyncedStateStore applies handled server messages", () => {
  const store = createSyncedStateStore(
    {
      initial: {
        value: 0,
      },
      toServer: (state) => ({
        type: "SetValueMessage",
        value: state.value,
      }),
      handlers: {
        ServerSetValueMessage: (state, msg: { value: number }) => {
          state.value = msg.value;
        },
      },
    },
    () => {},
  );

  const handled = store.applyFromServer({
    type: "ServerSetValueMessage",
    value: 9,
  } as never);

  assertEquals(handled, true);
  assertEquals(store.state.value, 9);
});

Deno.test("createSyncedStateStore keeps optimistic state when last-write-wins has a pending client send", () => {
  const sent: unknown[] = [];
  const store = createSyncedStateStore(
    {
      initial: {
        value: 0,
      },
      toServer: (state) => ({
        type: "SetValueMessage",
        value: state.value,
      }),
      handlers: {
        ServerSetValueMessage: (state, msg: { value: number }) => {
          state.value = msg.value;
        },
      },
      throttleMs: 1000,
      conflictStrategy: "last-write-wins",
    },
    (message) => {
      sent.push(message);
    },
  );

  store.setFromClient({ value: 1 });
  store.setFromClient({ value: 2 });

  const handled = store.applyFromServer({
    type: "ServerSetValueMessage",
    value: 99,
  } as never);

  assertEquals(handled, false);
  assertEquals(store.state.value, 2);
  assertEquals(sent, [{ type: "SetValueMessage", value: 1 }]);

  store.clearPending();
});

Deno.test("createSyncedStateStore lets server updates win when configured", () => {
  const store = createSyncedStateStore(
    {
      initial: {
        value: 0,
      },
      toServer: (state) => ({
        type: "SetValueMessage",
        value: state.value,
      }),
      handlers: {
        ServerSetValueMessage: (state, msg: { value: number }) => {
          state.value = msg.value;
        },
      },
      throttleMs: 1000,
      conflictStrategy: "server-wins",
    },
    () => {},
  );

  store.setFromClient({ value: 1 });
  store.setFromClient({ value: 2 });

  const handled = store.applyFromServer({
    type: "ServerSetValueMessage",
    value: 99,
  } as never);

  assertEquals(handled, true);
  assertEquals(store.state.value, 99);

  store.clearPending();
});

Deno.test("createSyncedStateStore reset clears pending optimistic updates", () => {
  const sent: unknown[] = [];
  const store = createSyncedStateStore(
    {
      initial: {
        value: 0,
      },
      toServer: (state) => ({
        type: "SetValueMessage",
        value: state.value,
      }),
      handlers: {},
      throttleMs: 1000,
    },
    (message) => {
      sent.push(message);
    },
  );

  store.setFromClient({ value: 1 });
  store.setFromClient({ value: 2 });
  store.reset();

  assertEquals(store.state.value, 0);
  assertEquals(sent, [{ type: "SetValueMessage", value: 1 }]);
});
