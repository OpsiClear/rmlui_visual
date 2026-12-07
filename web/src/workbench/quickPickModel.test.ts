import { assertEquals } from "https://deno.land/std@0.224.0/assert/mod.ts";
import {
  filterQuickPickItems,
  initialQuickPickSelection,
  moveQuickPickSelection,
} from "./quickPickModel.ts";
import type { QuickPickItem } from "./types.ts";

const items: QuickPickItem[] = [
  {
    id: "zoom",
    title: "Zoom Scene",
    category: "Camera",
    keywords: "orbit",
    detail: "Perspective",
    enabled: false,
  },
  { id: "reset", title: "Reset Scene", category: "Camera", priority: 10 },
  { id: "scene", title: "Scene", category: "View" },
  { id: "tree", title: "Scene Tree", category: "View" },
  { id: "other", title: "Frame Scene", category: "Camera", priority: 10 },
];

Deno.test("Quick Pick ranks exact, prefix and substring matches with stable priority", () => {
  const matches = filterQuickPickItems("sCeNe", items, "Picker");
  assertEquals(matches.map(({ index }) => index), [2, 3, 1, 4, 0]);
  assertEquals(
    filterQuickPickItems("scene", items, "Menu").map(({ index }) => index),
    [0, 1, 2, 3, 4],
  );
});

Deno.test("Quick Pick filters combined terms and highlights title and category", () => {
  const result = filterQuickPickItems(
    "  ZOOM\tCAM orbit perspective ",
    items,
    "Picker",
  );
  assertEquals(result, [{
    item: items[0],
    index: 0,
    titleMatches: [{ start: 0, end: 4 }],
    categoryMatches: [{ start: 0, end: 3 }],
  }]);
  assertEquals(filterQuickPickItems("scene nosuchword", items, "Picker"), []);
});

Deno.test("Quick Pick Search recognizes fuzzy matches and preserves original grapheme boundaries", () => {
  assertEquals(filterQuickPickItems("zms", items, "Picker"), []);
  const [result] = filterQuickPickItems("zms", items, "Search");
  assertEquals(result.index, 0);
  assertEquals(result.titleMatches, [
    { start: 0, end: 1 },
    { start: 3, end: 4 },
    { start: 5, end: 6 },
  ]);
  const [unicode] = filterQuickPickItems("é ss", [{
    id: "unicode",
    title: "🙂 e\u0301 ß",
  }], "Picker");
  assertEquals(unicode.titleMatches, [{ start: 3, end: 5 }, {
    start: 6,
    end: 7,
  }]);
});

Deno.test("Quick Pick selection uses original item indices and wraps past disabled items", () => {
  const results = filterQuickPickItems("camera", items, "Picker");
  assertEquals(initialQuickPickSelection(results), 1);
  assertEquals(moveQuickPickSelection(null, 1, results), 1);
  assertEquals(moveQuickPickSelection(1, 1, results), 4);
  assertEquals(moveQuickPickSelection(4, 1, results), 1);
  assertEquals(moveQuickPickSelection(1, -1, results), 4);
  const disabled = filterQuickPickItems("zoom", items, "Picker");
  assertEquals(initialQuickPickSelection(disabled), null);
  assertEquals(moveQuickPickSelection(0, 1, disabled), null);
  assertEquals(moveQuickPickSelection(null, -1, []), null);
});
