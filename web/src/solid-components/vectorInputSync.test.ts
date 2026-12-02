import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import {
  getVectorAdjustmentValue,
  parseVectorInputValue,
  syncVectorInputElements,
} from "./vectorInputSync.ts";

Deno.test("syncVectorInputElements preserves the focused field while syncing siblings", () => {
  const inputs = [{ value: "1" }, { value: "-" }, { value: "3" }];

  syncVectorInputElements({
    focusedIndex: 1,
    inputElements: inputs,
    propValues: [10, 20, 30],
  });

  assertEquals(inputs, [{ value: "10" }, { value: "-" }, { value: "30" }]);
});

Deno.test("parseVectorInputValue accepts complete numeric entries", () => {
  assertEquals(parseVectorInputValue("1.25"), 1.25);
  assertEquals(parseVectorInputValue("1."), 1);
});

Deno.test("parseVectorInputValue rejects incomplete edits", () => {
  assertEquals(parseVectorInputValue(""), null);
  assertEquals(parseVectorInputValue("-"), null);
  assertEquals(parseVectorInputValue("1e"), null);
});

Deno.test("getVectorAdjustmentValue falls back to the prop value for invalid input", () => {
  assertEquals(
    getVectorAdjustmentValue({
      propValue: 42,
      rawValue: "-",
    }),
    42,
  );
});
