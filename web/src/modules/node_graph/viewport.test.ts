import { strict as assert } from "node:assert";
import { Window as BrowserWindow } from "npm:happy-dom@20.8.9";
import {
  body,
  gap,
  inset,
  leading,
  outer_gap,
  title,
  touch_target,
} from "../../theme/generated/designScale.ts";
import {
  actor_height,
  anchor_margin,
  bezier_tension,
  card_size,
  cubic_point,
  cubic_tangent,
  folder_tab_height,
  frame_tab,
  grid_dot_contrast,
  grid_line_contrast,
  grid_major_dot_contrast,
  grid_major_line_contrast,
  group_size,
  inside_rounded_rect,
  lane_offset,
  lollipop_height,
  metric_width,
  projection,
  segment_distance_sq,
  self_loop_delta,
  shape_width_for_span,
  slot_offset,
  step_overlaps_rect,
} from "../../theme/generated/visualLayout.ts";
import { VSCODE_BUILTIN_THEMES } from "../../theme/generated/vscodeBuiltinThemes.generated.ts";
import { colorKeyToCssVar, mergeWithDefaults } from "../../theme/VSCodeTheme.ts";
import { GraphNavigation, overview, project, unproject } from "./camera.ts";
import { GraphDetail } from "./detail.ts";
import { drawLabel } from "./edges.ts";
import { GraphGeometry, LinkPresentation } from "./geometry.ts";
import { createNodeGraphViewport } from "./index.ts";
import { backgroundGuide, drawGroup, gridLayer } from "./layers.ts";
import { drawNode } from "./nodes.ts";
import { Paint } from "./paint.ts";
import { graphPalette } from "./palette.ts";
import { placeAnchor } from "./routing.ts";
import type { GraphEdge, GraphHit, GraphNode, GraphPoint } from "./types.ts";

const node = (id: string, x: number, y: number): GraphNode => ({
  id,
  label: id,
  x,
  y,
  width: 100,
  height: 40,
});
const group = (
  id: string,
  x: number,
  y: number,
  width: number,
  height: number,
  groupId?: string,
) => ({
  id,
  label: id,
  x,
  y,
  width,
  height,
  groupId,
});
const edge = (source: string, target: string): GraphEdge => ({
  id: source + target,
  source,
  target,
});

function close(actual: GraphPoint, expected: GraphPoint) {
  assert.ok(Math.abs(actual.x - expected.x) < 1e-8);
  assert.ok(Math.abs(actual.y - expected.y) < 1e-8);
}

Deno.test("fit uses refitted group bounds, padded on both sides, without moving the source scene", () => {
  const nodes = [90, 130].map((y, i) => ({
    ...node(String(i), 80, y),
    width: 220,
    height: 50,
    groupId: "lane",
  }));
  const layout = new GraphGeometry({
    width: 1400,
    height: 1200,
    separateRows: true,
    nodes,
    edges: [edge("0", "1")],
    groups: [{ ...node("lane", 0, 0), shape: "lane", fitMembers: true }],
  });
  assert.equal(nodes[1].y, 130);
  const second = nodes[0].y + nodes[0].height + outer_gap;
  assert.equal(layout.nodes[1].y, second);
  const top = nodes[0].y - group_size(0, 0, false).height - inset;
  const bounds = {
    x: nodes[0].x - outer_gap,
    y: top,
    width: nodes[0].width + 2 * outer_gap,
    height: second + nodes[1].height + outer_gap - top,
  };
  assert.deepEqual(layout.bounds, bounds);
  const nav = new GraphNavigation(48);
  nav.resize(bounds.width + 96, bounds.height + 96, layout.bounds);
  assert.deepEqual(nav.view, {
    x: bounds.x + bounds.width / 2,
    y: bounds.y + bounds.height / 2,
    zoom: 1,
  });
  close(project(nav.view, nav.width, nav.height, layout.bounds), {
    x: 48,
    y: 48,
  });
  const anchor = layout.anchor("1")!;
  assert.equal(anchor.y, second);
  assert.equal(anchor.centerY, second + nodes[1].height / 2);
  assert.equal(layout.routes[0].points.at(-1)?.y, second);
});

Deno.test("row separation moves attached terminals before fitting the group, not unrelated guides", () => {
  const nodes = [100, 110].map((y, i) => ({
    ...node(String(i), 80, y),
    groupId: "lane",
  }));
  const terminal = {
    kind: "end" as const,
    nodeId: "1",
    x: 130,
    y: 150,
    x2: 130,
    y2: 200,
    width: 20,
    height: 20,
  };
  const layout = new GraphGeometry({
    width: 400,
    height: 300,
    nodes,
    separateRows: true,
    edges: [],
    groups: [{ ...group("lane", 0, 0, 300, 280), fitMembers: true }],
    guides: [terminal, { ...terminal, nodeId: undefined }],
  });
  const dy = 140 + outer_gap - nodes[1].y;
  const [moved, fixed] = layout.scene.guides!;
  assert.equal(moved.y, layout.nodes[1].y + layout.nodes[1].height);
  assert.equal(moved.y2, terminal.y2 + dy);
  assert.equal(fixed.y2, 200);
  const bounds = layout.groupBounds("lane")!;
  assert.equal(
    bounds.y + bounds.height,
    moved.y2 + terminal.height / 2 + outer_gap,
  );
  assert.equal(terminal.y, 150);
});

Deno.test("Fit includes guide-only content and real origin endpoints, not a bar's unused endpoint", () => {
  const bar = {
    kind: "bar" as const,
    nodeId: "row",
    x: 620,
    y: 230,
    x2: 0,
    y2: 0,
    width: 200,
    height: 20,
  };
  const scene = {
    width: 1600,
    height: 900,
    nodes: [],
    edges: [],
    guides: [bar],
  };
  assert.deepEqual(new GraphGeometry(scene).bounds, {
    x: 620,
    y: 230,
    width: 200,
    height: 120,
  });
  const axis = {
    kind: "axis" as const,
    x: 350,
    y: 200,
    x2: 0,
    y2: 0,
    width: 0,
    height: 0,
  };
  assert.deepEqual(new GraphGeometry({ ...scene, guides: [axis] }).bounds, {
    x: 0,
    y: 0,
    width: 350,
    height: 200,
  });
  const layout = new GraphGeometry({
    ...scene,
    nodes: [{ ...node("row", 460, 220), groupId: "lane" }],
    groups: [
      { ...group("frame", 300, 80, 700, 400), fitMembers: "drag" },
      group("lane", 440, 180, 160, 120, "frame"),
    ],
  });
  const moved = layout.groupDrag("lane")(30, 40);
  const bounds = moved.groupBounds("frame")!;
  assert.equal(bounds.x, 440 + 30 - outer_gap);
  assert.equal(bounds.x + bounds.width, bar.x + 30 + bar.width + outer_gap);
  assert.deepEqual(moved.pick({ x: 820, y: 280 }, 1, [], null), {
    kind: "node",
    id: "row",
    guideIndex: 0,
  });
  assert.equal(moved.pick({ x: 820, y: 240 }, 1, [], null), null);
});

Deno.test("a subtree carries authored links, loops and guides but not unassigned, overlapping cards", () => {
  const points = [{ x: 180, y: 140 }, { x: 210, y: 140 }, { x: 210, y: 160 }, {
    x: 240,
    y: 160,
  }];
  const scene = {
    width: 900,
    height: 500,
    separateRows: true,
    intrinsicSizing: true,
    groups: [
      group("inner", 40, 40, 320, 200, "middle"),
      { ...group("outer", 0, 0, 460, 300), shape: "frame" as const },
      group("middle", 20, 20, 400, 260, "outer"),
    ],
    nodes: [
      { ...node("a", 80, 120), groupId: "inner" },
      { ...node("b", 240, 140), groupId: "middle" },
      { ...node("c", 600, 60), groupId: "outer" },
      node("free", 280, 180),
      node("outside", 600, 160),
    ],
    edges: [
      { ...edge("a", "b"), points },
      { ...edge("a", "a"), route: "bezier" as const, points },
      {
        ...edge("b", "outside"),
        route: "polyline" as const,
        points: [{ x: 340, y: 160 }, { x: 600, y: 180 }],
      },
      { ...edge("free", "outside"), points },
      {
        ...edge("outer", "outside"),
        points: [{ x: 460, y: 180 }, { x: 600, y: 180 }],
      },
    ],
    guides: [
      {
        kind: "start" as const,
        nodeId: "a",
        x: 50,
        y: 140,
        x2: 80,
        y2: 140,
        width: 0,
        height: 0,
      },
      {
        kind: "end" as const,
        nodeId: "b",
        x: 340,
        y: 160,
        x2: 370,
        y2: 160,
        width: 0,
        height: 0,
      },
      {
        kind: "end" as const,
        nodeId: "free",
        x: 380,
        y: 200,
        x2: 410,
        y2: 200,
        width: 0,
        height: 0,
      },
    ],
  };
  const original = structuredClone(scene);
  const layout = new GraphGeometry(scene);
  const drag = layout.groupDrag("outer");
  const moved = drag(120, 20);
  assert.deepEqual(moved.groups.map(({ x, y }) => [x, y]), [[160, 60], [
    120,
    20,
  ], [140, 40]]);
  assert.deepEqual(moved.nodes.map(({ x, y }) => [x, y]), [
    [200, 140],
    [360, 160],
    [720, 80],
    [280, 180],
    [600, 160],
  ]);
  const translated = points.map(({ x, y }) => ({ x: x + 120, y: y + 20 }));
  assert.deepEqual(moved.routes[0].points, translated);
  assert.deepEqual(moved.routes[1].points, translated);
  assert.deepEqual(moved.routes[2].points, [{ x: 460, y: 180 }, {
    x: 600,
    y: 180,
  }]);
  assert.deepEqual(moved.routes[3].points, points);
  assert.deepEqual(moved.routes[4].points, [{ x: 580, y: 200 }, {
    x: 600,
    y: 180,
  }]);
  assert.deepEqual(
    moved.scene.guides!.map(({ x, y, x2, y2 }) => [x, y, x2, y2]),
    [[170, 160, 200, 160], [460, 180, 490, 180], [380, 200, 410, 200]],
  );
  assert.equal(moved.pick({ x: 210, y: 150 }, 1, [], null)?.id, "a");
  assert.equal(moved.pick({ x: 100, y: 130 }, 1, [], null), null);
  close(moved.anchor("aa")!, {
    x: layout.anchor("aa")!.x + 120,
    y: layout.anchor("aa")!.y + 20,
  });
  assert.deepEqual(scene, original);
});

Deno.test("dragging a fitted child refits ancestors without separating the moved cards again", () => {
  const layout = new GraphGeometry({
    width: 900,
    height: 500,
    separateRows: true,
    edges: [],
    groups: [
      { ...group("root", 0, 0, 400, 300), fitMembers: true },
      { ...group("child", 0, 0, 200, 200, "root"), fitMembers: true },
    ],
    nodes: [
      { ...node("a", 60, 90), groupId: "root" },
      { ...node("b", 260, 90), groupId: "child" },
    ],
  });
  const child = layout.groupBounds("child")!;
  const moved = layout.groupDrag("child")(-200, 10);
  close(moved.groupBounds("child")!, { x: child.x - 200, y: child.y + 10 });
  close(moved.anchor("a")!, { x: 110, y: 90 });
  close(moved.anchor("b")!, { x: 110, y: 100 });
  assert.ok(
    moved.groupBounds("root")!.width < layout.groupBounds("root")!.width,
  );
  assert.equal(moved.groups[0].count, 2);
});

Deno.test("a moved lane refits its authored frame around internal tracks and terminal marks, not external wires", () => {
  const scene = {
    width: 1200,
    height: 500,
    groups: [
      {
        ...group("frame", 8, 12, 550, 410),
        shape: "frame" as const,
        fitMembers: "drag" as const,
      },
      group("lane", 40, 100, 260, 150, "frame"),
      group("sibling", 360, 160, 140, 120, "frame"),
    ],
    nodes: [
      { ...node("a", 60, 150), groupId: "lane" },
      { ...node("b", 180, 150), groupId: "lane" },
      { ...node("c", 380, 210), groupId: "sibling" },
      node("free", 1000, 100),
    ],
    edges: [
      {
        ...edge("a", "b"),
        route: "orthogonal" as const,
        points: [
          { x: 110, y: 150 },
          { x: 110, y: 60 },
          { x: 230, y: 60 },
          { x: 230, y: 150 },
        ],
      },
      {
        ...edge("c", "free"),
        points: [{ x: 480, y: 230 }, { x: 1000, y: 120 }],
      },
    ],
    guides: [{
      kind: "end" as const,
      nodeId: "b",
      x: 230,
      y: 190,
      x2: 230,
      y2: 290,
      width: 20,
      height: 20,
    }],
  };
  const original = { x: 8, y: 12, width: 550, height: 410 };
  const layout = new GraphGeometry(scene);
  assert.deepEqual(
    new GraphGeometry({ ...scene, edges: [] }).groupBounds("frame"),
    original,
  );
  const moved = layout.groupDrag("lane")(500, 90);
  const frame = moved.groupBounds("frame")!;
  assert.ok(frame.x <= 360 - inset);
  assert.ok(
    frame.x + frame.width >= 800 + inset && frame.x + frame.width < 1000,
  );
  assert.ok(frame.y + frame_tab(0).height + inset <= 150);
  assert.ok(frame.y + frame.height >= 390 + inset);
  assert.deepEqual(layout.groupBounds("frame"), original);
});

Deno.test("communication bypasses stay clear when a recipient moves or another lane covers a track", () => {
  const points = [{ x: 50, y: 100 }, { x: 50, y: 40 }, { x: 450, y: 40 }, {
    x: 450,
    y: 100,
  }];
  const layout = new GraphGeometry({
    width: 550,
    height: 240,
    nodes: [
      { ...node("a", 0, 100), groupId: "left" },
      { ...node("b", 229, 100), groupId: "middle", width: 6 },
      { ...node("c", 400, 100), groupId: "right" },
    ],
    groups: [
      group("left", 0, 20, 120, 160),
      group("middle", 200, 20, 100, 160),
      group("right", 380, 20, 140, 160),
    ],
    edges: [{ ...edge("a", "c"), route: "orthogonal", points }],
  });
  assert.deepEqual(layout.routes[0].points, points);
  const moved = layout.groupDrag("right")(24, 0);
  const path = moved.routes[0].points;
  close(path[0], { x: 100, y: 120 });
  close(path.at(-1)!, { x: 424, y: 120 });
  const crossing = path.findIndex((p, i) =>
    i && path[i - 1].x < 232 && p.x > 232
  );
  assert.ok(crossing > 0);
  assert.equal(path[crossing - 1].y, path[crossing].y);
  assert.ok(path[crossing].y < 100 || path[crossing].y > 140);
  assert.equal(
    moved.pick({ x: 232, y: path[crossing].y }, 1, moved.routes, null)?.id,
    "ac",
  );
  const drag = layout.groupDrag("middle");
  const covered = drag(0, -80);
  assert.equal(covered.scene.edges[0].points, undefined);
  assert.equal(
    covered.pick({ x: 232, y: 120 }, 1, covered.routes, null)?.id,
    "ac",
  );
  const clear = drag(45, 30);
  assert.deepEqual(clear.routes[0].points, points);
  assert.deepEqual(clear.bounds, layout.groupDrag("middle")(45, 30).bounds);
  assert.equal(drag(0, 0), layout);
});

Deno.test("crossing timeline tracks move one end independently of scene lifelines", () => {
  const points = [
    { x: 180, y: 160 },
    { x: 300, y: 160 },
    { x: 300, y: 220 },
    { x: 500, y: 220 },
  ];
  for (const lifelines of [false, true]) {
    const layout = new GraphGeometry({
      width: 750,
      height: 480,
      lifelines,
      groups: [
        { ...group("root", 0, 0, 650, 350), fitMembers: "drag" },
        group("lane", 40, 70, 180, 200, "root"),
      ],
      nodes: [
        { ...node("a", 80, 140), groupId: "lane" },
        { ...node("b", 500, 200), groupId: "root" },
      ],
      guides: [{
        kind: "bar",
        nodeId: "a",
        x: 110,
        y: 180,
        x2: 0,
        y2: 0,
        width: 20,
        height: 230,
      }],
      edges: [
        { ...edge("a", "b"), route: "polyline", points },
        { ...edge("a", "b"), id: "out", route: "timeline", points },
        { ...edge("b", "a"), route: "timeline", points: [...points].reverse() },
        { ...edge("a", "unbound"), route: "orthogonal", points },
      ],
    });
    const move = layout.groupDrag("lane");
    move(-150, -120);
    const final = move(45, 30);
    const [wire, out, incoming, unbound] = final.scene.edges;
    assert.equal(wire.points, undefined);
    const expected = [{ x: 225, y: 190 }, ...points.slice(1)];
    assert.deepEqual(out.points, expected);
    assert.deepEqual(incoming.points, [...expected].reverse());
    assert.deepEqual(unbound.points, expected);
    const bar = final.scene.guides![0];
    assert.deepEqual([bar.x, bar.y, bar.x2, bar.y2], [155, 210, 0, 0]);
    const frame = final.groupBounds("root")!;
    assert.ok(frame.y + frame.height > bar.y + bar.height);
    const direct = layout.groupDrag("lane")(45, 30);
    assert.deepEqual(frame, direct.groupBounds("root"));
    assert.deepEqual(final.bounds, direct.bounds);
    assert.deepEqual(final.routes, direct.routes);
    assert.equal(move(0, 0), layout);
  }
});

Deno.test("an automatic timeline step uses the midpoint between fixed anchors", () => {
  const layout = new GraphGeometry({
    width: 600,
    height: 300,
    intrinsicSizing: true,
    nodes: [node("a", 30, 40), node("b", 410, 65)],
    edges: [{ ...edge("a", "b"), route: "timeline" }],
  });
  assert.deepEqual(layout.routes[0].points, [
    { x: 130, y: 60 },
    { x: 270, y: 60 },
    { x: 270, y: 85 },
    { x: 410, y: 85 },
  ]);
});

Deno.test("orthogonal messages approach top and bottom normally and turn outside same-side return ports", () => {
  const layout = new GraphGeometry({
    width: 480,
    height: 360,
    nodes: [node("a", 0, 0), node("b", 100, 180)],
    edges: [{ ...edge("a", "b"), route: "orthogonal" }, {
      ...edge("b", "a"),
      route: "orthogonal",
    }],
  });
  const down = layout.routes[0].points, back = layout.routes[1].points;
  close(down[0], { x: 50, y: 40 });
  close(down.at(-1)!, { x: 150, y: 180 });
  assert.ok(down[1].x === 50 && down[1].y > 40);
  assert.ok(down.at(-2)!.x === 150 && down.at(-2)!.y < 180);
  assert.ok(back[1].x > 200 && back[1].x === back.at(-2)!.x);
  assert.equal(back[1].y, back[0].y);
  assert.equal(back.at(-2)!.y, back.at(-1)!.y);
});

Deno.test("a moved system boundary keeps associations attached to the facing hand, not the actor's label box", () => {
  const actor = {
    ...node("actor", 150, 25),
    shape: "figure" as const,
    width: 400,
    height: 115,
  };
  const oval = {
    ...node("use", 650, 40),
    shape: "oval" as const,
    groupId: "system",
  };
  const points = [{ x: 366, y: 61 }, { x: 650, y: 60 }];
  const layout = new GraphGeometry({
    width: 900,
    height: 480,
    nodes: [actor, oval],
    groups: [{ ...group("system", 600, 0, 220, 160), shape: "boundary" }],
    edges: [{ ...edge("actor", "use"), points }, {
      ...edge("use", "actor"),
      points: [...points].reverse(),
    }],
  });
  const drag = layout.groupDrag("system");
  for (const [dx, hand] of [[15, 366], [-640, 334]]) {
    const moved = drag(dx, 250);
    close(moved.routes[0].points[0], { x: hand, y: 61 });
    close(moved.routes[1].points.at(-1)!, { x: hand, y: 61 });
  }
});

Deno.test("short sequence lifelines stop inside the authored frame rather than growing the scene", () => {
  const header = {
    ...node("lifeline", 60, 60),
    shape: "lifeline" as const,
    groupId: "sequence",
  };
  const layout = new GraphGeometry({
    width: 400,
    height: 360,
    lifelines: true,
    nodes: [header],
    edges: [],
    groups: [{
      ...group("sequence", 24, 24, 260, 124),
      shape: "frame",
      draggable: false,
    }],
  });
  assert.equal(layout.lifelineEnd(header), 148 - 2 * gap);
  assert.equal(layout.bounds.y + layout.bounds.height, 148);
});

Deno.test("a legacy group keeps its original members after passing over a neighboring card", () => {
  const layout = new GraphGeometry({
    width: 600,
    height: 200,
    edges: [],
    nodes: [node("member", 50, 60), node("neighbor", 350, 60)],
    groups: [group("legacy", 0, 0, 200, 140)],
  });
  assert.equal(layout.pickGroup({ x: 50, y: 120 }), null);
  const moved = layout.groupDrag("legacy")(300, 0).groupDrag("legacy")(20, 10);
  close(moved.anchor("member")!, { x: 420, y: 70 });
  close(moved.anchor("neighbor")!, { x: 400, y: 60 });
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
  const small = nav.view.zoom;
  assert.ok(
    small > 0 && small * bounds.width <= nav.width &&
      small * bounds.height <= nav.height,
  );
  nav.resize(60, 40, bounds);
  assert.ok(nav.view.zoom > 0 && nav.view.zoom < small);
  nav.flyTo(point);
  nav.advance();
  assert.ok(nav.view.zoom > small);
  nav.panTo(400, 250);
  nav.advance();
  close(nav.view, { x: 400, y: 250 });
});

Deno.test("Zoom to Node preserves a closer manual view but frames a large card in a narrow split", () => {
  const bounds = { x: -300, y: 70, width: 16000, height: 9000 };
  const nav = new GraphNavigation();
  const target = node("target", -220, 50);
  nav.resize(600, 400, bounds);
  assert.ok(nav.zoomToNode(target));
  assert.deepEqual(nav.view, { x: -170, y: 70, zoom: 1.35 });
  nav.restoreCamera(0, 0, 2);
  assert.ok(nav.zoomToNode(target));
  nav.resize(320, 200, bounds);
  assert.deepEqual(nav.view, { x: -170, y: 70, zoom: 2 });
  assert.ok(nav.zoomToNode({ ...target, width: 560, height: 100 }));
  assert.deepEqual(nav.view, { x: 60, y: 100, zoom: 0.4 });
  nav.resize(0, 0, bounds);
  assert.equal(nav.zoomToNode(target), false);
  nav.resize(900, 500, bounds);
  assert.deepEqual(nav.view, { x: 60, y: 100, zoom: 0.4 });
});

Deno.test("Fit keeps a tall authored frame visible through zoom, pan and restore", () => {
  const frame = {
    ...group("states", -120, -400, 900, 16000),
    shape: "frame" as const,
  };
  const { bounds } = new GraphGeometry({
    width: 900,
    height: 16000,
    groups: [frame],
    edges: [],
    nodes: [{ ...node("entry", 40, -280), groupId: frame.id }, {
      ...node("exit", 40, 15400),
      groupId: frame.id,
    }],
  });
  const nav = new GraphNavigation();
  nav.resize(1024, 736, bounds);
  const fitted = { ...nav.view };
  const top = project(fitted, nav.width, nav.height, frame);
  const bottom = project(fitted, nav.width, nav.height, {
    x: frame.x + frame.width,
    y: frame.y + frame.height,
  });
  assert.ok(top.x >= 48 && bottom.x <= nav.width - 48);
  assert.equal(top.y, 48);
  assert.equal(bottom.y, nav.height - 48);

  const cursor = { x: 275, y: 160 };
  const point = unproject(fitted, nav.width, nav.height, cursor);
  nav.zoomBy(0.8, cursor);
  assert.equal(nav.view.zoom, fitted.zoom * 0.8);
  close(project(nav.view, nav.width, nav.height, point), cursor);
  nav.zoomBy(1.25, cursor);
  close(nav.view, fitted);
  assert.ok(Math.abs(nav.view.zoom - fitted.zoom) < 1e-10);

  nav.panTo(100, 200);
  const saved = { ...nav.view };
  nav.resize(0, 0, bounds);
  nav.fit(bounds, true);
  nav.restoreCamera(saved.x, saved.y, saved.zoom);
  nav.resize(1200, 940, bounds);
  assert.deepEqual(nav.view, saved);
  nav.fit({ ...bounds, height: 0 }, true);
  nav.fit({ ...bounds, x: NaN }, true);
  nav.fit({ ...bounds, width: Infinity }, true);
  assert.deepEqual(nav.view, saved);
  assert.equal(nav.autoFit, false);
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
  const runs: {
    text: string;
    x: number;
    y: number;
    size: number;
    width: number;
    clip?: number[];
  }[] = [];
  const rules: number[] = [];
  const spans: number[][] = [];
  const fills: string[] = [];
  const strokes: string[] = [];
  const polygons: { color: string; sides: number }[] = [];
  const outlines: { top: number; bottom: number }[] = [];
  let outline: typeof outlines[number] | undefined, segments = 0;
  const alignments: CanvasTextAlign[] = [], fonts: string[] = [];
  const stack: { clip?: number[]; scale: number }[] = [];
  let clip: number[] | undefined,
    rect: number[],
    fromY: number | undefined,
    toY: number | undefined;
  const context = {
    font: "",
    fillStyle: "",
    strokeStyle: "",
    globalAlpha: 1,
    scaleX: zoom,
    textAlign: "left" as CanvasTextAlign,
    save() {
      stack.push({ clip, scale: this.scaleX });
    },
    restore() {
      const state = stack.pop()!;
      clip = state.clip;
      this.scaleX = state.scale;
    },
    scale(x: number) {
      this.scaleX *= x;
    },
    setTransform(scale: number) {
      this.scaleX = scale;
    },
    beginPath() {
      rect = [];
      fromY = toY = undefined;
      outline = undefined;
      segments = 0;
    },
    rect(x: number, _y: number, width: number) {
      rect.push(x, width);
    },
    roundRect(x: number, y: number, width: number, height: number) {
      rect.push(x, width);
      outline = { top: y, bottom: y + height };
    },
    arc(x: number, _y: number, radius: number) {
      rect.push(x - radius, 2 * radius);
    },
    ellipse(x: number, _y: number, rx: number) {
      rect.push(x - rx, 2 * rx);
    },
    moveTo(_x: number, y: number) {
      fromY = y;
    },
    lineTo(_x: number, y: number) {
      toY = y;
      ++segments;
    },
    closePath() {
      toY = fromY;
    },
    stroke() {
      strokes.push(this.strokeStyle);
      if (outline) outlines.push(outline);
      if (fromY === undefined || toY === undefined) return;
      if (fromY !== toY) spans.push([fromY, toY]);
      else if (segments === 1) rules.push(fromY * zoom);
    },
    fill() {
      fills.push(this.fillStyle);
      if (segments >= 2) {
        polygons.push({ color: this.fillStyle, sides: segments + 1 });
      }
    },
    fillRect() {
      fills.push(this.fillStyle);
    },
    strokeRect() {
      strokes.push(this.strokeStyle);
    },
    clearRect() {
      fills.length =
        strokes.length =
        polygons.length =
        outlines.length =
          0;
    },
    clip() {
      clip = rect;
    },
    measureText(text: string) {
      const size = parseFloat(this.font.split(" ")[1]);
      return {
        width: Array.from(text).length * size / 2,
        fontBoundingBoxAscent: size * 0.8,
        fontBoundingBoxDescent: size * 0.2,
      };
    },
    fillText(text: string, x: number, y: number, limit = Infinity) {
      const size = parseFloat(this.font.split(" ")[1]) * this.scaleX;
      const width = Math.min(limit, this.measureText(text).width) * this.scaleX;
      runs.push({
        text,
        x,
        y: y - Math.round(size * 0.6) / 2,
        size,
        width,
        clip,
      });
      alignments.push(this.textAlign);
      fonts.push(this.font);
    },
  };
  const palette = graphPalette(
    { getPropertyValue: () => "" } as unknown as CSSStyleDeclaration,
  );
  const p = new Paint(context as unknown as CanvasRenderingContext2D, palette);
  p.begin(zoom, 2);
  return {
    p,
    runs,
    rules,
    spans,
    fills,
    strokes,
    polygons,
    outlines,
    alignments,
    fonts,
  };
}

function recordedCanvas(
  win: Window & typeof globalThis,
  width: number,
  height: number,
  zoom = 1,
) {
  const canvas = win.document.createElement("canvas");
  const ink = record(zoom);
  canvas.width = width;
  canvas.height = height;
  Object.defineProperty(ink.p.ctx, "canvas", { value: canvas });
  Object.defineProperties(canvas, {
    clientWidth: { value: width },
    clientHeight: { value: height },
    getContext: { value: () => ink.p.ctx },
  });
  canvas.getBoundingClientRect = () => new win.DOMRect(0, 0, width, height);
  win.document.body.append(canvas);
  function frame() {
    const { promise, resolve } = Promise.withResolvers<number>();
    win.requestAnimationFrame(resolve);
    return promise;
  }
  return { canvas, ink, frame };
}

Deno.test("the viewport moves a frame in world space, cancels a child drag and undoes one gesture at a time", async () => {
  const browser = new BrowserWindow();
  const win = browser as unknown as Window & typeof globalThis;
  const { canvas, ink, frame } = recordedCanvas(win, 800, 600, 2);
  canvas.getBoundingClientRect = () => new win.DOMRect(20, 10, 400, 300);
  const clicks: (string | null)[] = [];
  const viewport = createNodeGraphViewport({
    canvas,
    grid: "none",
    onSelect: (hit) => clicks.push(hit?.id ?? null),
  });
  const camera = { x: 200, y: 150, zoom: 2 };
  const scene = {
    width: 400,
    height: 300,
    groups: [
      {
        ...group("outer", 10, 10, 300, 245),
        shape: "frame" as const,
        fitMembers: "drag" as const,
      },
      { ...group("middle", 60, 35, 210, 177, "outer"), headerHeight: 24 },
      { ...group("inner", 85, 70, 155, 135, "middle"), headerHeight: 24 },
      { ...group("fixed", 320, 10, 70, 100), draggable: false },
    ],
    nodes: [
      { ...node("leaf", 110, 120), groupId: "inner" },
      node("free", 250, 185),
    ],
    edges: [{
      ...edge("leaf", "leaf"),
      head: "none" as const,
      points: [{ x: 210, y: 120 }, { x: 225, y: 120 }, { x: 225, y: 150 }, {
        x: 210,
        y: 150,
      }],
    }],
  };
  const mouse = (type: string, x: number, y: number) =>
    canvas.dispatchEvent(
      new win.MouseEvent(type, {
        clientX: x + 20,
        clientY: y + 10,
        bubbles: true,
        button: 0,
      }),
    );
  const key = (key: string, modifiers: KeyboardEventInit = {}) =>
    canvas.dispatchEvent(
      new win.KeyboardEvent("keydown", {
        key,
        ...modifiers,
        cancelable: true,
        bubbles: true,
      }),
    );
  try {
    viewport.setScene(scene);
    viewport.restoreCamera(camera);
    await frame();
    mouse("mousedown", 40, 130);
    mouse("mousemove", 45, 140);
    await frame();
    mouse("mousemove", 65, 140);
    mouse("mouseup", 70, 145);
    await frame();
    assert.deepEqual(clicks, []);
    assert.deepEqual(viewport.snapshot()!.camera, camera);
    close(viewport.groupBounds("outer")!, { x: 40, y: 25 });
    close(viewport.groupBounds("middle")!, { x: 90, y: 50 });
    close(viewport.anchor("leaf")!, { x: 190, y: 135 });
    close(viewport.anchor("free")!, { x: 300, y: 185 });
    const snapshot = viewport.snapshot(true)!;
    close(snapshot.groups!.find((g) => g.id === "inner")!, { x: 230, y: 170 });
    close(snapshot.edges![0].points[1], { x: 510, y: 270 });
    ink.strokes.length = ink.polygons.length = 0;
    const diagnostics = new Map(
      [["leaf", "error"], ["leafleaf", "warning"]] as const,
    );
    viewport.setPresentation({ diagnostics });
    await frame();
    assert.deepEqual(viewport.snapshot(true), snapshot);
    const { palette } = ink.p;
    assert.ok(ink.strokes.includes(palette.ink(palette.colors.red)));
    assert.ok(ink.strokes.includes(palette.ink(palette.colors.amber)));
    assert.deepEqual(
      ink.polygons.filter((shape) =>
        shape.color === palette.ink(palette.colors.red) ||
        shape.color === palette.ink(palette.colors.amber)
      ),
      [
        { color: palette.ink(palette.colors.red), sides: 4 },
        { color: palette.ink(palette.colors.amber), sides: 3 },
      ],
    );
    ink.strokes.length = ink.polygons.length = 0;
    viewport.setPresentation({ diagnostics, selectedId: "leafleaf" });
    await frame();
    assert.ok(ink.strokes.includes(palette.ink(palette.selection)));
    assert.ok(!ink.strokes.includes(palette.ink(palette.colors.amber)));
    assert.ok(
      !ink.polygons.some((shape) =>
        shape.color === palette.ink(palette.colors.amber)
      ),
    );
    viewport.setPresentation({});
    key("z", { ctrlKey: true });
    close(viewport.groupBounds("outer")!, { x: 10, y: 10 });
    close(viewport.anchor("leaf")!, { x: 160, y: 120 });
    key("Z", { metaKey: true, shiftKey: true });
    await frame();
    mouse("mousedown", 125, 93);
    mouse("mousemove", 205, 100);
    await frame();
    close(viewport.anchor("leaf")!, { x: 270, y: 142 });
    close(viewport.groupBounds("middle")!, { x: 90, y: 50 });
    const frameBounds = viewport.groupBounds("outer")!;
    assert.ok(frameBounds.x + frameBounds.width >= 350 + inset);
    key("Escape");
    mouse("mouseup", 205, 100);
    await frame();
    close(viewport.anchor("leaf")!, { x: 190, y: 135 });
    assert.deepEqual(viewport.groupBounds("outer"), {
      x: 40,
      y: 25,
      width: 300,
      height: 245,
    });
    mouse("mousedown", 150, 155);
    mouse("mouseup", 150, 155);
    mouse("mousedown", 255, 150);
    mouse("mouseup", 255, 150);
    assert.deepEqual(clicks, ["leaf", "leafleaf"]);
    mouse("mousedown", 330, 20);
    mouse("mousemove", 340, 20);
    mouse("mouseup", 340, 20);
    await frame();
    assert.equal(viewport.snapshot()!.camera.x, 190);
    close(viewport.groupBounds("fixed")!, { x: 320, y: 10 });
    key("z", { ctrlKey: true });
    close(viewport.anchor("leaf")!, { x: 160, y: 120 });
    viewport.setScene(scene);
    key("y", { ctrlKey: true });
    close(viewport.groupBounds("outer")!, { x: 10, y: 10 });
  } finally {
    viewport.dispose();
    await browser.happyDOM.close();
  }
});

Deno.test("fixed profile rows select the precise painted interval, including a one-pixel bar at Fit", async () => {
  const browser = new BrowserWindow();
  const win = browser as unknown as Window & typeof globalThis;
  const { canvas, frame } = recordedCanvas(win, 640, 400);
  const clicks: (GraphHit | null)[] = [], hovers: (GraphHit | null)[] = [];
  const viewport = createNodeGraphViewport({
    canvas,
    grid: "none",
    onSelect: (hit) => clicks.push(hit),
    onHover: (hit) => hovers.push(hit),
  });
  const row = {
    ...node("recording/a", 60, 80),
    label: "Reader",
    groupId: "profile",
  };
  const other = { ...row, id: "recording/b", y: 124 };
  const bar = {
    kind: "bar" as const,
    x: 240,
    y: 90,
    width: 100,
    height: 20,
    x2: 0,
    y2: 0,
    nodeId: row.id,
  };
  const click = (x: number, y: number) => {
    for (const type of ["mousemove", "mousedown", "mouseup"]) {
      canvas.dispatchEvent(
        new win.MouseEvent(type, {
          clientX: x,
          clientY: y,
          bubbles: true,
          button: 0,
        }),
      );
    }
  };
  try {
    viewport.setScene({
      width: 1280,
      height: 800,
      intrinsicSizing: true,
      separateRows: true,
      nodes: [row, other],
      edges: [],
      groups: [{
        ...group("profile", 0, 0, 1088, 608),
        shape: "header",
        fitMembers: true,
        draggable: false,
      }],
      guides: [
        { ...bar, nodeId: undefined },
        { ...bar, x: 360 },
        { ...bar, x: 500, width: 0.1 },
        { ...bar, y: 134, nodeId: other.id },
        { ...bar, x: 600, nodeId: "missing" },
      ],
    });
    await frame();
    const camera = viewport.snapshot()!.camera;
    assert.equal(camera.zoom, 0.5);
    close(viewport.anchor(other.id)!, { x: 110, y: 124 });
    const point = viewport.worldToScreen({ x: 380, y: 100 });
    const origin = viewport.worldToScreen(row);
    canvas.dispatchEvent(
      new win.WheelEvent("wheel", {
        clientX: point.x,
        clientY: point.y,
        deltaX: 40,
      }),
    );
    close(viewport.worldToScreen(row), origin);
    click(point.x, point.y);
    click(298.5, point.y);
    click(180, 120);
    click(180, point.y);
    click(360, point.y);
    click(100, 120);
    assert.deepEqual(clicks, [
      { kind: "node", id: row.id, guideIndex: 1 },
      { kind: "node", id: row.id, guideIndex: 2 },
      { kind: "node", id: other.id, guideIndex: 3 },
      null,
      null,
      { kind: "node", id: other.id },
    ]);
    assert.deepEqual(hovers.slice(0, 2), clicks.slice(0, 2));
    assert.deepEqual(viewport.groupBounds("profile"), {
      x: 0,
      y: 0,
      width: 1088,
      height: 608,
    });
  } finally {
    viewport.dispose();
    await browser.happyDOM.close();
  }
});

Deno.test("bar picking respects ink order, the owner mark and real wires before target expansion", () => {
  const bar = {
    kind: "bar" as const,
    x: 20,
    y: 20,
    x2: 0,
    y2: 0,
    width: 160,
    height: 30,
  };
  const layout = new GraphGeometry({
    width: 300,
    height: 200,
    nodes: [node("a", 0, 20), { ...node("b", 140, 20), width: 8, height: 8 }],
    guides: [{ ...bar, nodeId: "a" }, { ...bar, nodeId: "b", width: 100 }],
    edges: [{
      ...edge("a", "b"),
      points: [{ x: 110, y: 40 }, { x: 180, y: 40 }],
    }],
  });
  assert.deepEqual(layout.pick({ x: 60, y: 30 }, 1, [], null), {
    kind: "node",
    id: "a",
  });
  assert.deepEqual(layout.pick({ x: 110, y: 25 }, 1, [], null), {
    kind: "node",
    id: "b",
    guideIndex: 1,
  });
  assert.deepEqual(layout.pick({ x: 136, y: 25 }, 1, [], null), {
    kind: "node",
    id: "a",
    guideIndex: 0,
  });
  assert.deepEqual(layout.pick({ x: 136, y: 40 }, 1, layout.routes, null), {
    kind: "edge",
    id: "ab",
  });
});

function draw(card: GraphNode, zoom: number, selected = false) {
  const ink = record(zoom);
  const scene = new GraphGeometry({
    width: 600,
    height: 400,
    nodes: [card],
    edges: [],
  });
  drawNode(
    ink.p,
    card,
    new LinkPresentation(
      scene,
      { selectedId: selected ? card.id : null },
      null,
    ),
    0,
  );
  return ink;
}

Deno.test("diagnostic outlines preserve selection, title and badge and remain visible at compact zoom", () => {
  const card = {
    ...node("input", 20, 20),
    width: 220,
    height: 72,
    badge: "42",
  };
  const geometry = new GraphGeometry({
    width: 300,
    height: 150,
    nodes: [card],
    edges: [],
  });
  for (const severity of ["error", "warning"] as const) {
    const diagnostics = new Map([[card.id, severity]] as const);
    const selected = record(1.5);
    const { palette } = selected.p;
    const color = palette.ink(
      severity === "error" ? palette.colors.red : palette.colors.amber,
    );
    drawNode(
      selected.p,
      card,
      new LinkPresentation(
        geometry,
        { diagnostics, selectedId: card.id },
        null,
      ),
      0,
    );
    assert.deepEqual(selected.runs, draw(card, 1.5, true).runs);
    assert.ok(selected.runs.some((run) => run.text === card.badge));
    assert.ok(selected.strokes.includes(palette.selection));
    assert.ok(!selected.strokes.includes(color));

    const compact = record(0.5);
    drawNode(
      compact.p,
      card,
      new LinkPresentation(geometry, { diagnostics }, null),
      0,
    );
    assert.deepEqual(compact.polygons, []);
    assert.ok(compact.strokes.includes(color));
  }
});

Deno.test("diagnostic symbols yield to terminals, cards, headers, route captions and the minimap", async () => {
  const browser = new BrowserWindow();
  const win = browser as unknown as Window & typeof globalThis;
  const { canvas, ink, frame } = recordedCanvas(win, 640, 400);
  const { canvas: minimap } = recordedCanvas(win, 180, 90);
  minimap.getBoundingClientRect = () => new win.DOMRect(448, 20, 172, 86);
  const viewport = createNodeGraphViewport({ canvas, minimap, grid: "none" });
  try {
    viewport.setScene({
      width: 640,
      height: 400,
      hideMinimapWhenFit: false,
      nodes: [
        node("a", 20, 140),
        node("b", 180, 140),
        node("c", 340, 140),
        node("d", 500, 140),
        node("above", 180, 98),
        node("source", 20, 20),
        node("behind", 450, 111),
      ],
      groups: [{
        ...group("header", 340, 110, 100, 120),
        shape: "header",
        headerHeight: 28,
      }],
      edges: [
        {
          ...edge("source", "a"),
          head: "open_arrow",
          points: [{ x: 95, y: 60 }, { x: 95, y: 140 }],
        },
        {
          ...edge("a", "d"),
          head: "none",
          label: "data",
          labelMode: "always",
          points: [{ x: 70, y: 180 }, { x: 70, y: 300 }, { x: 550, y: 300 }, {
            x: 550,
            y: 180,
          }],
        },
      ],
    });
    viewport.restoreCamera({ x: 320, y: 200, zoom: 1 });
    const diagnostics = new Map(
      [
        ["a", "error"],
        ["b", "error"],
        ["c", "error"],
        ["d", "warning"],
        ["ad", "error"],
        ["behind", "error"],
      ] as const,
    );
    viewport.setPresentation({ diagnostics });
    await frame();
    assert.equal(minimap.hidden, false);
    const { palette } = ink.p;
    assert.ok(ink.runs.some((run) => run.text === "data"));
    assert.deepEqual(ink.polygons, [{
      color: palette.ink(palette.colors.amber),
      sides: 3,
    }]);
    ink.polygons.length = 0;
    viewport.setPresentation({ diagnostics, links: "incident" });
    await frame();
    assert.deepEqual(ink.polygons, [
      { color: palette.ink(palette.colors.red), sides: 4 },
      { color: palette.ink(palette.colors.amber), sides: 3 },
    ]);
  } finally {
    viewport.dispose();
    await browser.happyDOM.close();
  }
});

Deno.test("the overview takes a corner clear of unselected cards and captions, or hides", async () => {
  const browser = new BrowserWindow();
  const win = browser as unknown as Window & typeof globalThis;
  const { canvas, frame } = recordedCanvas(win, 800, 560);
  const { canvas: minimap } = recordedCanvas(win, 144, 90);
  minimap.getBoundingClientRect = () => new win.DOMRect(644, 422, 144, 90);
  const viewport = createNodeGraphViewport({ canvas, minimap, grid: "none" });
  const row = [0, 1, 2, 3].map((i) => node(`n${i}`, 160 + 120 * i, 200));
  const show = async (corners: GraphNode[], edges: GraphEdge[] = []) => {
    viewport.setScene({
      width: 1200,
      height: 560,
      nodes: [...row, node("far", 1100, 200), node("last", 1100, 300), ...corners],
      edges,
    });
    viewport.restoreCamera({ x: 400, y: 280, zoom: 1 });
    await frame();
    return minimap.hidden ? "hidden" : minimap.style.getPropertyValue("translate");
  };
  const caption = {
    ...edge("n0", "n1"),
    head: "none" as const,
    label: "data",
    labelMode: "always" as const,
    points: [{ x: 20, y: 460 }, { x: 140, y: 460 }],
  };
  try {
    assert.equal(await show([]), "");
    const right = node("right", 660, 440), left = node("left", 20, 440);
    assert.equal(await show([right]), "-632px 0px");
    assert.equal(await show([right], [caption]), "0px -410px");
    const top = node("top", 660, 40);
    assert.equal(await show([right, left, top]), "-632px -410px");
    assert.equal(
      await show([right, left, top, node("first", 20, 40)]),
      "hidden",
    );
  } finally {
    viewport.dispose();
    assert.equal(minimap.style.getPropertyValue("translate"), "");
    await browser.happyDOM.close();
  }
});

// The window's --workbench-zoom, as the workbench sets it for its own lengths.
function scaleInterface(win: Window, scale: number) {
  win.document.documentElement.style.setProperty(
    "--workbench-zoom",
    String(scale),
  );
}

for (const scale of [1, 1.5, 2]) {
  Deno.test(`at an interface scale of ${scale} text, targets, drags and the overview grow with the workbench`, async () => {
    const browser = new BrowserWindow();
    const win = browser as unknown as Window & typeof globalThis;
    scaleInterface(win, scale);
    const { canvas, ink, frame } = recordedCanvas(win, 960, 720);
    const { canvas: minimap } = recordedCanvas(win, 144, 90);
    minimap.getBoundingClientRect = () => {
      const { width, height } = minimap;
      return new win.DOMRect(948 - width, 708 - height, width, height);
    };
    const clicks: (string | null)[] = [], cameras: number[] = [];
    const viewport = createNodeGraphViewport({
      canvas,
      minimap,
      grid: "none",
      onSelect: (hit) => clicks.push(hit?.id ?? null),
      onViewportChange: (camera) => cameras.push(camera.zoom),
    });
    const mouse = (target: HTMLElement, type: string, x: number, y: number) =>
      target.dispatchEvent(
        new win.MouseEvent(type, {
          clientX: x,
          clientY: y,
          bubbles: true,
          button: 0,
        }),
      );
    try {
      const card = { ...node("card", 100, 100), width: 160, height: 60 };
      viewport.setScene({
        width: 4000,
        height: 1000,
        nodes: [card, ...[0, 1, 2, 3, 4].map((i) => node(`n${i}`, 2000 + 400 * i, 900))],
        edges: [],
      });
      const camera = { x: 180, y: 130, zoom: 1 };
      viewport.restoreCamera(camera);
      ink.runs.length = 0;
      await frame();

      // The zoom stays the camera's own, and only the size on screen grows.
      assert.deepEqual(cameras, [1]);
      assert.deepEqual(viewport.view(), {
        ...camera,
        width: 960 / scale,
        height: 720 / scale,
      });
      assert.equal(ink.runs.find((run) => run.text === "card")!.size, title * scale);
      const snapshot = viewport.snapshot()!;
      assert.deepEqual(snapshot.camera, camera);
      assert.equal(snapshot.width, 960);
      const left = 480 - 80 * scale, top = 360 - 30 * scale;
      assert.deepEqual(snapshot.nodes[0], {
        id: "card",
        label: "card",
        x: left,
        y: top,
        width: 160 * scale,
        height: 60 * scale,
      });
      close(viewport.worldToScreen(card), { x: left, y: top });
      const point = { x: -123.5, y: 77.25 };
      close(viewport.screenToWorld(viewport.worldToScreen(point)), point);

      for (const x of [left + 1, left + 160 * scale - 1, left - 1]) {
        mouse(canvas, "mousedown", x, 360);
        mouse(canvas, "mouseup", x, 360);
      }
      assert.deepEqual(clicks, ["card", "card", null]);

      // A click that slips by three logical pixels is still a click.
      mouse(canvas, "mousedown", 100, 100);
      mouse(canvas, "mousemove", 100 + 3 * scale, 100);
      assert.equal(viewport.view().x, 180);
      mouse(canvas, "mousemove", 100 + 40 * scale, 100 - 20 * scale);
      mouse(canvas, "mouseup", 100 + 40 * scale, 100 - 20 * scale);
      close(viewport.view(), { x: 140, y: 150 });

      const cursor = { x: 200, y: 150 };
      const held = viewport.screenToWorld(cursor);
      viewport.zoomBy(1.25, cursor);
      close(viewport.worldToScreen(held), cursor);

      assert.deepEqual([minimap.width, minimap.height], [144 * scale, 90 * scale]);
      assert.equal(minimap.hidden, false);
      mouse(minimap, "click", 948 - 72 * scale, 708 - 45 * scale);
      do await frame(); while (viewport.snapshot()!.animating);
      close(viewport.view(), { x: 1900, y: 520 });

      viewport.fit(true);
      await frame();
      const boxes = viewport.snapshot()!.nodes;
      const fitted = Math.min(...boxes.map((box) => box.x));
      assert.ok(Math.abs(fitted - 48 * scale) < 1e-8, `${fitted}`);
    } finally {
      viewport.dispose();
      assert.deepEqual([minimap.width, minimap.height], [144, 90]);
      await browser.happyDOM.close();
    }
  });
}

Deno.test("a new interface scale repaints a canvas of the same size and refits only a fitted camera", async () => {
  const browser = new BrowserWindow();
  const win = browser as unknown as Window & typeof globalThis;
  const { canvas, ink, frame } = recordedCanvas(win, 800, 600);
  const viewport = createNodeGraphViewport({ canvas, grid: "none" });
  const size = async (scale: number) => {
    ink.runs.length = 0;
    scaleInterface(win, scale);
    await frame();
    await frame();
    return ink.runs[0].size;
  };
  try {
    const card = { ...node("card", 0, 0), width: 400, height: 200 };
    viewport.setScene({ width: 400, height: 200, nodes: [card], edges: [] });
    viewport.restoreCamera({ x: 50, y: 40, zoom: 1 });
    assert.equal(await size(1), title);
    assert.equal(await size(2), 2 * title);
    assert.deepEqual(viewport.snapshot()!.camera, { x: 50, y: 40, zoom: 1 });
    viewport.fit(true);
    assert.equal(viewport.view().zoom, (400 - 96) / 400);
    await size(1);
    assert.equal(viewport.snapshot()!.camera.zoom, 1.35);
  } finally {
    viewport.dispose();
    await browser.happyDOM.close();
  }
});

function themed(name: keyof typeof VSCODE_BUILTIN_THEMES) {
  const { colors, type } = VSCODE_BUILTIN_THEMES[name];
  const values = new Map(
    Object.entries(mergeWithDefaults(colors, type)).map(
      ([key, value]) => [colorKeyToCssVar(key), value],
    ),
  );
  return graphPalette(
    { getPropertyValue: (key: string) => values.get(key) ?? "" } as unknown as CSSStyleDeclaration,
  );
}

function contrast(a: string, b: string) {
  const [x, y] = [a, b].map((color) => {
    const [r, g, b] = [1, 3, 5].map((i) => {
      const v = parseInt(color.slice(i, i + 2), 16) / 255;
      return v <= 0.04045 ? v / 12.92 : ((v + 0.055) / 1.055) ** 2.4;
    });
    return 0.2126 * r + 0.7152 * g + 0.0722 * b + 0.05;
  });
  return Math.max(x, y) / Math.min(x, y);
}

Deno.test("the canvas pattern is equally visible in dark, light and high contrast themes, behind the content", () => {
  for (
    const name of [
      "dark2026",
      "light2026",
      "highContrastDark",
      "highContrastLight",
    ] as const
  ) {
    const { background, dots, lines, edge } = themed(name);
    for (
      const [color, ratio] of [
        [dots[0], grid_dot_contrast],
        [dots[1], grid_major_dot_contrast],
        [lines[0], grid_line_contrast],
        [lines[1], grid_major_line_contrast],
      ] as const
    ) {
      const actual = contrast(color, background);
      assert.ok(actual >= ratio && actual < ratio + 0.1, `${name}: ${actual}`);
      assert.ok(actual < contrast(edge, background));
    }
  }
});

Deno.test("grid marks fill whole device pixels in one size, at any zoom, density or pan", () => {
  const palette = themed("dark2026"), width = 420, height = 300;
  for (const style of ["dots", "lines"] as const) {
    for (const density of [1, 1.25, 1.5, 2, 3]) {
      for (const zoom of [0.07, 0.7, 1, 1.3, 4]) {
        const pixels: string[] = [];
        const ctx = {
          canvas: { width, height },
          fillStyle: "",
          save() {},
          restore() {},
          setTransform(...matrix: number[]) {
            assert.deepEqual(matrix, [1, 0, 0, 1, 0, 0]);
          },
          fillRect(x: number, y: number, w: number, h: number) {
            assert.ok([x, y, w, h].every(Number.isInteger));
            for (let j = Math.max(0, y); j < Math.min(height, y + h); ++j) {
              const row = j * width;
              pixels.fill(this.fillStyle, row + Math.max(0, x), row + Math.min(width, Math.max(0, x + w)));
            }
          },
        };
        pixels.length = width * height;
        pixels.fill(palette.background);
        const p = new Paint(ctx as unknown as CanvasRenderingContext2D, palette);
        p.begin(zoom, density);
        gridLayer(p, style, outer_gap, density, -1237, 64);
        const [minor, major] = palette[style];
        const sizes = new Map([[minor, new Set<number>()], [major, new Set<number>()]]);
        const gaps = new Set<number>();
        for (let y = 0; y < height; ++y) {
          const row = pixels.slice(y * width, (y + 1) * width);
          if (!row.includes(palette.background)) continue;
          for (let x = 0, end = 0; x < width; x = end) {
            while (end < width && row[end] === row[x]) ++end;
            if (x && end < width) (sizes.get(row[x]) ?? gaps).add(end - x);
          }
        }
        const label = `${style} at ${density}x, zoom ${zoom}`;
        const mark = (dp: number) => [Math.max(1, Math.round(dp * density))];
        const dots = style === "dots";
        assert.deepEqual([...sizes.get(minor)!], mark(dots ? 2 : 1), label);
        assert.deepEqual([...sizes.get(major)!], mark(dots ? 3 : 1), label);
        assert.ok(Math.min(...gaps) >= 13 * density && Math.max(...gaps) <= 5 * 44 * density, label);
      }
    }
  }
});

Deno.test("a cramped caption keeps its whole quantity instead of a cut word", () => {
  const caption = (label: string, space: number, below = false) => {
    const target = below
      ? node("b", 0, 40 + space)
      : node("b", 100 + space, 0);
    const geometry = new GraphGeometry({
      width: 600,
      height: 200,
      nodes: [node("a", 0, 0), target],
      edges: [{ ...edge("a", "b"), label, labelMode: "always" }],
    });
    const { p, runs } = record(1);
    drawLabel(p, new LinkPresentation(geometry, {}, null), geometry.routes[0], []);
    return runs.map((r) => r.text);
  };
  // Half-em advances at 14px: room for five characters between the cards.
  const space = 5 * body / 2 + 2 * gap + 4 * gap + 2;
  assert.deepEqual(caption("Call ×12", 200), ["Call ×12"]);
  assert.deepEqual(caption("Call ×12", space), ["×12"]);
  assert.deepEqual(caption("36 composedOf", space), ["36"]);
  // A unit stays with its number, and two numbers have no single quantity.
  assert.deepEqual(caption("Busy 9 ms", space), ["9 ms"]);
  assert.ok(caption("3 of 50 stages", space).every((text) => text.endsWith("…")));
  // Too narrow on the wire itself, but clear beside it.
  assert.deepEqual(caption("Call ×12", 36, true), ["×12"]);
});

Deno.test("peer titles share one size below natural scale whatever their length", () => {
  const size = (label: string, zoom: number) =>
    draw({ ...node(label, 0, 0), width: 160, height: 60 }, zoom).runs[0].size;
  for (const zoom of [0.5, 0.625, 0.8]) {
    assert.equal(size("io", zoom), body);
    assert.equal(size("calibration", zoom), body);
  }
  assert.equal(size("io", 1), title);
});

Deno.test("a group title below its header floor uses only an empty strip above the members", () => {
  const titles = (y: number) => {
    const geometry = new GraphGeometry({
      width: 480,
      height: 300,
      nodes: [node("member", 40, y)],
      edges: [],
      groups: [{
        ...group("Baseline", 0, 0, 400, 240),
        shape: "header",
        headerHeight: 40,
      }],
    });
    const { p, runs } = record(0.32);
    drawGroup(
      p,
      geometry.groups[0],
      false,
      false,
      geometry.titleBand(0, p.bandLine, p.zoom),
    );
    return runs.map((r) => r.text);
  };
  assert.deepEqual(titles(64), ["Baseline"]);
  assert.deepEqual(titles(44), []);
});

Deno.test("a larger box reveals its summary and fields before metadata at the same zoom", () => {
  const card: GraphNode = {
    ...node("Reader", 0, 75),
    width: 320,
    shape: "rounded",
    tag: "service",
    subtitle: "Connected",
    rows: ["Read", "Write", "Close"],
  };
  const original = structuredClone(card);
  const { title_height, line_height, section_gap } = projection(1);
  const name = title_height + gap, summary = name + section_gap + line_height;
  const lines = (height: number, subtitle = card.subtitle) =>
    draw({ ...card, height, subtitle }, 1).runs.map((r) => r.text);
  assert.deepEqual(lines(name), ["Reader"]);
  assert.deepEqual(lines(summary), ["Reader", "Connected"]);
  assert.deepEqual(lines(summary, ""), ["Reader", "Read"]);
  assert.deepEqual(lines(summary + line_height), [
    "Reader",
    "Connected",
    "Read",
  ]);
  assert.deepEqual(lines(summary + 2 * line_height), [
    "Reader",
    "Connected",
    "Read",
    "Write",
  ]);
  assert.deepEqual(lines(card_size(0, 0, 3, true, true, true).height), [
    "SERVICE",
    "Reader",
    "Connected",
    "Read",
    "Write",
    "Close",
  ]);
  assert.deepEqual(draw({ ...card, width: 100 }, 0.25, true).runs, []);
  assert.deepEqual(draw({ ...card, height: 60 }, 0.14).runs, []);
  assert.deepEqual(card, original);
});

Deno.test("folded summaries have one outline and a common text inset, even when selected", () => {
  const rows = ["CPU", "GPU", "Auto", "Off"];
  const card: GraphNode = {
    ...node("CudaDispatchMode", 8, 12),
    shape: "state",
    stacked: true,
    tag: "Group · 4",
    rows,
    width: 240,
    height: card_size(0, 0, rows.length, true, false, true).height,
  };
  for (const zoom of [0.625, 1, 1.5, 2]) {
    const { runs, rules, outlines } = draw(card, zoom);
    assert.equal(outlines.length, 1);
    assert.ok(
      outlines[0].top >= card.y && outlines[0].bottom <= card.y + card.height,
    );
    assert.deepEqual(draw(card, zoom, true).runs, runs);
    if (zoom >= 1) {
      assert.deepEqual(runs.map((r) => r.text), [
        "GROUP · 4",
        card.label,
        ...rows,
      ]);
      assert.ok(
        runs.every((r) => r.x === (card.x + inset) * zoom && r.size >= body),
      );
      assert.equal(rules.length, 1);
      assert.ok(
        rules[0] > runs[1].y + runs[1].size / 2 &&
          rules[0] < runs[2].y - runs[2].size / 2,
      );
    }
  }
  const badge = draw({ ...card, badge: "OK" }, 1);
  assert.ok(badge.runs.some((r) => r.text === "OK" && r.y === badge.runs[1].y));
  assert.deepEqual(
    draw({ ...card, hint: "Inspect" }, 1).runs,
    draw(card, 1).runs,
  );
  const roomy = {
    ...card,
    height: card.height + 2 * projection(1).line_height,
  };
  const hinted = draw({ ...roomy, hint: "Inspect" }, 1);
  assert.deepEqual(hinted.runs.slice(0, -1), draw(roomy, 1).runs);
  assert.equal(hinted.runs.at(-1)?.text, "Inspect");
  assert.equal(hinted.runs.at(-1)?.x, hinted.runs[0].x);
});

Deno.test("package tabs keep the supplied count, shared title inset, hit area and top anchor", () => {
  const folder: GraphNode = {
    ...node("IO", 0, 120),
    shape: "folder",
    tag: "Group · 4",
    stacked: true,
    width: 120,
    height: folder_tab_height + card_size(0, 0, 0, false, false, true).height,
  };
  const source = node("input", 0, 0);
  const geometry = new GraphGeometry({
    width: 320,
    height: 240,
    nodes: [source, folder],
    edges: [edge(source.id, folder.id)],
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
  // The count outlives a tab too shallow for text.
  for (const [zoom, count] of [[1.0, folder.tag], [0.72, "4"]] as const) {
    const texts = draw(folder, zoom).runs.map((r) => r.text).sort();
    assert.deepEqual(texts, [count, folder.label]);
  }
});

Deno.test("Reader metrics retain their values, common edge, and vertical rhythm through zoom", () => {
  const rows = ["Processing\t4.8 ms", "I/O\t0.98 ms", "Overlap\t5.7 ms"];
  const size = card_size(
    6 * title / 2,
    metric_width(10 * body / 2, 6 * body / 2),
    rows.length,
    false,
    true,
    true,
  );
  const card = {
    ...node("Reader", 0, 0),
    ...size,
    rows,
    subtitle: "Busy 5.8 ms",
  };
  const original = structuredClone(card);
  let previous: string[] = [];
  for (const zoom of [0.25, 0.5, 0.75, 1, 1.25, 1.5, 1.6, 2]) {
    const { p, runs, alignments, fonts } = draw(card, zoom);
    const labels = runs.map((r) => r.text);
    assert.ok(
      runs.every((r) =>
        r.size >= body && r.y >= r.size / 2 &&
        r.y + r.size / 2 <= card.height * zoom
      ),
    );
    assert.ok(fonts.every((f) => f.endsWith(p.palette.font)));
    if (zoom >= 1) {
      assert.deepEqual(labels, [
        "Reader",
        "Busy 5.8 ms",
        "Processing",
        "4.8 ms",
        "I/O",
        "0.98 ms",
        "Overlap",
        "5.7 ms",
      ]);
      assert.deepEqual(alignments, [
        "left",
        "left",
        "left",
        "right",
        "left",
        "right",
        "left",
        "right",
      ]);
      for (let i = 2; i < runs.length; i += 2) {
        const key = runs[i], value = runs[i + 1];
        assert.equal(key.y, value.y);
        assert.ok(key.x + key.width < value.x - value.width);
        assert.ok(Math.abs(value.x - (card.width - inset) * zoom) <= 0.25);
        assert.ok(key.y - runs[i - 1].y >= (key.size + runs[i - 1].size) / 2);
      }
      const bottom = runs.at(-1)!.y + projection(zoom).line_height * zoom / 2;
      assert.ok(
        Math.abs(card.height * zoom - bottom - inset * zoom) <= 0.25,
        "no empty footer",
      );
    }
    const values = labels.filter((v) => v.endsWith(" ms"));
    assert.ok(
      previous.every((value) => values.includes(value)),
      "zooming in should not hide an admitted value",
    );
    previous = values;
  }
  assert.deepEqual(card, original);
});

Deno.test("a complete name at a smaller role precedes a supplied variant and a shortened prefix", () => {
  const card: GraphNode = {
    ...node("decode_png", 0, 0),
    shape: "lifeline",
    width: 160,
    height: 120,
    compactTitle: "PNG",
    subtitle: "Busy 11.6 ms · 2 calls",
    compactSubtitle: "Busy 11.6 ms",
  };
  const original = structuredClone(card);
  const atFit = draw(card, 0.625).runs;
  assert.deepEqual(atFit.map((r) => [r.text, r.size]), [["decode_png", body], [
    "Busy 11.6 ms",
    body,
  ]]);
  const qualified = { ...card, label: "service::decode_png_with_alpha" };
  assert.deepEqual(draw(qualified, 0.625).runs.map((r) => r.text), [
    "PNG",
    "Busy 11.6 ms",
  ]);
  assert.deepEqual(
    draw({ ...qualified, width: 140 }, 0.625).runs.map((r) => r.text),
    ["PNG"],
  );
  assert.deepEqual(draw(card, 1.75).runs.map((r) => r.text), [
    card.label,
    card.subtitle,
  ]);
  assert.deepEqual(card, original);
});

Deno.test("compact cards and lifelines yield their insets before losing short names", () => {
  for (
    const [label, width, shape] of [
      ["slimcv", 80, "card"],
      ["src", 52, "card"],
      ["input", 68, "lifeline"],
    ] as const
  ) {
    const { runs } = draw(
      { ...node(label, 0, 0), width, height: 48, shape },
      0.625,
    );
    assert.deepEqual(runs.map((r) => [r.text, r.size]), [[label, body]]);
    assert.ok(runs[0].x > 0 && runs[0].x + runs[0].width < width * 0.625);
  }
});

Deno.test("summary zoom recovers the name from the inset and keeps readable rows below a prefix", () => {
  const rows = ["cuda", "cpu", "vulkan", "automatic"];
  // Without an inline tag, the folder has one fewer interior line of space to reclaim.
  for (const [shape, zoom] of [["state", 0.75], ["folder", 0.75]] as const) {
    const card = {
      ...node("CudaDispatchMode", 0, 0),
      shape,
      width: 204,
      height:
        card_size(0, 0, rows.length + 1, shape === "state", true, true).height +
        (shape === "folder" ? folder_tab_height : 0),
      tag: "Group · 4",
      badge: "OK",
      hint: "Inspect",
      subtitle: "9 internal links",
      rows,
    };
    const fit = draw(card, zoom).runs;
    assert.deepEqual(
      fit.map((r) => r.text),
      shape === "folder"
        ? [card.label, "4", card.subtitle, ...rows]
        : ["GROUP · 4", card.label, card.subtitle, ...rows],
    );
    for (const run of fit) {
      if (run.text !== "4") assert.equal(run.x, fit[0].x);
      assert.ok(run.x > 0 && run.x + run.width < card.width * zoom);
      assert.ok(
        run.size >= body - Number.EPSILON * body,
        `${run.text} at ${run.size}px`,
      );
    }
    const long = { ...card, label: "QualifiedName::CudaDispatchMode", width: 240, height: card.height + 48 };
    const summary = draw(long, zoom, true).runs;
    assert.ok(
      summary[0].text.startsWith("Qualified") && summary[0].text.endsWith("…"),
    );
    assert.deepEqual(summary.slice(1).map((r) => r.text), [
      card.subtitle,
      ...rows,
    ]);
  }
});

Deno.test("a prefix identifies a narrow overview card before any support; detail keeps complete fields", () => {
  const card = {
    ...node("decode_png_with_alpha", 0, 0),
    width: 170,
    height: 140,
    subtitle: "Busy 5 ms",
    rows: ["I/O\t2 ms"],
    tag: "stage",
    badge: "3",
  };
  const overview = draw(card, 0.5);
  assert.deepEqual(overview.runs.map((r) => r.text), ["decode_pn…"]);
  assert.deepEqual(overview.rules, []);
  const detail = draw(card, 1);
  assert.deepEqual(detail.runs.map((r) => r.text), [
    "decode_png_with_…",
    "Busy 5 ms",
    "I/O",
    "2 ms",
  ]);
});

Deno.test("a missing metric never leaves a partial number, empty row, or orphaned rule", () => {
  const card = {
    ...node("File", 0, 0),
    height: 160,
    rows: ["Count\t12345678901234567890", "Processing\t7 ms"],
  };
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
      ...node("decode_png_with_alpha", 0, 0),
      shape,
      height: 112,
      width: 192,
      subtitle: "Input",
      tag: "io",
      badge: "42",
      rows: ["Load"],
    };
    const { runs, rules } = draw(card, 0.25);
    assert.deepEqual(runs.map((r) => [r.text, r.size, r.width]), [[
      "deco…",
      body,
      5 * body / 2,
    ]]);
    assert.deepEqual(rules, []);
    assert.deepEqual(draw({ ...card, width: 140 }, 0.25).runs, []);
    assert.deepEqual(draw({ ...card, height: 80 }, 0.25).runs, []);
    assert.deepEqual(
      draw({ ...card, label: "IO", width: 100 }, 0.25).runs.map((r) => r.text),
      ["IO"],
    );
    const accented = { ...card, label: "abce\u0301xyz" };
    assert.deepEqual(draw({ ...accented, width: 140 }, 0.25).runs, []);
    assert.deepEqual(
      draw({ ...accented, width: 240 }, 0.25).runs.map((r) => r.text),
      ["abce\u0301…"],
    );
    const larger = draw(card, 0.4);
    assert.ok(
      larger.runs[0].text.startsWith("deco") && larger.runs[0].size >= body,
    );
  }
});

Deno.test("tags and badges disappear before the full-size name is shortened", () => {
  for (const shape of ["lifeline", "folder", "frame"] as const) {
    const card = {
      ...node("decode_png_with_alpha", 0, 0),
      shape,
      height: 120,
      width: 120,
      tag: "io",
      badge: "2",
    };
    const { runs } = draw(card, 1.25);
    assert.equal(runs.length, 1);
    assert.equal(runs[0].size, projection(1.25).title);
    assert.ok(runs[0].text.startsWith("decode") && runs[0].text.endsWith("…"));
  }
});

Deno.test("lifelines and compartments never draw rules through a title or across a hidden body", () => {
  for (
    const shape of [
      "lifeline",
      "record",
      "compartments",
      "state",
      "profile",
    ] as const
  ) {
    const card = {
      ...node("decode_png", 0, 0),
      shape,
      width: 240,
      height: 56,
      tag: "stage",
      subtitle: "Input",
      rows: ["Load"],
      lowerRows: ["Transform"],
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
  for (
    const shape of [
      "timingBand",
      "figure",
      "oval",
      "folder",
      "component",
      "lollipop",
      "box3d",
      "document",
      "frame",
      "part",
      "person",
      "diamond",
      "hexagon",
      "pill",
      "rect",
    ] as const
  ) {
    const reserved = shape === "figure"
      ? actor_height
      : shape === "lollipop"
      ? lollipop_height
      : shape === "folder"
      ? folder_tab_height
      : shape === "person"
      ? title + leading + inset
      : 0;
    const card = {
      ...node("Read", 0, 0),
      shape,
      width: 300,
      height: 78 + reserved,
      tag: "stage",
      subtitle: "Input",
      hint: "Inspect",
      rows: ["Load"],
      badge: "42",
    };
    const { runs } = draw(card, 0.5);
    assert.deepEqual(runs.map((r) => r.text), ["Read"], shape);
    assert.ok(
      runs[0].y >= runs[0].size / 2 &&
        runs[0].y + runs[0].size / 2 <= card.height * 0.5,
      shape,
    );
  }
});

Deno.test("a full compartment uses the last line for data and only rules visible sections", () => {
  const card: GraphNode = {
    ...node("File", 0, 0),
    shape: "compartments",
    width: 220,
    height: 74,
    rows: ["Name", "Size", "Permissions"],
    lowerRows: ["Open"],
  };
  const { runs, rules } = draw(card, 1);
  assert.deepEqual(runs.map((r) => r.text), ["File", "Name", "Size"]);
  assert.equal(rules.length, 1);
  const expanded = draw({
    ...card,
    height: card_size(0, 0, 4, false, false, true, 3).height,
  }, 1);
  assert.deepEqual(expanded.runs.map((r) => r.text), [
    "File",
    "Name",
    "Size",
    "Permissions",
    "Open",
  ]);
  assert.equal(expanded.rules.length, 2);
  assert.ok(
    expanded.rules[1] > expanded.runs[3].y &&
      expanded.rules[1] < expanded.runs[4].y,
  );
});

Deno.test("short tinted cards keep a readable name; badges yield to names and selection wins over tint", () => {
  const card: GraphNode = {
    ...node("Layer Norm", 0, 0),
    width: 248,
    height: 36,
    tintSurface: true,
    color: "green",
    badge: "42",
    hint: "Inspect",
    subtitle: "Network",
    tag: "layer",
  };
  const { p, runs, fills } = draw(card, 0.68);
  assert.deepEqual(runs.map((r) => r.text), ["Layer Norm"]);
  assert.ok(runs[0].size >= body && fills.includes(p.palette.tint("green")));
  assert.ok(draw(card, 0.68, true).fills.includes(p.palette.selected));
  assert.deepEqual(draw(card, 1).runs.map((r) => r.text), ["Layer Norm", "42"]);
  assert.deepEqual(draw({ ...card, width: 120 }, 1).runs.map((r) => r.text), [
    "Layer Norm",
  ]);
  assert.deepEqual(
    draw({ ...card, height: 72 }, 0.68).runs.map((r) => r.text),
    ["Layer Norm", "Network"],
  );
});

Deno.test("projected group titles precede counts, and short frame tabs still fit their label", () => {
  const group = {
    ...node("Encoder", 0, 0),
    width: 220,
    height: 180,
    count: 123,
    shape: "header" as const,
  };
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
    ...node("Output throughput (frames/s)", 0, 24),
    width: 480,
    height: 260,
    count: 7,
    shape: "header" as const,
    headerHeight: 40,
  };
  const { p, runs, spans } = record(0.46);
  drawGroup(p, group);
  assert.deepEqual(runs.map((r) => [r.text, r.size]), [[group.label, body]]);
  backgroundGuide(
    p,
    { kind: "tick", x: 200, y: 0, x2: 200, y2: 180, width: 0, height: 0 },
    0.46,
    0.5,
  );
  assert.deepEqual(spans, [[0, group.y], [group.y + group.headerHeight, 180]]);
  const cramped = record(0.46);
  drawGroup(cramped.p, { ...group, headerHeight: 34 });
  assert.deepEqual(cramped.runs, []);
  const frame = record(0.62);
  drawGroup(frame.p, { ...group, shape: "frame" });
  assert.deepEqual(frame.runs.map((r) => r.text), [group.label]);
});

Deno.test("projected rows elide only whole graphemes without squeezing or drawing tiny fragments", () => {
  const { p, runs } = record(1.8);
  const lines = ["ABCDEA\u{10400}e\u0301W very long value", "a\r\nb"];
  const size = p.detail.micro, unit = size / p.zoom;
  p.caption(
    lines,
    lines[0],
    50 / p.zoom,
    20 / p.zoom,
    (4.5 * size + 0.25) / p.zoom,
    0,
    "center",
  );
  p.caption(lines, lines[1], 40 / p.zoom, 35 / p.zoom, 2 * unit, 1);
  p.caption(lines, lines[0], 60 / p.zoom, 50 / p.zoom, 2 * unit, 0, "right");
  p.caption(lines, lines[0], 60 / p.zoom, 65 / p.zoom, unit / 4, 0, "right");
  p.caption(
    lines,
    lines[0],
    60 / p.zoom,
    80 / p.zoom,
    (2 * size - 1) / p.zoom,
    0,
    "right",
  );
  assert.deepEqual(runs, [
    {
      text: "ABCDEA\u{10400}…",
      x: 50,
      y: 20,
      size,
      width: 4 * size,
      clip: [50 - 2.25 * size, 4.5 * size],
    },
    { text: "a b", x: 40, y: 35, size, width: 1.5 * size, clip: undefined },
    {
      text: "ABC…",
      x: 60,
      y: 50,
      size,
      width: 2 * size,
      clip: [60 - 2 * size, 2 * size],
    },
  ]);
});

Deno.test("edge labels require summary zoom or compact focus and a sparse scene", () => {
  const link: GraphEdge = {
    ...edge("a", "b"),
    label: "feeds",
    labelMode: "always",
  };
  const scene = {
    width: 600,
    height: 160,
    nodes: [node("a", 0, 0), node("b", 500, 0)],
    edges: [link],
  };
  const geometry = new GraphGeometry(scene);
  const idle = new LinkPresentation(geometry, {}, null);
  const fit = new GraphDetail(0.25),
    compact = new GraphDetail(0.5),
    summary = new GraphDetail(0.75);
  assert.equal(fit.edgeLabel(link, idle), false);
  assert.equal(compact.edgeLabel(link, idle), false);
  assert.equal(summary.edgeLabel(link, idle), true);
  assert.equal(
    compact.edgeLabel(link, new LinkPresentation(geometry, {}, "a")),
    true,
  );
  const many = Array.from(
    { length: 25 },
    (_, i) => ({ ...link, id: `link${i}` }),
  );
  const dense = new GraphGeometry({ ...scene, edges: many });
  const focus = new LinkPresentation(dense, { selectedId: "a" }, many[0].id);
  assert.equal(summary.edgeLabel(many[1], focus), false);
  assert.equal(fit.edgeLabel(many[0], focus), false);
  assert.equal(compact.edgeLabel(many[0], focus), true);
  assert.equal(
    compact.edgeLabel({ ...many[0], labelMode: "none" }, focus),
    false,
  );
});

Deno.test("letterboxed overview uses the same nonzero world origin for painting and recentering", () => {
  const camera = overview(
    { x: -40, y: 120, width: 400, height: 100 },
    208,
    108,
  );
  close(project(camera, 208, 108, { x: -40, y: 120 }), { x: 4, y: 29 });
  close(unproject(camera, 208, 108, { x: 204, y: 79 }), { x: 360, y: 220 });
});

Deno.test("incident mode reveals only focus, hover and explicit links, not a pair of text matches", () => {
  const geometry = new GraphGeometry({
    width: 1000,
    height: 300,
    nodes: [
      node("a", 0, 0),
      node("b", 200, 0),
      node("c", 400, 0),
      node("d", 600, 0),
    ],
    edges: [edge("a", "b"), edge("b", "c"), edge("c", "d")],
  });
  const state = {
    links: "incident" as const,
    highlightedNodes: new Set(["a", "b"]),
  };
  const hidden = new LinkPresentation(geometry, state, null);
  const marked = new LinkPresentation(geometry, {
    ...state,
    diagnostics: new Map([["bc", "warning"]] as const),
  }, null);
  assert.deepEqual(marked.visible, []);
  assert.equal(marked.active.size, 0);
  const point = geometry.anchor("ab")!;
  assert.equal(geometry.pick(point, 1, hidden.visible, null), null);
  const hover = new LinkPresentation(geometry, state, "b");
  assert.deepEqual(hover.visible.map((r) => r.edge.id), ["ab", "bc"]);
  assert.deepEqual(geometry.pick(point, 1, hover.visible, "b"), {
    kind: "edge",
    id: "ab",
  });
  const mixed = new LinkPresentation(geometry, {
    ...state,
    selectedId: "d",
    highlightedEdges: new Set(["ab"]),
  }, null);
  assert.deepEqual(mixed.visible.map((r) => r.edge.id), ["ab", "cd"]);
  const all = new LinkPresentation(geometry, { links: "all" }, null);
  assert.deepEqual(all.visible.map((r) => r.edge.id), ["ab", "bc", "cd"]);
});

Deno.test("picking prioritizes uppermost nodes, then nearest visible lane with stable hover ties", () => {
  const edges = [10, 14, 14].map((y, i) => ({
    ...edge("left", "right"),
    id: String(i),
    points: [{ x: -100, y }, { x: 300, y }],
  }));
  const scene = {
    width: 400,
    height: 220,
    nodes: [node("left", -90, 0), node("above", -80, 5), node("right", 240, 0)],
    edges,
  };
  const nearest = new GraphGeometry({ ...scene, edgePicking: "nearest" });
  assert.equal(
    nearest.pick({ x: -20, y: 14 }, 1, nearest.routes, "2")?.id,
    "above",
  );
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
    {
      ...node("w", 300, 0),
      label: "WWWWWWWW",
      rows: ["Processing\t123.45 ms", "I/O\t6 ms"],
    },
  ];
  const scene = {
    width: 640,
    height: 300,
    nodes,
    intrinsicSizing: true,
    edges: [{ ...edge("i", "w"), points }],
  };
  const original = structuredClone(scene);
  const authored = new GraphGeometry(scene);
  assert.deepEqual(authored.nodes, nodes);
  assert.deepEqual(authored.routes[0].points, points);
  const layout = new GraphGeometry({ ...scene, edges: [] });
  assert.ok(layout.nodes[1].width > layout.nodes[0].width);
  assert.ok(
    layout.nodes[1].height >=
      title + leading + 2 * (body + leading) + 2 * inset,
  );
  const { runs } = draw(layout.nodes[1], 1);
  assert.equal(runs.at(-1)?.text, "6 ms");
  assert.deepEqual(scene, original);
});

Deno.test("flow marks frame a single centered name and retain their silhouettes on selection", () => {
  const shapes = [
    "flow_process",
    "flow_store",
    "flow_io",
    "flow_subprocess",
  ] as const;
  const nodes = shapes.map((shape, i) => ({
    ...node(shape, 24, i * 100 + 12),
    shape,
    label: "Read",
    tag: "hidden",
    badge: "hidden",
    rows: ["hidden"],
    color: "green" as const,
    tintSurface: true,
  }));
  const layout = new GraphGeometry({
    width: 300,
    height: 420,
    nodes,
    edges: [],
    intrinsicSizing: true,
  });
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
    if (n !== io) {
      assert.equal(
        layout.pick({ x: n.x + 1, y: n.y + 1 }, 1, [], null)?.id,
        n.id,
      );
    }
  }
  const open = draw(store, 1, true);
  assert.deepEqual(open.rules, [store.y, store.y + store.height]);
  assert.deepEqual(open.outlines, []);
  assert.deepEqual(draw(sub, 1, true).spans, [[sub.y, sub.y + sub.height], [
    sub.y,
    sub.y + sub.height,
  ]]);
});

Deno.test("input/output links and picking follow opposite slants, including self-links", () => {
  const io = { ...node("read", 40, 30), shape: "flow_io" as const, height: 80 };
  const layout = new GraphGeometry({
    width: 500,
    height: 180,
    nodes: [io, node("done", 360, 50)],
    edges: [edge("read", "done"), edge("read", "read")],
  });
  const right = io.x + io.width;
  close(layout.routes[0].points[0], {
    x: right - inset / 2,
    y: io.y + io.height / 2,
  });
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
  for (
    const shape of ["diamond", "oval", "hexagon", "folder", "document"] as const
  ) {
    const above = { ...below, id: "above", shape };
    const geometry = new GraphGeometry({
      width: 300,
      height: 200,
      nodes: [below, above],
      edges: [],
    });
    const corner = shape === "folder" || shape === "document"
      ? { x: 196, y: 2 }
      : { x: 4, y: 4 };
    assert.equal(geometry.pick(corner, 1, [], null)?.id, "below", shape);
    const center = { x: 100, y: 60 };
    assert.equal(geometry.pick(center, 1, [], null)?.id, "above", shape);
    assert.equal(
      geometry.pick(center, 1, [], null, [below])?.id,
      "below",
      shape,
    );
  }
});

Deno.test("small target expansion yields to a real wire and picks the nearest neighbor", () => {
  const nodes = [20, 36].map((x) => ({
    ...node(String(x), x, 20),
    width: 8,
    height: 8,
  }));
  const geometry = new GraphGeometry({
    width: 120,
    height: 60,
    nodes,
    edges: [{
      ...edge("20", "36"),
      points: [{ x: 0, y: 32 }, { x: 90, y: 32 }],
    }],
  });
  const pick = (x: number, y: number) =>
    geometry.pick({ x, y }, 1, geometry.routes, null);
  assert.equal(pick(30, 20)?.id, "20");
  assert.equal(pick(35, 20)?.id, "36");
  assert.equal(pick(30, 32)?.kind, "edge");
  assert.equal(pick(30, 8), null);
  assert.equal(
    geometry.pick(
      { x: 30, y: 8 },
      1,
      geometry.routes,
      null,
      undefined,
      touch_target,
    )?.id,
    "20",
  );
  assert.equal(geometry.pick({ x: 30, y: 8 }, 0.5, [], null)?.id, "20");
  assert.equal(geometry.pick({ x: 30, y: 20 }, 2.5, [], null), null);
  assert.equal(geometry.pick({ x: 32, y: 20 }, 0.0001, [], null), null);
  assert.equal(geometry.pick({ x: 10000, y: 20 }, 0.0001, [], null)?.id, "36");
});

Deno.test("cubic picking and projected anchors follow the curve rather than its control polygon", () => {
  const geometry = new GraphGeometry({
    width: 400,
    height: 300,
    nodes: [],
    edges: [{
      ...edge("a", "b"),
      route: "bezier",
      points: [{ x: 0, y: 0 }, { x: 0, y: 200 }, { x: 200, y: 200 }, {
        x: 200,
        y: 0,
      }],
    }],
  });
  const anchor = geometry.anchor("ab")!;
  close(anchor, { x: 100, y: 150 });
  assert.equal(geometry.pick(anchor, 4, geometry.routes, null)?.id, "ab");
  assert.equal(
    geometry.pick({ x: 100, y: 200 }, 1, geometry.routes, null),
    null,
  );
});

Deno.test("automatic routes skirt obstructing cards and remain pickable", () => {
  const geometry = new GraphGeometry({
    width: 500,
    height: 120,
    nodes: [node("a", 0, 30), node("b", 400, 30), node("c", 200, 30)],
    edges: [edge("a", "b")],
  });
  const anchor = geometry.anchor("ab")!;
  assert.ok(anchor.y < 30 || anchor.y > 70);
  assert.equal(geometry.pick(anchor, 1, geometry.routes, null)?.id, "ab");
  assert.equal(
    geometry.pick({ x: 250, y: 50 }, 1, geometry.routes, null)?.id,
    "c",
  );
});

Deno.test("shared parity: node_graph_geometry.json", () => {
  const fixture = JSON.parse(
    Deno.readTextFileSync(
      new URL(
        "../../../../tests/parity/node_graph_geometry.json",
        import.meta.url,
      ),
    ),
  );
  const near = (actual: number, expected: number, label: string) => {
    assert.ok(
      Math.abs(actual - expected) <= 1e-6,
      `${label}: expected ${expected}, got ${actual}`,
    );
  };
  for (const c of fixture.anchor_margin) {
    near(anchor_margin(c.args[0]), c.expected, `anchor_margin(${c.args})`);
  }
  for (const c of fixture.slot_offset) {
    near(
      slot_offset(c.args[0], c.args[1]),
      c.expected,
      `slot_offset(${c.args})`,
    );
  }
  for (const c of fixture.self_loop_delta) {
    near(
      self_loop_delta(c.args[0]),
      c.expected,
      `self_loop_delta(${c.args})`,
    );
  }
  for (const c of fixture.lane_offset) {
    near(
      lane_offset(c.args[0], c.args[1]),
      c.expected,
      `lane_offset(${c.args})`,
    );
  }
  for (const c of fixture.shape_width_for_span) {
    near(
      shape_width_for_span(c.args[0], c.args[1], c.args[2]),
      c.expected,
      `shape_width_for_span(${c.args})`,
    );
  }
  for (const c of fixture.bezier_tension) {
    near(
      bezier_tension(c.args[0], c.args[1], c.args[2]),
      c.expected,
      `bezier_tension(${c.args})`,
    );
  }
  for (const c of fixture.cubic_point) {
    const p = cubic_point(
      c.args[0],
      c.args[1],
      c.args[2],
      c.args[3],
      c.args[4],
      c.args[5],
      c.args[6],
      c.args[7],
      c.args[8],
    );
    close(p, { x: c.expected[0], y: c.expected[1] });
  }
  for (const c of fixture.cubic_tangent) {
    const v = cubic_tangent(
      c.args[0],
      c.args[1],
      c.args[2],
      c.args[3],
      c.args[4],
      c.args[5],
      c.args[6],
      c.args[7],
      c.args[8],
    );
    close(v, { x: c.expected[0], y: c.expected[1] });
  }
  for (const c of fixture.step_overlaps_rect) {
    assert.equal(
      step_overlaps_rect(
        c.args[0],
        c.args[1],
        c.args[2],
        c.args[3],
        c.args[4],
        c.args[5],
        c.args[6],
        c.args[7],
      ),
      c.expected,
      `step_overlaps_rect(${c.args})`,
    );
  }
  for (const c of fixture.inside_rounded_rect) {
    assert.equal(
      inside_rounded_rect(
        c.args[0],
        c.args[1],
        c.args[2],
        c.args[3],
        c.args[4],
      ),
      c.expected,
      `inside_rounded_rect(${c.args})`,
    );
  }
  for (const c of fixture.segment_distance_sq) {
    near(
      segment_distance_sq(
        c.args[0],
        c.args[1],
        c.args[2],
        c.args[3],
        c.args[4],
        c.args[5],
      ),
      c.expected,
      `segment_distance_sq(${c.args})`,
    );
  }
  for (const c of fixture.figure_anchors) {
    const fig: GraphNode = {
      ...node("fig", c.node.x, c.node.y),
      width: c.node.width,
      height: c.node.height,
      shape: "figure",
    };
    const out = { x: 0, y: 0 };
    placeAnchor(fig, c.side, out, c.offset);
    close(out, { x: c.expected[0], y: c.expected[1] });
  }
});
