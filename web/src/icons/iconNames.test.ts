import {
  assert,
  assertEquals,
} from "https://deno.land/std@0.224.0/assert/mod.ts";
import {
  accessibleIconName,
  iconCodepoint,
  iconGlyph,
  parseIconLabel,
  stripIcons,
} from "./iconNames.ts";
import {
  MATERIAL_SYMBOL_CODEPOINTS,
  MATERIAL_SYMBOL_FONT_FAMILY,
} from "./materialSymbols.generated.ts";

Deno.test("known host and timeline icon names", () => {
  assertEquals(iconCodepoint("search"), 0xef7a);
  assertEquals(iconCodepoint("close"), 0xe5cd);
  for (
    const name of [
      "minimize",
      "3d_rotation",
      "fit_screen",
      "restart_alt",
      "save",
      "note_add",
      "link",
      "content_copy",
      "content_paste",
      "download",
      "upload",
      "arrow_back",
      "arrow_forward",
      "select_all",
      "deselect",
      "arrow_selector_tool",
      "rectangle",
      "circle",
      "pentagon",
      "polyline",
      "scatter_plot",
      "shape_line",
      "donut_large",
      "image",
      "format_shapes",
      "check_circle",
      "biotech",
      "diamond",
      "skip_previous",
      "skip_next",
      "repeat",
      "radio_button_unchecked",
      "school",
    ]
  ) {
    assert(iconCodepoint(name) !== undefined, `${name} is in the subset`);
    assertEquals(iconGlyph(name), String.fromCodePoint(iconCodepoint(name)!));
  }
  assertEquals(stripIcons("$(repeat) Loop"), "Loop");
});

Deno.test("unknown, empty and prototype-key names", () => {
  for (
    const name of ["not_an_icon", "", "toString", "__proto__", "constructor"]
  ) {
    assertEquals(iconCodepoint(name), undefined);
    assertEquals(iconGlyph(name), undefined);
  }
});

Deno.test("strip icons preserves native spacing behavior", () => {
  for (
    const [input, expected] of [
      ["$(check) Ready", "Ready"],
      ["Ready $(check)", "Ready"],
      ["Save $(check) now", "Save now"],
      ["a$(check)b", "ab"],
      ["$(nope) Ready", "$(nope) Ready"],
      ["Plain", "Plain"],
      ["", ""],
      ["$(search)", ""],
      ["  Plain\t", "  Plain\t"],
      ["\t$(check)\t Ready\t", "Ready"],
      ["a\t$(check)\tb", "a b"],
      ["a $(check)$(close) b", "a b"],
      ["a$(check) \t$(close)b", "a b"],
      ["\n$(check)\n", "\n\n"],
    ]
  ) {
    assertEquals(stripIcons(input), expected, input);
  }
});

Deno.test("escaped tokens stay literal and adjacent literals merge", () => {
  assertEquals(parseIconLabel("\\$(check) x $(check)"), [
    { text: "$(check) x ", icon: "" },
    { text: "", icon: "check" },
  ]);
  assertEquals(stripIcons("\\$(check) Ready"), "$(check) Ready");
  assertEquals(stripIcons("\\$(check) $(check) Ready"), "$(check) Ready");
  assertEquals(parseIconLabel(""), []);
  assertEquals(parseIconLabel("$(check)$(close)"), [
    { text: "", icon: "check" },
    { text: "", icon: "close" },
  ]);
  const literal = "$(nope) $() $(Check) $(check!) $(check $(toString)";
  assertEquals(parseIconLabel(literal), [{ text: literal, icon: "" }]);
});

Deno.test("icon-only accessible names use a stripped fallback", () => {
  assertEquals(
    accessibleIconName("$(check)", "Notifications $(check)"),
    "Notifications",
  );
  assertEquals(accessibleIconName("$(check) Ready", "ignored"), "Ready");
  assertEquals(accessibleIconName("$(check)", ""), "");
  assertEquals(accessibleIconName("$(check)"), "");
  assertEquals(accessibleIconName("\\$(check) Ready"), "$(check) Ready");
});

Deno.test("generated map has exact key and codepoint parity with native source", async () => {
  const source = await Deno.readTextFile(
    new URL(
      "../../../third_party/material-symbols/codepoints.txt",
      import.meta.url,
    ),
  );
  const entries = source.trim().split(/\r?\n/).map((line) => {
    const [name, code] = line.trim().split(/\s+/);
    return [name, Number.parseInt(code, 16)] as const;
  });
  assertEquals(Object.keys(MATERIAL_SYMBOL_CODEPOINTS).length, entries.length);
  assertEquals(MATERIAL_SYMBOL_CODEPOINTS, Object.fromEntries(entries));
});

Deno.test("web font has bytes and declares the shared family and plain face", async () => {
  const font = await Deno.readFile(
    new URL(
      "../../public/fonts/MaterialSymbolsOutlined-subset.woff2",
      import.meta.url,
    ),
  );
  assert(font.length > 0);
  assertEquals(new TextDecoder().decode(font.slice(0, 4)), "wOF2");
  assertEquals(MATERIAL_SYMBOL_FONT_FAMILY, "Material Symbols Outlined Subset");
  const css = await Deno.readTextFile(
    new URL("./workbenchIcon.css", import.meta.url),
  );
  assert(css.includes(`font-family: "${MATERIAL_SYMBOL_FONT_FAMILY}"`));
  assert(css.includes("font-style: normal;"));
  assert(css.includes("font-weight: 300;"));
});
