import { assertStrictEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";
import { asTransformControlsInternal } from "./gizmoTypes.ts";

Deno.test("asTransformControlsInternal widens the structural type without runtime change", () => {
  const stub = {
    mode: "translate",
    space: "world",
    dragging: false,
    axis: null,
    showX: true,
    showY: true,
    showZ: true,
    gizmo: { mode: "translate", updateMatrixWorld: () => {} },
    updateMatrixWorld: () => {},
    addEventListener: () => {},
    removeEventListener: () => {},
  };
  // deno-lint-ignore no-explicit-any
  const widened = asTransformControlsInternal(stub as any);
  // Same identity, just a typed view.
  assertStrictEquals(widened, stub);
});
