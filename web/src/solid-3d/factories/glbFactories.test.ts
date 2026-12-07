import {
  assert,
  assertEquals,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
import * as THREE from "three";

import { createGlb } from "./glbFactories.ts";
import { tryExtractedFactory } from "./index.ts";

Deno.test("createGlb returns a group and cleanup is safe", () => {
  const result = createGlb({
    type: "GlbMessage",
    name: "/glb",
    scene_id: "",
    props: {
      glb_data: new Uint8Array(),
      scale: 1,
      cast_shadow: false,
      receive_shadow: false,
    },
  });

  const object = result.makeObject();
  assert(object instanceof THREE.Group);
  result.cleanup?.();
});

Deno.test("tryExtractedFactory dispatches extracted glb node type", () => {
  const result = tryExtractedFactory({
    type: "GlbMessage",
    name: "/glb",
    scene_id: "",
    props: {
      glb_data: new Uint8Array(),
      scale: 1,
      cast_shadow: false,
      receive_shadow: false,
    },
  });

  assert(result !== null);
  assertEquals(typeof result.makeObject, "function");
  result.cleanup?.();
});
