import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import { createServerStateStore } from "./server-state.ts";

Deno.test("createServerStateStore mutateLocal applies optimistic local mutations", () => {
  const store = createServerStateStore<{
    value: number;
    nested: { enabled: boolean };
  }>({
    fallback: {
      value: 0,
      nested: { enabled: false },
    },
    handlers: {},
  });

  store.mutateLocal((state) => {
    state.value = 3;
    state.nested.enabled = true;
  });

  assertEquals(store.state.value, 3);
  assertEquals(store.state.nested.enabled, true);
});

Deno.test("createServerStateStore handleDisconnect tolerates non-cloneable state for custom cleanup", () => {
  const store = createServerStateStore<{
    resource: unknown;
    cleaned: boolean;
  }>({
    fallback: {
      resource: null,
      cleaned: false,
    },
    handlers: {
      SetResourceMessage: (state, msg: { resource: unknown }) => {
        state.resource = msg.resource;
      },
    },
    onDisconnect: (state) => ({
      resource: null,
      cleaned: state.resource === globalThis,
    }),
  });

  store.applyMessage({
    type: "SetResourceMessage",
    resource: globalThis,
  } as never);

  store.handleDisconnect();

  assertEquals(store.state.resource, null);
  assertEquals(store.state.cleaned, true);
});
