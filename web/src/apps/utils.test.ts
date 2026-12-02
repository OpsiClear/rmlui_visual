import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import { defineApp } from "./types.ts";
import { getEffectiveUIDriver, shouldRenderApp } from "./utils.ts";

Deno.test("shouldRenderApp respects execution context and enabled state", () => {
  const clientApp = {
    definition: {
      id: "client",
      displayName: "Client",
      version: "1.0.0",
      execution: "client" as const,
    },
    enabled: true,
    setEnabled: () => {},
    setConfig: () => {},
  };

  const serverApp = {
    definition: {
      id: "server",
      displayName: "Server",
      version: "1.0.0",
      execution: "server" as const,
    },
    enabled: true,
    setEnabled: () => {},
    setConfig: () => {},
  };

  assertEquals(shouldRenderApp(undefined, true), false);
  assertEquals(
    shouldRenderApp({ ...clientApp, enabled: false } as never, true),
    false,
  );
  assertEquals(shouldRenderApp(clientApp as never, false), true);
  assertEquals(shouldRenderApp(serverApp as never, false), false);
  assertEquals(shouldRenderApp(serverApp as never, true), true);
});

Deno.test("getEffectiveUIDriver uses legacy override and composed execution defaults", () => {
  const legacyApp = {
    definition: {
      id: "legacy",
      displayName: "Legacy",
      version: "1.0.0",
      execution: "hybrid" as const,
      uiDriver: "client" as const,
    },
    enabled: true,
    setEnabled: () => {},
    setConfig: () => {},
  };

  const composedApp = {
    definition: defineApp({
      id: "composed",
      displayName: "Composed",
      version: "1.0.0",
      composition: {
        client: {
          initial: { open: true },
        },
        server: {
          fallback: { count: 0 },
          handlers: {},
        },
      },
    }),
    execution: "hybrid" as const,
    enabled: true,
    setEnabled: () => {},
    setConfig: () => {},
  };

  assertEquals(getEffectiveUIDriver(legacyApp as never), "client");
  assertEquals(getEffectiveUIDriver(composedApp as never), "sync");
});
