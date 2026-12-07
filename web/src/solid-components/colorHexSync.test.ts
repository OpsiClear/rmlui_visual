import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import { getSyncedHexValue } from "./colorHexSync.ts";

Deno.test("getSyncedHexValue preserves in-progress edits while focused", () => {
  assertEquals(
    getSyncedHexValue({
      isFocused: true,
      localHex: "#12",
      propHex: "#112233",
    }),
    "#12",
  );
});

Deno.test("getSyncedHexValue snaps back to the prop value when not focused", () => {
  assertEquals(
    getSyncedHexValue({
      isFocused: false,
      localHex: "#12",
      propHex: "#112233",
    }),
    "#112233",
  );
});
