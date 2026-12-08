import {
  assertEquals,
  assertStrictEquals,
} from "https://deno.land/std@0.224.0/assert/mod.ts";

import {
  colorHexFromValue,
  formatInterpolationLabel,
  interpolationOptionsForSpec,
  parseColorHexValue,
  parseDraftKeyframeValue,
  valueDraftFromKeyframeValue,
  valueEditorFieldLabels,
  valueEditorInputWidth,
} from "./timelineValueEditor.ts";

Deno.test("valueDraftFromKeyframeValue formats scalar and tuple drafts", () => {
  assertEquals(valueDraftFromKeyframeValue("float", 1.25), ["1.25"]);
  assertEquals(valueDraftFromKeyframeValue("bool", true), ["true"]);
  assertEquals(valueDraftFromKeyframeValue("vec3", [1, 2.5, 3]), [
    "1",
    "2.5",
    "3",
  ]);
  assertEquals(valueDraftFromKeyframeValue("quat", [1, 0, 0, 0]), [
    "1",
    "0",
    "0",
    "0",
  ]);
});

Deno.test("parseDraftKeyframeValue parses authored float, bool, vec3, and quat values", () => {
  assertStrictEquals(parseDraftKeyframeValue("float", ["2.75"]), 2.75);
  assertStrictEquals(parseDraftKeyframeValue("bool", [" true "]), true);
  assertEquals(parseDraftKeyframeValue("vec3", ["1", "2", "3"]), [1, 2, 3]);
  assertEquals(parseDraftKeyframeValue("quat", ["1", "0", "0.5", "0"]), [
    1,
    0,
    0.5,
    0,
  ]);
});

Deno.test("parseDraftKeyframeValue clamps color channels into rgb byte range", () => {
  assertEquals(parseDraftKeyframeValue("color", ["-2", "127.6", "999"]), [
    0,
    128,
    255,
  ]);
});

Deno.test("parseDraftKeyframeValue rejects invalid authored values", () => {
  assertStrictEquals(parseDraftKeyframeValue("float", ["abc"]), null);
  assertStrictEquals(parseDraftKeyframeValue("bool", ["maybe"]), null);
  assertStrictEquals(parseDraftKeyframeValue("vec3", ["1", "", "3"]), null);
  assertStrictEquals(
    parseDraftKeyframeValue("quat", ["1", "0", "bad", "0"]),
    null,
  );
  assertStrictEquals(parseDraftKeyframeValue("color", ["12", "x", "56"]), null);
});

Deno.test("colorHex helpers round-trip rgb values", () => {
  assertEquals(colorHexFromValue([12, 34, 56]), "#0c2238");
  assertEquals(parseColorHexValue("#0c2238"), [12, 34, 56]);
  assertEquals(parseColorHexValue("0C2238"), [12, 34, 56]);
  assertStrictEquals(parseColorHexValue("#xyzxyz"), null);
});

Deno.test("value editor metadata stays compact and type-specific", () => {
  assertEquals(valueEditorFieldLabels(["x", "y", "z"]), ["x", "y", "z"]);
  assertEquals(valueEditorFieldLabels(["w", "x", "y", "z"]), [
    "w",
    "x",
    "y",
    "z",
  ]);
  assertEquals(valueEditorFieldLabels(["r", "g", "b"]), ["r", "g", "b"]);
  assertEquals(valueEditorFieldLabels(null), []);
  assertStrictEquals(valueEditorInputWidth("number"), "4.8rem");
  assertStrictEquals(valueEditorInputWidth("quat"), "2.5rem");
  assertStrictEquals(valueEditorInputWidth("color"), "2.9rem");
});

Deno.test("interpolation helpers expose registry-provided options", () => {
  assertEquals(
    interpolationOptionsForSpec({
      allowed_interpolations: ["step", "linear", "cubic"],
    }),
    [
      "step",
      "linear",
      "cubic",
    ],
  );
  assertEquals(
    interpolationOptionsForSpec({
      allowed_interpolations: ["step", "linear", "slerp"],
    }),
    [
      "step",
      "linear",
      "slerp",
    ],
  );
  assertEquals(
    interpolationOptionsForSpec({
      allowed_interpolations: ["step"],
    }),
    ["step"],
  );
  assertEquals(interpolationOptionsForSpec(null), []);
  assertStrictEquals(formatInterpolationLabel("step"), "Step");
  assertStrictEquals(formatInterpolationLabel("linear"), "Linear");
  assertStrictEquals(formatInterpolationLabel("slerp"), "Slerp");
  assertStrictEquals(formatInterpolationLabel("cubic"), "Cubic");
});
