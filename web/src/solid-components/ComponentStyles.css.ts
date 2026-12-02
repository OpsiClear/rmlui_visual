import { globalStyle, style } from "@vanilla-extract/css";

// Focus ring constant for accessibility
const focusRingColor = "var(--vscode-focusBorder)";

// Base button style with focus states
export const buttonBase = style({
  whiteSpace: "nowrap",
  textOverflow: "ellipsis",
  overflow: "hidden",
  ":hover": {
    backgroundColor: "var(--vscode-button-hoverBackground)",
  },
  ":active": {
    opacity: "0.85",
  },
  ":focus-visible": {
    outline: `2px solid ${focusRingColor}`,
    outlineOffset: "2px",
  },
  ":focus": {
    outline: "none",
  },
});

// Base input style with focus states and disabled styling
export const inputBase = style({
  "::placeholder": {
    color: "var(--vscode-input-placeholderForeground)",
  },
  ":focus-visible": {
    outline: `2px solid ${focusRingColor}`,
    outlineOffset: "2px",
  },
  ":focus": {
    outline: "none",
  },
  ":disabled": {
    opacity: "var(--viser-opacity-disabled)",
    cursor: "not-allowed",
    color: "var(--vscode-disabledForeground)",
    backgroundColor: "var(--vscode-input-background)",
  },
  selectors: {
    "&:disabled:focus-visible": {
      outline: "none",
    },
  },
});

// Canonical form-input chrome shared by NumberInput, TextInput, Vector, and
// any future single-line text/number control. Provides the full visual
// stack (background, border, padding, font, height, hover/focus/disabled)
// so individual components only need to layer behaviour on top.
//
// Notes:
// - `width: 100%` lets the input fill its parent's flex/grid cell.
// - `min-width: 0` is critical inside flex parents so the input can shrink
//   below its intrinsic content size; without it, long values would push
//   the surrounding row wider than its container.
// - The hover border lift uses focusBorder so the affordance survives
//   theming, including high-contrast themes.
// - Disabled styling is on the element itself (not the parent) so the
//   `not-allowed` cursor lands precisely over the input area.
export const formControlBase = style([
  inputBase,
  {
    width: "100%",
    minWidth: 0,
    height: "var(--viser-component-input-height)",
    minHeight: "var(--viser-component-input-height)",
    padding: "var(--viser-component-input-padding)",
    fontSize: "var(--viser-component-input-fontSize)",
    color: "var(--vscode-input-foreground)",
    backgroundColor: "var(--vscode-input-background)",
    border: "1px solid var(--vscode-input-border)",
    borderRadius: "var(--viser-radius-sm)",
    boxSizing: "border-box",
    transition: "border-color var(--viser-motion-fast, 0.15s) ease",
    selectors: {
      "&:hover:not(:disabled):not(:focus-visible)": {
        borderColor: "var(--vscode-focusBorder)",
      },
    },
  },
]);

// Segmented button style with inset focus ring (for segmented radio, etc.)
export const segmentedButton = style({
  ":focus-visible": {
    outline: `2px solid ${focusRingColor}`,
    outlineOffset: "-2px",
  },
  ":focus": {
    outline: "none",
  },
});

// Interactive element style with focus states (for checkbox, radio, etc.)
export const interactiveBase = style({
  ":focus-visible": {
    outline: `2px solid ${focusRingColor}`,
    outlineOffset: "2px",
  },
  ":focus": {
    outline: "none",
  },
});

// ============================================================================
// Toggle switch (oval track + circular thumb) — used by the checkbox component
// ============================================================================
//
// Sizing is anchored to the form-row input height so a toggle aligns to the
// same vertical baseline as text inputs and sliders sharing the same labeled
// row.  All dimensions derive from a single height token plus a single
// inset constant so the left and right gaps between the thumb and the
// track are guaranteed identical:
//
//   trackHeight  = H         (height token)
//   trackWidth   = H * 1.75
//   thumbInset   = I         (single source of truth, 2px)
//   thumbSize    = H - 2*I
//   thumbTravel  = trackWidth - thumbSize - 2*I
//                = H*1.75 - (H - 2*I) - 2*I
//                = H*0.75
//
// The travel simplifies to `H * 0.75` exactly, but only when both rest and
// checked states use the same inset on every side. Earlier versions used
// `left: 2px` for rest and an approximated translate that drifted by ~1px
// on either side; the variables below remove that drift entirely.

const TOGGLE_H = "var(--viser-component-toggle-height, 1.125rem)";
const TOGGLE_INSET = "2px";
const TOGGLE_THUMB_SIZE = `calc(${TOGGLE_H} - 2 * ${TOGGLE_INSET})`;
const TOGGLE_TRAVEL =
  `calc(${TOGGLE_H} * 1.75 - ${TOGGLE_THUMB_SIZE} - 2 * ${TOGGLE_INSET})`;

export const toggleSwitch = style({
  // The wrapper is the click target — the visible track sits inside it.
  position: "relative",
  display: "inline-flex",
  alignItems: "center",
  justifyContent: "flex-start",
  height: TOGGLE_H,
  width: `calc(${TOGGLE_H} * 1.75)`,
  flexShrink: 0,
  cursor: "pointer",
  // Keep keyboard focus on the visually-hidden input — selectors below
  // promote that focus state up to the visible track.
  selectors: {
    "&[aria-disabled='true']": {
      cursor: "not-allowed",
      opacity: "var(--viser-opacity-disabled)",
    },
  },
});

export const toggleInput = style({
  // Visually hidden but kept in the layout so it can receive focus.
  position: "absolute",
  inset: 0,
  width: "100%",
  height: "100%",
  margin: 0,
  opacity: 0,
  cursor: "inherit",
  zIndex: 1,
});

export const toggleTrack = style({
  position: "absolute",
  inset: 0,
  borderRadius: "999px",
  border: "1px solid var(--vscode-checkbox-border)",
  backgroundColor: "var(--vscode-checkbox-background)",
  transition:
    "background-color 0.15s ease, border-color 0.15s ease, box-shadow 0.15s ease",
  boxSizing: "border-box",
  selectors: {
    // Hover (only when not disabled) — subtle lift via border color.
    [`${toggleSwitch}:not([aria-disabled='true']):hover &`]: {
      borderColor: "var(--vscode-focusBorder)",
    },
    // Checked (input is the previous sibling — `:has()` gives us the state).
    [`${toggleSwitch}:has(${toggleInput}:checked) &`]: {
      backgroundColor: "var(--vscode-button-background)",
      borderColor: "var(--vscode-button-background)",
    },
    // Keyboard focus ring on the visible track (input keeps focus).
    [`${toggleSwitch}:has(${toggleInput}:focus-visible) &`]: {
      boxShadow: `0 0 0 2px ${focusRingColor}`,
    },
  },
});

export const toggleThumb = style({
  position: "absolute",
  // Anchor at the top-left corner of the track plus the inset, then
  // vertically center via translate. Travelling along X is then simply
  // `TOGGLE_TRAVEL`, which is exactly the gap that has to close on the
  // right side at rest.
  top: "50%",
  left: TOGGLE_INSET,
  width: TOGGLE_THUMB_SIZE,
  height: TOGGLE_THUMB_SIZE,
  borderRadius: "50%",
  backgroundColor: "var(--vscode-checkbox-foreground)",
  transform: "translate(0, -50%)",
  transition: "transform 0.18s ease, background-color 0.15s ease",
  boxShadow: "0 1px 2px rgba(0, 0, 0, 0.25)",
  pointerEvents: "none",
  selectors: {
    // When checked, slide the thumb across by exactly the empty gap.
    [`${toggleSwitch}:has(${toggleInput}:checked) &`]: {
      transform: `translate(${TOGGLE_TRAVEL}, -50%)`,
      backgroundColor: "var(--vscode-button-foreground)",
    },
  },
});

// ============================================================================
// Radio (non-segmented variant) — circular dial with inner dot
// ============================================================================
//
// Same `:has()`-based pattern as the toggle switch: a wrapping label owns
// the click target plus aria/disabled state, the visible chrome reads its
// state from selectors against the hidden input.

export const radioWrapper = style({
  position: "relative",
  display: "inline-flex",
  alignItems: "center",
  cursor: "pointer",
  selectors: {
    "&[aria-disabled='true']": {
      cursor: "not-allowed",
      opacity: "var(--viser-opacity-disabled)",
    },
  },
});

export const radioInput = style({
  position: "absolute",
  width: "var(--viser-component-radio-size)",
  height: "var(--viser-component-radio-size)",
  margin: 0,
  opacity: 0,
  cursor: "inherit",
  zIndex: 1,
});

export const radioDial = style({
  width: "var(--viser-component-radio-size)",
  height: "var(--viser-component-radio-size)",
  flexShrink: 0,
  border: "1px solid var(--vscode-checkbox-border)",
  borderRadius: "50%",
  backgroundColor: "var(--vscode-checkbox-background)",
  display: "inline-flex",
  alignItems: "center",
  justifyContent: "center",
  boxSizing: "border-box",
  transition:
    "border-color 0.15s ease, background-color 0.15s ease, box-shadow 0.15s ease",
  selectors: {
    // Hover affordance (only when not disabled).
    [`${radioWrapper}:not([aria-disabled='true']):hover &`]: {
      borderColor: "var(--vscode-focusBorder)",
    },
    // Checked: highlight the rim. The inner dot is a separate element so
    // it can fade in independently.
    [`${radioWrapper}:has(${radioInput}:checked) &`]: {
      borderColor: "var(--vscode-focusBorder)",
    },
    // Keyboard focus ring on the dial.
    [`${radioWrapper}:has(${radioInput}:focus-visible) &`]: {
      boxShadow: `0 0 0 2px ${focusRingColor}`,
    },
  },
});

export const radioDot = style({
  width: "var(--viser-component-radio-dotSize)",
  height: "var(--viser-component-radio-dotSize)",
  borderRadius: "50%",
  backgroundColor: "var(--vscode-checkbox-foreground)",
  transform: "scale(0)",
  transition: "transform 0.15s ease",
  selectors: {
    [`${radioWrapper}:has(${radioInput}:checked) &`]: {
      transform: "scale(1)",
    },
  },
});

export const radioLabel = style({
  paddingLeft: "var(--viser-spacing-xs)",
  fontSize: "var(--viser-typography-fontSize-sm)",
  color: "var(--vscode-foreground)",
  cursor: "inherit",
  userSelect: "none",
  selectors: {
    [`${radioWrapper}[aria-disabled='true'] &`]: {
      color: "var(--vscode-disabledForeground)",
    },
  },
});

// ============================================================================
// Toggle button (sticky on/off button) — uses aria-pressed for state
// ============================================================================
//
// Single button whose pressed state is conveyed via `aria-pressed`. The
// component still passes a `--toggleButton-color` CSS variable inline when
// a custom color is provided (set by the Python `color` param).

export const stickyToggleButton = style({
  width: "100%",
  minHeight: "var(--viser-component-button-height)",
  padding: "var(--viser-component-button-padding)",
  fontSize: "var(--viser-component-button-fontSize)",
  borderRadius: "var(--viser-radius-sm)",
  border: "1px solid var(--vscode-editorWidget-border)",
  backgroundColor: "var(--vscode-button-secondaryBackground)",
  color: "var(--vscode-button-secondaryForeground)",
  display: "flex",
  alignItems: "center",
  justifyContent: "center",
  gap: "var(--viser-spacing-sm)",
  boxSizing: "border-box",
  cursor: "pointer",
  transition:
    "background-color 0.15s ease, color 0.15s ease, border-color 0.15s ease",
  selectors: {
    "&:hover:not(:disabled):not([aria-pressed='true'])": {
      backgroundColor: "var(--vscode-button-secondaryHoverBackground)",
    },
    "&[aria-pressed='true']": {
      backgroundColor:
        "var(--toggleButton-color, var(--vscode-button-background))",
      color: "var(--vscode-button-foreground)",
      borderColor: "var(--vscode-focusBorder)",
    },
    "&[aria-pressed='true']:hover:not(:disabled)": {
      filter: "brightness(1.05)",
    },
    "&:focus-visible": {
      outline: `2px solid ${focusRingColor}`,
      outlineOffset: "2px",
    },
    "&:focus": {
      outline: "none",
    },
    "&:disabled": {
      opacity: "var(--viser-opacity-disabled)",
      cursor: "not-allowed",
      color: "var(--vscode-disabledForeground)",
    },
  },
});

export const htmlIconWrapper = style({
  // Use 1em to scale with font size, not fill entire container
  height: "1em",
  width: "1em",
  position: "relative",
  display: "inline-flex",
  alignItems: "center",
  justifyContent: "center",
  flexShrink: 0,
});

globalStyle(`${htmlIconWrapper} svg`, {
  // SVG fills 100% of the wrapper
  height: "100%",
  width: "100%",
  // Inherit color for SVG icons
  color: "currentColor",
  // Remove any borders or outlines that might appear
  border: "none",
  outline: "none",
  display: "block",
});

// Lucide icons use stroke-based rendering with fill="none" on paths
// Only apply fill to paths that have an EXPLICIT fill attribute that's NOT "none"
// Paths without fill attribute should NOT get fill (they rely on stroke)
globalStyle(
  `${htmlIconWrapper} svg path[fill]:not([fill="none"]):not([fill="transparent"])`,
  {
    fill: "currentColor",
  },
);

// Paths with fill="none" should stay transparent (stroke-based icons)
globalStyle(`${htmlIconWrapper} svg path[fill="none"]`, {
  fill: "none !important",
});

// For stroke-based icons: apply stroke to paths that have stroke attribute
globalStyle(`${htmlIconWrapper} svg path[stroke]:not([stroke="none"])`, {
  stroke: "currentColor",
});

// Paths without fill should use stroke (Lucide icon pattern)
globalStyle(`${htmlIconWrapper} svg path:not([fill])`, {
  fill: "none",
  stroke: "currentColor",
});

// Hidden background paths (stroke="none") - completely hide them
// Lucide icons use this as a hit-target area, not for display
globalStyle(`${htmlIconWrapper} svg path[stroke="none"]`, {
  display: "none",
});

// Activity bar icon class - more aggressive styling for clean icons
export const activityBarIcon = style({
  // Activity bar icons should be clean without any borders
  display: "flex",
  alignItems: "center",
  justifyContent: "center",
  border: "none",
  outline: "none",
  background: "transparent",
  boxShadow: "none",
});

// Base SVG styling for activity bar icons
globalStyle(`${activityBarIcon} svg`, {
  height: "100%",
  width: "100%",
  color: "currentColor",
  border: "none !important",
  outline: "none !important",
  background: "transparent !important",
  display: "block",
  boxShadow: "none !important",
});

// Lucide icons are stroke-based - ensure all elements inherit currentColor for stroke
globalStyle(`${activityBarIcon} svg circle`, {
  stroke: "currentColor",
});

globalStyle(`${activityBarIcon} svg rect`, {
  stroke: "currentColor",
});

globalStyle(`${activityBarIcon} svg path`, {
  stroke: "currentColor",
});

globalStyle(`${activityBarIcon} svg line`, {
  stroke: "currentColor",
});

globalStyle(`${activityBarIcon} svg polyline`, {
  stroke: "currentColor",
});

// Lucide icons are stroke-based - ensure all elements inherit currentColor for stroke
globalStyle(`${htmlIconWrapper} svg circle`, {
  stroke: "currentColor",
});

globalStyle(`${htmlIconWrapper} svg rect`, {
  stroke: "currentColor",
});

globalStyle(`${htmlIconWrapper} svg path`, {
  stroke: "currentColor",
});

globalStyle(`${htmlIconWrapper} svg line`, {
  stroke: "currentColor",
});

globalStyle(`${htmlIconWrapper} svg polyline`, {
  stroke: "currentColor",
});

// Table action button style with VS Code theming
export const tableActionButton = style({
  padding: "4px 6px",
  fontSize: "var(--viser-typography-fontSize-sm)",
  fontWeight: "500",
  backgroundColor: "var(--vscode-button-secondaryBackground)",
  color: "var(--vscode-button-secondaryForeground)",
  border: "1px solid var(--vscode-editorWidget-border)",
  borderRadius: "var(--viser-radius-sm)",
  cursor: "pointer",
  display: "inline-flex",
  alignItems: "center",
  justifyContent: "center",
  transition: "background-color 0.15s ease, opacity 0.15s ease",
  selectors: {
    "&:hover:not(:disabled)": {
      backgroundColor: "var(--vscode-button-secondaryHoverBackground)",
    },
    "&:active:not(:disabled)": {
      opacity: "0.8",
    },
    "&:disabled": {
      opacity: "var(--viser-opacity-disabled)",
      cursor: "not-allowed",
      pointerEvents: "none",
    },
    "&:focus-visible": {
      outline: `2px solid ${focusRingColor}`,
      outlineOffset: "2px",
    },
    "&:focus": {
      outline: "none",
    },
  },
});

// Button group container style
// Flex-wrap layout: buttons take their natural label width and pack greedily.
// When a row can't fit the next button, it wraps to a new row that itself
// is fully filled by the remaining buttons (no empty grid cells). The 1px
// gap between cells shows the container's background-color as a uniform
// divider that stays aligned across rows.
export const buttonGroupContainer = style({
  display: "flex",
  flexWrap: "wrap",
  alignItems: "stretch",
  width: "100%",
  minWidth: 0,
  gap: "1px",
  backgroundColor: "var(--vscode-editorWidget-border)",
  border: "1px solid var(--vscode-editorWidget-border)",
  borderRadius: "var(--viser-radius-sm)",
  overflow: "hidden",
  boxSizing: "border-box",
});

// Button group item style
export const buttonGroupItem = style({
  selectors: {
    "&:hover:not(:disabled)": {
      backgroundColor: "var(--vscode-list-hoverBackground)",
    },
  },
});

export const tabTrigger = style({
  padding: "0.25em 0.5em",
  border: "none",
  background: "transparent",
  cursor: "pointer",
  display: "flex",
  alignItems: "center",
  gap: "0.375em",
  fontSize: "var(--viser-typography-fontSize-sm)",
  borderBottom: "2px solid transparent",
  color: "var(--vscode-tab-inactiveForeground)",
  transition: "border-color 0.2s, color 0.2s",
  selectors: {
    "&[data-selected]": {
      borderBottomColor: "var(--vscode-button-background)",
      color: "var(--vscode-tab-activeForeground)",
    },
    "&:hover": {
      color: "var(--vscode-tab-activeForeground)",
    },
    "&:focus-visible": {
      outline: `2px solid ${focusRingColor}`,
      outlineOffset: "2px",
    },
  },
});

// Toolbar button style with hover effects
// Single source of truth for all icon buttons (top bar, toolbar, panel headers).
// Activity bar buttons use a separate class due to their larger icon size.
export const toolbarButton = style({
  width: "var(--viser-component-toolbar-buttonSize)",
  height: "var(--viser-component-toolbar-buttonSize)",
  backgroundColor: "transparent",
  padding: "var(--viser-component-toolbar-buttonPadding)",
  display: "inline-flex",
  alignItems: "center",
  justifyContent: "center",
  borderRadius: "var(--viser-radius-sm)",
  transition: "background-color 0.15s ease",
  selectors: {
    "&:hover:not(:disabled):not([data-active])": {
      backgroundColor: "var(--vscode-toolbar-hoverBackground)",
    },
    "&[data-active]": {
      backgroundColor: "var(--vscode-toolbar-activeBackground)",
    },
    "&:disabled": {
      opacity: "var(--viser-opacity-disabled)",
      cursor: "not-allowed",
    },
    "&:focus-visible": {
      outline: `1px solid ${focusRingColor}`,
      outlineOffset: "-1px",
    },
  },
});

// Status button style with hover effects
export const statusButton = style({
  backgroundColor: "transparent",
  transition: "background-color 0.15s ease",
  selectors: {
    "&:hover:not(:disabled)": {
      backgroundColor: "var(--vscode-statusBar-hoverBackground)",
    },
    "&:focus-visible": {
      outline: `2px solid ${focusRingColor}`,
      outlineOffset: "2px",
    },
  },
});

// Calendar day button style for date picker
export const calendarDay = style({
  backgroundColor: "transparent",
  transition: "background-color 0.15s ease, border-color 0.15s ease",
  selectors: {
    "&:hover:not(:disabled):not([data-selected])": {
      backgroundColor: "var(--vscode-list-hoverBackground)",
    },
    "&[data-selected]": {
      backgroundColor: "var(--vscode-button-background)",
      color: "var(--vscode-button-foreground)",
    },
    "&[data-today]:not([data-selected])": {
      backgroundColor: "var(--vscode-list-hoverBackground)",
      fontWeight: "600",
    },
    "&:focus-visible": {
      outline: `2px solid ${focusRingColor}`,
      outlineOffset: "2px",
    },
  },
});

// List button style with hover effects (for row action buttons)
export const listButton = style({
  backgroundColor: "var(--vscode-button-secondaryBackground)",
  transition: "background-color 0.15s ease",
  selectors: {
    "&:hover:not(:disabled)": {
      backgroundColor: "var(--vscode-button-secondaryHoverBackground)",
    },
    "&:focus-visible": {
      outline: `2px solid ${focusRingColor}`,
      outlineOffset: "2px",
    },
  },
});

// Theme card style for theme selector with hover/active states
export const themeCard = style({
  border: "2px solid transparent",
  transition: "border-color 0.15s ease, box-shadow 0.15s ease",
  selectors: {
    "&:hover:not([data-selected])": {
      borderColor: "var(--vscode-focusBorder)",
      boxShadow: "0 2px 8px rgba(0, 0, 0, 0.1)",
    },
    "&[data-selected]": {
      borderColor: "var(--vscode-button-background)",
      boxShadow: "0 2px 8px rgba(0, 0, 0, 0.15)",
    },
    "&:focus-visible": {
      outline: `2px solid ${focusRingColor}`,
      outlineOffset: "2px",
    },
  },
});
