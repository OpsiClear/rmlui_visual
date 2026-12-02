import type { ComparisonMode } from "./types.ts";

export interface ComparisonToolbarButton {
  mode: Exclude<ComparisonMode, "single">;
  tooltip: string;
}

export const comparisonToolbarButtons: ComparisonToolbarButton[] = [
  { mode: "side_by_side", tooltip: "Side by Side" },
  { mode: "overlay", tooltip: "Overlay" },
  { mode: "swipe", tooltip: "Swipe" },
  { mode: "grid", tooltip: "Grid" },
];
