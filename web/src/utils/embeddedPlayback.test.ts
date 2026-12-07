import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import {
  getEmbeddedPlaybackData,
  getEmbeddedPlaybackDefaultMode,
} from "./embeddedPlayback.ts";

Deno.test("getEmbeddedPlaybackData returns embedded base64 payload", () => {
  assertEquals(
    getEmbeddedPlaybackData({ __VISER_EMBED_DATA__: "abc123" }),
    "abc123",
  );
  assertEquals(getEmbeddedPlaybackData({}), null);
});

Deno.test("getEmbeddedPlaybackDefaultMode maps darkMode config to theme mode", () => {
  assertEquals(
    getEmbeddedPlaybackDefaultMode({
      __VISER_EMBED_CONFIG__: { darkMode: true },
    }),
    "dark",
  );
  assertEquals(
    getEmbeddedPlaybackDefaultMode({
      __VISER_EMBED_CONFIG__: { darkMode: false },
    }),
    "light",
  );
  assertEquals(getEmbeddedPlaybackDefaultMode({}), null);
});
