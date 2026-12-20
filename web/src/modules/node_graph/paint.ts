import { clamp } from "./camera.ts";
import { GraphDetail } from "./detail.ts";
import type { GraphPalette } from "./palette.ts";
import type { GraphMarker, GraphPoint } from "./types.ts";

const mono = "ui-monospace, Menlo, Consolas, monospace";
// Both workbench inset faces share Plex Sans's 1000-unit em. Measure them
// at design size before the browser rounds the font box to CSS pixels.
const insetFace = /^["']?(?:IBM Plex Sans|Workbench Screen) Inset\b/;
const unitsPerEm = 1000;
const graphemes = new Intl.Segmenter(undefined, { granularity: "grapheme" });
type CaptionRole = "title" | "compact" | "tag" | "subtitle" | "badge" | "hint" | "micro" | "tick" | number;
type LineAlign = "left" | "center" | "right";

interface Caption {
  text: string;
  line: string;
  size: number;
  font: string;
  measureFont: string;
  scale: number;
  advance: number;
  extent: number;
  baseline: number;
  clip: boolean;
  limit: number;
  fitted: string;
}

// A final sidebearing need not fit if all the ink does. Use the smaller
// bearing so the same decision is safe for left, center and right alignment.
function extent(m: TextMetrics) {
  const bearing = Math.min(-m.actualBoundingBoxLeft, m.width - m.actualBoundingBoxRight);
  return bearing > 0 ? m.width - bearing : m.width;
}

function elide(c: CanvasRenderingContext2D, line: string, width: number, minimum: number) {
  const segments = /\P{ASCII}/u.test(line) ? graphemes.segment(line) : undefined;
  let min = 0;
  for (let visible = 0; visible < minimum;) {
    if (min >= line.length) return "";
    const cluster = segments?.containing(min)?.segment ?? line.charAt(min);
    min += cluster.length;
    if (cluster.trim()) ++visible;
  }
  let low = min, high = line.length, fitted = "";
  while (low < high) {
    const mid = Math.floor((low + high) / 2);
    const cluster = segments?.containing(mid);
    const cut = cluster?.index ?? mid;
    const candidate = line.slice(0, cut).trimEnd() + "…";
    if (extent(c.measureText(candidate)) <= width) {
      if (candidate.length > min) fitted = candidate;
      low = cut + (cluster?.segment.length ?? 1);
    } else high = cut;
  }
  return fitted;
}

/** All coordinates are in graph units except device-sized labels. */
export class Paint {
  detail = new GraphDetail(1);
  private dpr = 1;
  // Each placed tick occupies [left, right, centerY] in projected pixels.
  private readonly ticks: number[] = [];
  // Named roles use the owning node/group/guide. Monospace rows use their array and index.
  private captions: Partial<Record<CaptionRole, WeakMap<object, Caption>>> = {};

  constructor(readonly ctx: CanvasRenderingContext2D, readonly palette: GraphPalette) {}

  get zoom() { return this.detail.zoom; }

  begin(zoom: number, dpr: number) {
    if (zoom !== this.zoom) this.detail = new GraphDetail(zoom);
    if (dpr !== this.dpr) {
      this.dpr = dpr;
      this.captions = {};
    }
    this.ticks.length = 0;
    this.ctx.textBaseline = "alphabetic";
    this.ctx.textAlign = "left";
  }

  stroke(dp: number) {
    return Math.max(0.75, dp * clamp(this.zoom, 0.38, 1.35)) / this.zoom;
  }

  radius(dp: number) {
    return dp * clamp(this.zoom, 0.3, 1.25) / this.zoom;
  }

  line(x: number, y: number, x2: number, y2: number, color: string, width: number) {
    const c = this.ctx;
    c.beginPath();
    c.moveTo(x, y);
    c.lineTo(x2, y2);
    c.strokeStyle = color;
    c.lineWidth = width;
    c.stroke();
  }

  box(x: number, y: number, w: number, h: number, radius: number, fill: string, border?: string, width = 1) {
    const c = this.ctx;
    c.beginPath();
    c.roundRect(x, y, w, h, radius);
    c.fillStyle = fill;
    c.fill();
    if (border) {
      // Native rectangles include their entire stroke inside the content bounds.
      if (width >= w || width >= h) {
        c.fillStyle = border;
        c.fill();
        return;
      }
      const inset = width / 2;
      c.beginPath();
      c.roundRect(x + inset, y + inset, w - width, h - width, Math.max(0, radius - inset));
      c.lineWidth = width;
      c.strokeStyle = border;
      c.stroke();
    }
  }

  dot(x: number, y: number, r: number, fill: string, border?: string, width = 1) {
    const c = this.ctx;
    c.beginPath();
    c.arc(x, y, r, 0, Math.PI * 2);
    c.fillStyle = fill;
    c.fill();
    if (border) {
      c.lineWidth = width;
      c.strokeStyle = border;
      c.stroke();
    }
  }

  textLeft(x: number) {
    const px = this.zoom * this.dpr;
    return Math.round(x * px) / px;
  }

  private measure(key: object, text: string, role: CaptionRole) {
    const cache = this.captions[role] ??= new WeakMap<object, Caption>();
    const size = role === "title" ? this.detail.title : role === "compact" ? 14 : this.detail.micro;
    let layout = cache.get(key);
    if (layout && layout.text === text && layout.size === size) return layout;
    const weight = role === "title" && size >= 18 ? 700 : 400;
    const family = typeof role === "number" ? mono : this.palette.font;
    const font = `${weight} ${size}px ${family}`;
    const inset = insetFace.test(family);
    const measureFont = inset ? `${weight} ${unitsPerEm}px ${family}` : font;
    const scale = inset ? size / unitsPerEm : 1;
    const source = role === "tag" ? text.replace(/_/g, " ").toUpperCase() : text;
    const line = source.replace(/\r\n|[\r\n\t\u2028\u2029]/g, " ");
    this.ctx.font = measureFont;
    const m = this.ctx.measureText(line);
    // FreeType rounds each side of the face box outwards at the device
    // font size. An odd height leaves a half pixel in the baseline offset.
    const pixels = inset ? Math.round(size * this.dpr) : this.dpr;
    const ascent = inset ? Math.ceil(m.fontBoundingBoxAscent * pixels / unitsPerEm) : Math.round(m.fontBoundingBoxAscent * pixels);
    const descent = inset ? Math.ceil(m.fontBoundingBoxDescent * pixels / unitsPerEm) : Math.round(m.fontBoundingBoxDescent * pixels);
    const baseline = (ascent - descent) / (2 * this.dpr);
    const half = (size + 4) / 2;
    const clip = m.actualBoundingBoxLeft > 0 || m.actualBoundingBoxRight > m.width ||
      m.actualBoundingBoxAscent * scale - baseline > half || m.actualBoundingBoxDescent * scale + baseline > half;
    layout = { text, line, size, font, measureFont, scale, advance: m.width * scale,
      extent: extent(m) * scale, baseline, clip, limit: 0, fitted: line };
    cache.set(key, layout);
    return layout;
  }

  captionWidth(key: object, text: string, role: CaptionRole) {
    return Math.ceil(this.measure(key, text, role).advance * this.dpr) / (this.zoom * this.dpr);
  }

  private fit(key: object, text: string | undefined, width: number, role: CaptionRole) {
    if (!text || width * this.zoom < 6) return;
    const limit = Math.floor(width * this.zoom * this.dpr) / this.dpr;
    const layout = this.measure(key, text, role);
    if (layout.extent > limit) {
      // Small headings use measured graphemes, not an em estimate. Keep that
      // policy through compact/summary so zooming in never erases a fitted name.
      const identity = role === "title" && !this.detail.full;
      if ((!identity && (this.detail.tier === "silhouette" || limit < 4 * layout.size)) ||
        role === "badge" || role === "hint" || role === "tick") return;
      if (layout.limit !== limit) {
        this.ctx.font = layout.measureFont;
        layout.fitted = elide(this.ctx, layout.line, limit / layout.scale, identity ? 4 : 3);
        layout.limit = limit;
      }
    } else if (layout.fitted !== layout.line) {
      layout.fitted = layout.line;
      layout.limit = limit;
    }
    if (layout.fitted) return layout;
  }

  canCaption(key: object, text: string | undefined, width: number, role: CaptionRole) {
    return !!this.fit(key, text, width, role);
  }

  heading(key: object, text: string, width: number, height: number, group = false) {
    const slot = this.detail.titleSlot(height, group);
    if (!slot) return;
    if (slot === this.detail.title && this.canCaption(key, text, width, "title")) return "title";
    if (this.detail.title > 14 && this.canCaption(key, text, width, "compact")) return "compact";
  }

  /** Render at the chosen physical slot. Never use fillText's horizontal compression. */
  caption(key: object, text: string | undefined, x: number, y: number, width: number, role: CaptionRole,
    align: LineAlign = "left", color = this.palette.text) {
    const layout = this.fit(key, text, width, role);
    if (!layout) return;
    const c = this.ctx, px = this.dpr * this.zoom;
    const sx = Math.round(x * px) / this.dpr, sy = y * this.zoom;
    if (role === "tick") {
      const left = sx - layout.advance / 2, right = sx + layout.advance / 2;
      for (let i = 0; i < this.ticks.length; i += 3) {
        if (left < this.ticks[i + 1] + 4 && right > this.ticks[i] - 4 &&
          Math.abs(sy - this.ticks[i + 2]) < layout.size + 8) return;
      }
      this.ticks.push(left, right, sy);
    }
    c.save();
    c.scale(1 / this.zoom, 1 / this.zoom);
    c.font = layout.font;
    c.fillStyle = color;
    c.textAlign = align;
    if (layout.clip || layout.fitted !== layout.line || layout.advance > width * this.zoom) {
      const limit = Math.floor(width * px) / this.dpr;
      const left = align === "center" ? limit / 2 : align === "right" ? limit : 0;
      const half = (layout.size + 4) / 2;
      c.beginPath();
      c.rect(sx - left, sy - half, limit, 2 * half);
      c.clip();
    }
    // Native Canvas snaps the final pen, not the center and offset separately.
    c.fillText(layout.fitted, sx, Math.round((sy + layout.baseline) * this.dpr) / this.dpr);
    c.restore();
  }

  /** Badges use only spare space. A count never shortens its owner's title. */
  badge(key: object, text: string, right: number, mid: number, space: number, border = this.palette.border) {
    if (!this.detail.full || space * this.zoom < 30) return;
    const width = Math.max(24 / this.zoom, this.captionWidth(key, text, "badge") + 12 / this.zoom);
    if (width + 6 / this.zoom > space) return;
    const height = this.detail.lineHeight + 2 / this.zoom;
    this.box(right - width, mid - height / 2, width, height, this.radius(7), this.palette.alt, border, this.stroke(1));
    this.caption(key, text, right - width / 2, mid, width - 8 / this.zoom, "badge", "center", this.palette.secondary);
  }

  marker(from: GraphPoint, tip: GraphPoint, kind: GraphMarker, color: string, size: number, pull = 0) {
    if (kind === "none") return;
    const dx = tip.x - from.x, dy = tip.y - from.y;
    if (Math.abs(dx) + Math.abs(dy) < 1e-4) return;
    const c = this.ctx;
    c.save();
    c.translate(tip.x, tip.y);
    c.rotate(Math.atan2(dy, dx));
    if (pull) c.translate(-pull, 0);
    c.strokeStyle = color;
    c.fillStyle = color;
    c.lineWidth = this.stroke(1.6);
    c.beginPath();
    if (kind === "circle_plus" || kind === "dot") {
      const r = size * 0.68;
      this.dot(-r, 0, r, kind === "dot" ? color : this.palette.background, color, c.lineWidth);
      if (kind === "circle_plus") {
        this.line(-r, -r * 0.65, -r, r * 0.65, color, c.lineWidth);
        this.line(-r * 1.65, 0, -r * 0.35, 0, color, c.lineWidth);
      }
    } else if (kind === "socket") {
      c.arc(0, 0, size * 0.88, Math.PI * 0.55, Math.PI * 1.45);
      c.stroke();
    } else if (kind === "open_arrow") {
      c.moveTo(-size, -size * 0.5);
      c.lineTo(0, 0);
      c.lineTo(-size, size * 0.5);
      c.stroke();
    } else {
      const diamond = kind === "hollow_diamond" || kind === "filled_diamond";
      const hollow = kind === "hollow_triangle" || kind === "hollow_diamond";
      const length = size * (diamond ? 1.35 : hollow ? 1.25 : 1);
      const dx = length * (diamond ? 0.5 : 1), dy = length * (diamond ? 0.34 : hollow ? 0.52 : 0.48);
      c.moveTo(0, 0);
      c.lineTo(-dx, -dy);
      if (diamond) c.lineTo(-length, 0);
      c.lineTo(-dx, dy);
      c.closePath();
      if (hollow) c.fillStyle = this.palette.background;
      c.fill();
      if (diamond || hollow) c.stroke();
    }
    c.restore();
  }
}
