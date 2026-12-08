import {
  assertEquals,
  assertFalse,
} from "https://deno.land/std@0.224.0/assert/mod.ts";

import { createViewerMutable } from "./viewerMutable.ts";

Deno.test("createViewerMutable exposes grouped viewport, interaction, and notification slots", () => {
  const mutable = createViewerMutable();

  const scene = { id: "scene" } as never;
  const camera = { id: "camera" } as never;
  mutable.viewport.scene = scene;
  mutable.viewport.camera = camera;

  assertEquals(mutable.viewport.scene, scene);
  assertEquals(mutable.viewport.camera, camera);
  assertEquals(mutable.interaction.scenePointerInfo.enabled, false);
  assertEquals(mutable.interaction.transformControlsHovered, false);
  assertEquals(mutable.notifications.store, null);
  assertFalse("sceneGraph" in mutable);
  assertFalse("sender" in mutable);
  assertFalse("transport" in mutable);
});
