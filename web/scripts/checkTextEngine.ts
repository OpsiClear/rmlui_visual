import { instantiateTextEngine } from "../src/workbench/typography/engine.ts";

interface Font {
  path: string;
  weight: number;
  id: number;
}

interface Nominal {
  px: number;
  weight: number;
  codepoint: number;
  glyph: number[];
}

interface Paint {
  box: [number, number, number, number];
  background: number;
  ink: number;
  rgba: string;
}

interface Layout {
  px: number;
  weight: number;
  text: string;
  limit: number;
  mode: number;
  spacing: number;
  metrics: number[];
  line: number[];
  glyphs: { glyph: number[]; bounds: number[]; alpha: string }[];
  paints: Paint[];
}

const root = new URL("../../", import.meta.url);
const native = Deno.args[0];
if (!native) throw new Error("Pass the path to text_engine_test");
const capture = await new Deno.Command(native, {
  cwd: root,
  args: ["--capture"],
  stderr: "inherit",
}).output();
if (!capture.success) throw new Error(`Native test exited ${capture.code}`);
const records = new TextDecoder().decode(capture.stdout).trimEnd().split("\n");
const fonts: Font[] = JSON.parse(records[0]);
const wasm = await instantiateTextEngine(
  await Deno.readFile(
    new URL("web/src/workbench/typography/text_engine.wasm", root),
  ),
);
const engine = wasm.rv_text_create();
if (!engine) throw new Error("WASM engine creation failed");

const glyphFields = ["face", "id", "cluster", "x", "y", "advance"];
const metrics = [
  "ascent", "descent", "height", "x_height", "underline", "thickness",
];
const lineFields = ["width", "count", "consumed"];
const bounds = ["left", "top", "width", "height"];
const utf8 = new TextEncoder();
let context = "initialization";
let layouts = 0, glyphs = 0, pixels = 0;

function equal(field: string, actual: number, expected: number) {
  if (actual !== expected) {
    throw new Error(`${context}: ${field} WASM=${actual} native=${expected}`);
  }
}

function alloc(size: number) {
  const ptr = wasm.malloc(size);
  if (!ptr) throw new Error(`${context}: allocation failed (${size} bytes)`);
  return ptr;
}

// A call can grow linear memory. Only byte offsets, never views, survive calls.
function words(ptr: number, names: string[], expected: number[]) {
  if (!ptr) throw new Error(`${context}: missing ${names.join(", ")}`);
  equal("field count", names.length, expected.length);
  const values = new Int32Array(wasm.memory.buffer, ptr, names.length);
  for (let i = 0; i < names.length; ++i) equal(names[i], values[i], expected[i]);
}

function pointerAfter(ptr: number, fields: string[]) {
  return new DataView(wasm.memory.buffer).getUint32(
    ptr + fields.length * 4,
    true,
  );
}

function comparePixels(
  ptr: number,
  width: number,
  height: number,
  channels: 1 | 4,
  expected: string,
) {
  const length = width * height * channels;
  equal("hex length", length * 2, expected.length);
  if (length && !ptr) throw new Error(`${context}: null bitmap`);
  const data = new Uint8Array(wasm.memory.buffer, ptr, length);
  const digits = "0123456789abcdef";
  for (let i = 0; i < length; ++i) {
    const byte = data[i];
    if (
      digits[byte >> 4] !== expected[2 * i] ||
      digits[byte & 15] !== expected[2 * i + 1]
    ) {
      const p = Math.floor(i / channels);
      const channel = channels === 1 ? "alpha" : "RGBA"[i % 4];
      equal(
        `${channel} at (${p % width}, ${Math.floor(p / width)})`,
        byte,
        parseInt(expected.slice(2 * i, 2 * i + 2), 16),
      );
    }
  }
  pixels += width * height;
}

function paint(line: number, px: number, sample: Paint) {
  const [width, height, x, baseline] = sample.box;
  const size = width * height * 4;
  const guard = 64;
  const block = alloc(size + 2 * guard);
  const ptr = block + guard;
  try {
    new Uint8Array(wasm.memory.buffer, block, guard).fill(0x95);
    new Uint8Array(wasm.memory.buffer, ptr + size, guard).fill(0x95);
    const dst = new DataView(wasm.memory.buffer, ptr, size);
    for (let i = 0; i < size; i += 4) dst.setUint32(i, sample.background);
    equal(
      "paint",
      wasm.rv_text_paint(
        engine, line, px, ptr, width, height, x, baseline, sample.ink,
      ),
      1,
    );
    comparePixels(ptr, width, height, 4, sample.rgba);
    const data = new Uint8Array(wasm.memory.buffer, block, size + 2 * guard);
    for (let i = 0; i < guard; ++i) {
      equal("before destination", data[i], 0x95);
      equal("after destination", data[guard + size + i], 0x95);
    }
  } finally {
    wasm.free(block);
  }
}

function replay(row: Layout) {
  const { weight, px, text, limit, mode, spacing } = row;
  const label = `${weight}/${px}px ${JSON.stringify(text)} ` +
    `mode=${mode} max=${limit} spacing=${spacing}`;
  context = label;
  words(wasm.rv_text_size(engine, 0, weight, px), metrics, row.metrics);
  const bytes = utf8.encode(text);
  const ptr = alloc(bytes.length || 1);
  try {
    new Uint8Array(wasm.memory.buffer, ptr, bytes.length).set(bytes);
    const line = wasm.rv_text_layout(
      engine, 0, weight, px, ptr, bytes.length, limit, mode, spacing,
    );
    words(line, lineFields, row.line);
    const first = pointerAfter(line, lineFields);
    equal("glyph count", row.glyphs.length, row.line[1]);
    for (const [index, glyph] of row.glyphs.entries()) {
      context = `${label} glyph ${index}`;
      words(first + index * glyphFields.length * 4, glyphFields, glyph.glyph);
      const [face, id] = glyph.glyph;
      const bitmap = wasm.rv_text_raster(engine, face, id, px);
      words(bitmap, bounds, glyph.bounds);
      comparePixels(
        pointerAfter(bitmap, bounds),
        glyph.bounds[2],
        glyph.bounds[3],
        1,
        glyph.alpha,
      );
      ++glyphs;
    }
    for (const sample of row.paints) {
      context = `${label} box=${sample.box} ink=${sample.ink.toString(16)}`;
      paint(line, px, sample);
    }
    ++layouts;
  } finally {
    wasm.free(ptr);
  }
}

function invalidInputs(ptr: number) {
  new Uint8Array(wasm.memory.buffer, ptr, 4).set([0xff, 0, 0xff, 0]);
  equal("invalid font", wasm.rv_text_face(engine, ptr, 4, 400, 0), 0);
  equal("invalid face", wasm.rv_text_size(engine, 999, 400, 13), 0);
  equal("invalid size", wasm.rv_text_size(engine, 0, 400, 0), 0);
  equal("invalid raster", wasm.rv_text_raster(engine, 999, 1, 13), 0);
  new Uint8Array(wasm.memory.buffer, ptr, 1)[0] = 84;
  const shape = (length: number, mode: number) =>
    wasm.rv_text_layout(engine, 0, 400, 13, ptr, length, 0, mode, 0);
  equal("invalid length", shape(-1, 0), 0);
  equal("invalid mode", shape(1, 4), 0);
  new Uint8Array(wasm.memory.buffer, ptr, 2).set([0xff, 84]);
  const broken = shape(2, 0);
  if (!broken) throw new Error("Invalid UTF-8 was not repaired");
  const header = new Int32Array(wasm.memory.buffer, broken, 3);
  equal("invalid UTF-8 glyphs", header[1], 2);
  equal("invalid UTF-8 consumed", header[2], 2);
  const glyphs = pointerAfter(broken, lineFields);
  const data = new Int32Array(wasm.memory.buffer, glyphs, 2 * glyphFields.length);
  const replacement = data[1];
  equal("cluster after invalid UTF-8", data[glyphFields.length + 2], 1);
  new Uint8Array(wasm.memory.buffer, ptr, 4).set([0xef, 0xbf, 0xbd, 84]);
  const repaired = shape(4, 0);
  if (!repaired) throw new Error("Replacement glyph layout failed");
  const first = pointerAfter(repaired, lineFields);
  equal("U+FFFD", new Int32Array(wasm.memory.buffer, first, 2)[1], replacement);
  new Uint8Array(wasm.memory.buffer, ptr, 1)[0] = 84;
  const line = shape(1, 0);
  if (!line) throw new Error("WASM failed after rejecting invalid inputs");
  equal(
    "null target",
    wasm.rv_text_paint(engine, line, 13, 0, 3, 2, 0, 0, 0xffffffff),
    0,
  );
  equal(
    "invalid extent",
    wasm.rv_text_paint(engine, line, 13, ptr, 1, 0, 0, 0, 0xffffffff),
    0,
  );
}

const retained: number[] = [];
try {
  for (const font of fonts) {
    const bytes = await Deno.readFile(new URL(font.path, root));
    const ptr = alloc(bytes.length);
    retained.push(ptr);
    new Uint8Array(wasm.memory.buffer, ptr, bytes.length).set(bytes);
    equal(
      font.path,
      wasm.rv_text_face(engine, ptr, bytes.length, font.weight, 0),
      font.id,
    );
  }
  const out = alloc(glyphFields.length * 4);
  retained.push(out);
  invalidInputs(out);
  for (let i = 1; i < records.length; ++i) {
    const row: Nominal | Layout = JSON.parse(records[i]);
    if ("codepoint" in row) {
      context = `${row.weight}/${row.px}px U+${row.codepoint.toString(16)}`;
      equal(
        "nominal",
        wasm.rv_text_nominal(engine, 0, row.weight, row.px, row.codepoint, out),
        1,
      );
      words(out, glyphFields, row.glyph);
    } else {
      replay(row);
    }
  }
  if (!layouts || !glyphs || !pixels) throw new Error("Empty native capture");
  console.log(
    `Identical native/WASM: ${layouts} layouts, ${glyphs} glyphs, ${pixels} pixels`,
  );
} finally {
  wasm.rv_text_destroy(engine);
  for (const ptr of retained) wasm.free(ptr);
}
