import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";
import { quaternionFromWxyz } from "./coordinateTransforms.ts";

Deno.test("quaternionFromWxyz maps WXYZ to Three.js XYZW order", () => {
  const quaternion = quaternionFromWxyz([0.8, -0.36, 0, 0.48]);
  assertEquals(quaternion.toArray(), [-0.36, 0, 0.48, 0.8]);
});
