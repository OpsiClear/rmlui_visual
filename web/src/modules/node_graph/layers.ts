import { clamp } from "./camera.ts";
import type { LayoutGroup } from "./geometry.ts";
import type { Paint } from "./paint.ts";
import type { GraphGrid, GraphGuide, GraphRect } from "./types.ts";

export function gridLayer(
  p: Paint,
  bounds: GraphRect,
  style: GraphGrid,
  gridStep: number,
) {
  if (style === "none") return;
  const { zoom, ctx: c, palette } = p;
  let step = Math.max(8, gridStep);
  while (step * zoom < 16) step *= 2;
  while (step * zoom > 44) step /= 2;
  const left = Math.floor(bounds.x / step), top = Math.floor(bounds.y / step);
  const right = Math.ceil((bounds.x + bounds.width) / step),
    bottom = Math.ceil((bounds.y + bounds.height) / step);
  const radius = clamp(0.68 / Math.max(0.35, zoom), 0.55, 1.8);
  c.save();
  c.fillStyle = palette.muted;
  c.strokeStyle = palette.muted;
  // Batch the minor and major grid separately to avoid a state change per dot.
  for (let major = 0; major <= 1; ++major) {
    c.globalAlpha =
      (major ? palette.light ? 56 : 34 : palette.light ? 30 : 18) / 255;
    c.beginPath();
    if (style === "dots") {
      const r = major ? radius * 1.45 : radius;
      for (let x = left; x <= right; ++x) {
        for (let y = top; y <= bottom; ++y) {
          if ((x % 5 === 0 && y % 5 === 0) === !!major) {
            c.rect(x * step - r, y * step - r, r * 2, r * 2);
          }
        }
      }
      c.fill();
    } else {
      c.globalAlpha *= major ? 0.5 : 0.45;
      c.lineWidth = (major ? 1 : 0.7) / zoom;
      for (let x = left; x <= right; ++x) {
        if ((x % 5 === 0) !== !!major) continue;
        c.moveTo(x * step, top * step);
        c.lineTo(x * step, bottom * step);
      }
      for (let y = top; y <= bottom; ++y) {
        if ((y % 5 === 0) !== !!major) continue;
        c.moveTo(left * step, y * step);
        c.lineTo(right * step, y * step);
      }
      c.stroke();
    }
  }
  c.restore();
}

export function drawGroup(p: Paint, g: LayoutGroup) {
  const { ctx: c, palette, zoom, detail } = p;
  const { x, y, width: w, height: h, label, shape } = g;
  const role = g.color ?? "neutral", accent = palette.color(role);
  const { fill, border } = palette.group(role);
  if (g.dashed) {
    const scale = clamp(zoom, 0.35, 1.35);
    c.setLineDash([
      Math.max(1.5, 5 * scale) / zoom,
      Math.max(1.5, 4 * scale) / zoom,
    ]);
  }
  const lane = shape === "lane";
  p.box(
    x,
    y,
    w,
    h,
    p.radius(shape === "frame" || lane ? 6 : 10),
    fill,
    lane ? palette.border : border,
    p.stroke(lane ? 1.2 : 1.15),
  );
  if (g.dashed) c.setLineDash([]);
  if (shape === "frame") {
    const required = (detail.micro + 6) / zoom;
    const height = Math.min(h, clamp(required, 24, 32));
    const pad = Math.max(8, 4 / zoom), inset = 2 * pad + 4;
    if (height < 20 / zoom) return;
    const title = height >= required ? "micro" : "compact";
    if (!p.canCaption(g, label, w - inset, title)) return;
    const tab = Math.min(
      w,
      Math.max(
        96,
        label.length * 8 + 28,
        p.captionWidth(g, label, title) + inset + 1,
      ),
    );
    if (detail.tier !== "silhouette") {
      c.beginPath();
      c.moveTo(x, y);
      c.lineTo(x + tab, y);
      c.lineTo(x + tab, y + height - 8);
      c.lineTo(x + tab - 10, y + height);
      c.lineTo(x, y + height);
      c.closePath();
      c.fillStyle = palette.groupHeader;
      c.fill();
      c.stroke();
    }
    p.caption(g, label, x + pad, y + height / 2, tab - inset, title);
    return;
  }
  if (lane) {
    const column = Math.min(156, w * 0.28), pad = Math.max(10, 4 / zoom);
    const title = p.heading(g, label, column - 2 * pad, h, true);
    if (!title) return;
    if (detail.tier !== "silhouette") {
      p.line(x + column, y, x + column, y + h, palette.border, p.stroke(1.1));
    }
    p.caption(g, label, x + pad, y + h / 2, column - 2 * pad, title);
    return;
  }
  const height = Math.min(h, g.headerHeight ?? 40), mid = y + height / 2;
  const pad = Math.max(14, 6 / zoom), width = w - pad - detail.padding;
  const title = p.heading(g, label, width, height, true);
  if (!title) return;
  if (shape === "header" && detail.tier !== "silhouette") {
    p.box(x + 1, y + 1, w - 2, height - 1, p.radius(9), palette.groupHeader);
    c.fillRect(x + 1, mid, w - 2, height / 2);
    p.line(x + 1, y + height, x + w - 1, y + height, border, p.stroke(1));
    p.box(x + 4, y + height * 0.2, 3, height * 0.6, p.radius(1.5), accent);
    if (g.count && detail.full && height >= detail.lineHeight + 4 / zoom) {
      p.badge(
        g,
        String(g.count),
        x + w - detail.padding,
        mid,
        width - p.captionWidth(g, label, title),
        border,
      );
    }
  }
  const center = shape === "boundary";
  p.caption(
    g,
    label,
    center ? x + w / 2 : x + pad,
    mid,
    width,
    title,
    center ? "center" : "left",
  );
}

// Native tiny rounded corners have two chords per quadrant. Below this diameter
// the one-device-pixel feather has no interior and the canvas draws a solid mark.
const minRoundedDiameter = 1 / Math.cos(Math.PI / 8);

function drawBar(p: Paint, d: GraphGuide, scale: number) {
  const { fill, border } = p.palette.bar(d.colorRole);
  const w = Math.max(1, d.width), h = Math.max(1, d.height);
  if (Math.min(w, h) * scale >= minRoundedDiameter) {
    p.box(d.x, d.y, w, h, p.radius(2), fill, border, p.stroke(1.2));
    return;
  }
  const left = Math.round(d.x * scale), top = Math.round(d.y * scale);
  const width = Math.max(1, Math.round((d.x + w) * scale) - left);
  const height = Math.max(1, Math.round((d.y + h) * scale) - top);
  p.ctx.fillStyle = border;
  p.ctx.fillRect(left / scale, top / scale, width / scale, height / scale);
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
    p.line(x, y, x2, y2, palette.muted, p.stroke(1));
    c.globalAlpha = alpha;
    if (!label || detail.tier === "silhouette") return;
    if (d.kind === "baseline") {
      if (!d.height || d.height >= detail.lineHeight) {
        p.caption(
          d,
          label,
          x - 10,
          y,
          (d.width || 148) - 14,
          "micro",
          "right",
          palette.secondary,
        );
      }
    } else {
      p.caption(
        d,
        label,
        x2,
        y2 + detail.lineHeight,
        148,
        "tick",
        "center",
        palette.secondary,
      );
    }
  } else if (d.kind === "axis") {
    p.line(x, y, x2, y2, palette.edge, p.stroke(1.5));
    p.marker(d, { x: x2, y: y2 }, "open_arrow", palette.edge, 8 / p.zoom);
    if (detail.tier !== "silhouette") {
      p.caption(d, label, x2 + 8, y2, 148, "micro", "left", palette.secondary);
    }
  }
}

export function foregroundGuide(p: Paint, d: GraphGuide) {
  const { palette, detail } = p;
  const { x, y, x2, y2, label } = d;
  if (d.kind === "start") {
    p.dot(x, y, 8, palette.text);
    p.line(x + 8, y, x2, y2, palette.edge, p.stroke(1.5));
    p.marker(
      { x: x + 8, y },
      { x: x2, y: y2 },
      "open_arrow",
      palette.edge,
      8 / p.zoom,
    );
  } else if (d.kind === "end") {
    p.line(x, y, x2 - 11, y2, palette.edge, p.stroke(1.5));
    p.marker(d, { x: x2 - 11, y: y2 }, "open_arrow", palette.edge, 8 / p.zoom);
    p.dot(x2, y2, 10, palette.background, palette.text, p.stroke(1.6));
    p.dot(x2, y2, 5.5, palette.text);
  } else if (d.kind === "arrow") {
    const color = palette.ink(palette.colors.accent);
    p.line(x, y, x2, y2, color, p.stroke(1.5));
    p.marker(d, { x: x2, y: y2 }, "filled_arrow", color, 7 / p.zoom);
    if (label && detail.summary) {
      const mx = (x + x2) / 2, my = (y + y2) / 2;
      const width = Math.min(
        210,
        p.captionWidth(d, label, "micro") + 12 / p.zoom,
      );
      const inner = width - 8 / p.zoom, height = detail.lineHeight;
      if (!p.canCaption(d, label, inner, "micro")) return;
      p.box(
        mx - width / 2,
        my - height - 2,
        width,
        height,
        p.radius(7),
        palette.card,
        palette.border,
        p.stroke(1),
      );
      p.caption(d, label, mx, my - height / 2 - 2, inner, "micro", "center");
    }
  }
}
