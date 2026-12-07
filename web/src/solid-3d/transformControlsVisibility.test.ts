import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";

import { syncTransformControlsVisibility } from "./transformControlsVisibility.ts";

Deno.test("syncTransformControlsVisibility updates controls and gizmo visibility", () => {
  const controls = {
    gizmo: { visible: true },
    visible: true,
  };

  syncTransformControlsVisibility(controls, false);

  assertEquals(controls.visible, false);
  assertEquals(controls.gizmo.visible, false);
});

Deno.test("syncTransformControlsVisibility tolerates missing gizmo helpers", () => {
  const controls = { visible: false };

  syncTransformControlsVisibility(controls, true);

  assertEquals(controls.visible, true);
});
