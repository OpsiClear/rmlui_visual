import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import { createPreferencesStore } from "./preferencesStore.ts";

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

  try {
    await callback(storage);
  } finally {
    if (originalDescriptor) {
      Object.defineProperty(globalThis, "localStorage", originalDescriptor);
    } else {
      delete (globalThis as Record<string, unknown>).localStorage;
    }
  }
}

Deno.test("createPreferencesStore updates and persists folder collapsed state", async () => {
  await withMockLocalStorage(async (storage) => {
    const store = createPreferencesStore();

    assertEquals(store.actions.isFolderCollapsed("folder-a"), false);

    store.actions.setFolderCollapsed("folder-a", true);
    await Promise.resolve();

    assertEquals(store.actions.isFolderCollapsed("folder-a"), true);
    assertEquals(
      storage.get("rmlui_visual.preferences"),
      JSON.stringify({
        version: 1,
        folderCollapsed: { "folder-a": true },
      }),
    );

    const toggled = store.actions.toggleFolderCollapsed("folder-a");
    await Promise.resolve();

    assertEquals(toggled, false);
    assertEquals(store.actions.isFolderCollapsed("folder-a"), false);
  });
});

Deno.test("createPreferencesStore restores persisted preferences and clears them", async () => {
  await withMockLocalStorage((storage) => {
    storage.set(
      "rmlui_visual.preferences",
      JSON.stringify({
        version: 1,
        folderCollapsed: {
          restored: true,
        },
      }),
    );

    const store = createPreferencesStore();

    assertEquals(store.actions.isFolderCollapsed("restored"), true);

    store.actions.clearPreferences();

    assertEquals(store.actions.isFolderCollapsed("restored"), false);
    assertEquals(storage.has("rmlui_visual.preferences"), false);
  });
});
