import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";
import {
  buildGuiButtonClickInvoke,
  decodePlotSeries,
  indexGuiNodes,
  parseDropdownOptions,
  rgbaFromImageBlob,
} from "./documentGuiModel.ts";

Deno.test("parseDropdownOptions splits newline or comma delimited values", () => {
  assertEquals(parseDropdownOptions("alpha\nbeta\r\ngamma\n"), [
    "alpha",
    "beta",
    "gamma",
  ]);
  assertEquals(parseDropdownOptions(" fast , accurate , balanced "), [
    "fast",
    "accurate",
    "balanced",
  ]);
  assertEquals(parseDropdownOptions(""), []);
});

Deno.test("buildGuiButtonClickInvoke sends tagged int clicks + 1", () => {
  assertEquals(buildGuiButtonClickInvoke("btn-1", 4), {
    id: "scene.set_property",
    params: {
      object: "btn-1",
      property: "clicks",
      value: { $type: "int", value: 5 },
    },
  });
});

Deno.test("decodePlotSeries handles 1D [N], [S, N], and [N, S] series", () => {
  const oneD = decodePlotSeries([0, 1, 2], [10, 20, 30], [3], "loss");
  assertEquals(oneD.x, [0, 1, 2]);
  assertEquals(oneD.series, [{ label: "loss", values: [10, 20, 30] }]);

  const rowSeries = decodePlotSeries(
    [0, 1, 2],
    [1, 2, 3, 4, 5, 6],
    [2, 3],
    "train, val",
  );
  assertEquals(rowSeries.series, [
    { label: "train", values: [1, 2, 3] },
    { label: "val", values: [4, 5, 6] },
  ]);

  const colSeries = decodePlotSeries(
    [0, 1, 2],
    [1, 10, 2, 20, 3, 30],
    [3, 2],
    "a, b",
  );
  assertEquals(colSeries.series, [
    { label: "a", values: [1, 2, 3] },
    { label: "b", values: [10, 20, 30] },
  ]);
});

Deno.test("rgbaFromImageBlob unpacks RGB/RGBA uint8 tensors and ignores encoded bytes", () => {
  const rgb = rgbaFromImageBlob(
    new Uint8Array([10, 20, 30, 40, 50, 60]),
    "uint8",
    [1, 2, 3],
  );
  assertEquals(rgb?.width, 2);
  assertEquals(rgb?.height, 1);
  assertEquals(
    Array.from(rgb?.rgba ?? []),
    [10, 20, 30, 255, 40, 50, 60, 255],
  );

  const rgba = rgbaFromImageBlob(
    new Uint8Array([1, 2, 3, 128]),
    "uint8",
    [1, 1, 4],
  );
  assertEquals(Array.from(rgba?.rgba ?? []), [1, 2, 3, 128]);

  assertEquals(
    rgbaFromImageBlob(new Uint8Array([137, 80, 78, 71]), "bytes", [4]),
    null,
  );
});

Deno.test("indexGuiNodes preserves stable string IDs across refreshed trees", () => {
  const roots = [
    {
      id: "folder-1",
      value: 1,
      children: [{ id: "slider-1", value: 0.25, children: [] }],
    },
    { id: "btn-1", value: 0, children: [] },
  ];
  const indexed = indexGuiNodes(roots);
  assertEquals(indexed.rootIds, ["folder-1", "btn-1"]);
  assertEquals(indexed.byId.get("slider-1")?.value, 0.25);

  const refreshed = [
    {
      id: "folder-1",
      value: 1,
      children: [{ id: "slider-1", value: 0.75, children: [] }],
    },
    { id: "btn-1", value: 1, children: [] },
  ];
  const indexed2 = indexGuiNodes(refreshed);
  assertEquals(indexed2.rootIds, indexed.rootIds);
  assertEquals(indexed2.byId.get("slider-1")?.value, 0.75);
});
