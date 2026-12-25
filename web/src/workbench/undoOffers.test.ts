import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";
// @deno-types="npm:solid-js@^1.9.10"
import { createRoot, createSignal } from "npm:solid-js@^1.9.10/dist/solid.js";
import { createUndoOffers } from "./undoOffers.ts";

Deno.test("an undo offer runs once, a newer offer replaces it, and withdrawal drops it", () => {
  createRoot((dispose: () => void) => {
    try {
      const undo = createUndoOffers({ createSignal });
      const ran: string[] = [];
      undo.offerUndo("a", "Undo A", "A done", () => ran.push("first"));
      undo.offerUndo("a", "Undo A", "A done", () => ran.push("second"));
      assertEquals(undo.pendingUndos().length, 1);
      assertEquals(undo.pendingUndos()[0].serial, 2);
      assertEquals([undo.takeUndo("a"), undo.takeUndo("a"), undo.canUndo("a")], [true, false, false]);
      assertEquals(ran, ["second"]);
      undo.offerUndo("b", "Undo B", "B done", () => ran.push("b"));
      undo.withdrawUndo("b");
      assertEquals(undo.canUndo("b"), false);
      assertEquals(undo.pendingUndos().length, 0);
    } finally {
      dispose();
    }
  });
});
