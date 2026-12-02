import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import {
  clampImageViewerPosition,
  getImageViewerCenteredPosition,
  getImageViewerPanelSize,
} from "./ImageViewerFloatingPanelLayout.ts";

Deno.test("ImageViewerFloatingPanel helpers recenter when the viewport changes", () => {
  assertEquals(
    getImageViewerCenteredPosition({ width: 1200, height: 1000 }),
    { x: 60, y: 100 },
  );
  assertEquals(
    getImageViewerCenteredPosition({ width: 1600, height: 1000 }),
    { x: 200, y: 100 },
  );
});

Deno.test("ImageViewerFloatingPanel helpers clamp to the resized viewport", () => {
  assertEquals(
    getImageViewerPanelSize({ width: 800, height: 600 }),
    { width: 720, height: 480 },
  );
  assertEquals(
    clampImageViewerPosition({ width: 800, height: 600 }, 500, -10),
    { x: 60, y: 20 },
  );
});
