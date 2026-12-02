import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import { createClientStateStore } from "./client-state.ts";

async function withMockLocalStorage(
  callback: (storage: Map<string, string>) => void | Promise<void>,
) {
  const originalDescriptor = Object.getOwnPropertyDescriptor(
    globalThis,
    "localStorage",
  );
  const storage = new Map<string, string>();

  const mockStorage = {
    getItem(key: string) {
      return storage.get(key) ?? null;
    },
    setItem(key: string, value: string) {
      storage.set(key, value);
    },
    removeItem(key: string) {
      storage.delete(key);
    },
    clear() {
      storage.clear();
    },
  };

  Object.defineProperty(globalThis, "localStorage", {
    configurable: true,
    value: mockStorage,
  });

  const restore = () => {
    if (originalDescriptor) {
      Object.defineProperty(globalThis, "localStorage", originalDescriptor);
    } else {
      delete (globalThis as Record<string, unknown>).localStorage;
    }
  };

  try {
    return await callback(storage);
  } finally {
    restore();
  }
}

Deno.test("createClientStateStore updates and resets local-only state", () => {
  const store = createClientStateStore({
    initial: {
      collapsed: false,
      label: "initial",
    },
  });

  assertEquals(store.state.collapsed, false);
  assertEquals(store.state.label, "initial");

  store.set("collapsed", true);
  store.update({ label: "next" });

  assertEquals(store.state.collapsed, true);
  assertEquals(store.state.label, "next");

  store.reset();

  assertEquals(store.state.collapsed, false);
  assertEquals(store.state.label, "initial");
});

Deno.test("createClientStateStore restores and clears persisted state", async () => {
  await withMockLocalStorage(async (storage) => {
    storage.set(
      "client-state-test",
      JSON.stringify({
        collapsed: true,
      }),
    );

    const store = createClientStateStore({
      initial: {
        collapsed: false,
        label: "fallback",
      },
      persist: true,
      persistKey: "client-state-test",
    });

    assertEquals(store.state.collapsed, true);
    assertEquals(store.state.label, "fallback");

    store.update({ label: "persisted" });
    await Promise.resolve();

    assertEquals(
      storage.get("client-state-test"),
      JSON.stringify({
        collapsed: true,
        label: "persisted",
      }),
    );

    store.reset();

    assertEquals(storage.has("client-state-test"), false);
    assertEquals(store.state.collapsed, false);
    assertEquals(store.state.label, "fallback");
  });
});

Deno.test("createClientStateStore ignores invalid persisted JSON", () => {
  withMockLocalStorage((storage) => {
    storage.set("client-state-invalid", "{not-json");

    const store = createClientStateStore({
      initial: {
        count: 0,
      },
      persist: true,
      persistKey: "client-state-invalid",
    });

    assertEquals(store.state.count, 0);
  });
});

Deno.test("createClientStateStore handles structured state updates", () => {
  const store = createClientStateStore({
    initial: {
      nested: {
        value: 1,
      },
      enabled: false,
    },
  });

  store.update({
    nested: { value: 2 },
    enabled: true,
  });

  assertEquals(store.state.nested.value, 2);
  assertEquals(store.state.enabled, true);
});

Deno.test("createClientStateStore ignores unknown keys from persisted state", async () => {
  await withMockLocalStorage((storage) => {
    storage.set(
      "client-state-schema-prune",
      JSON.stringify({
        collapsed: true,
        staleZoom: 2,
      }),
    );

    const store = createClientStateStore({
      initial: {
        collapsed: false,
        label: "fallback",
      },
      persist: true,
      persistKey: "client-state-schema-prune",
    });

    assertEquals(store.state.collapsed, true);
    assertEquals(store.state.label, "fallback");
    assertEquals(
      (store.state as Record<string, unknown>).staleZoom,
      undefined,
    );
  });
});
