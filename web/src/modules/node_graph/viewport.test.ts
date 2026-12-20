import { strict as assert } from "node:assert";
import { GraphNavigation, overview, project, unproject } from "./camera.ts";
import { GraphDetail } from "./detail.ts";
import { GraphGeometry, LinkPresentation } from "./geometry.ts";
import { drawGroup } from "./layers.ts";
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
  assert.equal(layout.nodes[1].y, 162);
  assert.deepEqual(layout.bounds, { x: 56, y: 40, width: 268, height: 196 });
  const nav = new GraphNavigation(48);
  nav.resize(364, 292, layout.bounds);
  assert.deepEqual(nav.view, { x: 190, y: 138, zoom: 1 });
  close(project(nav.view, nav.width, nav.height, layout.bounds), { x: 48, y: 48 });
  const anchor = layout.anchor("1")!;
  assert.equal(anchor.y, 162);
  assert.equal(anchor.centerY, 187);
  assert.equal(layout.routes[0].points.at(-1)?.y, 162);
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

// Record canvas ink at deterministic half-em advances, independent of the host's fonts.
function record(zoom: number) {
  const runs: { text: string; x: number; y: number; size: number; width: number; clip?: number[] }[] = [];
  const rules: number[] = [];
  const fills: string[] = [];
  const stack: { clip?: number[]; scale: number }[] = [];
  let clip: number[] | undefined, rect: number[], fromY: number | undefined, toY: number | undefined;
  const context = {
    font: "", fillStyle: "", globalAlpha: 1, scaleX: zoom,
    save() { stack.push({ clip, scale: this.scaleX }); },
    restore() {
      const state = stack.pop()!;
      clip = state.clip;
      this.scaleX = state.scale;
    },
    scale(x: number) { this.scaleX *= x; },
    beginPath() { rect = []; fromY = toY = undefined; },
    rect(x: number, _y: number, width: number) { rect.push(x, width); },
    roundRect(x: number, _y: number, width: number) { rect.push(x, width); },
    arc(x: number, _y: number, radius: number) { rect.push(x - radius, 2 * radius); },
    ellipse(x: number, _y: number, rx: number) { rect.push(x - rx, 2 * rx); },
    moveTo(_x: number, y: number) { fromY = y; },
    lineTo(_x: number, y: number) { toY = y; },
    closePath() { toY = fromY; },
    stroke() { if (fromY !== undefined && fromY === toY) rules.push(fromY * zoom); },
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
    },
  };
  const palette = graphPalette({ getPropertyValue: () => "" } as unknown as CSSStyleDeclaration);
  const p = new Paint(context as unknown as CanvasRenderingContext2D, palette);
  p.begin(zoom, 2);
  return { p, runs, rules, fills };
}

function draw(card: GraphNode, zoom: number, selected = false) {
  const ink = record(zoom);
  const scene = new GraphGeometry({ width: 600, height: 400, nodes: [card], edges: [] });
  drawNode(ink.p, card, new LinkPresentation(scene, { selectedId: selected ? card.id : null }, null), 0);
  return ink;
}

Deno.test("projection drops rows, then the summary, then incomplete names without moving the card", () => {
  const card: GraphNode = {
    ...node("Reader", 0, 75), width: 300, height: 160, shape: "rounded", tag: "service",
    subtitle: "Connected", rows: ["Read", "Write", "Close"],
  };
  const original = structuredClone(card);
  for (const zoom of [0.35, 0.649]) {
    const { runs, rules } = draw(card, zoom);
    assert.deepEqual(runs.map((r) => r.text), ["Reader"]);
    assert.ok(Math.abs(runs[0].y - (card.y + card.height / 2) * zoom) <= 0.25);
    assert.deepEqual(rules, []);
  }
  for (const zoom of [0.65, 0.899]) {
    const { runs } = draw(card, zoom);
    assert.deepEqual(runs.map((r) => r.text), ["Reader", "Connected"]);
    assert.ok(runs[1].y - runs[0].y >= 18);
  }
  const full = draw(card, 0.9);
  assert.deepEqual(full.runs.map((r) => r.text), ["SERVICE", "Reader", "Connected", "Read", "Write", "Close"]);
  assert.ok(full.runs[1].size >= 18 && full.runs.every((r) => r.size >= 14));
  assert.deepEqual(draw({ ...card, subtitle: "" }, 0.65).runs.map((r) => r.text), ["Reader", "Read"]);
  assert.deepEqual(draw(card, 0.349).runs.map((r) => r.text), ["Reader"]);
  assert.deepEqual(draw({ ...card, width: 100 }, 0.349, true).runs, []);
  assert.deepEqual(draw({ ...card, height: 60 }, 0.14).runs, []);
  assert.deepEqual(card, original);
});

Deno.test("silhouettes keep four measured graphemes or a whole short name, never metadata", () => {
  for (const shape of ["lifeline", "card"] as const) {
    const card = {
      ...node("decode_png_with_alpha", 0, 0), shape, height: 96, width: 172,
      subtitle: "Input", tag: "io", badge: "42", rows: ["Load"],
    };
    const { runs, rules } = draw(card, 0.25);
    assert.deepEqual(runs.map((r) => [r.text, r.size, r.width]), [["deco…", 14, 35]]);
    assert.deepEqual(rules, []);
    assert.deepEqual(draw({ ...card, width: 168 }, 0.25).runs, []);
    assert.deepEqual(draw({ ...card, height: 84 }, 0.25).runs, []);
    assert.deepEqual(draw({ ...card, label: "IO", width: 100 }, 0.25).runs.map((r) => r.text), ["IO"]);
    const accented = { ...card, label: "abce\u0301xyz" };
    assert.deepEqual(draw(accented, 0.25).runs, []);
    assert.deepEqual(draw({ ...accented, width: 200 }, 0.25).runs.map((r) => r.text), ["abce\u0301…"]);
    assert.deepEqual(draw(card, 0.35).runs.map((r) => r.text), ["decode…"]);
  }
});

Deno.test("tags and badges disappear before the full-size name is shortened", () => {
  for (const shape of ["lifeline", "folder", "frame"] as const) {
    const card = { ...node("decode_png_with_alpha", 0, 0), shape, height: 120, width: 120, tag: "io", badge: "2" };
    assert.deepEqual(draw(card, 1.25).runs.map((r) => [r.text, r.size]), [["decode_pn…", 22]]);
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
    const card = {
      ...node("Read", 0, 0), shape, width: 300, height: 160, tag: "stage",
      subtitle: "Input", hint: "Inspect", rows: ["Load"], badge: "42",
    };
    const { runs } = draw(card, 0.5);
    assert.deepEqual(runs.map((r) => r.text), ["Read"], shape);
    assert.ok(runs[0].y >= runs[0].size / 2 && runs[0].y + runs[0].size / 2 <= card.height * 0.5, shape);
  }
});

Deno.test("a full compartment reports hidden rows without drawing the next divider", () => {
  const { runs, rules } = draw({
    ...node("File", 0, 0), shape: "compartments", width: 220, height: 74,
    rows: ["Name", "Size", "Permissions"], lowerRows: ["Open"],
  }, 1);
  assert.deepEqual(runs.map((r) => r.text), ["File", "Name", "+3 more"]);
  assert.equal(rules.length, 1);
});

Deno.test("short tinted cards keep a readable name; badges yield to names and selection wins over tint", () => {
  const card: GraphNode = {
    ...node("Layer Norm", 0, 0), width: 248, height: 36, tintSurface: true, color: "green",
    badge: "42", hint: "Inspect", subtitle: "Network", tag: "layer",
  };
  const { p, runs, fills } = draw(card, 0.68);
  assert.deepEqual(runs.map((r) => r.text), ["Layer Norm"]);
  assert.ok(runs[0].size >= 14 && fills.includes(p.palette.tint("green")));
  assert.ok(draw(card, 0.68, true).fills.includes(p.palette.selected));
  assert.deepEqual(draw(card, 1).runs.map((r) => r.text), ["Layer Norm", "42"]);
  assert.deepEqual(draw({ ...card, width: 120 }, 1).runs.map((r) => r.text), ["Layer Norm"]);
  assert.deepEqual(draw({ ...card, height: 64 }, 0.65).runs.map((r) => r.text), ["Layer Norm", "Network"]);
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
  const frame = record(0.68);
  drawGroup(frame.p, { ...group, shape: "frame" });
  assert.deepEqual(frame.runs.map((r) => r.text), ["Encoder"]);
  assert.ok(frame.runs[0].y - frame.runs[0].size / 2 >= 0);
});

Deno.test("projected rows elide only whole graphemes without squeezing or drawing tiny fragments", () => {
  const { p, runs } = record(1.8);
  const lines = ["ABCDEA\u{10400}e\u0301W very long value", "a\r\nb"];
  const size = p.detail.micro, unit = size / p.zoom;
  p.caption(lines, lines[0], 50 / p.zoom, 20 / p.zoom, (4.5 * size + 0.25) / p.zoom, 0, "center");
  p.caption(lines, lines[1], 40 / p.zoom, 35 / p.zoom, 2 * unit, 1);
  p.caption(lines, lines[0], 60 / p.zoom, 50 / p.zoom, 2 * unit, 0, "right");
  p.caption(lines, lines[0], 60 / p.zoom, 65 / p.zoom, unit / 4, 0, "right");
  assert.deepEqual(runs, [
    { text: "ABCDEA\u{10400}…", x: 50, y: 20, size, width: 4 * size, clip: [50 - 2.25 * size, 4.5 * size] },
    { text: "a b", x: 40, y: 35, size, width: 1.5 * size, clip: undefined },
  ]);
});

Deno.test("edge labels require summary zoom or compact focus and a sparse scene", () => {
  const link: GraphEdge = { ...edge("a", "b"), label: "feeds", labelMode: "always" };
  const scene = { width: 600, height: 160, nodes: [node("a", 0, 0), node("b", 500, 0)], edges: [link] };
  const geometry = new GraphGeometry(scene);
  const idle = new LinkPresentation(geometry, {}, null);
  const fit = new GraphDetail(0.349), compact = new GraphDetail(0.35), summary = new GraphDetail(0.65);
  assert.equal(fit.edgeLabel(link, idle), false);
  assert.equal(new GraphDetail(0.649).edgeLabel(link, idle), false);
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
