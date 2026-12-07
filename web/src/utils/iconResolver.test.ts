import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";
import { iconNameToSvg } from "./iconResolver.ts";

Deno.test("iconNameToSvg resolves Lucide icons synchronously and returns null for empty names", () => {
  assertEquals(iconNameToSvg(""), null);
  const camera = iconNameToSvg("camera");
  assertEquals(typeof camera, "string");
  assertEquals(camera?.startsWith("<svg "), true);
});
