import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import { comparisonToolbarButtons } from "./ImageViewerComparisonToolbar.ts";

Deno.test("ImageViewerPanel exposes a toolbar control for grid comparison mode", () => {
  assertEquals(
    comparisonToolbarButtons.map((button) => button.mode),
    ["side_by_side", "overlay", "swipe", "grid"],
  );
});
