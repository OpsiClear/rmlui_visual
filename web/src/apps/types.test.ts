import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import { defineApp, isComposedApp, isComposedAppInstance } from "./types.ts";

Deno.test("defineApp derives execution from composition shape", () => {
  const clientApp = defineApp({
    id: "client",
    displayName: "Client",
    version: "1.0.0",
    composition: {
      client: {
        initial: { visible: true },
      },
    },
  });

  const serverApp = defineApp({
    id: "server",
    displayName: "Server",
    version: "1.0.0",
    composition: {
      server: {
        fallback: { count: 0 },
        handlers: {},
      },
    },
  });

  const hybridApp = defineApp({
    id: "hybrid",
    displayName: "Hybrid",
    version: "1.0.0",
    composition: {
      client: {
        initial: { visible: true },
      },
      sync: {
        initial: { count: 0 },
        toServer: (state) => state,
        handlers: {},
      },
    },
  });

  assertEquals(clientApp.execution, "client");
  assertEquals(serverApp.execution, "server");
  assertEquals(hybridApp.execution, "hybrid");
  assertEquals(isComposedApp(clientApp), true);
});

Deno.test("isComposedAppInstance narrows instances by composition presence", () => {
  const composedInstance = {
    definition: defineApp({
      id: "test",
      displayName: "Test",
      version: "1.0.0",
      composition: {
        client: {
          initial: { open: true },
        },
      },
    }),
    execution: "client" as const,
    enabled: true,
    setEnabled: () => {},
    setConfig: () => {},
  };

  const legacyInstance = {
    definition: {
      id: "legacy",
      displayName: "Legacy",
      version: "1.0.0",
      execution: "client" as const,
    },
    enabled: true,
    setEnabled: () => {},
    setConfig: () => {},
  };

  assertEquals(isComposedAppInstance(composedInstance as never), true);
  assertEquals(isComposedAppInstance(legacyInstance as never), false);
});
