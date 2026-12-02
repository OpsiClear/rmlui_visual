import {
  assertEquals,
  assertNotEquals,
} from "https://deno.land/std@0.224.0/assert/mod.ts";

import {
  buildPlotlyLayout,
  getUplotOptionsKey,
  parsePlotlyPayload,
} from "./plottingUtils.ts";

Deno.test("parsePlotlyPayload handles empty, invalid, and valid payloads", () => {
  const errors: unknown[] = [];

  assertEquals(parsePlotlyPayload("", (error) => errors.push(error)), null);
  assertEquals(parsePlotlyPayload("{", (error) => errors.push(error)), null);
  assertEquals(errors.length, 1);

  assertEquals(
    parsePlotlyPayload(
      JSON.stringify({
        data: [{ x: [1, 2], y: [3, 4] }],
        layout: { title: "Example" },
        config: { displayModeBar: false },
      }),
      (error) => errors.push(error),
    ),
    {
      data: [{ x: [1, 2], y: [3, 4] }],
      layout: { title: "Example" },
      config: { displayModeBar: false },
    },
  );
  assertEquals(errors.length, 1);
});

Deno.test("buildPlotlyLayout preserves layout fields and injects responsive sizing", () => {
  assertEquals(
    buildPlotlyLayout({ title: "Plot", height: 1 }, 320, 0.5),
    {
      title: "Plot",
      height: 160,
      uirevision: "true",
      width: 320,
    },
  );
});

Deno.test("getUplotOptionsKey ignores size-only changes but tracks semantic changes", () => {
  const baseOptions = {
    width: 320,
    height: 160,
    title: "Plot",
    axes: [{ label: "x" }],
  };

  assertEquals(
    getUplotOptionsKey(baseOptions),
    getUplotOptionsKey({ ...baseOptions, width: 640, height: 320 }),
  );
  assertNotEquals(
    getUplotOptionsKey(baseOptions),
    getUplotOptionsKey({ ...baseOptions, title: "Updated plot" }),
  );
});
