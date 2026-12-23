import {
  body,
  gap,
  leading,
  radius,
  stroke,
  title,
} from "../../theme/generated/designScale.ts";
import {
  badge_width,
  type Metric,
  metric,
  project_stroke,
} from "../../theme/generated/visualLayout.ts";
import { GraphDetail, worldRadius } from "./detail.ts";
import type { GraphPalette } from "./palette.ts";
import type { GraphMarker, GraphPoint, GraphRect } from "./types.ts";

// Both workbench inset faces share Plex Sans's 1000-unit em. Measure them
// at design size before the browser rounds the font box to CSS pixels.
const insetFace = /^["']?(?:IBM Plex Sans|Workbench Screen) Inset\b/;
const unitsPerEm = 1000;
const graphemes = new Intl.Segmenter(undefined, { granularity: "grapheme" });
type CaptionRole =
  | "title"
  | "floor"
  | "compact"
  | "tag"
  | "subtitle"
  | "badge"
  | "hint"
  | "micro"
  | "tick"
  | number;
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
  minimum: number;
  fitted: string;
}

// A final sidebearing need not fit if all the ink does. Use the smaller
// bearing so the same decision is safe for left, center and right alignment.
function extent(m: TextMetrics) {
  const bearing = Math.min(
    -m.actualBoundingBoxLeft,
    m.width - m.actualBoundingBoxRight,
  );
  return bearing > 0 ? m.width - bearing : m.width;
}

function prefixEnd(line: string, minimum: number, segments?: Intl.Segments) {
  let min = 0;
  for (let visible = 0; visible < minimum;) {
    if (min >= line.length) return Infinity;
    const cluster = segments?.containing(min)?.segment ?? line.charAt(min);
    min += cluster.length;
    if (cluster.trim()) ++visible;
  }
  return min;
}

function elide(
  c: CanvasRenderingContext2D,
  line: string,
  width: number,
  minimum: number,
) {
  const segments = /\P{ASCII}/u.test(line)
    ? graphemes.segment(line)
    : undefined;
  const min = prefixEnd(line, minimum, segments);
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
  dimmed = false;
  // Device pixels in a logical pixel. The interface scale is part of it.
  private dpr = 1;
  // Each placed tick occupies [left, right, centerY] in projected pixels.
  private readonly ticks: number[] = [];
  // The actual shape's text plan, not the nominal card width, determines whether
  // the hovered identity is already visible. Never remeasure the scene for help.
  hoverId: string | null = null;
  identityVisible = false;
  readonly groupHeaders: GraphRect[] = [];
  // Guide text drawn outside the cards and headers in this frame.
  readonly guideLabels: GraphRect[] = [];
  readonly barBox: GraphRect = { x: 0, y: 0, width: 0, height: 0 };
  // Each row array owns its indexed label and value runs. Reuse the fitted cells for one card at a time.
  private captions: Partial<Record<CaptionRole, WeakMap<object, Caption>>> = {};
  private alternatives: Partial<Record<CaptionRole, WeakMap<object, Caption>>> =
    {};
  private cells?: Metric;
  private readonly rows: {
    label?: Caption;
    value?: Caption;
    labelWidth: number;
    valueWidth: number;
    center: boolean;
    color: string;
  }[] = [];

  constructor(
    readonly ctx: CanvasRenderingContext2D,
    readonly palette: GraphPalette,
  ) {}

  get zoom() {
    return this.detail.zoom;
  }

  /** A reserved band needs room for the ink and its two strokes, not leading. */
  get bandLine() {
    return (body + 2 * stroke) / this.zoom;
  }

  begin(zoom: number, dpr: number) {
    if (zoom !== this.zoom) this.detail = new GraphDetail(zoom);
    if (dpr !== this.dpr) {
      this.dpr = dpr;
      this.captions = {};
      this.alternatives = {};
    }
    this.ticks.length = this.groupHeaders.length = this.guideLabels.length = 0;
    this.ctx.textBaseline = "alphabetic";
    this.ctx.textAlign = "left";
  }

  stroke(dp: number) {
    return project_stroke(dp, this.zoom) / this.zoom;
  }

  outline(selected: boolean, hovered: boolean) {
    const weight = (selected ? 2 : hovered ? 1.5 : 1) * stroke;
    return Math.max(weight / this.zoom, this.stroke(weight));
  }

  radius(dp: number) {
    return worldRadius(dp, this.zoom);
  }

  line(
    x: number,
    y: number,
    x2: number,
    y2: number,
    color: string,
    width: number,
  ) {
    const c = this.ctx;
    c.beginPath();
    c.moveTo(x, y);
    c.lineTo(x2, y2);
    c.strokeStyle = color;
    c.lineWidth = width;
    c.stroke();
  }

  box(
    x: number,
    y: number,
    w: number,
    h: number,
    radius: number,
    fill: string,
    border?: string,
    width = 1,
  ) {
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
      c.roundRect(
        x + inset,
        y + inset,
        w - width,
        h - width,
        Math.max(0, radius - inset),
      );
      c.lineWidth = width;
      c.strokeStyle = border;
      c.stroke();
    }
  }

  dot(
    x: number,
    y: number,
    r: number,
    fill: string,
    border?: string,
    width = 1,
  ) {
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

  private measure(
    key: object,
    text: string,
    role: CaptionRole,
    alternate = false,
  ) {
    const cache = (alternate ? this.alternatives : this.captions)[role] ??=
      new WeakMap<object, Caption>();
    const size = role === "title"
      ? this.detail.title
      : role === "floor"
      ? title
      : role === "compact"
      ? body
      : this.detail.micro;
    let layout = cache.get(key);
    if (layout && layout.text === text && layout.size === size) return layout;
    const weight = role === "title" || role === "floor" ? 600 : 400;
    const family = this.palette.font;
    const font = `${weight} ${size}px ${family}`;
    const inset = insetFace.test(family);
    const measureFont = inset ? `${weight} ${unitsPerEm}px ${family}` : font;
    const scale = inset ? size / unitsPerEm : 1;
    const source = role === "tag"
      ? text.replace(/[a-z_]/g, (ch) => ch === "_" ? " " : ch.toUpperCase())
      : text;
    const line = source.replace(/\r\n|[\r\n\t\u2028\u2029]/g, " ");
    this.ctx.font = measureFont;
    const m = this.ctx.measureText(line);
    // FreeType rounds each side of the face box outwards at the device
    // font size. An odd height leaves a half pixel in the baseline offset.
    const pixels = inset ? Math.round(size * this.dpr) : this.dpr;
    const ascent = inset
      ? Math.ceil(m.fontBoundingBoxAscent * pixels / unitsPerEm)
      : Math.round(m.fontBoundingBoxAscent * pixels);
    const descent = inset
      ? Math.ceil(m.fontBoundingBoxDescent * pixels / unitsPerEm)
      : Math.round(m.fontBoundingBoxDescent * pixels);
    const baseline = (ascent - descent) / (2 * this.dpr);
    const half = (size + leading) / 2;
    const clip = m.actualBoundingBoxLeft > 0 ||
      m.actualBoundingBoxRight > m.width ||
      m.actualBoundingBoxAscent * scale - baseline > half ||
      m.actualBoundingBoxDescent * scale + baseline > half;
    layout = {
      text,
      line,
      size,
      font,
      measureFont,
      scale,
      advance: m.width * scale,
      extent: extent(m) * scale,
      baseline,
      clip,
      limit: -1,
      minimum: 0,
      fitted: line,
    };
    cache.set(key, layout);
    return layout;
  }

  advance(layout: Caption) {
    return Math.ceil(layout.advance * this.dpr) / (this.zoom * this.dpr);
  }

  captionWidth(key: object, text: string, role: CaptionRole) {
    return this.advance(this.measure(key, text, role));
  }

  private textSpan(width: number) {
    // An already snapped metric advance can round just below an integer after unprojection.
    const pixels = width * this.zoom * this.dpr;
    return Math.floor(pixels + Number.EPSILON * pixels) / this.dpr;
  }

  private fit(
    key: object,
    text: string | undefined,
    width: number,
    role: CaptionRole,
    whole = false,
    alternate = false,
  ) {
    if (!text || width <= 0) return;
    return this.fitMeasured(
      this.measure(key, text, role, alternate),
      width,
      role,
      whole,
    );
  }

  private fitMeasured(
    layout: Caption,
    width: number,
    role: CaptionRole,
    whole = false,
  ) {
    const limit = this.textSpan(width);
    const identity = role === "title" || role === "floor" || role === "compact";
    const minimum = identity && !this.detail.full ? 4 : 3;
    if (layout.extent > limit) {
      if (
        whole || role === "subtitle" || role === "badge" || role === "hint" ||
        role === "tick"
      ) return;
      if (layout.limit !== limit || layout.minimum !== minimum) {
        this.ctx.font = layout.measureFont;
        layout.fitted = elide(
          this.ctx,
          layout.line,
          limit / layout.scale,
          minimum,
        );
        layout.limit = limit;
        layout.minimum = minimum;
      }
    } else if (layout.limit < layout.extent || layout.minimum !== minimum) {
      // A pre-elided label must clear the same grapheme floor as one shortened here.
      // A complete short identifier has no minimum length.
      layout.fitted = layout.line;
      const suffix = layout.line.endsWith("…")
        ? 1
        : layout.line.endsWith("...")
        ? 3
        : 0;
      if (suffix) {
        const prefix = layout.line.slice(0, -suffix);
        const segments = /\P{ASCII}/u.test(prefix)
          ? graphemes.segment(prefix)
          : undefined;
        if (prefixEnd(prefix, minimum, segments) > prefix.length) {
          layout.fitted = "";
        }
      }
      layout.limit = limit;
      layout.minimum = minimum;
    }
    if (layout.fitted) return layout;
  }

  canCaption(
    key: object,
    text: string | undefined,
    width: number,
    role: CaptionRole,
  ) {
    return !!this.fit(key, text, width, role);
  }

  heading(
    key: object,
    text: string,
    width: number,
    height: number,
    group = false,
    alternative?: string,
    compactWidth = width,
  ) {
    const available = group ? height : height - gap / this.zoom;
    if (
      !text || compactWidth <= 0 ||
      available < (group ? this.bandLine : (body + leading) / this.zoom)
    ) return;
    // Below natural scale every title shares the body slot. Otherwise the
    // names that happen to be short would look more important than their peers.
    const { full } = this.detail;
    const primary = full &&
      available >= (this.detail.title + leading) / this.zoom;
    const floor = full && this.detail.title > title &&
      available >= (title + leading) / this.zoom;
    // Whole name, then whole host alternative, then a measured prefix of the name.
    for (let pass = 0; pass < 3; ++pass) {
      const alternate = pass === 1, whole = pass !== 2;
      const label = alternate ? alternative : text;
      if (!label) continue;
      const heading = (primary &&
        this.fit(key, label, width, "title", whole, alternate)) ||
        (floor &&
          this.fit(key, label, width, "floor", whole, alternate)) ||
        this.fit(key, label, compactWidth, "compact", whole, alternate);
      if (heading) return heading;
    }
  }

  subtitle(
    key: object,
    text: string | undefined,
    alternative: string | undefined,
    width: number,
  ) {
    if (!text) return;
    return this.fit(key, text, width, "subtitle") ??
      this.fit(key, alternative, width, "subtitle", true, true);
  }

  /** Fit before planning: an empty or unreadable row must not reserve a line or a rule. */
  prepareRow(
    index: number,
    lines: readonly string[],
    slot: number,
    width: number,
    center: boolean,
    color: string,
  ) {
    const text = lines[slot];
    const tab = text.indexOf("\t");
    const key = tab < 0 ? text : text.slice(0, tab);
    const val = tab < 0 ? "" : text.slice(tab + 1);
    if ((!key && !val) || width <= 0) return false;
    const valueSlot = -slot - 1;
    const label = key ? this.measure(lines, key, slot) : undefined;
    const value = val ? this.measure(lines, val, valueSlot) : undefined;
    let labelWidth = width, valueWidth = width;
    if (label && value) {
      this.cells = metric(
        width,
        this.advance(label),
        this.advance(value),
        undefined,
        this.cells,
      );
      labelWidth = this.cells.label_width;
      valueWidth = this.cells.value_width;
      if (labelWidth <= 0 || valueWidth <= 0) return false;
    }
    // A key and value form one metric. Only single-column prose may elide.
    if (label && !this.fitMeasured(label, labelWidth, slot, !!value)) {
      return false;
    }
    if (value && !this.fitMeasured(value, valueWidth, valueSlot, true)) {
      return false;
    }
    const row = this.rows[index] ??= { labelWidth, valueWidth, center, color };
    row.label = label;
    row.value = value;
    row.labelWidth = labelWidth;
    row.valueWidth = valueWidth;
    row.center = center && !value;
    row.color = color;
    return true;
  }

  row(index: number, left: number, mid: number, width: number) {
    const { label, value, labelWidth, valueWidth, center, color } =
      this.rows[index];
    if (label) {
      this.ink(
        label,
        center ? left + width / 2 : left,
        mid,
        labelWidth,
        center ? "center" : "left",
        color,
      );
    }
    if (value) {
      this.ink(
        value,
        left + width,
        mid,
        valueWidth,
        "right",
        this.palette.text,
      );
    }
  }

  /** Render at the chosen physical slot. Never use fillText's horizontal compression. */
  caption(
    key: object,
    text: string | undefined,
    x: number,
    y: number,
    width: number,
    role: CaptionRole,
    align: LineAlign = "left",
    color = this.palette.text,
  ) {
    const layout = this.fit(key, text, width, role);
    if (layout) this.ink(layout, x, y, width, align, color, role === "tick");
  }

  ink(
    layout: Caption,
    x: number,
    y: number,
    width: number,
    align: LineAlign = "left",
    color = this.palette.text,
    tick = false,
  ) {
    const c = this.ctx, px = this.dpr * this.zoom;
    const sx = Math.round(x * px) / this.dpr, sy = y * this.zoom;
    if (tick) {
      const left = sx - layout.advance / 2, right = sx + layout.advance / 2;
      for (let i = 0; i < this.ticks.length; i += 3) {
        if (
          left < this.ticks[i + 1] + gap && right > this.ticks[i] - gap &&
          Math.abs(sy - this.ticks[i + 2]) < layout.size + leading + gap
        ) return;
      }
      this.ticks.push(left, right, sy);
    }
    c.save();
    c.scale(1 / this.zoom, 1 / this.zoom);
    c.font = layout.font;
    c.fillStyle = this.dimmed ? this.palette.quiet : color;
    c.textAlign = align;
    if (
      layout.clip || layout.fitted !== layout.line ||
      layout.advance > width * this.zoom
    ) {
      const limit = this.textSpan(width);
      const left = align === "center"
        ? limit / 2
        : align === "right"
        ? limit
        : 0;
      const half = (layout.size + leading) / 2;
      c.beginPath();
      c.rect(sx - left, sy - half, limit, 2 * half);
      c.clip();
    }
    // Native Canvas snaps the final pen, not the center and offset separately.
    c.fillText(
      layout.fitted,
      sx,
      Math.round((sy + layout.baseline) * this.dpr) / this.dpr,
    );
    c.restore();
  }

  /** Badges use only spare space. A count never shortens its owner's title. */
  badge(key: object, text: string, right: number, mid: number, space: number) {
    if (!text || space <= 0) return;
    const badge = this.measure(key, text, "badge");
    const used = badge_width(this.advance(badge) * this.zoom) / this.zoom;
    if (used > space) return;
    const width = used - gap / this.zoom;
    if (!this.fitMeasured(badge, width, "badge")) return;
    const height = (this.detail.micro + leading + 2 * stroke) / this.zoom;
    this.box(
      right - width,
      mid - height / 2,
      width,
      height,
      this.radius(radius),
      this.palette.alt,
      this.palette.rule,
      this.stroke(stroke),
    );
    this.ink(
      badge,
      right - width / 2,
      mid,
      width,
      "center",
      this.palette.secondary,
    );
  }

  marker(
    from: GraphPoint,
    tip: GraphPoint,
    kind: GraphMarker,
    color: string,
    size: number,
    pull = 0,
  ) {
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
      this.dot(
        -r,
        0,
        r,
        kind === "dot" ? color : this.palette.background,
        color,
        c.lineWidth,
      );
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
      const dx = length * (diamond ? 0.5 : 1),
        dy = length * (diamond ? 0.34 : hollow ? 0.52 : 0.48);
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
