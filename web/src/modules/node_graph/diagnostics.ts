import { stroke } from "../../theme/generated/designScale.ts";
import type { LinkPresentation } from "./geometry.ts";
import type { Paint } from "./paint.ts";
import { type GraphRoute, routePoint } from "./routing.ts";
import type { GraphNode, GraphRect } from "./types.ts";

// A conservative, reusable screen-space mask keeps placement independent of
// graph density. Zero is free, a positive cell belongs to just one card (which
// may straddle its own rim), and negative cells are always occupied.
const cell = 4;

export class DiagnosticLayer {
  private cells = new Int32Array(0);
  private columns = 0;
  private rows = 0;
  private left = 0;
  private top = 0;
  private scale = 0;

  begin(p: Paint, view: GraphRect, cards: readonly GraphNode[], labels: readonly number[], mini?: GraphRect) {
    this.scale = p.zoom / cell;
    this.left = view.x;
    this.top = view.y;
    this.columns = Math.ceil(view.width * this.scale);
    this.rows = Math.ceil(view.height * this.scale);
    const count = this.columns * this.rows;
    if (this.cells.length < count) this.cells = new Int32Array(count);
    else this.cells.fill(0, 0, count);
    for (let i = 0; i < cards.length; ++i) {
      const n = cards[i];
      this.block(n.x, n.y, n.x + n.width, n.y + n.height, i + 1);
    }
    for (const g of p.groupHeaders) this.block(g.x, g.y, g.x + g.width, g.y + g.height);
    // Packed terminal and caption bounds, collected even for unlabelled routes.
    for (let i = 0; i < labels.length; i += 4) this.block(labels[i], labels[i + 1], labels[i + 2], labels[i + 3]);
    if (mini) {
      const x = view.x + mini.x * view.width, y = view.y + mini.y * view.height;
      this.block(x, y, x + mini.width * view.width, y + mini.height * view.height);
    }
  }

  private block(x: number, y: number, right: number, bottom: number, owner = -1) {
    const start = Math.max(0, Math.floor((x - this.left) * this.scale));
    const end = Math.min(this.columns - 1, Math.floor((right - this.left) * this.scale));
    const last = Math.min(this.rows - 1, Math.floor((bottom - this.top) * this.scale));
    for (let row = Math.max(0, Math.floor((y - this.top) * this.scale)); row <= last; ++row) {
      const offset = row * this.columns;
      for (let i = offset + start; i <= offset + end; ++i) this.cells[i] = this.cells[i] ? -1 : owner;
    }
  }

  symbol(p: Paint, x: number, y: number, error: boolean, color: string, owner = 0) {
    const cx = (x - this.left) * this.scale, cy = (y - this.top) * this.scale;
    const pad = 8 / cell; // glyph, keyline and clearance
    const left = Math.floor(cx - pad), right = Math.floor(cx + pad);
    const top = Math.floor(cy - pad), bottom = Math.floor(cy + pad);
    if (left < 0 || right >= this.columns || top < 0 || bottom >= this.rows) return;
    for (let row = top; row <= bottom; ++row) {
      const offset = row * this.columns;
      for (let i = offset + left; i <= offset + right; ++i) {
        if (this.cells[i] && this.cells[i] !== owner) return;
      }
    }
    const c = p.ctx, r = 5 / p.zoom;
    this.block(x - r, y - r, x + r, y + r);
    c.beginPath();
    c.moveTo(x, y - r);
    if (error) {
      c.lineTo(x + r, y);
      c.lineTo(x, y + r);
      c.lineTo(x - r, y);
    } else {
      c.lineTo(x + r, y + r);
      c.lineTo(x - r, y + r);
    }
    c.closePath();
    c.fillStyle = color;
    c.fill();
    c.strokeStyle = p.palette.background;
    c.lineWidth = stroke / p.zoom;
    c.stroke();
  }

  edges(p: Paint, links: LinkPresentation, routes: readonly GraphRoute[]) {
    const { diagnostics, dimOthers } = links.state;
    if (!diagnostics || links.hasNodeFocus || dimOthers) return;
    const { palette } = p;
    for (const route of routes) {
      const { edge, points, longest, bezier } = route;
      const severity = diagnostics.get(edge.id);
      if (!severity || links.active.has(edge.id)) continue;
      const a = points[bezier ? 0 : longest], b = points[bezier ? 3 : longest + 1];
      if (Math.hypot(b.x - a.x, b.y - a.y) * p.zoom < 40) continue;
      const mid = routePoint(route, 0.5);
      const error = severity === "error";
      this.symbol(p, mid.x, mid.y, error, palette.ink(error ? palette.colors.red : palette.colors.amber));
    }
  }
}
