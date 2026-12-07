import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import { createViewerAppearanceStorageScope } from "./appearanceScope.ts";

Deno.test("createViewerAppearanceStorageScope uses the active websocket server", () => {
  assertEquals(
    createViewerAppearanceStorageScope({
      path: "/viewer",
      messageSource: "websocket",
      server: "ws://active.example",
      playbackPath: null,
      defaultServer: "ws://default.example",
    }),
    JSON.stringify({
      path: "/viewer",
      server: "ws://active.example",
      playbackPath: null,
    }),
  );
});

Deno.test("createViewerAppearanceStorageScope falls back to the default websocket server", () => {
  assertEquals(
    createViewerAppearanceStorageScope({
      path: "/viewer",
      messageSource: "websocket",
      server: "",
      playbackPath: null,
      defaultServer: "ws://default.example",
    }),
    JSON.stringify({
      path: "/viewer",
      server: "ws://default.example",
      playbackPath: null,
    }),
  );
});

Deno.test("createViewerAppearanceStorageScope ignores websocket servers for file playback", () => {
  assertEquals(
    createViewerAppearanceStorageScope({
      path: "/viewer",
      messageSource: "file_playback",
      server: "ws://active.example",
      playbackPath: "/tmp/demo.viser",
      defaultServer: "ws://default.example",
    }),
    JSON.stringify({
      path: "/viewer",
      server: null,
      playbackPath: "/tmp/demo.viser",
    }),
  );
});
