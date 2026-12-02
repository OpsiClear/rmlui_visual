import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import { createSharedStateStore } from "./sharedStateStore.ts";

Deno.test("createSharedStateStore applies snapshots, optimistic updates, and removals", () => {
  const store = createSharedStateStore();

  store.actions.setSnapshot("camera", {
    enabled: true,
    count: 1,
  });
  assertEquals(store.state.camera, {
    enabled: true,
    count: 1,
  });

  store.actions.mergeOptimistic("camera", {
    count: 2,
    label: "updated",
  });
  assertEquals(store.state.camera, {
    enabled: true,
    count: 2,
  });

  store.actions.setSnapshot("camera", null);
  assertEquals(store.state.camera, undefined);
});

Deno.test("createSharedStateStore clear removes all shared states", () => {
  const store = createSharedStateStore();

  store.actions.setSnapshot("a", { value: 1 });
  store.actions.setSnapshot("b", { value: 2 });
  assertEquals(Object.keys(store.state).sort(), ["a", "b"]);

  store.actions.clear();
  assertEquals(store.state, {});
});

Deno.test("createSharedStateStore supports remove and recreate for the same state id", () => {
  const store = createSharedStateStore();

  store.actions.setSnapshot("selection", {
    active: true,
    count: 1,
  });
  store.actions.setSnapshot("selection", null);
  assertEquals(store.state.selection, undefined);

  store.actions.setSnapshot("selection", {
    active: false,
    count: 5,
  });
  store.actions.mergeOptimistic("selection", {
    count: 6,
    label: "recreated",
  });

  assertEquals(store.state.selection, {
    active: false,
    count: 6,
  });
});

Deno.test("createSharedStateStore ignores optimistic keys outside the latest snapshot", () => {
  const store = createSharedStateStore();

  store.actions.setSnapshot("selection", {
    active: true,
    count: 1,
  });
  store.actions.mergeOptimistic("selection", {
    count: 2,
    phantom: "client-only",
  });

  assertEquals(store.state.selection, {
    active: true,
    count: 2,
  });
});
