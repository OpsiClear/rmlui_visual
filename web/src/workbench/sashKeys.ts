// Keyboard resizing of a dock sash, shared with the native workbench through tests/parity/shortcuts.json.
export const sashKeyStep = { coarse: 10, fine: 1 } as const;

interface SashKeyPanel {
  width: number;
  edge: "left" | "right";
  minWidth: number;
  maxWidth: number;
  clamp: (width: number) => number;
}

// The panel width a key asks for, or undefined when the key does not resize. Home and End set the panel to its
// minimum and maximum, as the WAI-ARIA window splitter does.
export function sashKeyWidth(key: string, shiftKey: boolean, panel: SashKeyPanel): number | undefined {
  const step = (shiftKey ? sashKeyStep.fine : sashKeyStep.coarse) * (panel.edge === "right" ? 1 : -1);
  if (key === "ArrowLeft") return panel.clamp(panel.width - step);
  if (key === "ArrowRight") return panel.clamp(panel.width + step);
  if (key === "Home") return panel.minWidth;
  if (key === "End") return panel.maxWidth;
  return undefined;
}
