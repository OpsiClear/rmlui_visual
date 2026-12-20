import * as design from "../../theme/generated/designScale.ts";
import {
  actor_height, folder_tab_height, folder_tab_width, lollipop_height, plan_card,
} from "../../theme/generated/visualLayout.ts";
import { clamp } from "./camera.ts";
import type { LinkPresentation } from "./geometry.ts";
import type { Paint } from "./paint.ts";
import type { GraphNode } from "./types.ts";

function card(p: Paint, n: GraphNode, selected: boolean, hovered: boolean, stroke: string, fill: string, accent: string) {
  const { ctx: c, palette: colors, detail } = p;
  const { x, y, width: w, height: h } = n;
  const { gap, inset, unit } = design;
  const radius = 2 * design.radius;
  if (detail.summary && c.globalAlpha > 200 / 255) {
    p.box(x, y + gap + design.stroke, w, h, p.radius(radius + 1.5), colors.shadowFar);
    p.box(x, y + gap / 2, w, h, p.radius(radius + 0.5), colors.shadowNear);
  }
  if (selected) {
    const pad = clamp(3 / Math.max(0.5, p.zoom), 1.5, 3.5);
    c.save();
    c.globalAlpha *= colors.light ? 34 / 255 : 42 / 255;
    p.box(x - pad, y - pad, w + pad * 2, h + pad * 2, p.radius(radius + gap / 2), colors.selection);
    c.restore();
  }
  const weight = selected ? Math.max(2 * design.stroke / p.zoom, p.stroke(2 * design.stroke)) :
    p.stroke((hovered ? 1.5 : 1) * design.stroke);
  p.box(x, y, w, h, p.radius(radius), fill, stroke, weight);
  const band = !!(n.rows?.length || n.details?.length || n.lowerRows?.length);
  const rail = !band && detail.compact && w >= inset + unit && h * p.zoom >= inset;
  const left = detail.padding + (rail ? unit : 0);
  content(p, n, x + left, y, w - left - detail.padding, h, band ? "band" : "flat", n.tag, rail ? accent : undefined);
}

function headerBand(p: Paint, n: GraphNode, y: number, height: number) {
  const { x, width } = n;
  const { palette, ctx: c } = p;
  const { stroke } = design;
  const radius = n.shape === "rect" ? design.radius : n.shape === "component" || n.shape === "folder" ? 0 : 2 * design.radius;
  p.box(x + stroke, y + stroke, width - 2 * stroke, height - stroke, p.radius(radius), palette.facet);
  c.fillRect(x + stroke, y + height / 2, width - 2 * stroke, height / 2);
}

type Treatment = "title" | "centerTitle" | "flat" | "center" | "band" | "rule" | "compartments";

// The shared plan operates on the shape's actual text rectangle, not its bounding box.
function content(p: Paint, n: GraphNode, left: number, top: number, width: number, height: number,
  style: Treatment, tag = n.tag, rail?: string) {
  const { detail, palette, zoom } = p;
  // Native text boxes snap only the left edge; retain the projected right
  // edge for the title decision, actual elision and supporting lines.
  let right = left + width;
  left = p.textLeft(left);
  width = right - left;
  const flexible = rail || (detail.compact && n.shape === "lifeline");
  const tightPad = Math.max(design.gap, 2 * design.stroke / zoom);
  const tightLeft = flexible ? p.textLeft(n.x + tightPad) : left;
  const tightWidth = flexible ? n.x + n.width - tightPad - tightLeft : width;
  const heading = p.heading(n, n.label, width, height, false, n.compactTitle, tightWidth);
  // Give up the decorative rail and generous insets only when the compact ink needs them.
  if (heading?.size === design.body && tightWidth > width && p.advance(heading) > width) {
    left = tightLeft;
    width = tightWidth;
    right = left + width;
  } else if (rail) {
    const pad = Math.min(design.inset - design.unit / 2, height * 0.16);
    p.box(n.x + design.gap, top + pad, design.unit - design.stroke, height - 2 * pad, p.radius(design.unit / 2), rail);
  }
  if (!heading) return;
  const center = style === "center" || style === "centerTitle" || style === "compartments";
  const tx = center ? left + width / 2 : left, align = center ? "center" : "left";
  const sections = style === "band" || style === "rule" || style === "compartments";
  const complete = heading.fitted === heading.line;
  const support = (complete || detail.full) && style !== "title" && style !== "centerTitle";
  const metadata = support && complete && heading.size === detail.title && heading.text === n.label;
  const descriptions = n.details !== n.rows ? n.details : undefined;
  const first = descriptions?.length ?? 0, split = first + (n.rows?.length ?? 0);
  const total = support ? split + (n.lowerRows?.length ?? 0) : 0;
  const subtitle = support ? p.subtitle(n, n.subtitle, n.compactSubtitle, width) : undefined;
  const spare = metadata && (tag || n.badge) ? width - p.advance(heading) : 0;
  const eyebrow = metadata && !!tag && spare >= 0 && p.captionWidth(n, tag, "tag") <= width;
  const fallback = heading.size === detail.title ? 0 : (heading.size + design.leading) / zoom;
  let plan = detail.plan(width, height, total, eyebrow, !!subtitle, sections, 0, fallback);
  if (!plan.show_title) {
    // A tight authored box may fit the chosen ink but not the continuous line envelope.
    plan = detail.plan(width, height, 0, false, false, false, 0, (detail.title + design.leading) / zoom);
    if (!plan.show_title) return;
  }

  // Bound shaping by the number of slots. Re-plan only when measurement removed a
  // candidate or the visible rows cross an internal compartment boundary.
  let count = 0, splitAfter = 0;
  for (let i = 0; i < total && count < plan.capacity; ++i) {
    if (sections && i === split) splitAfter = count;
    const lines = i < first ? descriptions : i < split ? n.rows : n.lowerRows;
    const slot = i < first ? i : i < split ? i - first : i - split;
    if (!lines || !p.prepareRow(count, lines, slot, width, i < first || style === "center",
      i < split ? palette.secondary : palette.colors.blue)) continue;
    ++count;
  }
  if (splitAfter === count) splitAfter = 0;
  if (count < plan.capacity || splitAfter) {
    plan = detail.plan(width, height, count, eyebrow, !!subtitle, sections, splitAfter, fallback);
  }
  // The optional interaction hint can use spare space, never a slot needed by the content.
  let hint = false;
  if (metadata && detail.full && n.hint && count === total && p.canCaption(n, n.hint, width, "hint")) {
    const extra = plan_card(zoom, width, height, count + 1, eyebrow, !!subtitle, sections, splitAfter);
    if (extra.capacity > count && extra.show_tag === plan.show_tag) {
      hint = true;
      plan = extra;
    }
  }

  const { top: inset, line_height: line, title_height: titleHeight, section_gap: gap } = plan;
  let y = top + inset + (plan.show_tag ? line : 0);
  const titleY = y + titleHeight / 2;
  const rule = y + titleHeight + gap / 2;
  if (gap && style === "band" && !n.tintSurface) headerBand(p, n, top, rule - top);
  const pen = design.stroke;
  if (gap) p.line(n.x + pen, rule, n.x + n.width - pen, rule, palette.border, p.stroke(pen));
  if (plan.show_tag) p.caption(n, tag, tx, y - line / 2, width, "tag", align, palette.secondary);
  p.ink(heading, tx, titleY, width, align);
  if (metadata && detail.full && n.badge && titleHeight * zoom >= detail.micro + design.leading + 2 * pen) {
    p.badge(n, n.badge, right, titleY, center ? spare / 2 : spare);
  }
  y += titleHeight + gap;
  if (plan.show_subtitle && subtitle) {
    p.ink(subtitle, tx, y + line / 2, width, align, palette.secondary);
    y += line;
  }
  for (let i = 0; i < plan.capacity - Number(hint); ++i) {
    if (splitAfter && i === splitAfter) {
      p.line(n.x + pen, y + gap / 2, n.x + n.width - pen, y + gap / 2, palette.border, p.stroke(pen));
      y += gap;
    }
    p.row(i, left, y + line / 2, width);
    y += line;
  }
  if (hint) p.caption(n, n.hint, right, y + line / 2, width, "hint", "right", palette.secondary);
}

function notation(p: Paint, n: GraphNode, stroke: string, fill: string, accent: string, strong: boolean) {
  const { ctx: c, palette: colors, detail } = p;
  const { shape, x, y, width: w, height: h, tag } = n;
  const cx = x + w / 2, cy = y + h / 2, right = x + w, bottom = y + h;
  const sw = strong ? Math.max(2 * design.stroke / p.zoom, p.stroke(2 * design.stroke)) : p.stroke(design.stroke);
  const pad = detail.padding;
  const { muted, alt, facet } = colors;
  c.fillStyle = fill;
  c.strokeStyle = stroke;
  c.lineWidth = sw;
  switch (shape) {
    case "timingBand":
      p.box(x, y, w, h, p.radius(design.radius), fill, stroke, sw);
      if (detail.compact) p.line(x + 2, y + 1.5, right - 2, y + 1.5, accent, p.stroke(2.4));
      content(p, n, x + pad, y, w - 2 * pad, h, "title");
      return;
    case "figure": {
      const top = y + 16, ink = strong ? stroke : colors.ink(accent), pen = strong ? sw : p.stroke(1.8);
      p.dot(cx, top, 10, fill, ink, pen);
      p.line(cx, top + 10, cx, top + 34, ink, pen);
      p.line(cx - 16, top + 20, cx + 16, top + 20, ink, pen);
      p.line(cx, top + 34, cx - 13, top + 52, ink, pen);
      p.line(cx, top + 34, cx + 13, top + 52, ink, pen);
      content(p, n, x + pad, y + actor_height, w - 2 * pad, h - actor_height, "centerTitle");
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
      const tab = folder_tab_width(w), by = y + folder_tab_height;
      p.box(x, y, tab, folder_tab_height, 0, facet, stroke, sw);
      p.box(x, by, w, h - folder_tab_height, 0, fill, stroke, sw);
      content(p, n, x + pad, by, w - 2 * pad, h - folder_tab_height, "band", "");
      if (detail.full && detail.micro + design.leading + 2 * design.stroke <= folder_tab_height * p.zoom &&
        (h - folder_tab_height) * p.zoom >= detail.title + design.leading + design.gap &&
        p.captionWidth(n, n.label, "title") <= w - 2 * pad) {
        const name = n.stacked ? "SUBSYSTEM" : tag || "PACKAGE";
        if (p.captionWidth(n, name, "tag") + 2 * design.gap / p.zoom <= tab) {
          p.caption(n, name, x + tab / 2, y + folder_tab_height / 2, tab, "tag", "center", colors.secondary);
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
      content(p, n, x + pad, y + lollipop_height, w - 2 * pad, h - lollipop_height, "centerTitle");
      return;
    case "box3d": {
      const depth = Math.min(design.inset - design.unit / 2, w / 2, h / 2);
      c.beginPath();
      c.moveTo(x, y + depth);
      c.lineTo(x + depth, y);
      c.lineTo(right, y);
      c.lineTo(right - depth, y + depth);
      c.closePath();
      c.fillStyle = facet;
      c.fill();
      c.stroke();
      c.beginPath();
      c.moveTo(right - depth, y + depth);
      c.lineTo(right, y);
      c.lineTo(right, bottom - depth);
      c.lineTo(right - depth, bottom);
      c.closePath();
      c.fillStyle = alt;
      c.fill();
      c.stroke();
      p.box(x, y + depth, w - depth, h - depth, p.radius(design.radius), fill, stroke, sw);
      content(p, n, x + pad, y + depth, w - 2 * pad - depth, h - depth, "flat");
      return;
    }
    case "document": {
      const fold = Math.min(design.inset, w / 2, h / 2);
      c.beginPath();
      c.moveTo(x, y);
      c.lineTo(right - fold, y);
      c.lineTo(right, y + fold);
      c.lineTo(right, bottom);
      c.lineTo(x, bottom);
      c.closePath();
      c.fill();
      c.stroke();
      c.beginPath();
      c.moveTo(right - fold, y);
      c.lineTo(right - fold, y + fold);
      c.lineTo(right, y + fold);
      c.stroke();
      content(p, n, x + pad, y, w - 2 * pad - fold, h, "flat", tag || "ARTIFACT");
      return;
    }
    case "state":
      p.box(x, y, w, h, p.radius(2 * design.radius + 2 * design.unit), fill, stroke, sw);
      content(p, n, x + pad, y, w - 2 * pad, h, "rule");
      return;
    case "frame": {
      p.box(x, y, w, h, 0, fill, stroke, sw);
      const tab = tag || "ref";
      const tabHeight = design.title + design.leading;
      const tabWidth = 2 * design.pointer_target;
      const show = detail.full && w >= tabWidth + design.inset && detail.micro + design.leading <= tabHeight * p.zoom &&
        (h - tabHeight - (n.subtitle ? detail.lineHeight : 0)) * p.zoom >= detail.title + design.leading + design.gap &&
        p.captionWidth(n, n.label, "title") <= w - 2 * pad && p.canCaption(n, tab, tabWidth - design.inset, "micro");
      content(p, n, x + pad, y + (show ? tabHeight : 0), w - 2 * pad, h - (show ? tabHeight : 0), "flat", "");
      if (!show) return;
      c.beginPath();
      c.moveTo(x, y);
      c.lineTo(x + tabWidth, y);
      c.lineTo(x + tabWidth, y + tabHeight - 2 * design.gap);
      c.lineTo(x + tabWidth - 2 * design.gap, y + tabHeight);
      c.lineTo(x, y + tabHeight);
      c.closePath();
      c.fillStyle = facet;
      c.fill();
      c.stroke();
      p.caption(n, tab, x + design.inset / 2, y + tabHeight / 2, tabWidth - design.inset, "micro", "left", colors.secondary);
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

  const cut = shape === "hexagon" ? Math.min(design.body, w / 2) : 0;
  c.beginPath();
  if (shape === "diamond") {
    c.moveTo(cx, y);
    c.lineTo(right, cy);
    c.lineTo(cx, bottom);
    c.lineTo(x, cy);
    c.closePath();
  } else if (shape === "hexagon") {
    c.moveTo(x + cut, y);
    c.lineTo(right - cut, y);
    c.lineTo(right, cy);
    c.lineTo(right - cut, bottom);
    c.lineTo(x + cut, bottom);
    c.lineTo(x, cy);
    c.closePath();
  } else {
    const radius = shape === "pill" ? Math.min(h * 0.45, design.inset + 2 * design.gap) :
      shape === "rect" ? design.radius : 2 * design.radius;
    c.roundRect(x, y, w, h, p.radius(radius));
  }
  c.fill();
  if (n.dashed) c.setLineDash([5, 4]);
  c.stroke();
  if (n.dashed) c.setLineDash([]);
  if (shape === "diamond") {
    const width = w * (1 - Math.min(1, detail.titleHeight / Math.max(1, h))) - 2 * pad;
    content(p, n, cx - width / 2, y, width, h, "centerTitle");
  } else if (shape === "hexagon" || shape === "pill") {
    const inset = pad + cut;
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
    hovered ? palette.hover : detail.compact ? palette.border : palette.ink(accent);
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
    const inset = Math.min(design.inset, n.width * 0.06);
    p.box(n.x + inset, n.y + n.height - design.gap / 2, n.width - 2 * inset, 1.5 * design.gap,
      p.radius(design.unit), palette.alt, palette.border, p.stroke(design.stroke));
  }
  if (compact) card(p, n, selected, hovered, stroke, fill, accent);
  else notation(p, n, stroke, fill, accent, selected || !!pulse);
  c.restore();
}
