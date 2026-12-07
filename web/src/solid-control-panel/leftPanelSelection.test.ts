import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import { resolveLeftPanelActiveContainerUuid } from "./leftPanelSelection.ts";

Deno.test("resolveLeftPanelActiveContainerUuid keeps the active tab when it still exists", () => {
  assertEquals(
    resolveLeftPanelActiveContainerUuid({
      activeContainerUuid: "files",
      linkedContainerUuids: ["files", "data"],
    }),
    "files",
  );
});

Deno.test("resolveLeftPanelActiveContainerUuid falls back to the first available tab when the active tab disappears", () => {
  assertEquals(
    resolveLeftPanelActiveContainerUuid({
      activeContainerUuid: "missing",
      linkedContainerUuids: ["files", "data"],
    }),
    "files",
  );
});

Deno.test("resolveLeftPanelActiveContainerUuid clears stale state when no linked tabs remain", () => {
  assertEquals(
    resolveLeftPanelActiveContainerUuid({
      activeContainerUuid: "missing",
      linkedContainerUuids: [null, undefined],
    }),
    null,
  );
});
