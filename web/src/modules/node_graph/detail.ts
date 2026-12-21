import { type CardPlan, plan_card, type Projection, project_radius, projection } from "../../theme/generated/visualLayout.ts";
import type { LinkPresentation } from "./geometry.ts";
import type { GraphEdge } from "./types.ts";

export function worldRadius(dp: number, zoom: number) {
  return project_radius(dp, zoom) / zoom;
}

/** The reference level controls graph chrome, not how many rows a particular box can show. */
export class GraphDetail {
  private readonly layout: Projection;
  private card?: CardPlan;

  constructor(readonly zoom: number) {
    this.layout = projection(zoom);
  }

  get title() { return this.layout.title; }
  get micro() { return this.layout.micro; }
  get padding() { return this.layout.padding; }
  get titleHeight() { return this.layout.title_height; }
  get lineHeight() { return this.layout.line_height; }
  get compact() { return this.layout.level >= 1; }
  get summary() { return this.layout.level >= 2; }
  get full() { return this.layout.level === 3; }

  // Only the current card needs a plan; don't allocate another one on every animation frame.
  plan(width: number, height: number, rows: number, tag: boolean, subtitle: boolean, sections: boolean,
    split = 0, fallback = 0) {
    this.card = plan_card(this.zoom, width, height, rows, tag, subtitle, sections, split, 3, fallback, this.card);
    return this.card;
  }

  edgeLabel(edge: GraphEdge, links: LinkPresentation) {
    const { id, label, labelMode } = edge;
    if (!label || labelMode === "none" || !this.compact) return false;
    // Explicitly labelled routes can reserve their own message lanes.
    if (labelMode === "always" && edge.points && edge.points.length >= 2) return true;
    if (id === links.selected || id === links.hover) return true;
    if (links.active.size <= 10 && links.active.has(id)) return true;
    if (links.dense || !this.summary || labelMode === "focus") return false;
    return labelMode === "always" || labelMode === "auto" || this.full;
  }
}
