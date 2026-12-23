import * as design from "../../theme/generated/designScale.ts";
import {
  grid_dot,
  grid_edge,
  grid_major_dot,
  grid_major_every,
  grid_mark,
  grid_pitch,
  project_dash,
} from "../../theme/generated/visualLayout.ts";
import { clamp } from "./camera.ts";
import { barBounds, type LayoutGroup } from "./geometry.ts";
import type { Paint } from "./paint.ts";
import { groupHeaderBounds } from "./routing.ts";
import type { GraphGrid, GraphGuide, GraphRect } from "./types.ts";

/** The pattern on an empty canvas, in whole device pixels. The graph origin
 * lies at (tx, ty), and density is the number of them in a logical pixel. */
export function gridLayer(
  p: Paint,
  style: GraphGrid,
  step: number,
  density: number,
  tx: number,
  ty: number,
) {
  if (style === "none") return;
  const { zoom, ctx: c, palette } = p;
  const { width, height } = c.canvas;
  const pitch = grid_pitch(step, zoom) * zoom * density;
  // Where the visible marks start along an axis, counting every so many.
  function marks(origin: number, length: number, mark: number, every = 1) {
    const stride = pitch * every, edges: number[] = [];
    const last = Math.ceil((length - origin) / stride);
    for (let i = Math.floor(-origin / stride); i <= last; ++i) {
      edges.push(origin + grid_edge(i * every, pitch, mark));
    }
    return edges;
  }
  const [minor, major] = palette[style];
  c.save();
  c.setTransform(1, 0, 0, 1, 0, 0);
  if (style === "lines") {
    const line = grid_mark(design.stroke, density);
    for (const every of [1, grid_major_every]) {
      c.fillStyle = every === 1 ? minor : major;
      for (const x of marks(tx, width, line, every)) c.fillRect(x, 0, line, height);
      for (const y of marks(ty, height, line, every)) c.fillRect(0, y, width, line);
    }
  } else {
    // Full columns, then the canvas between the rows, leave dots where they
    // cross. A large canvas has hundreds of either, but tens of thousands of dots.
    const dot = grid_mark(grid_dot, density);
    c.fillStyle = minor;
    for (const x of marks(tx, width, dot)) c.fillRect(x, 0, dot, height);
    c.fillStyle = palette.background;
    const rows = marks(ty, height, dot);
    for (let i = 1; i < rows.length; ++i) {
      const gap = rows[i - 1] + dot;
      c.fillRect(0, gap, width, rows[i] - gap);
    }
    const large = grid_mark(grid_major_dot, density);
    const majors = marks(ty, height, large, grid_major_every);
    c.fillStyle = major;
    for (const x of marks(tx, width, large, grid_major_every)) {
      for (const y of majors) c.fillRect(x, y, large, large);
    }
  }
  c.restore();
}

export function drawGroup(
  p: Paint,
  g: LayoutGroup,
  hovered = false,
  selected = false,
  band = 0,
) {
  const { ctx: c, palette, zoom, detail } = p;
  const { x, y, width: w, height: h, label, shape } = g;
  const role = g.color ?? "neutral";
  const group = palette.group(role);
  const border = selected
    ? palette.selection
    : hovered
    ? palette.hover
    : group.border;
  const headerFill = selected ? palette.selected : palette.groupHeader;
  if (g.dashed) {
    c.setLineDash([project_dash(5, zoom) / zoom, project_dash(4, zoom) / zoom]);
  }
  const lane = shape === "lane";
  const rim = p.outline(selected, hovered);
  p.box(
    x,
    y,
    w,
    h,
    shape === "frame"
      ? 0
      : p.radius(lane ? design.inset / 2 : 2 * design.radius + design.unit / 2),
    group.fill,
    border,
    rim,
  );
  if (g.dashed) c.setLineDash([]);
  const { gap, leading, radius, stroke } = design;
  const pad = detail.padding;
  if (lane) {
    const column = clamp(g.laneWidth ?? w * 0.28, 0, w);
    const width = column - 2 * pad;
    const title = p.heading(g, label, width, h, true);
    if (!title) return;
    p.groupHeaders.push({ x, y, width: column, height: h });
    if (detail.compact) {
      p.line(
        x + column,
        y + rim,
        x + column,
        y + h - rim,
        palette.rule,
        p.stroke(1.1 * stroke),
      );
    }
    p.ink(title, x + pad, y + h / 2, width);
    return;
  }
  const header = groupHeaderBounds(g);
  p.groupHeaders.push(header);
  if (shape === "frame") {
    const required = (detail.micro + leading + 2 * stroke) / zoom;
    const height = Math.min(
      h,
      clamp(required, header.height, header.height + gap),
    );
    if (height < p.bandLine) return;
    const title = height >= required ? "micro" : "compact";
    if (!p.canCaption(g, label, w - 2 * pad, title)) return;
    const tab = Math.min(
      w,
      Math.max(header.width, p.captionWidth(g, label, title) + 2 * pad),
    );
    header.width = tab;
    header.height = height;
    if (detail.compact) {
      // Only stroke the seam inside the frame, even when the tab spans a whole side.
      const rule = p.stroke(stroke);
      const side = w - tab > rim + rule / 2, base = h - height > rim + rule / 2;
      const left = x + rim, top = y + rim;
      const right = x + (side ? tab : w - rim),
        bottom = y + (base ? height : h - rim);
      const cut = bottom - Math.min(2 * gap, (bottom - top) / 2);
      c.beginPath();
      c.moveTo(left, top);
      c.lineTo(right, top);
      c.lineTo(right, cut);
      c.lineTo(right - design.inset, bottom);
      c.lineTo(left, bottom);
      c.fillStyle = headerFill;
      c.fill();
      c.beginPath();
      c.moveTo(right, side ? top : cut);
      if (side) c.lineTo(right, cut);
      c.lineTo(right - design.inset, bottom);
      if (base) c.lineTo(left, bottom);
      c.strokeStyle = border;
      c.lineWidth = rule;
      c.stroke();
    }
    p.caption(g, label, x + pad, y + height / 2, tab - 2 * pad, title);
    return;
  }
  // A title may also use the empty strip that the caller found above the members.
  const height = header.height = Math.max(header.height, band),
    mid = y + height / 2;
  const width = w - 2 * pad;
  const title = p.heading(g, label, width, height, true);
  if (!title) return;
  if (shape === "header" && detail.compact) {
    const rule = p.stroke(stroke);
    const seam = h - height > rim + rule / 2;
    const bottom = seam ? height : h - rim;
    p.box(
      x + rim,
      y + rim,
      w - 2 * rim,
      bottom - rim,
      Math.max(0, p.radius(2 * radius) - rim),
      headerFill,
    );
    if (seam) {
      c.fillRect(x + rim, mid, w - 2 * rim, height / 2);
      p.line(x + rim, y + height, x + w - rim, y + height, palette.rule, rule);
    }
    p.box(
      x + Math.max(gap, rim),
      y + height * 0.2,
      design.unit - stroke,
      height * 0.6,
      p.radius(design.unit / 2),
      palette.ink(palette.color(role)),
    );
    if (
      g.count && detail.full && height * zoom >= detail.micro + leading + gap
    ) {
      p.badge(g, String(g.count), x + w - pad, mid, width - p.advance(title));
    }
  }
  const center = shape === "boundary";
  p.ink(
    title,
    center ? x + w / 2 : x + pad,
    mid,
    width,
    center ? "center" : "left",
  );
}

function drawBar(p: Paint, d: GraphGuide, scale: number) {
  const { fill, border } = p.palette.bar(d.colorRole);
  const rounded = barBounds(d, scale, p.barBox);
  const { x, y, width, height } = p.barBox;
  if (rounded) {
    p.box(x, y, width, height, p.radius(2), fill, border, p.stroke(1.2));
  } else {
    p.ctx.fillStyle = border;
    p.ctx.fillRect(x, y, width, height);
  }
}

// Record the ink, so the overview can stay clear of it.
function guideCaption(
  p: Paint,
  d: GraphGuide,
  x: number,
  y: number,
  width: number,
  role: "micro" | "tick",
  align: "left" | "center" | "right",
) {
  const { label } = d;
  if (!label || !p.canCaption(d, label, width, role)) return;
  const ink = Math.min(width, p.captionWidth(d, label, role));
  const height = (p.detail.micro + design.leading) / p.zoom;
  p.guideLabels.push({
    x: align === "left" ? x : align === "right" ? x - ink : x - ink / 2,
    y: y - height / 2,
    width: ink,
    height,
  });
  p.caption(d, label, x, y, width, role, align, p.palette.secondary);
}

/** The label chip above a message arrow, or undefined without readable text. */
export function arrowLabel(p: Paint, d: GraphGuide): GraphRect | undefined {
  const { label } = d, { detail, zoom } = p;
  if (d.kind !== "arrow" || !label || !detail.summary) return;
  const width = Math.min(
    design.card_max_width / 2,
    p.captionWidth(d, label, "micro") * zoom + design.inset,
  ) / zoom;
  if (!p.canCaption(d, label, width - 2 * design.gap / zoom, "micro")) return;
  const height = (detail.micro + design.leading + design.gap) / zoom;
  return {
    x: (d.x + d.x2) / 2 - width / 2,
    y: (d.y + d.y2) / 2 - design.gap / zoom - height,
    width,
    height,
  };
}

export function backgroundGuide(
  p: Paint,
  d: GraphGuide,
  scale: number,
  lineAlpha: number,
) {
  const { ctx: c, palette, detail } = p;
  const { x, y, x2, y2, label } = d;
  if (d.kind === "bar") {
    drawBar(p, d, scale);
  } else if (d.kind === "baseline" || d.kind === "tick") {
    const alpha = c.globalAlpha;
    c.globalAlpha = lineAlpha;
    const pen = p.stroke(1);
    if (d.kind === "tick" && x === x2 && p.groupHeaders.length) {
      // Header bands are sorted by top, so overlapping panels cut out a single span.
      let top = Math.min(y, y2);
      const end = Math.max(y, y2);
      for (const h of p.groupHeaders) {
        if (h.y >= end) break;
        if (
          x < h.x || x > h.x + h.width || h.y + h.height <= top || h.height <= 0
        ) continue;
        if (top < h.y) p.line(x, top, x, h.y, palette.muted, pen);
        top = h.y + h.height;
      }
      if (top < end) p.line(x, top, x, end, palette.muted, pen);
    } else {
      p.line(x, y, x2, y2, palette.muted, pen);
    }
    c.globalAlpha = alpha;
    if (!label || !detail.compact) return;
    if (d.kind === "baseline") {
      if (!d.height || d.height >= detail.lineHeight) {
        guideCaption(p, d, x - 10, y, (d.width || 148) - 14, "micro", "right");
      }
    } else {
      guideCaption(p, d, x2, y2 + detail.lineHeight, 148, "tick", "center");
    }
  } else if (d.kind === "axis") {
    p.line(x, y, x2, y2, palette.edge, p.stroke(1.5));
    p.marker(d, { x: x2, y: y2 }, "open_arrow", palette.edge, 8 / p.zoom);
    if (detail.compact) {
      guideCaption(p, d, x2 + 2 * design.gap, y2, 148, "micro", "left");
    }
  }
}

export function foregroundGuide(p: Paint, d: GraphGuide) {
  const { palette } = p;
  const { x, y, x2, y2, label } = d;
  if (d.kind === "start" || d.kind === "end") {
    const initial = d.kind === "start";
    const radius = initial ? 8 : 10;
    const trim = initial ? radius : radius + design.stroke;
    const dx = x2 - x, dy = y2 - y, length = Math.hypot(dx, dy);
    if (length > trim) {
      const from = { x, y }, tip = { x: x2, y: y2 };
      const end = initial ? from : tip;
      const offset = (initial ? trim : -trim) / length;
      end.x += dx * offset;
      end.y += dy * offset;
      p.line(from.x, from.y, tip.x, tip.y, palette.edge, p.stroke(1.5));
      p.marker(
        from,
        tip,
        "open_arrow",
        palette.edge,
        Math.min(8 / p.zoom, length - trim),
      );
    }
    if (initial) {
      p.dot(x, y, radius, palette.text);
    } else {
      p.dot(x2, y2, radius, palette.background, palette.text, p.stroke(1.6));
      p.dot(x2, y2, 5.5, palette.text);
    }
  } else if (d.kind === "arrow") {
    const color = palette.ink(palette.colors.accent);
    p.line(x, y, x2, y2, color, p.stroke(1.5));
    p.marker(d, { x: x2, y: y2 }, "filled_arrow", color, 7 / p.zoom);
    const box = arrowLabel(p, d);
    if (box) {
      p.box(
        box.x,
        box.y,
        box.width,
        box.height,
        p.radius(design.radius),
        palette.card,
        palette.border,
        p.stroke(design.stroke),
      );
      p.caption(
        d,
        label,
        box.x + box.width / 2,
        box.y + box.height / 2,
        box.width - 2 * design.gap / p.zoom,
        "micro",
        "center",
      );
    }
  }
}
