import { clamp } from "./camera.ts";
import type { LinkPresentation } from "./geometry.ts";
import type { Paint } from "./paint.ts";
import type { GraphNode } from "./types.ts";

function card(p: Paint, n: GraphNode, selected: boolean, hovered: boolean, stroke: string, fill: string, accent: string) {
  const { ctx: c, palette: colors, detail } = p;
  const { x, y, width: w, height: h } = n;
  if (detail.summary && c.globalAlpha > 200 / 255) {
    p.box(x, y + 5, w, h, p.radius(9.5), colors.shadowFar);
    p.box(x, y + 2, w, h, p.radius(8.5), colors.shadowNear);
  }
  if (selected) {
    const pad = clamp(3 / Math.max(0.5, p.zoom), 1.5, 3.5);
    c.save();
    c.globalAlpha *= colors.light ? 34 / 255 : 42 / 255;
    p.box(x - pad, y - pad, w + pad * 2, h + pad * 2, p.radius(10), colors.selection);
    c.restore();
  }
  const weight = selected ? Math.max(2 / p.zoom, p.stroke(2)) : p.stroke(hovered ? 1.5 : 1);
  p.box(x, y, w, h, p.radius(8), fill, stroke, weight);
  const rail = !n.rows?.length && detail.tier !== "silhouette";
  if (rail && w >= 16 && h * p.zoom >= 12) {
    const pad = Math.min(9, h * 0.16);
    p.box(x + 4, y + pad, 3.2, h - 2 * pad, p.radius(1.6), accent);
  }
  const left = rail ? Math.max(15, detail.padding) : detail.padding;
  content(p, n, x + left, y, w - left - detail.padding, h, n.rows?.length ? "band" : "flat");
}

function rows(p: Paint, n: GraphNode, left: number, y: number, width: number, bottom: number,
  section: boolean, center: boolean) {
  const { detail, palette } = p;
  const descriptions = n.details !== n.rows ? n.details : undefined;
  const first = descriptions?.length ?? 0, split = first + (n.rows?.length ?? 0);
  const total = detail.full ? split + (n.lowerRows?.length ?? 0) : 1;
  const line = detail.lineHeight;
  for (let i = 0; i < total; ++i) {
    const gap = section && split > 0 && i === split ? detail.sectionGap : 0;
    const room = bottom - y - gap;
    if (room < line) break;
    if (i > 0 && i + 1 < total && room < 2 * line) {
      p.caption(n, `+${total - i} more`, left, y + line / 2, width, "micro", "left", palette.secondary);
      return y + line;
    }
    const lines = i < first ? descriptions : i < split ? n.rows : n.lowerRows;
    const slot = i < first ? i : i < split ? i - first : i - split;
    if (!lines || !p.canCaption(lines, lines[slot], width, slot)) continue;
    if (gap) {
      p.line(n.x + 1, y + gap / 2, n.x + n.width - 1, y + gap / 2, palette.border, p.stroke(1));
      y += gap;
    }
    const middle = center || i < first;
    p.caption(lines, lines[slot], middle ? left + width / 2 : left, y + line / 2, width, slot,
      middle ? "center" : "left", i < split ? palette.secondary : palette.colors.blue);
    y += line;
  }
  return y;
}

function headerBand(p: Paint, n: GraphNode, y: number, height: number) {
  const { x, width } = n;
  const { palette, ctx: c } = p;
  const radius = n.shape === "rect" ? 4 : n.shape === "component" || n.shape === "folder" ? 0 : 8;
  p.box(x + 1, y + 1, width - 2, height - 1, p.radius(radius), palette.facet);
  c.fillRect(x + 1, y + height / 2, width - 2, height / 2);
  p.line(x + 1, y + height, x + width - 1, y + height, palette.border, p.stroke(1));
}

type Treatment = "title" | "centerTitle" | "flat" | "center" | "band" | "rule" | "compartments";

// Resolve one content rectangle per shape. The name wins, followed by one summary,
// then the role and remaining rows. No band or rule exists without its body.
function content(p: Paint, n: GraphNode, left: number, top: number, width: number, height: number,
  style: Treatment, tag = n.tag) {
  const { detail, palette, zoom } = p;
  // Native text boxes snap only the left edge; retain the projected right
  // edge for the title decision, actual elision and supporting lines.
  const right = left + width;
  left = p.textLeft(left);
  width = right - left;
  const role = p.heading(n, n.label, width, height);
  if (!role) return;
  const center = style === "center" || style === "centerTitle" || style === "compartments";
  const tx = center ? left + width / 2 : left, align = center ? "center" : "left";
  const sections = style === "band" || style === "rule" || style === "compartments";
  const support = role === "title" && style !== "title" && style !== "centerTitle";
  const capacity = support ? detail.supportRows(height, sections) : 0;
  const subtitle = capacity > 0 && p.canCaption(n, n.subtitle, width, "subtitle");
  const first = n.details?.length ? n.details : n.rows?.length ? n.rows : n.lowerRows;
  const showRows = capacity > Number(subtitle) && width * zoom >= 4 * detail.micro &&
    first && p.canCaption(first, first[0], width, 0);
  const body = subtitle || !!showRows;
  const slots = body ? capacity : support ? detail.supportRows(height, false) : 0;
  const spareWidth = detail.full && role === "title" && (tag || n.badge)
    ? width - p.captionWidth(n, n.label, role) : 0;
  const showTag = detail.full && slots > Number(body) && spareWidth >= 0 && p.canCaption(n, tag, width, "tag");
  const line = detail.lineHeight, gap = sections && body ? detail.sectionGap : 0;
  const titleHeight = role === "compact" ? 18 / zoom : detail.titleHeight;
  const head = titleHeight + (showTag ? line : 0);
  const hint = support && detail.full && n.hint && slots > Number(showTag) + Number(body) &&
    p.canCaption(n, n.hint, width, "hint");
  const spare = height - head - gap - (body ? line : 0) - (hint && !showRows ? line : 0);
  const inset = showRows && detail.full ? Math.min(4 / zoom, spare / 2) : spare / 2;
  const titleY = top + inset + head - titleHeight / 2;
  let y = top + inset + head;
  if (gap) {
    const rule = y + gap / 2;
    if (style === "band" && !n.tintSurface) headerBand(p, n, top, rule - top);
    else p.line(n.x + 1, rule, n.x + n.width - 1, rule, palette.border, p.stroke(1));
    y += gap;
  }

  if (showTag) p.caption(n, tag, tx, top + inset + line / 2, width, "tag", align, palette.secondary);
  p.caption(n, n.label, tx, titleY, width, role, align);
  if (role === "title" && detail.full && n.badge) {
    p.badge(n, n.badge, left + width, titleY, center ? spareWidth / 2 : spareWidth);
  }
  if (subtitle) {
    p.caption(n, n.subtitle, tx, y + line / 2, width, "subtitle", align, palette.secondary);
    y += line;
  }
  const bottom = top + height - 2 / zoom;
  if (showRows) y = rows(p, n, left, y, width, bottom, sections, style === "center");
  if (hint && y + line <= bottom) {
    p.caption(n, n.hint, left + width, y + line / 2, width, "hint", "right", palette.secondary);
  }
}

function notation(p: Paint, n: GraphNode, stroke: string, fill: string, accent: string, strong: boolean) {
  const { ctx: c, palette: colors, detail } = p;
  const { shape, x, y, width: w, height: h, tag } = n;
  const cx = x + w / 2, cy = y + h / 2, right = x + w, bottom = y + h;
  const sw = strong ? Math.max(2 / p.zoom, p.stroke(2)) : p.stroke(1), pad = detail.padding;
  const { muted, alt, facet } = colors;
  c.fillStyle = fill;
  c.strokeStyle = stroke;
  c.lineWidth = sw;
  switch (shape) {
    case "timingBand":
      p.box(x, y, w, h, 4, fill, stroke, sw);
      if (detail.tier !== "silhouette") p.line(x + 2, y + 1.5, right - 2, y + 1.5, accent, p.stroke(2.4));
      content(p, n, x + pad, y, w - 2 * pad, h, "title");
      return;
    case "figure": {
      const top = y + 16, ink = strong ? stroke : colors.ink(accent), pen = strong ? sw : p.stroke(1.8);
      p.dot(cx, top, 10, fill, ink, pen);
      p.line(cx, top + 10, cx, top + 34, ink, pen);
      p.line(cx - 16, top + 20, cx + 16, top + 20, ink, pen);
      p.line(cx, top + 34, cx - 13, top + 52, ink, pen);
      p.line(cx, top + 34, cx + 13, top + 52, ink, pen);
      content(p, n, x + pad, y + 70, w - 2 * pad, h - 70, "centerTitle");
      return;
    }
    case "oval": {
      c.beginPath();
      c.ellipse(cx, cy, w / 2, h / 2, 0, 0, Math.PI * 2);
      c.fill();
      c.stroke();
      const ratio = Math.min(1, detail.titleHeight / Math.max(1, h));
      const width = w * Math.sqrt(1 - ratio * ratio) - 2 * pad;
      content(p, n, cx - width / 2, y, width, h, "centerTitle");
      return;
    }
    case "compartments":
    case "record":
      p.box(x, y, w, h, 0, fill, stroke, sw);
      content(p, n, x + pad, y, w - 2 * pad, h, "compartments");
      return;
    case "folder": {
      const tab = Math.min(w * 0.44, 104), by = y + 18;
      p.box(x, y, tab, 18, 0, facet, stroke, sw);
      p.box(x, by, w, h - 18, 0, fill, stroke, sw);
      content(p, n, x + pad, by, w - 2 * pad, h - 18, "band", "");
      if (detail.full && detail.lineHeight + 2 / p.zoom <= 18 && detail.titleSlot(h - 18) === detail.title &&
        p.captionWidth(n, n.label, "title") <= w - 2 * pad) {
        const name = n.stacked ? "SUBSYSTEM" : tag || "PACKAGE";
        if (p.captionWidth(n, name, "tag") + 8 / p.zoom <= tab) {
          p.caption(n, name, x + tab / 2, y + 9, tab, "tag", "center", colors.secondary);
        }
      }
      return;
    }
    case "component": {
      p.box(x, y, w, h, 0, fill, stroke, sw);
      const icon = detail.full && h >= 32 && p.captionWidth(n, n.label, "title") + 20 <= w - 2 * pad;
      content(p, n, x + pad, y, w - 2 * pad - (icon ? 20 : 0), h, "band");
      if (!icon) return;
      c.strokeStyle = muted;
      c.lineWidth = 1.2;
      c.strokeRect(right - 20, y + 8, 13, 16);
      p.box(right - 24, y + 11, 7, 4, 0, alt, muted, 1.2);
      p.box(right - 24, y + 17, 7, 4, 0, alt, muted, 1.2);
      return;
    }
    case "lollipop":
      p.dot(cx, y + 18, 11, fill, strong ? stroke : colors.ink(accent), strong ? sw : p.stroke(1.8));
      content(p, n, x + pad, y + 30, w - 2 * pad, h - 30, "centerTitle");
      return;
    case "box3d":
      c.beginPath();
      c.moveTo(x, y + 10);
      c.lineTo(x + 10, y);
      c.lineTo(right, y);
      c.lineTo(right - 10, y + 10);
      c.closePath();
      c.fillStyle = facet;
      c.fill();
      c.stroke();
      c.beginPath();
      c.moveTo(right - 10, y + 10);
      c.lineTo(right, y);
      c.lineTo(right, bottom - 10);
      c.lineTo(right - 10, bottom);
      c.closePath();
      c.fillStyle = alt;
      c.fill();
      c.stroke();
      p.box(x, y + 10, w - 10, h - 10, 0, fill, stroke, 1.5);
      content(p, n, x + pad, y + 10, w - 2 * pad - 10, h - 10, "flat");
      return;
    case "document":
      c.beginPath();
      c.moveTo(x, y);
      c.lineTo(right - 12, y);
      c.lineTo(right, y + 12);
      c.lineTo(right, bottom);
      c.lineTo(x, bottom);
      c.closePath();
      c.fill();
      c.stroke();
      c.beginPath();
      c.moveTo(right - 12, y);
      c.lineTo(right - 12, y + 12);
      c.lineTo(right, y + 12);
      c.stroke();
      content(p, n, x + pad, y, w - 2 * pad - 4, h, "flat", tag || "ARTIFACT");
      return;
    case "state":
      p.box(x, y, w, h, 16, fill, stroke, sw);
      content(p, n, x + pad, y, w - 2 * pad, h, "rule");
      return;
    case "frame": {
      p.box(x, y, w, h, 0, fill, stroke, sw);
      const tab = tag || "ref";
      const show = detail.full && w >= 60 && detail.lineHeight <= 22 &&
        detail.titleSlot(h - 22 - (n.subtitle ? detail.lineHeight : 0)) === detail.title &&
        p.captionWidth(n, n.label, "title") <= w - 2 * pad && p.canCaption(n, tab, 36, "micro");
      content(p, n, x + pad, y + (show ? 22 : 0), w - 2 * pad, h - (show ? 22 : 0), "flat", "");
      if (!show) return;
      c.beginPath();
      c.moveTo(x, y);
      c.lineTo(x + 48, y);
      c.lineTo(x + 48, y + 15);
      c.lineTo(x + 40, y + 22);
      c.lineTo(x, y + 22);
      c.closePath();
      c.fillStyle = facet;
      c.fill();
      c.stroke();
      p.caption(n, tab, x + 6, y + 11, 36, "micro", "left", colors.secondary);
      return;
    }
    case "part":
    case "profile":
      p.box(x, y, w, h, 0, fill, stroke, sw);
      if (shape === "part") {
        p.box(x - 5, cy - 5, 10, 10, 0, alt, stroke, 1.6);
        p.box(right - 5, cy - 5, 10, 10, 0, alt, stroke, 1.6);
      }
      content(p, n, x + pad, y, w - 2 * pad, h, "rule");
      return;
    case "person":
      p.box(x, y + 32, w, h - 32, 16, fill, stroke, sw);
      p.dot(cx, y + 18, 16, fill, stroke, sw);
      content(p, n, x + pad, y + 34, w - 2 * pad, h - 34, "center");
      return;
  }

  c.beginPath();
  if (shape === "diamond") {
    c.moveTo(cx, y);
    c.lineTo(right, cy);
    c.lineTo(cx, bottom);
    c.lineTo(x, cy);
    c.closePath();
  } else if (shape === "hexagon") {
    c.moveTo(x + 14, y);
    c.lineTo(right - 14, y);
    c.lineTo(right, cy);
    c.lineTo(right - 14, bottom);
    c.lineTo(x + 14, bottom);
    c.lineTo(x, cy);
    c.closePath();
  } else c.roundRect(x, y, w, h, shape === "pill" ? h * 0.45 : shape === "rect" ? 5 : 10);
  c.fill();
  if (n.dashed) c.setLineDash([5, 4]);
  c.stroke();
  if (n.dashed) c.setLineDash([]);
  if (shape === "diamond") {
    const width = w * (1 - Math.min(1, detail.titleHeight / Math.max(1, h))) - 2 * pad;
    content(p, n, cx - width / 2, y, width, h, "centerTitle");
  } else if (shape === "hexagon" || shape === "pill") {
    const inset = shape === "hexagon" ? pad + 14 : Math.max(pad, h * 0.35);
    content(p, n, x + inset, y, w - 2 * inset, h, "center");
  } else {
    content(p, n, x + pad, y, w - 2 * pad, h, "band");
  }
}

export function drawNode(p: Paint, n: GraphNode, links: LinkPresentation, phase: number) {
  const { ctx: c, palette, detail } = p;
  const { state } = links;
  const selected = links.selected === n.id, hovered = links.hover === n.id, focused = links.focus === n.id;
  const pulse = state.pulses?.get(n.id);
  const active = selected || hovered || focused || pulse || state.highlightedNodes?.has(n.id);
  const compact = !n.shape || n.shape === "card";
  const accent = palette.color(n.color ?? "blue");
  const stroke = pulse ? palette.color(pulse) : selected || focused ? palette.selection :
    hovered ? palette.hover : detail.tier === "silhouette" ? palette.ink(accent) : palette.border;
  const fill = selected ? palette.selected : n.fill ? palette.surface(n.fill) :
    n.tintSurface ? palette.tint(n.color ?? "blue") : n.shape === "timingBand" ? palette.alt : palette.card;
  c.save();
  if (!active && state.dimOthers) c.globalAlpha = 56 / 255;
  else if (!active && links.dense && links.hasNodeFocus && !links.neighbors.has(n.id)) c.globalAlpha = 152 / 255;
  if (pulse || focused) {
    c.save();
    c.beginPath();
    c.roundRect(n.x - 5, n.y - 5, n.width + 10, n.height + 10, 12);
    c.globalAlpha = 0.35 + 0.25 * Math.sin(phase * 3);
    c.strokeStyle = stroke;
    c.lineWidth = 4;
    c.stroke();
    c.restore();
  }
  if (n.stacked && detail.summary) {
    const inset = Math.min(10, n.width * 0.06);
    p.box(n.x + inset, n.y + n.height - 2, n.width - 2 * inset, 6, p.radius(4), palette.alt, palette.border, p.stroke(1));
  }
  if (compact) card(p, n, selected, hovered, stroke, fill, accent);
  else notation(p, n, stroke, fill, accent, selected || !!pulse);
  c.restore();
}
