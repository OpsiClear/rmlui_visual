import * as design from "../../theme/generated/designScale.ts";
import { text_width } from "../../theme/generated/fontAdvances.ts";
import {
    actor_height, folder_tab_height, folder_tab_width, lollipop_height
} from "../../theme/generated/visualLayout.ts";
import { captionQuantity } from "./edges.ts";
import { isFlowShape, type LinkPresentation } from "./geometry.ts";
import type { Paint } from "./paint.ts";
import { actorArms } from "./routing.ts";
import type { GraphNode } from "./types.ts";

function card(p: Paint, n: GraphNode, weight: number, stroke: string, fill: string, accent: string) {
  const { palette: colors, detail } = p;
  const { x, y, width: w, height: h } = n;
  const { gap, inset, unit } = design;
  const radius = 2 * design.radius;
  if (detail.summary && !p.dimmed) {
    p.box(x, y + gap + design.stroke, w, h, p.radius(radius + 1.5), colors.shadowFar);
    p.box(x, y + gap / 2, w, h, p.radius(radius + 0.5), colors.shadowNear);
  }
  p.box(x, y, w, h, p.radius(radius), fill, stroke, weight);
  const band = !!(n.rows?.length || n.details?.length || n.lowerRows?.length);
  const rail = !band && detail.compact && w >= inset + unit && h * p.zoom >= inset;
  const left = detail.padding + (rail ? unit : 0);
  content(p, n, x + left, y, w - left - detail.padding, h, band ? "band" : "flat", weight, n.tag, rail ? accent : undefined);
}

function headerBand(p: Paint, n: GraphNode, y: number, height: number, rim: number) {
  const { x, width } = n;
  const { palette, ctx: c } = p;
  const radius = n.shape === "rect" ? design.radius : n.shape === "component" ? 0 : 2 * design.radius;
  p.box(x + rim, y + rim, width - 2 * rim, height - rim, Math.max(0, p.radius(radius) - rim), palette.facet);
  c.fillRect(x + rim, y + height / 2, width - 2 * rim, height / 2);
}

type Treatment = "title" | "centerTitle" | "flat" | "center" | "band" | "rule";

// The shared plan operates on the shape's actual text rectangle, not its bounding box.
function content(p: Paint, n: GraphNode, left: number, top: number, width: number, height: number,
  style: Treatment, rim = 0, tag = n.tag, rail?: string) {
  const { detail, palette, zoom } = p;
  // At summary zoom the compact name can borrow the card inset, but never socket clearance.
  const sections = style === "band" || style === "rule";
  const summaryCard = sections && detail.summary && !detail.full && n.shape !== "part";
  const flexible = rail || summaryCard || (detail.compact && n.shape === "lifeline");
  const tightPad = Math.max(design.gap, 2 * design.stroke / zoom);
  const tightWidth = flexible ? n.width - 2 * tightPad : width;
  const heading = p.heading(n, n.label, width, height, false, n.compactTitle, tightWidth);
  // Give up the decorative rail and generous insets only when the compact ink needs them.
  if (heading?.size === design.body && tightWidth > width && p.advance(heading) > width) {
    left = n.x + tightPad;
    width = tightWidth;
  } else if (rail) {
    const pad = Math.min(design.inset - design.unit / 2, height * 0.16);
    p.box(n.x + Math.max(design.gap, rim), top + pad, design.unit - design.stroke, height - 2 * pad,
      p.radius(design.unit / 2), rail);
  }
  if (!heading) return;
  const right = left + width;
  const center = style === "center" || style === "centerTitle";
  const tx = center ? left + width / 2 : left, align = center ? "center" : "left";
  // A readable prefix can own a summary, but not a competing tag or badge.
  const complete = heading.fitted === heading.line;
  const support = (complete || detail.summary) && style !== "title" && style !== "centerTitle";
  const metadata = support && complete && detail.summary &&
    heading.size === (detail.full ? detail.title : design.body) && heading.text === n.label;
  const descriptions = n.details !== n.rows ? n.details : undefined;
  const first = descriptions?.length ?? 0, split = first + (n.rows?.length ?? 0);
  const total = support ? split + (n.lowerRows?.length ?? 0) : 0;
  const subtitle = support ? p.subtitle(n, n.subtitle, n.compactSubtitle, width) : undefined;
  const spare = metadata && (tag || n.badge || n.stacked) ? width - p.advance(heading) : 0;
  const eyebrow = metadata && !!tag && spare >= 0 && p.captionWidth(n, tag, "tag") <= width;
  const fallback = heading.size === detail.title ? 0 : (heading.size + design.leading) / zoom;
  let plan = detail.plan(width, height, total, eyebrow, !!subtitle, sections, 0, fallback);
  if (!plan.show_title) {
    // A tight authored box may fit the chosen ink but not the continuous line envelope.
    plan = detail.plan(width, height, 0, false, false, false, 0, (heading.size + design.leading) / zoom);
    if (!plan.show_title) return;
  }

  // Bound shaping by the number of slots. Re-plan only when measurement removed a
  // candidate or the visible rows cross an internal compartment boundary.
  let count = 0, splitAfter = 0;
  for (let i = 0; i < total && count < plan.capacity; ++i) {
    if (sections && i === split) splitAfter = count;
    const lines = i < first ? descriptions : i < split ? n.rows : n.lowerRows;
    const slot = i < first ? i : i < split ? i - first : i - split;
    if (!lines || !p.prepareRow(count, lines, slot, width, center,
      i < split ? palette.secondary : palette.link)) continue;
    ++count;
  }
  if (splitAfter === count) splitAfter = 0;
  if (count < plan.capacity || splitAfter) {
    plan = detail.plan(width, height, count, eyebrow, !!subtitle, sections, splitAfter, fallback);
  }

  const { top: inset, line_height: line, title_height: titleHeight, section_gap: gap } = plan;
  let y = top + inset + (plan.show_tag ? line : 0);
  const titleY = y + titleHeight / 2;
  const rule = y + titleHeight + gap / 2;
  if (gap && style === "band" && !n.tintSurface) headerBand(p, n, top, rule - top, rim);
  const pen = design.stroke;
  if (gap) p.line(n.x + rim, rule, n.x + n.width - rim, rule, palette.rule, p.stroke(pen));
  if (plan.show_tag) p.caption(n, tag, tx, y - line / 2, width, "tag", align, palette.secondary);
  p.ink(heading, tx, titleY, width, align);
  const shallowTab = n.shape === "folder" && folder_tab_height * zoom < design.body;
  if (shallowTab && detail.compact && complete && heading.text === n.label) {
    // The tab is too shallow for its caption. Keep the count beside the name.
    const quantity = captionQuantity(n.tag ?? "");
    const advance = quantity ? p.captionWidth(n, quantity, 0) : 0;
    if (advance && advance + 2 * design.gap / zoom <= width - p.advance(heading)) {
      p.caption(n, quantity, right - advance, titleY, advance, 0, "left", palette.secondary);
    }
  }
  if (p.hoverId === n.id) {
    p.identityVisible = detail.full && complete && heading.text === n.label &&
      (!n.subtitle || plan.show_subtitle && subtitle?.text === n.subtitle);
  }
  const trailing = center ? spare / 2 : spare;
  if (metadata && detail.full && n.badge && titleHeight * zoom >= detail.micro + design.leading + 2 * pen) {
    p.badge(n, n.badge, right, titleY, trailing);
  } else if (metadata && n.stacked && !n.badge && detail.summary && !shallowTab &&
    trailing * zoom >= design.inset + design.gap) {
    // Explicit stacks use only spare header ink, never a second card outside the hit box.
    const c = p.ctx, r = design.inset / zoom / 2, x = right - r;
    c.beginPath();
    c.moveTo(x - r, titleY - r / 2);
    c.lineTo(x, titleY - r);
    c.lineTo(x + r, titleY - r / 2);
    c.lineTo(x, titleY);
    c.closePath();
    c.moveTo(x - r, titleY + r / 2);
    c.lineTo(x, titleY + r);
    c.lineTo(x + r, titleY + r / 2);
    c.strokeStyle = palette.secondary;
    c.lineWidth = p.stroke(pen);
    c.stroke();
  }
  y += titleHeight + gap;
  if (plan.show_subtitle && subtitle) {
    p.ink(subtitle, tx, y + line / 2, width, align, palette.secondary);
    y += line;
  }
  for (let i = 0; i < plan.capacity; ++i) {
    if (splitAfter && i === splitAfter) {
      p.line(n.x + rim, y + gap / 2, n.x + n.width - rim, y + gap / 2, palette.rule, p.stroke(pen));
      y += gap;
    }
    p.row(i, left, y + line / 2, width);
    y += line;
  }
  // A hint may occupy unused footer space, but never move the stack or create a section.
  if (metadata && detail.full && n.hint && plan.capacity === total && (!tag || plan.show_tag) &&
    (!n.subtitle || plan.show_subtitle) && y + line + detail.padding <= top + height) {
    p.caption(n, n.hint, tx, y + line / 2, width, "hint", align, palette.secondary);
  }
  return metadata;
}

// The focus halo follows the same contour without closing a store or adding a second set of rules.
function flowNode(p: Paint, n: GraphNode, stroke: string, sw: number, fill?: string) {
  const c = p.ctx, outset = fill === undefined ? design.gap / p.zoom : 0;
  const x = n.x - outset, y = n.y - outset, right = n.x + n.width + outset, bottom = n.y + n.height + outset;
  let inset = 0;
  if (n.shape === "flow_store") {
    if (fill !== undefined) {
      c.fillStyle = fill;
      c.fillRect(x, y, n.width, n.height);
    }
    p.line(x, y, right, y, stroke, sw);
    p.line(x, bottom, right, bottom, stroke, sw);
  } else if (n.shape === "flow_io" || fill === undefined) {
    if (n.shape === "flow_io") inset = Math.min(design.inset, n.width / 2);
    c.beginPath();
    c.moveTo(x + inset, y);
    c.lineTo(right, y);
    c.lineTo(right - inset, bottom);
    c.lineTo(x, bottom);
    c.closePath();
    if (fill !== undefined) {
      c.fillStyle = fill;
      c.fill();
    }
    c.strokeStyle = stroke;
    c.lineWidth = sw;
    c.stroke();
  } else {
    p.box(x, y, n.width, n.height, 0, fill, stroke, sw);
    if (n.shape === "flow_subprocess") {
      inset = Math.min(design.inset, n.width / 4);
      p.line(x + inset, y, x + inset, bottom, stroke, sw);
      p.line(right - inset, y, right - inset, bottom, stroke, sw);
    }
  }
  if (fill === undefined) return;
  const pad = p.detail.padding + inset;
  content(p, n, x + pad, y, n.width - 2 * pad, n.height, "centerTitle");
}

function notation(p: Paint, n: GraphNode, stroke: string, fill: string, accent: string, strong: boolean, sw: number) {
  const { ctx: c, palette: colors, detail } = p;
  const { shape, x, y, width: w, height: h, tag } = n;
  const cx = x + w / 2, cy = y + h / 2, right = x + w, bottom = y + h;
  const pad = detail.padding;
  const { muted, alt, facet } = colors;
  c.fillStyle = fill;
  c.strokeStyle = stroke;
  c.lineWidth = sw;
  switch (shape) {
    case "timingBand":
      p.box(x, y, w, h, p.radius(design.radius), fill, stroke, sw);
      content(p, n, x + pad, y, w - 2 * pad, h, "title");
      return;
    case "figure": {
      const top = y + 16, ink = strong ? stroke : accent, pen = Math.max(sw, p.stroke(1.8));
      p.dot(cx, top, 10, fill, ink, pen);
      p.line(cx, top + 10, cx, top + 34, ink, pen);
      p.line(cx - actorArms.halfSpan, y + actorArms.y, cx + actorArms.halfSpan, y + actorArms.y, ink, pen);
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
      content(p, n, x + pad, y, w - 2 * pad, h, "rule", sw);
      return;
    case "folder": {
      const tab = folder_tab_width(w, text_width(tag ?? "", design.body)), by = y + folder_tab_height;
      if (h <= folder_tab_height) {
        p.box(x, y, tab, h, 0, fill, stroke, sw);
        return;
      }
      // One silhouette, including the tab. Polygon strokes straddle their path.
      c.beginPath();
      c.moveTo(x, y);
      c.lineTo(x + tab, y);
      c.lineTo(x + tab, by);
      c.lineTo(right, by);
      c.lineTo(right, bottom);
      c.lineTo(x, bottom);
      c.closePath();
      c.fill();
      c.stroke();
      if (tab > sw && folder_tab_height > sw) {
        c.fillStyle = facet;
        c.fillRect(x + sw / 2, y + sw / 2, tab - sw, folder_tab_height - sw);
      }
      p.line(x, by, x + tab, by, stroke, sw);
      const metadata = content(p, n, x + pad, by, w - 2 * pad, h - folder_tab_height, "rule", sw / 2, "");
      if (metadata && detail.micro <= folder_tab_height * p.zoom) {
        // The tab narrows with the zoom, but its text stops at the body slot.
        // Give up the inset first, then the words around the count.
        const name = tag || "PACKAGE", mid = y + folder_tab_height / 2;
        const width = tab - pad - design.gap, tight = design.gap / p.zoom;
        const advance = p.captionWidth(n, name, "micro");
        if (advance <= width) {
          p.caption(n, name, x + pad, mid, width, "micro", "left", colors.secondary);
        } else if (advance <= tab - 2 * tight) {
          p.caption(n, name, x + tight, mid, tab - 2 * tight, "micro", "left", colors.secondary);
        } else {
          const quantity = captionQuantity(name);
          if (quantity && p.captionWidth(n, quantity, 0) <= width) {
            p.caption(n, quantity, x + pad, mid, width, 0, "left", colors.secondary);
          }
        }
      }
      return;
    }
    case "component": {
      p.box(x, y, w, h, 0, fill, stroke, sw);
      const icon = detail.full && h >= 32 && p.captionWidth(n, n.label, "title") + 20 <= w - 2 * pad;
      content(p, n, x + pad, y, w - 2 * pad - (icon ? 20 : 0), h, "band", sw);
      if (!icon) return;
      c.strokeStyle = muted;
      c.lineWidth = 1.2;
      c.strokeRect(right - 20, y + 8, 13, 16);
      p.box(right - 24, y + 11, 7, 4, 0, alt, muted, 1.2);
      p.box(right - 24, y + 17, 7, 4, 0, alt, muted, 1.2);
      return;
    }
    case "lollipop":
      p.dot(cx, y + 18, 11, fill, strong ? stroke : accent, Math.max(sw, p.stroke(1.8)));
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
      content(p, n, x + pad, y, w - 2 * pad - fold, h, "flat");
      return;
    }
    case "state":
      p.box(x, y, w, h, p.radius(2 * design.radius + 2 * design.unit), fill, stroke, sw);
      content(p, n, x + pad, y, w - 2 * pad, h, "rule", sw);
      return;
    case "frame": {
      p.box(x, y, w, h, 0, fill, stroke, sw);
      const tab = tag || "ref";
      const tabHeight = design.title + design.leading;
      const tabWidth = 2 * design.pointer_target;
      const show = detail.full && w >= tabWidth + design.inset && detail.micro + design.leading <= tabHeight * p.zoom &&
        (h - tabHeight - (n.subtitle ? detail.lineHeight : 0)) * p.zoom >= detail.title + design.leading + design.gap &&
        p.captionWidth(n, n.label, "title") <= w - 2 * pad && p.canCaption(n, tab, tabWidth - design.inset, "micro");
      content(p, n, x + pad, y + (show ? tabHeight : 0), w - 2 * pad, h - (show ? tabHeight : 0), "flat", sw, "");
      if (!show) return;
      const tx = x + tabWidth, ty = y + tabHeight, fold = 2 * design.gap;
      c.beginPath();
      c.moveTo(x + sw, y + sw);
      c.lineTo(tx, y + sw);
      c.lineTo(tx, ty - fold);
      c.lineTo(tx - fold, ty);
      c.lineTo(x + sw, ty);
      c.closePath();
      c.fillStyle = facet;
      c.fill();
      c.beginPath();
      c.moveTo(tx, y + sw);
      c.lineTo(tx, ty - fold);
      c.lineTo(tx - fold, ty);
      c.lineTo(x + sw, ty);
      c.strokeStyle = stroke;
      c.lineWidth = p.stroke(design.stroke);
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
      content(p, n, x + pad, y, w - 2 * pad, h, "rule", sw);
      return;
    case "person":
      p.box(x, y + 32, w, h - 32, 16, fill, stroke, sw);
      p.dot(cx, y + 18, 16, fill, stroke, sw);
      content(p, n, x + pad, y + 34, w - 2 * pad, h - 34, "center");
      return;
  }

  const cut = shape === "hexagon" ? Math.min(design.body, w / 2) : 0;
  if (n.dashed) c.setLineDash([5, 4]);
  if (shape === "diamond" || shape === "hexagon") {
    c.beginPath();
    if (shape === "diamond") {
      c.moveTo(cx, y);
      c.lineTo(right, cy);
      c.lineTo(cx, bottom);
      c.lineTo(x, cy);
    } else {
      c.moveTo(x + cut, y);
      c.lineTo(right - cut, y);
      c.lineTo(right, cy);
      c.lineTo(right - cut, bottom);
      c.lineTo(x + cut, bottom);
      c.lineTo(x, cy);
    }
    c.closePath();
    c.fill();
    c.stroke();
  } else {
    const radius = shape === "pill" ? Math.min(h * 0.45, design.inset + 2 * design.gap) :
      shape === "rect" ? design.radius : 2 * design.radius;
    p.box(x, y, w, h, p.radius(radius), fill, stroke, sw);
  }
  if (n.dashed) c.setLineDash([]);
  if (shape === "diamond") {
    const width = w * (1 - Math.min(1, detail.titleHeight / Math.max(1, h))) - 2 * pad;
    content(p, n, cx - width / 2, y, width, h, "centerTitle");
  } else if (shape === "hexagon" || shape === "pill") {
    const inset = pad + cut;
    content(p, n, x + inset, y, w - 2 * inset, h, "center");
  } else {
    content(p, n, x + pad, y, w - 2 * pad, h, "band", sw);
  }
}

export function drawNode(p: Paint, n: GraphNode, links: LinkPresentation, phase: number) {
  const { ctx: c, palette, detail } = p;
  const { state } = links;
  const selected = links.selected === n.id, hovered = links.hover === n.id, focused = links.focus === n.id;
  const pulse = state.pulses?.get(n.id);
  const highlighted = !!state.highlightedNodes?.has(n.id);
  const active = selected || hovered || focused || pulse || highlighted;
  // Recede by elevation and ink role, not transparency: wires must not show through the text.
  p.dimmed = !active && (!!state.dimOthers || (links.dense && links.hasNodeFocus && !links.neighbors.has(n.id)));
  const compact = !n.shape || n.shape === "card";
  const flow = isFlowShape(n.shape);
  const tinted = !selected && !p.dimmed && (n.fill || n.tintSurface);
  const emphasis = tinted ? "tint" : "normal";
  const accent = p.dimmed ? palette.border : palette.ink(palette.color(n.color ?? "blue"), emphasis);
  const severity = p.dimmed ? undefined : state.diagnostics?.get(n.id);
  const mark = severity && palette.ink(severity === "error" ? palette.colors.red : palette.colors.amber, emphasis);
  const diagnosticStroke = !active && mark;
  const stroke = selected ? palette.selection : pulse ? palette.ink(palette.color(pulse), emphasis) :
    hovered ? palette.hover : highlighted ? palette.ink(palette.colors.accent, emphasis) :
    diagnosticStroke ? diagnosticStroke :
    !detail.compact || flow || n.shape === "timingBand" ? accent : tinted ? palette.ink(palette.border, "tint") : palette.border;
  const fill = selected ? palette.selected : p.dimmed ? palette.alt : n.fill ? palette.surface(n.fill) :
    n.tintSurface ? palette.tint(n.color ?? "blue") : n.shape === "timingBand" ? palette.alt : palette.card;
  const strong = selected || !!pulse;
  const sw = p.outline(strong, hovered || highlighted);
  c.save();
  if (pulse || focused) {
    c.save();
    const ink = focused ? palette.selection : stroke;
    const weight = (focused ? 2 * design.stroke : design.unit) / p.zoom;
    const offset = design.gap / p.zoom;
    if (focused) c.setLineDash([2 * offset, offset]);
    else c.globalAlpha = 0.35 + 0.25 * Math.sin(phase * 3);
    if (flow) flowNode(p, n, ink, weight);
    else {
      c.beginPath();
      c.roundRect(n.x - offset, n.y - offset, n.width + 2 * offset, n.height + 2 * offset,
        p.radius(2 * design.radius) + offset);
      c.strokeStyle = ink;
      c.lineWidth = weight;
      c.stroke();
    }
    c.restore();
  }
  if (compact) card(p, n, sw, stroke, fill, accent);
  else if (flow) flowNode(p, n, stroke, sw, fill);
  else notation(p, n, stroke, fill, accent, strong || hovered || highlighted || !!diagnosticStroke, sw);
  p.dimmed = false;
  c.restore();
  return mark;
}
