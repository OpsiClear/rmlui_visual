import {
  assert,
  assertEquals,
  assertFalse,
  assertStrictEquals,
  assertThrows,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
import { type CollectionFacet, createCollectionFacets } from "./collectionFacets.ts";

function facet(label: string, keys: string[]): CollectionFacet {
  return {
    id: label.toLowerCase(), label,
    key: (index) => keys[index], display: (index) => keys[index],
  };
}

function collection() {
  const facets = createCollectionFacets();
  facets.reset(7, [
    facet("Side", ["left", "right", "left", "right", "left", "right", "left"]),
    facet("Kind", ["A", "B", "B", "A", "A", "C", "B"]),
    facet("Color", ["red", "blue", "red", "blue", "green", "red", "blue"]),
  ]);
  return facets;
}

Deno.test("facets preserve absolute positions and order groups by the first matching row", () => {
  const facets = collection();
  assertEquals(facets.groups(), [
    { id: "side:left", label: "left", indices: [0, 2, 4, 6] },
    { id: "side:right", label: "right", indices: [1, 3, 5] },
  ]);
  assert(facets.apply("facet:filter:kind:B"));
  const groups = facets.groups();
  assertEquals(groups, [
    { id: "side:right", label: "right", indices: [1] },
    { id: "side:left", label: "left", indices: [2, 6] },
  ]);
  assert(facets.apply("facet:group:side"));
  assertFalse(facets.apply("facet:filter:color:green"));
  assertStrictEquals(facets.groups(), groups);
  assert(facets.apply("facet:group:color"));
  assertEquals(facets.groups(), [
    { id: "color:blue", label: "blue", indices: [1, 6] },
    { id: "color:red", label: "red", indices: [2] },
  ]);
  assert(facets.apply("facet:clear"));
  assertEquals(facets.groups().map(({ indices }) => indices), [[0, 2, 5], [1, 3, 6], [4]]);
  assertEquals(facets.choices().filter((item) => item.checked).map((item) => item.title), ["Group by Color"]);
  assertEquals(facets.control().badge, undefined);
  assertFalse(facets.apply("facet:clear"));
});

Deno.test("facet counts exclude only their own axis and stale refinements cannot empty the result", () => {
  const facets = collection();
  const options = () => facets.choices().filter((item) => item.category)
    .map(({ id, detail, checked }) => [id, detail, checked]);
  assert(facets.apply("facet:filter:kind:B"));
  assert(facets.apply("facet:filter:side:left"));
  assertEquals(options(), [
    ["facet:filter:side:left", "2 matches", true],
    ["facet:filter:side:right", "1 match", false],
    ["facet:filter:kind:A", "2 matches", false],
    ["facet:filter:kind:B", "2 matches", true],
    ["facet:filter:color:red", "1 match", false],
    ["facet:filter:color:blue", "1 match", false],
  ]);
  assertFalse(facets.apply("facet:filter:kind:C"));
  assert(facets.apply("facet:filter:color:red"));
  assertEquals(facets.control().badge, "1/7");
  assertEquals(facets.control().detail, "left · B · red");
  assertEquals(facets.groups()[0].indices, [2]);
  assertEquals(options(), [
    ["facet:filter:side:left", "1 match", true],
    ["facet:filter:kind:A", "1 match", false],
    ["facet:filter:kind:B", "1 match", true],
    ["facet:filter:color:red", "1 match", true],
    ["facet:filter:color:blue", "1 match", false],
  ]);
  assert(facets.apply("facet:filter:color:blue"));
  assertEquals(facets.groups()[0].indices, [6]);
  assert(facets.apply("facet:filter:color:blue"));
  assertEquals(facets.groups()[0].indices, [2, 6]);
  facets.clear();
  assert(facets.apply("facet:filter:color:green"));
  assertFalse(facets.apply("facet:filter:side:left"));
  assertEquals(options(), [
    ["facet:filter:color:red", "3 matches", false],
    ["facet:filter:color:blue", "3 matches", false],
    ["facet:filter:color:green", "1 match", true],
  ]);
});

Deno.test("empty and delimited keys remain distinct despite identical captions", () => {
  const facets = createCollectionFacets();
  const code = facet("Code", ["", "x:y", "", "x:y"]);
  code.display = (index) => index < 2 ? "Same" : "Later";
  facets.reset(4, [code, facet("Other", ["x:y", "x:y", "", ""])]);
  assertEquals(facets.groups(), [
    { id: "code:", label: "Same", indices: [0, 2] },
    { id: "code:x:y", label: "Same", indices: [1, 3] },
  ]);
  const choices = facets.choices().filter((item) => item.title === "Same");
  assertEquals(choices.map(({ id }) => id), ["facet:filter:code:", "facet:filter:code:x:y"]);
  assert(facets.apply(choices[0].id));
  assertEquals(facets.groups()[0].indices, [0, 2]);
  assert(facets.apply(choices[1].id));
  assert(facets.apply("facet:filter:other:"));
  assertEquals(facets.groups()[0].indices, [3]);
});

Deno.test("reset discards the old grouping, checked values and stale choices", () => {
  const facets = collection();
  assert(facets.apply("facet:group:kind"));
  assert(facets.apply("facet:filter:kind:B"));
  facets.reset(2, [facet("Side", ["east", "west"]), facet("Kind", ["D", "E"])]);
  assertFalse(facets.apply("facet:filter:kind:B"));
  assertFalse(facets.apply("facet:group:color"));
  assertFalse(facets.apply("facet:control"));
  assertEquals(facets.control().detail, undefined);
  assertEquals(facets.groups().map(({ id }) => id), ["side:east", "side:west"]);
  facets.reset(0, []);
  assertEquals(facets.groups(), []);
  assertEquals(facets.choices(), []);
  const axis = facet("Side", ["east"]);
  assertThrows(() => facets.reset(1, []));
  assertThrows(() => facets.reset(1, [axis, axis]));
  assertThrows(() => facets.reset(1, [{ ...axis, id: "side:east" }]));
});
