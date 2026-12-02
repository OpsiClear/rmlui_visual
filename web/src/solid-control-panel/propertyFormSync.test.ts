import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import { mergePropertyFormValues } from "./propertyFormSync.ts";

Deno.test("mergePropertyFormValues initializes from the first server snapshot", () => {
  assertEquals(
    mergePropertyFormValues({
      currentValues: {},
      nextInitialValues: { visible: "true" },
    }),
    { visible: "true" },
  );
});

Deno.test("mergePropertyFormValues refreshes clean fields from new server values", () => {
  assertEquals(
    mergePropertyFormValues({
      currentValues: { visible: "true", opacity: "0.5" },
      nextInitialValues: { visible: "false", opacity: "0.75" },
      previousInitialValues: { visible: "true", opacity: "0.5" },
    }),
    { visible: "false", opacity: "0.75" },
  );
});

Deno.test("mergePropertyFormValues preserves dirty local edits during upstream refreshes", () => {
  assertEquals(
    mergePropertyFormValues({
      currentValues: { visible: "true", opacity: "0.8" },
      nextInitialValues: { visible: "false", opacity: "0.6" },
      previousInitialValues: { visible: "true", opacity: "0.5" },
    }),
    { visible: "false", opacity: "0.8" },
  );
});
