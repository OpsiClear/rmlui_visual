import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";
import { formatUserMessage, userMessageFrom } from "./userMessage.ts";

const context = { what: "Could not load rows", why: "This table has nothing to show", next: "Reopen the view to try again" };

Deno.test("userMessageFrom keeps raw text in details and out of the headline", () => {
  const message = userMessageFrom(new Error("ECONNRESET 10.0.0.4"), context);
  assertEquals(formatUserMessage(message), "Could not load rows. This table has nothing to show. Reopen the view to try again.");
  assertEquals(message.details, "ECONNRESET 10.0.0.4");
});

Deno.test("thrown values without text add no details", () => {
  for (const thrown of [null, undefined, "", new Error("")]) {
    assertEquals(userMessageFrom(thrown, context).details, undefined);
    assertEquals(formatUserMessage(userMessageFrom(thrown, context), "append").includes("Details"), false);
  }
  assertEquals(userMessageFrom(42, context).details, "42");
});

Deno.test("trailing whitespace is trimmed from details as in the C++ model", () => {
  assertEquals(userMessageFrom(new Error("disk offline \n"), context).details, "disk offline");
  assertEquals(userMessageFrom("  \n", context).details, undefined);
});
