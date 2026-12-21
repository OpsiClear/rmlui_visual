import { strict as assert } from "node:assert";
import { body, gap, inset, leading, outer_gap, title, touch_target } from "../../theme/generated/designScale.ts";
import {
  actor_height, card_size, folder_tab_height, group_size, lollipop_height, metric_width, projection,
} from "../../theme/generated/visualLayout.ts";
import { GraphNavigation, overview, project, unproject } from "./camera.ts";
import { GraphDetail } from "./detail.ts";
import { GraphGeometry, LinkPresentation } from "./geometry.ts";
import { backgroundGuide, drawGroup } from "./layers.ts";
import { drawNode } from "./nodes.ts";
import { Paint } from "./paint.ts";
import { graphPalette } from "./palette.ts";
import type { GraphEdge, GraphNode, GraphPoint } from "./types.ts";

const node = (id: string, x: number, y: number): GraphNode => ({
  id, label: id, x, y, width: 100, height: 40,
});
const edge = (source: string, target: string): GraphEdge => ({
  id: source + target, source, target,
});

function close(actual: GraphPoint, expected: GraphPoint) {
  assert.ok(Math.abs(actual.x - expected.x) < 1e-8);
  assert.ok(Math.abs(actual.y - expected.y) < 1e-8);
}

Deno.test("fit uses refitted group bounds, padded on both sides, without moving the source scene", () => {
  const nodes = [90, 130].map((y, i) => ({
    ...node(String(i), 80, y), width: 220, height: 50, groupId: "lane",
  }));
  const layout = new GraphGeometry({
    width: 1400, height: 1200, separateRows: true, nodes, edges: [edge("0", "1")],
    groups: [{ ...node("lane", 0, 0), shape: "lane", fitMembers: true }],
  });
  assert.equal(nodes[1].y, 130);
  const second = nodes[0].y + nodes[0].height + outer_gap;
  assert.equal(layout.nodes[1].y, second);
  const top = nodes[0].y - group_size(0, 0, false).height - inset;
  const bounds = {
    x: nodes[0].x - outer_gap, y: top, width: nodes[0].width + 2 * outer_gap,
    height: second + nodes[1].height + outer_gap - top,
  };
  assert.deepEqual(layout.bounds, bounds);
  const nav = new GraphNavigation(48);
  nav.resize(bounds.width + 96, bounds.height + 96, layout.bounds);
  assert.deepEqual(nav.view, { x: bounds.x + bounds.width / 2, y: bounds.y + bounds.height / 2, zoom: 1 });
  close(project(nav.view, nav.width, nav.height, layout.bounds), { x: 48, y: 48 });
  const anchor = layout.anchor("1")!;
  assert.equal(anchor.y, second);
  assert.equal(anchor.centerY, second + nodes[1].height / 2);
  assert.equal(layout.routes[0].points.at(-1)?.y, second);
});

Deno.test("zoom anchors the pointer, suspends auto-fit through detach, and fit resumes it", () => {
  const bounds = { x: -700, y: 90, width: 1200, height: 400 };
  const nav = new GraphNavigation();
  nav.resize(696, 556, bounds);
  assert.equal(nav.view.zoom, 0.5);
  const cursor = { x: 215, y: 76 };
  const point = unproject(nav.view, nav.width, nav.height, cursor);
  nav.zoomBy(1.12, cursor);
  close(project(nav.view, nav.width, nav.height, point), cursor);
  const manual = { ...nav.view };
  nav.resize(0, 0, bounds);
  nav.resize(1296, 800, bounds);
  assert.deepEqual(nav.view, manual);
  nav.fit(bounds, false);
  for (let i = 0; i < 64 && nav.target; ++i) nav.advance();
  assert.equal(nav.target, null);
  assert.deepEqual(nav.view, { x: -100, y: 290, zoom: 1 });
  nav.resize(0, 0, bounds);
  nav.resize(5000, 5000, bounds);
  assert.equal(nav.view.zoom, 1.35);
  nav.resize(120, 110, bounds);
  assert.equal(nav.view.zoom, 0.14);
  nav.flyTo(point);
  nav.advance();
  assert.ok(nav.view.zoom > 0.14);
  nav.panTo(400, 250);
  nav.advance();
  close(nav.view, { x: 400, y: 250 });
});

Deno.test("restoring fractional pan and zoom cancels a different scene's animated and deferred fits", () => {
  const nav = new GraphNavigation();
  const first = { x: -700, y: 90, width: 1200, height: 400 };
  const next = { x: 100, y: 50, width: 400, height: 300 };
  nav.resize(696, 556, first);
  nav.zoomBy(0.25);
  nav.panTo(-317.125, 42.875);
  const saved = { ...nav.view };

  nav.fit(next, false);
  nav.advance();
  assert.notDeepEqual(nav.view, saved);
  nav.restoreCamera(saved.x, saved.y, saved.zoom);
  nav.advance();
  assert.deepEqual(nav.view, saved);
  nav.resize(0, 0, next);
  nav.fit(next, true);
  nav.restoreCamera(saved.x, saved.y, saved.zoom);
  nav.resize(1024, 680, first);
  assert.deepEqual(nav.view, saved);
  close(project(nav.view, nav.width, nav.height, saved), { x: 512, y: 340 });

  nav.restoreCamera(Number.MAX_VALUE, 0, 1);
  nav.restoreCamera(0, NaN, 1);
  nav.restoreCamera(0, 0, Infinity);
  nav.restoreCamera(0, 0, 0);
  assert.deepEqual(nav.view, saved);
});

// Record canvas ink at deterministic half-em advances, independent of the host's fonts.
function record(zoom: number) {
  const runs: { text: string; x: number; y: number; size: number; width: number; clip?: number[] }[] = [];
  const rules: number[] = [];
  const spans: number[][] = [];
  const fills: string[] = [];
  const outlines: { top: number; bottom: number }[] = [];
  let outline: typeof outlines[number] | undefined, segments = 0;
  const alignments: CanvasTextAlign[] = [], fonts: string[] = [];
  const stack: { clip?: number[]; scale: number }[] = [];
  let clip: number[] | undefined, rect: number[], fromY: number | undefined, toY: number | undefined;
  const context = {
    font: "", fillStyle: "", globalAlpha: 1, scaleX: zoom, textAlign: "left" as CanvasTextAlign,
    save() { stack.push({ clip, scale: this.scaleX }); },
    restore() {
      const state = stack.pop()!;
      clip = state.clip;
      this.scaleX = state.scale;
    },
    scale(x: number) { this.scaleX *= x; },
    beginPath() { rect = []; fromY = toY = undefined; outline = undefined; segments = 0; },
    rect(x: number, _y: number, width: number) { rect.push(x, width); },
    roundRect(x: number, y: number, width: number, height: number) {
      rect.push(x, width);
      outline = { top: y, bottom: y + height };
    },
    arc(x: number, _y: number, radius: number) { rect.push(x - radius, 2 * radius); },
    ellipse(x: number, _y: number, rx: number) { rect.push(x - rx, 2 * rx); },
    moveTo(_x: number, y: number) { fromY = y; },
    lineTo(_x: number, y: number) { toY = y; ++segments; },
    closePath() { toY = fromY; },
    stroke() {
      if (outline) outlines.push(outline);
      if (fromY === undefined || toY === undefined) return;
      if (fromY !== toY) spans.push([fromY, toY]);
      else if (segments === 1) rules.push(fromY * zoom);
    },
    fill() { fills.push(this.fillStyle); },
    fillRect() { fills.push(this.fillStyle); },
    clip() { clip = rect; },
    measureText(text: string) {
      const size = parseFloat(this.font.split(" ")[1]);
      return { width: Array.from(text).length * size / 2, fontBoundingBoxAscent: size * 0.8, fontBoundingBoxDescent: size * 0.2 };
    },
    fillText(text: string, x: number, y: number, limit = Infinity) {
      const size = parseFloat(this.font.split(" ")[1]) * this.scaleX;
      const width = Math.min(limit, this.measureText(text).width) * this.scaleX;
      runs.push({ text, x, y: y - Math.round(size * 0.6) / 2, size, width, clip });
      alignments.push(this.textAlign);
      fonts.push(this.font);
    },
  };
  const palette = graphPalette({ getPropertyValue: () => "" } as unknown as CSSStyleDeclaration);
  const p = new Paint(context as unknown as CanvasRenderingContext2D, palette);
  p.begin(zoom, 2);
  return { p, runs, rules, spans, fills, outlines, alignments, fonts };
}

function draw(card: GraphNode, zoom: number, selected = false) {
  const ink = record(zoom);
  const scene = new GraphGeometry({ width: 600, height: 400, nodes: [card], edges: [] });
  drawNode(ink.p, card, new LinkPresentation(scene, { selectedId: selected ? card.id : null }, null), 0);
  return ink;
}

Deno.test("a larger box reveals its summary and fields before metadata at the same zoom", () => {
  const card: GraphNode = {
    ...node("Reader", 0, 75), width: 320, shape: "rounded", tag: "service",
    subtitle: "Connected", rows: ["Read", "Write", "Close"],
  };
  const original = structuredClone(card);
  const { title_height, line_height, section_gap } = projection(1);
  const name = title_height + gap, summary = name + section_gap + line_height;
  const lines = (height: number, subtitle = card.subtitle) =>
    draw({ ...card, height, subtitle }, 1).runs.map((r) => r.text);
  assert.deepEqual(lines(name), ["Reader"]);
  assert.deepEqual(lines(summary), ["Reader", "Connected"]);
  assert.deepEqual(lines(summary, ""), ["Reader", "Read"]);
  assert.deepEqual(lines(summary + line_height), ["Reader", "Connected", "Read"]);
  assert.deepEqual(lines(summary + 2 * line_height), ["Reader", "Connected", "Read", "Write"]);
  assert.deepEqual(lines(card_size(0, 0, 3, true, true, true).height),
    ["SERVICE", "Reader", "Connected", "Read", "Write", "Close"]);
  assert.deepEqual(draw({ ...card, width: 100 }, 0.25, true).runs, []);
  assert.deepEqual(draw({ ...card, height: 60 }, 0.14).runs, []);
  assert.deepEqual(card, original);
});

Deno.test("folded summaries have one outline and a common text inset, even when selected", () => {
  const rows = ["CPU", "GPU", "Auto", "Off"];
  const card: GraphNode = {
    ...node("CudaDispatchMode", 8, 12), shape: "state", stacked: true, tag: "Group · 4", rows,
    width: 240, height: card_size(0, 0, rows.length, true, false, true).height,
  };
  for (const zoom of [0.625, 1, 1.5, 2]) {
    const { runs, rules, outlines } = draw(card, zoom);
    assert.equal(outlines.length, 1);
    assert.ok(outlines[0].top >= card.y && outlines[0].bottom <= card.y + card.height);
    assert.deepEqual(draw(card, zoom, true).runs, runs);
    if (zoom >= 1) {
      assert.deepEqual(runs.map((r) => r.text), ["GROUP · 4", card.label, ...rows]);
      assert.ok(runs.every((r) => r.x === (card.x + inset) * zoom && r.size >= body));
      assert.equal(rules.length, 1);
      assert.ok(rules[0] > runs[1].y + runs[1].size / 2 && rules[0] < runs[2].y - runs[2].size / 2);
    }
  }
  const badge = draw({ ...card, badge: "OK" }, 1);
  assert.ok(badge.runs.some((r) => r.text === "OK" && r.y === badge.runs[1].y));
  assert.deepEqual(draw({ ...card, hint: "Inspect" }, 1).runs, draw(card, 1).runs);
  const roomy = { ...card, height: card.height + 2 * projection(1).line_height };
  const hinted = draw({ ...roomy, hint: "Inspect" }, 1);
  assert.deepEqual(hinted.runs.slice(0, -1), draw(roomy, 1).runs);
  assert.equal(hinted.runs.at(-1)?.text, "Inspect");
  assert.equal(hinted.runs.at(-1)?.x, hinted.runs[0].x);
});

Deno.test("package tabs keep the supplied count, shared title inset, hit area and top anchor", () => {
  const folder: GraphNode = {
    ...node("IO", 0, 120), shape: "folder", tag: "Group · 4", stacked: true,
    width: 120, height: folder_tab_height + card_size(0, 0, 0, false, false, true).height,
  };
  const source = node("input", 0, 0);
  const geometry = new GraphGeometry({
    width: 320, height: 240, nodes: [source, folder], edges: [edge(source.id, folder.id)],
  });
  const x = folder.x + folder.width / 2, y = folder.y + folder_tab_height / 2;
  assert.equal(geometry.pick({ x, y }, 1, [], null)?.id, folder.id);
  assert.equal(geometry.pick({ x: folder.width - 1, y }, 1, [], null), null);
  assert.equal(geometry.routes[0].points.at(-1)?.y, folder.y);
  const { runs, rules } = draw(folder, 1);
  assert.deepEqual(runs.map((r) => r.text).sort(), [folder.tag, folder.label]);
  assert.ok(runs.every((r) => r.x === folder.x + inset));
  assert.equal(runs.find((r) => r.text === folder.tag)!.y, y);
  assert.deepEqual(rules, [folder.y + folder_tab_height]);
});

Deno.test("Reader metrics retain their values, common edge, and vertical rhythm through zoom", () => {
  const rows = ["Processing\t4.8 ms", "I/O\t0.98 ms", "Overlap\t5.7 ms"];
  const size = card_size(6 * title / 2, metric_width(10 * body / 2, 6 * body / 2), rows.length, false, true, true);
  const card = { ...node("Reader", 0, 0), ...size, rows, subtitle: "Busy 5.8 ms" };
  const original = structuredClone(card);
  let previous: string[] = [];
  for (const zoom of [0.25, 0.5, 0.75, 1, 1.25, 1.5, 1.6, 2]) {
    const { p, runs, alignments, fonts } = draw(card, zoom);
    const labels = runs.map((r) => r.text);
    assert.ok(runs.every((r) => r.size >= body && r.y >= r.size / 2 && r.y + r.size / 2 <= card.height * zoom));
    assert.ok(fonts.every((f) => f.endsWith(p.palette.font)));
    if (zoom >= 1) {
      assert.deepEqual(labels, ["Reader", "Busy 5.8 ms", "Processing", "4.8 ms", "I/O", "0.98 ms", "Overlap", "5.7 ms"]);
      assert.deepEqual(alignments, ["left", "left", "left", "right", "left", "right", "left", "right"]);
      for (let i = 2; i < runs.length; i += 2) {
        const key = runs[i], value = runs[i + 1];
        assert.equal(key.y, value.y);
        assert.ok(key.x + key.width < value.x - value.width);
        assert.ok(Math.abs(value.x - (card.width - inset) * zoom) <= 0.25);
        assert.ok(key.y - runs[i - 1].y >= (key.size + runs[i - 1].size) / 2);
      }
      const bottom = runs.at(-1)!.y + projection(zoom).line_height * zoom / 2;
      assert.ok(Math.abs(card.height * zoom - bottom - inset * zoom) <= 0.25, "no empty footer");
    }
    const values = labels.filter((v) => v.endsWith(" ms"));
    assert.ok(previous.every((value) => values.includes(value)), "zooming in should not hide an admitted value");
    previous = values;
  }
  assert.deepEqual(card, original);
});

Deno.test("a complete name at a smaller role precedes a supplied variant and a shortened prefix", () => {
  const card: GraphNode = {
    ...node("decode_png", 0, 0), shape: "lifeline", width: 160, height: 120, compactTitle: "PNG",
    subtitle: "Busy 11.6 ms · 2 calls", compactSubtitle: "Busy 11.6 ms",
  };
  const original = structuredClone(card);
  const atFit = draw(card, 0.625).runs;
  assert.deepEqual(atFit.map((r) => [r.text, r.size]), [["decode_png", body], ["Busy 11.6 ms", body]]);
  const qualified = { ...card, label: "service::decode_png_with_alpha" };
  assert.deepEqual(draw(qualified, 0.625).runs.map((r) => r.text), ["PNG", "Busy 11.6 ms"]);
  assert.deepEqual(draw({ ...qualified, width: 140 }, 0.625).runs.map((r) => r.text), ["PNG"]);
  assert.deepEqual(draw(card, 1.5).runs.map((r) => r.text), [card.label, card.subtitle]);
  assert.deepEqual(card, original);
});

Deno.test("compact cards and lifelines yield their insets before losing short names", () => {
  for (const [label, width, shape] of [["slimcv", 80, "card"], ["src", 52, "card"], ["input", 68, "lifeline"]] as const) {
    const { runs } = draw({ ...node(label, 0, 0), width, height: 48, shape }, 0.625);
    assert.deepEqual(runs.map((r) => [r.text, r.size]), [[label, body]]);
    assert.ok(runs[0].x > 0 && runs[0].x + runs[0].width < width * 0.625);
  }
});

Deno.test("summary zoom recovers the name from the inset and keeps readable rows below a prefix", () => {
  const rows = ["cuda", "cpu", "vulkan", "automatic"];
  // Without an inline tag, the folder has one fewer interior line of space to reclaim.
  for (const [shape, zoom] of [["state", 0.72], ["folder", 0.75]] as const) {
    const card = {
      ...node("CudaDispatchMode", 0, 0), shape, width: 168,
      height: card_size(0, 0, rows.length, shape === "state", true, true).height +
        (shape === "folder" ? folder_tab_height : 0),
      tag: "Group · 4", badge: "OK", hint: "Inspect", subtitle: "9 internal links", rows,
    };
    const fit = draw(card, zoom).runs;
    assert.deepEqual(fit.map((r) => r.text), [card.label, card.subtitle, ...rows]);
    for (const run of fit) {
      assert.equal(run.x, fit[0].x);
      assert.ok(run.x > 0 && run.x + run.width < card.width * zoom);
      assert.ok(run.size >= body - Number.EPSILON * body, `${run.text} at ${run.size}px`);
    }
    const long = { ...card, label: "QualifiedName::CudaDispatchMode" };
    const summary = draw(long, zoom, true).runs;
    assert.ok(summary[0].text.startsWith("Qualified") && summary[0].text.endsWith("…"));
    assert.deepEqual(summary.slice(1).map((r) => r.text), [card.subtitle, ...rows]);
  }
});

Deno.test("a prefix identifies a narrow overview card before any support; detail keeps complete fields", () => {
  const card = {
    ...node("decode_png_with_alpha", 0, 0), width: 170, height: 140,
    subtitle: "Busy 5 ms", rows: ["I/O\t2 ms"], tag: "stage", badge: "3",
  };
  const overview = draw(card, 0.5);
  assert.deepEqual(overview.runs.map((r) => r.text), ["decode_pn…"]);
  assert.deepEqual(overview.rules, []);
  const detail = draw(card, 1);
  assert.deepEqual(detail.runs.map((r) => r.text), ["decode_png_with…", "Busy 5 ms", "I/O", "2 ms"]);
});

Deno.test("a missing metric never leaves a partial number, empty row, or orphaned rule", () => {
  const card = { ...node("File", 0, 0), height: 160, rows: ["Count\t12345678901234567890", "Processing\t7 ms"] };
  const hidden = draw(card, 1);
  assert.deepEqual(hidden.runs.map((r) => r.text), ["File"]);
  assert.deepEqual(hidden.rules, []);
  const later = draw({ ...card, rows: [...card.rows, "", "I/O\t7 ms"] }, 1);
  const only = draw({ ...card, rows: ["I/O\t7 ms"] }, 1);
  assert.deepEqual(later.runs.map((r) => r.text), ["File", "I/O", "7 ms"]);
  assert.deepEqual(later.runs, only.runs);
  assert.deepEqual(later.rules, only.rules);
});

Deno.test("silhouettes keep four measured graphemes or a whole short name, never metadata", () => {
  for (const shape of ["lifeline", "card"] as const) {
    const card = {
      ...node("decode_png_with_alpha", 0, 0), shape, height: 96, width: 172,
      subtitle: "Input", tag: "io", badge: "42", rows: ["Load"],
    };
    const { runs, rules } = draw(card, 0.25);
    assert.deepEqual(runs.map((r) => [r.text, r.size, r.width]), [["deco…", body, 5 * body / 2]]);
    assert.deepEqual(rules, []);
    assert.deepEqual(draw({ ...card, width: 168 }, 0.25).runs, []);
    assert.deepEqual(draw({ ...card, height: 84 }, 0.25).runs, []);
    assert.deepEqual(draw({ ...card, label: "IO", width: 100 }, 0.25).runs.map((r) => r.text), ["IO"]);
    const accented = { ...card, label: "abce\u0301xyz" };
    assert.deepEqual(draw(accented, 0.25).runs, []);
    assert.deepEqual(draw({ ...accented, width: 200 }, 0.25).runs.map((r) => r.text), ["abce\u0301…"]);
    const larger = draw(card, 0.4);
    assert.ok(larger.runs[0].text.startsWith("deco") && larger.runs[0].size >= body);
  }
});

Deno.test("tags and badges disappear before the full-size name is shortened", () => {
  for (const shape of ["lifeline", "folder", "frame"] as const) {
    const card = { ...node("decode_png_with_alpha", 0, 0), shape, height: 120, width: 120, tag: "io", badge: "2" };
    const { runs } = draw(card, 1.25);
    assert.equal(runs.length, 1);
    assert.equal(runs[0].size, projection(1.25).title);
    assert.ok(runs[0].text.startsWith("decode") && runs[0].text.endsWith("…"));
  }
});

Deno.test("lifelines and compartments never draw rules through a title or across a hidden body", () => {
  for (const shape of ["lifeline", "record", "compartments", "state", "profile"] as const) {
    const card = {
      ...node("decode_png", 0, 0), shape, width: 240, height: 56, tag: "stage",
      subtitle: "Input", rows: ["Load"], lowerRows: ["Transform"],
    };
    for (const zoom of [0.5, 0.65, 0.7]) {
      const { runs, rules } = draw(card, zoom);
      assert.deepEqual(runs.map((r) => r.text), ["decode_png"]);
      assert.deepEqual(rules, []);
    }
    const { runs, rules } = draw({ ...card, height: 160 }, 1);
    assert.ok(rules.length > 0);
    for (const y of rules) {
      for (const run of runs) assert.ok(Math.abs(run.y - y) > run.size / 2);
    }
  }
});

Deno.test("notation-specific tabs and symbols leave room for a compact name, not metadata", () => {
  for (const shape of [
    "timingBand", "figure", "oval", "folder", "component", "lollipop", "box3d", "document",
    "frame", "part", "person", "diamond", "hexagon", "pill", "rect",
  ] as const) {
    const reserved = shape === "figure" ? actor_height : shape === "lollipop" ? lollipop_height :
      shape === "folder" ? folder_tab_height : shape === "person" ? title + leading + inset : 0;
    const card = {
      ...node("Read", 0, 0), shape, width: 300, height: 80 + reserved, tag: "stage",
      subtitle: "Input", hint: "Inspect", rows: ["Load"], badge: "42",
    };
    const { runs } = draw(card, 0.5);
    assert.deepEqual(runs.map((r) => r.text), ["Read"], shape);
    assert.ok(runs[0].y >= runs[0].size / 2 && runs[0].y + runs[0].size / 2 <= card.height * 0.5, shape);
  }
});

Deno.test("a full compartment uses the last line for data and only rules visible sections", () => {
  const card: GraphNode = {
    ...node("File", 0, 0), shape: "compartments", width: 220, height: 74,
    rows: ["Name", "Size", "Permissions"], lowerRows: ["Open"],
  };
  const { runs, rules } = draw(card, 1);
  assert.deepEqual(runs.map((r) => r.text), ["File", "Name", "Size"]);
  assert.equal(rules.length, 1);
  const expanded = draw({ ...card, height: card_size(0, 0, 4, false, false, true, 3).height }, 1);
  assert.deepEqual(expanded.runs.map((r) => r.text), ["File", "Name", "Size", "Permissions", "Open"]);
  assert.equal(expanded.rules.length, 2);
  assert.ok(expanded.rules[1] > expanded.runs[3].y && expanded.rules[1] < expanded.runs[4].y);
});

Deno.test("short tinted cards keep a readable name; badges yield to names and selection wins over tint", () => {
  const card: GraphNode = {
    ...node("Layer Norm", 0, 0), width: 248, height: 36, tintSurface: true, color: "green",
    badge: "42", hint: "Inspect", subtitle: "Network", tag: "layer",
  };
  const { p, runs, fills } = draw(card, 0.68);
  assert.deepEqual(runs.map((r) => r.text), ["Layer Norm"]);
  assert.ok(runs[0].size >= body && fills.includes(p.palette.tint("green")));
  assert.ok(draw(card, 0.68, true).fills.includes(p.palette.selected));
  assert.deepEqual(draw(card, 1).runs.map((r) => r.text), ["Layer Norm", "42"]);
  assert.deepEqual(draw({ ...card, width: 120 }, 1).runs.map((r) => r.text), ["Layer Norm"]);
  assert.deepEqual(draw({ ...card, height: 72 }, 0.68).runs.map((r) => r.text), ["Layer Norm", "Network"]);
});

Deno.test("projected group titles precede counts, and short frame tabs still fit their label", () => {
  const group = { ...node("Encoder", 0, 0), width: 220, height: 180, count: 123, shape: "header" as const };
  const compact = record(0.55);
  drawGroup(compact.p, group);
  assert.deepEqual(compact.runs.map((r) => r.text), ["Encoder"]);
  const full = record(1);
  drawGroup(full.p, group);
  assert.deepEqual(full.runs.map((r) => r.text).sort(), ["123", "Encoder"]);
  const narrow = record(1);
  drawGroup(narrow.p, { ...group, width: 98 });
  assert.deepEqual(narrow.runs.map((r) => r.text), ["Encoder"]);
  const frame = record(1);
  drawGroup(frame.p, { ...group, shape: "frame" });
  assert.deepEqual(frame.runs.map((r) => r.text), ["Encoder"]);
  assert.ok(frame.runs[0].y - frame.runs[0].size / 2 >= 0);
});

Deno.test("a chart heading uses its reserved line at fit and interrupts only the grid inside the header", () => {
  const group = {
    ...node("Output throughput (frames/s)", 0, 24), width: 480, height: 260, count: 7,
    shape: "header" as const, headerHeight: 40,
  };
  const { p, runs, spans } = record(0.46);
  drawGroup(p, group);
  assert.deepEqual(runs.map((r) => [r.text, r.size]), [[group.label, body]]);
  backgroundGuide(p, { kind: "tick", x: 200, y: 0, x2: 200, y2: 180, width: 0, height: 0 }, 0.46, 0.5);
  assert.deepEqual(spans, [[0, group.y], [group.y + group.headerHeight, 180]]);
  const cramped = record(0.46);
  drawGroup(cramped.p, { ...group, headerHeight: 38 });
  assert.deepEqual(cramped.runs, []);
  const frame = record(0.62);
  drawGroup(frame.p, { ...group, shape: "frame" });
  assert.deepEqual(frame.runs.map((r) => r.text), [group.label]);
});

Deno.test("projected rows elide only whole graphemes without squeezing or drawing tiny fragments", () => {
  const { p, runs } = record(1.8);
  const lines = ["ABCDEA\u{10400}e\u0301W very long value", "a\r\nb"];
  const size = p.detail.micro, unit = size / p.zoom;
  p.caption(lines, lines[0], 50 / p.zoom, 20 / p.zoom, (4.5 * size + 0.25) / p.zoom, 0, "center");
  p.caption(lines, lines[1], 40 / p.zoom, 35 / p.zoom, 2 * unit, 1);
  p.caption(lines, lines[0], 60 / p.zoom, 50 / p.zoom, 2 * unit, 0, "right");
  p.caption(lines, lines[0], 60 / p.zoom, 65 / p.zoom, unit / 4, 0, "right");
  p.caption(lines, lines[0], 60 / p.zoom, 80 / p.zoom, (2 * size - 1) / p.zoom, 0, "right");
  assert.deepEqual(runs, [
    { text: "ABCDEA\u{10400}…", x: 50, y: 20, size, width: 4 * size, clip: [50 - 2.25 * size, 4.5 * size] },
    { text: "a b", x: 40, y: 35, size, width: 1.5 * size, clip: undefined },
    { text: "ABC…", x: 60, y: 50, size, width: 2 * size, clip: [60 - 2 * size, 2 * size] },
  ]);
});

Deno.test("edge labels require summary zoom or compact focus and a sparse scene", () => {
  const link: GraphEdge = { ...edge("a", "b"), label: "feeds", labelMode: "always" };
  const scene = { width: 600, height: 160, nodes: [node("a", 0, 0), node("b", 500, 0)], edges: [link] };
  const geometry = new GraphGeometry(scene);
  const idle = new LinkPresentation(geometry, {}, null);
  const fit = new GraphDetail(0.25), compact = new GraphDetail(0.5), summary = new GraphDetail(0.75);
  assert.equal(fit.edgeLabel(link, idle), false);
  assert.equal(compact.edgeLabel(link, idle), false);
  assert.equal(summary.edgeLabel(link, idle), true);
  assert.equal(compact.edgeLabel(link, new LinkPresentation(geometry, {}, "a")), true);
  const many = Array.from({ length: 25 }, (_, i) => ({ ...link, id: `link${i}` }));
  const dense = new GraphGeometry({ ...scene, edges: many });
  const focus = new LinkPresentation(dense, { selectedId: "a" }, many[0].id);
  assert.equal(summary.edgeLabel(many[1], focus), false);
  assert.equal(fit.edgeLabel(many[0], focus), false);
  assert.equal(compact.edgeLabel(many[0], focus), true);
  assert.equal(compact.edgeLabel({ ...many[0], labelMode: "none" }, focus), false);
});

Deno.test("letterboxed overview uses the same nonzero world origin for painting and recentering", () => {
  const camera = overview({ x: -40, y: 120, width: 400, height: 100 }, 208, 108);
  close(project(camera, 208, 108, { x: -40, y: 120 }), { x: 4, y: 29 });
  close(unproject(camera, 208, 108, { x: 204, y: 79 }), { x: 360, y: 220 });
});

Deno.test("incident mode reveals only focus, hover and explicit links, not a pair of text matches", () => {
  const geometry = new GraphGeometry({
    width: 1000, height: 300,
    nodes: [node("a", 0, 0), node("b", 200, 0), node("c", 400, 0), node("d", 600, 0)],
    edges: [edge("a", "b"), edge("b", "c"), edge("c", "d")],
  });
  const state = { links: "incident" as const, highlightedNodes: new Set(["a", "b"]) };
  const hidden = new LinkPresentation(geometry, state, null);
  const point = geometry.anchor("ab")!;
  assert.equal(geometry.pick(point, 1, hidden.visible, null), null);
  const hover = new LinkPresentation(geometry, state, "b");
  assert.deepEqual(hover.visible.map((r) => r.edge.id), ["ab", "bc"]);
  assert.deepEqual(geometry.pick(point, 1, hover.visible, "b"), { kind: "edge", id: "ab" });
  const mixed = new LinkPresentation(geometry, {
    ...state, selectedId: "d", highlightedEdges: new Set(["ab"]),
  }, null);
  assert.deepEqual(mixed.visible.map((r) => r.edge.id), ["ab", "cd"]);
  const all = new LinkPresentation(geometry, { links: "all" }, null);
  assert.deepEqual(all.visible.map((r) => r.edge.id), ["ab", "bc", "cd"]);
});

Deno.test("picking prioritizes uppermost nodes, then nearest visible lane with stable hover ties", () => {
  const edges = [10, 14, 14].map((y, i) => ({
    ...edge("left", "right"), id: String(i), points: [{ x: -100, y }, { x: 300, y }],
  }));
  const scene = {
    width: 400, height: 220, nodes: [node("left", -90, 0), node("above", -80, 5), node("right", 240, 0)], edges,
  };
  const nearest = new GraphGeometry({ ...scene, edgePicking: "nearest" });
  assert.equal(nearest.pick({ x: -20, y: 14 }, 1, nearest.routes, "2")?.id, "above");
  assert.equal(nearest.pick({ x: 50, y: 14 }, 1, nearest.routes, "0")?.id, "1");
  assert.equal(nearest.pick({ x: 50, y: 14 }, 1, nearest.routes, "2")?.id, "2");
  assert.equal(nearest.pick({ x: 50, y: 19 }, 2, nearest.routes, null), null);
  const first = new GraphGeometry(scene);
  assert.equal(first.pick({ x: 50, y: 14 }, 1, first.routes, "2")?.id, "0");
});

Deno.test("intrinsic cards fit measured text, while authored boxes and waypoints stay fixed", () => {
  const points = [{ x: 50, y: 20 }, { x: 350, y: 20 }];
  const nodes = [
    { ...node("i", 0, 0), label: "iiiiiiii" },
    { ...node("w", 300, 0), label: "WWWWWWWW", rows: ["Processing\t123.45 ms", "I/O\t6 ms"] },
  ];
  const scene = { width: 640, height: 300, nodes, intrinsicSizing: true, edges: [{ ...edge("i", "w"), points }] };
  const original = structuredClone(scene);
  const authored = new GraphGeometry(scene);
  assert.deepEqual(authored.nodes, nodes);
  assert.deepEqual(authored.routes[0].points, points);
  const layout = new GraphGeometry({ ...scene, edges: [] });
  assert.ok(layout.nodes[1].width > layout.nodes[0].width);
  assert.ok(layout.nodes[1].height >= title + leading + 2 * (body + leading) + 2 * inset);
  const { runs } = draw(layout.nodes[1], 1);
  assert.equal(runs.at(-1)?.text, "6 ms");
  assert.deepEqual(scene, original);
});

Deno.test("flow marks frame a single centered name and retain their silhouettes on selection", () => {
  const shapes = ["flow_process", "flow_store", "flow_io", "flow_subprocess"] as const;
  const nodes = shapes.map((shape, i) => ({
    ...node(shape, 24, i * 100 + 12), shape, label: "Read", tag: "hidden", badge: "hidden", rows: ["hidden"],
    color: "green" as const, tintSurface: true,
  }));
  const layout = new GraphGeometry({ width: 300, height: 420, nodes, edges: [], intrinsicSizing: true });
  const [process, store, io, sub] = layout.nodes;
  assert.equal(store.width, process.width);
  assert.equal(io.width, process.width + 2 * inset);
  assert.equal(sub.width, io.width);
  for (const n of layout.nodes) {
    const normal = draw(n, 1), selected = draw(n, 1, true);
    assert.deepEqual(normal.runs.map((r) => r.text), ["Read"]);
    assert.deepEqual(normal.alignments, ["center"]);
    close(normal.runs[0], { x: n.x + n.width / 2, y: n.y + n.height / 2 });
    assert.deepEqual(selected.runs, normal.runs);
    assert.ok(normal.fills.includes(normal.p.palette.tint("green")));
    assert.ok(selected.fills.includes(selected.p.palette.selected));
    assert.deepEqual(draw(n, 0.25).runs, []);
    if (n !== io) assert.equal(layout.pick({ x: n.x + 1, y: n.y + 1 }, 1, [], null)?.id, n.id);
  }
  const open = draw(store, 1, true);
  assert.deepEqual(open.rules, [store.y, store.y + store.height]);
  assert.deepEqual(open.outlines, []);
  assert.deepEqual(draw(sub, 1, true).spans, [[sub.y, sub.y + sub.height], [sub.y, sub.y + sub.height]]);
});

Deno.test("input/output links and picking follow opposite slants, including self-links", () => {
  const io = { ...node("read", 40, 30), shape: "flow_io" as const, height: 80 };
  const layout = new GraphGeometry({
    width: 500, height: 180, nodes: [io, node("done", 360, 50)],
    edges: [edge("read", "done"), edge("read", "read")],
  });
  const right = io.x + io.width;
  close(layout.routes[0].points[0], { x: right - inset / 2, y: io.y + io.height / 2 });
  const loop = layout.routes[1].points;
  for (const point of [loop[0], loop.at(-1)!]) {
    assert.equal(point.x, right - inset * (point.y - io.y) / io.height);
  }
  const pick = (x: number, y: number) => layout.pick({ x, y }, 1, [], null)?.id;
  assert.equal(pick(io.x + 2, io.y + 2), undefined);
  assert.equal(pick(io.x + 2, io.y + io.height - 2), io.id);
  assert.equal(pick(right - 2, io.y + 2), io.id);
  assert.equal(pick(right - 2, io.y + io.height - 2), undefined);
});

Deno.test("shape cutouts pass through and a raised card wins only on its own ink", () => {
  const below = { ...node("below", 0, 0), width: 200, height: 120 };
  for (const shape of ["diamond", "oval", "hexagon", "folder", "document"] as const) {
    const above = { ...below, id: "above", shape };
    const geometry = new GraphGeometry({ width: 300, height: 200, nodes: [below, above], edges: [] });
    const corner = shape === "folder" || shape === "document" ? { x: 196, y: 4 } : { x: 4, y: 4 };
    assert.equal(geometry.pick(corner, 1, [], null)?.id, "below", shape);
    const center = { x: 100, y: 60 };
    assert.equal(geometry.pick(center, 1, [], null)?.id, "above", shape);
    assert.equal(geometry.pick(center, 1, [], null, [below])?.id, "below", shape);
  }
});

Deno.test("small target expansion yields to a real wire and picks the nearest neighbor", () => {
  const nodes = [20, 36].map((x) => ({ ...node(String(x), x, 20), width: 8, height: 8 }));
  const geometry = new GraphGeometry({
    width: 120, height: 60, nodes, edges: [{ ...edge("20", "36"), points: [{ x: 0, y: 32 }, { x: 90, y: 32 }] }],
  });
  const pick = (x: number, y: number) => geometry.pick({ x, y }, 1, geometry.routes, null);
  assert.equal(pick(30, 20)?.id, "20");
  assert.equal(pick(35, 20)?.id, "36");
  assert.equal(pick(30, 32)?.kind, "edge");
  assert.equal(pick(30, 8), null);
  assert.equal(geometry.pick({ x: 30, y: 8 }, 1, geometry.routes, null, undefined, touch_target)?.id, "20");
  assert.equal(geometry.pick({ x: 30, y: 8 }, 0.5, [], null)?.id, "20");
  assert.equal(geometry.pick({ x: 30, y: 20 }, 2.5, [], null), null);
});

Deno.test("cubic picking and projected anchors follow the curve rather than its control polygon", () => {
  const geometry = new GraphGeometry({
    width: 400, height: 300, nodes: [], edges: [{
      ...edge("a", "b"), route: "bezier",
      points: [{ x: 0, y: 0 }, { x: 0, y: 200 }, { x: 200, y: 200 }, { x: 200, y: 0 }],
    }],
  });
  const anchor = geometry.anchor("ab")!;
  close(anchor, { x: 100, y: 150 });
  assert.equal(geometry.pick(anchor, 4, geometry.routes, null)?.id, "ab");
  assert.equal(geometry.pick({ x: 100, y: 200 }, 1, geometry.routes, null), null);
});

Deno.test("automatic routes skirt obstructing cards and remain pickable", () => {
  const geometry = new GraphGeometry({
    width: 500, height: 120, nodes: [node("a", 0, 30), node("b", 400, 30), node("c", 200, 30)],
    edges: [edge("a", "b")],
  });
  const anchor = geometry.anchor("ab")!;
  assert.ok(anchor.y < 30 || anchor.y > 70);
  assert.equal(geometry.pick(anchor, 1, geometry.routes, null)?.id, "ab");
  assert.equal(geometry.pick({ x: 250, y: 50 }, 1, geometry.routes, null)?.id, "c");
});
