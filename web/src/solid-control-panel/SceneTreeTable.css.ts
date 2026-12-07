import { style } from "@vanilla-extract/css";

export const tableWrapper = style({
  borderRadius: "var(--viser-radius-xs)",
  padding: "0.1em 0",
  overflowX: "auto",
  display: "flex",
  flexDirection: "column",
  gap: "0",
});

export const propsWrapper = style({
  position: "relative",
  boxSizing: "border-box",
  overflowX: "auto",
  display: "flex",
  flexDirection: "column",
  gap: "var(--viser-spacing-xs)",
});
