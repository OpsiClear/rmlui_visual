import type { LinkPresentation } from "./geometry.ts";
import type { GraphEdge } from "./types.ts";

type Tier = "silhouette" | "compact" | "summary" | "detail";

/** Mirrors the native graph projection. Font slots are CSS px; layout stays in graph units. */
export class GraphDetail {
  readonly tier: Tier;
  readonly title: number;
  readonly micro: number;
  readonly padding: number;
  readonly titleHeight: number;
  readonly lineHeight: number;
  readonly sectionGap: number;

  constructor(readonly zoom: number) {
    this.tier = zoom < 0.35 ? "silhouette" : zoom < 0.65 ? "compact" : zoom < 0.9 ? "summary" : "detail";
    this.title = zoom < 0.9 ? 14 : zoom < 1.25 ? 18 : zoom < 1.6 ? 22 : zoom < 2 ? 28 : 36;
    this.micro = zoom < 1.25 ? 14 : zoom < 1.6 ? 18 : zoom < 2 ? 22 : 28;
    this.padding = Math.max(12, 4 / zoom);
    this.titleHeight = (this.title + 4) / zoom;
    this.lineHeight = (this.micro + 4) / zoom;
    this.sectionGap = 6 / zoom;
  }

  get full() { return this.tier === "detail"; }
  get summary() { return this.tier === "summary" || this.full; }

  // A narrow or flat card can still identify itself, but cannot carry detail.
  titleSlot(height: number, group = false) {
    const available = height * this.zoom - (group ? 2 : 4);
    return available >= this.title + 4 ? this.title : available >= 18 ? 14 : 0;
  }

  /** Whole supporting lines after the title, any rule, and both outer margins. */
  supportRows(height: number, section: boolean) {
    if (!this.summary) return 0;
    const available = height * this.zoom - this.title - 8 - (section ? 6 : 0);
    const rows = Math.max(0, Math.floor(available / (this.micro + 4)));
    return this.full ? rows : Math.min(1, rows);
  }

  edgeLabel(edge: GraphEdge, links: LinkPresentation) {
    const { id, label, labelMode } = edge;
    if (!label || labelMode === "none" || this.tier === "silhouette") return false;
    if (id === links.selected || id === links.hover) return true;
    if (links.active.size <= 10 && links.active.has(id)) return true;
    if (links.dense || !this.summary || labelMode === "focus") return false;
    return labelMode === "always" || labelMode === "auto" || (this.zoom >= 1.25 && label.length <= 24);
  }
}
