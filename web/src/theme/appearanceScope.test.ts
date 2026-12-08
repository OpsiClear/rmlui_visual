import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import { createViewerAppearanceStorageScope } from "./appearanceScope.ts";

Deno.test("createViewerAppearanceStorageScope uses the active websocket server", () => {
  assertEquals(
    createViewerAppearanceStorageScope({
      path: "/viewer",
      messageSource: "websocket",
      server: "ws://active.example",
      defaultServer: "ws://default.example",
    }),
    JSON.stringify({
      path: "/viewer",
      server: "ws://active.example",
    }),
  );
});

Deno.test("createViewerAppearanceStorageScope falls back to the default websocket server", () => {
  assertEquals(
    createViewerAppearanceStorageScope({
      path: "/viewer",
      messageSource: "websocket",
      server: "",
      defaultServer: "ws://default.example",
    }),
    JSON.stringify({
      path: "/viewer",
      server: "ws://default.example",
    }),
  );
});

Deno.test("createViewerAppearanceStorageScope omits server for standalone mode", () => {
  assertEquals(
    createViewerAppearanceStorageScope({
      path: "/viewer",
      messageSource: "standalone",
      server: "ws://active.example",
      defaultServer: "ws://default.example",
    }),
    JSON.stringify({
      path: "/viewer",
      server: null,
    }),
  );
});
