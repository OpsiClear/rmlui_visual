import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";
import {
  buildGuiButtonClickInvoke,
  decodeGuiHistogram,
  decodeGuiScatter,
  decodePlotSeries,
  filterGuiRootIds,
  indexGuiNodes,
  parseDropdownOptions,
  parseGuiChannels,
  projectGuiFilePicker,
  projectGuiRange,
  projectGuiScatter,
  rgbaFromImageBlob,
} from "./documentGuiModel.ts";

Deno.test("range projection clamps endpoints and gamma and normalizes typed histogram bins", () => {
  assertEquals(
    projectGuiRange({
      range: { $type: "vec3", value: [-4, 9, -1] },
      bounds_min: -2,
      bounds_max: 4,
      step: 0.25,
    }),
    { lower: -2, upper: 4, step: 0.25, range: [-2, 4, 1e-6] },
  );
  assertEquals(projectGuiRange({ bounds_min: 5, bounds_max: 4 }).range, [
    0,
    1,
    1,
  ]);
  assertEquals(decodeGuiHistogram(new Float32Array([NaN, -1, 2, 4])), [
    0,
    0,
    0.5,
    1,
  ]);
  for (
    const kind of [
      Float64Array,
      Uint32Array,
      Int32Array,
      Uint16Array,
      Uint8Array,
    ]
  ) {
    assertEquals(decodeGuiHistogram(new kind([0, 2, 4])), [0, 0.5, 1]);
  }
});

Deno.test("scatter pairs finite coordinates and keeps point IDs aligned with the source", () => {
  const { ids, selectedIds, height, xLabel, yLabel } = projectGuiScatter({
    point_ids: "first,\r\nthird",
    selected_ids: "first\n2",
    height: 10,
    x_label: "X",
  });
  assertEquals({ ids, selectedIds, height, xLabel, yLabel }, {
    ids: ["first", "", "third"],
    selectedIds: ["first", "2"],
    height: 80,
    xLabel: "X",
    yLabel: "",
  });
  assertEquals(
    decodeGuiScatter([0, NaN, 2, 3], [4, 5, 6], [3, 8, Infinity], ids),
    [
      { id: "first", x: 0, y: 4, color: 3 },
      { id: "third", x: 2, y: 6, color: undefined },
    ],
  );
  assertEquals(decodeGuiScatter([1, 2], [3], [], [])[0].id, "0");
  assertEquals(decodeGuiScatter([1], [], [], []), []);
});

Deno.test("channel settings decode escapes, clamp values and reject malformed lists", () => {
  const channels = parseGuiChannels(
    '[{"id":"a","name":"Line \\u03b1","min":2,"gamma":-1,"opacity":2}]',
  );
  assertEquals(channels, [
    {
      id: "a",
      name: "Line α",
      visible: true,
      color: "",
      min: 2,
      max: 2,
      gamma: 1e-6,
      opacity: 1,
    },
  ]);
  assertEquals(parseGuiChannels(JSON.stringify(channels)), channels);
  assertEquals(parseGuiChannels('[{"id":"a","min":1e309}]'), null);
  assertEquals(parseGuiChannels('[{"id":"a"},{"id":"a"}]'), null);
  assertEquals(parseGuiChannels('[{"id":"a"},]'), null);
});

Deno.test("file picker projects editable paths and supported host modes", () => {
  assertEquals(
    projectGuiFilePicker("output", {
      mode: "save_file",
      path: "output.bin",
      filters: "Binary",
      placeholder: "Output path",
    }),
    {
      request: {
        id: "output",
        mode: "save_file",
        path: "output.bin",
        filters: "Binary",
      },
      placeholder: "Output path",
    },
  );
  assertEquals(
    projectGuiFilePicker("input", { mode: "missing" }).request.mode,
    "open_file",
  );
});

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

  assertEquals(filterGuiRootIds(indexed2), ["folder-1", "btn-1"]);
  assertEquals(filterGuiRootIds(indexed2, "folder-1"), ["folder-1"]);
  assertEquals(filterGuiRootIds(indexed2, "slider-1"), ["slider-1"]);
  assertEquals(filterGuiRootIds(indexed2, "missing"), []);
});
