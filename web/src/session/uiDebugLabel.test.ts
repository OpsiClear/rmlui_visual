import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import { createDevSettingsStore } from "./stores/devSettingsStore.ts";
import {
  appendClientUiSuffix,
  debugSuffixForWidget,
  isUiDebugLabelsEnabled,
  withUiDebugSuffix,
} from "./uiDebugLabel.ts";

/**
 * Test the same browser-global mocking pattern used by
 * `stores/preferencesStore.test.ts` so the dev settings store can be
 * constructed without a real window/localStorage.
 */
async function withMockBrowserGlobals(
  callback: (storage: Map<string, string>) => void | Promise<void>,
) {
  const originalLocation = Object.getOwnPropertyDescriptor(
    globalThis,
    "location",
  );
  const originalLocalStorage = Object.getOwnPropertyDescriptor(
    globalThis,
    "localStorage",
  );
  const storage = new Map<string, string>();

  Object.defineProperty(globalThis, "location", {
    configurable: true,
    value: new URL("https://example.test/") as unknown as Location,
  });
  Object.defineProperty(globalThis, "localStorage", {
    configurable: true,
    value: {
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
    },
  });

  try {
    await callback(storage);
  } finally {
    if (originalLocation) {
      Object.defineProperty(globalThis, "location", originalLocation);
    } else {
      delete (globalThis as Record<string, unknown>).location;
    }
    if (originalLocalStorage) {
      Object.defineProperty(globalThis, "localStorage", originalLocalStorage);
    } else {
      delete (globalThis as Record<string, unknown>).localStorage;
    }
  }
}

Deno.test("withUiDebugSuffix omits the suffix when dev labels are disabled", async () => {
  await withMockBrowserGlobals(() => {
    const store = createDevSettingsStore();
    assertEquals(store.state.showUiDebugLabels, false);
    assertEquals(isUiDebugLabelsEnabled(store), false);
    assertEquals(withUiDebugSuffix("Settings", "[ui]", store), "Settings");
    assertEquals(appendClientUiSuffix("Settings", store), "Settings");
  });
});

Deno.test("withUiDebugSuffix appends the suffix when dev labels are enabled", async () => {
  await withMockBrowserGlobals(() => {
    const store = createDevSettingsStore();
    store.actions.setShowUiDebugLabels(true);
    assertEquals(isUiDebugLabelsEnabled(store), true);
    assertEquals(
      withUiDebugSuffix("Settings", "[ui]", store),
      "Settings  [ui]",
    );
    assertEquals(
      appendClientUiSuffix("Top Bar", store),
      "Top Bar  [ui]",
    );
  });
});

Deno.test("withUiDebugSuffix returns base when suffix is empty or nullish", async () => {
  await withMockBrowserGlobals(() => {
    const store = createDevSettingsStore();
    store.actions.setShowUiDebugLabels(true);
    assertEquals(withUiDebugSuffix("Settings", "", store), "Settings");
    assertEquals(withUiDebugSuffix("Settings", null, store), "Settings");
    assertEquals(
      withUiDebugSuffix("Settings", undefined, store),
      "Settings",
    );
  });
});

Deno.test("debugSuffixForWidget gates the #widget-id form on the dev flag", async () => {
  await withMockBrowserGlobals(() => {
    const store = createDevSettingsStore();
    // Disabled: returns null so callers render the plain tooltip.
    assertEquals(debugSuffixForWidget("camera_button_42", store), null);
    assertEquals(debugSuffixForWidget(undefined, store), null);

    store.actions.setShowUiDebugLabels(true);
    assertEquals(
      debugSuffixForWidget("camera_button_42", store),
      "#camera_button_42",
    );
    assertEquals(debugSuffixForWidget(undefined, store), "[ui]");
    // Internal/synthetic widget ids (prefixed with __) fall back to [ui].
    assertEquals(debugSuffixForWidget("__internal", store), "[ui]");
  });
});

Deno.test(
  "setShowUiDebugLabels persists the value to localStorage so reloads keep the flag",
  async () => {
    await withMockBrowserGlobals((storage) => {
      const store = createDevSettingsStore();
      store.actions.setShowUiDebugLabels(true);
      assertEquals(
        storage.get("rmlui_visual.dev.showUiDebugLabels"),
        "true",
      );

      // A fresh store reads the persisted value on initialisation.
      const restored = createDevSettingsStore();
      assertEquals(restored.state.showUiDebugLabels, true);

      restored.actions.setShowUiDebugLabels(false);
      assertEquals(
        storage.get("rmlui_visual.dev.showUiDebugLabels"),
        "false",
      );
    });
  },
);

Deno.test("?showUiDebugLabels= URL parameter overrides the persisted value", () => {
  const originalLocation = Object.getOwnPropertyDescriptor(
    globalThis,
    "location",
  );
  const originalLocalStorage = Object.getOwnPropertyDescriptor(
    globalThis,
    "localStorage",
  );
  const storage = new Map<string, string>([
    ["rmlui_visual.dev.showUiDebugLabels", "true"],
  ]);

  Object.defineProperty(globalThis, "location", {
    configurable: true,
    value: new URL(
      "https://example.test/?showUiDebugLabels=false",
    ) as unknown as Location,
  });
  Object.defineProperty(globalThis, "localStorage", {
    configurable: true,
    value: {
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
    },
  });

  try {
    const store = createDevSettingsStore();
    // URL says false → wins over persisted true.
    assertEquals(store.state.showUiDebugLabels, false);
  } finally {
    if (originalLocation) {
      Object.defineProperty(globalThis, "location", originalLocation);
    } else {
      delete (globalThis as Record<string, unknown>).location;
    }
    if (originalLocalStorage) {
      Object.defineProperty(globalThis, "localStorage", originalLocalStorage);
    } else {
      delete (globalThis as Record<string, unknown>).localStorage;
    }
  }
});
