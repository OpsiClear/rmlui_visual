/**
 * Component Tokens
 *
 * Fixed component sizing that does not vary by theme mode.
 * Matches native VS Code behavior where UI sizing is consistent.
 *
 * IMPORTANT: Font sizes reference CSS variables from layoutTokens.ts (the ONLY source of truth).
 * layoutTokens.ts defines --viser-typography-fontSize-* which are applied by ThemeProvider.tsx
 */

export const componentTokens = {
  activityBar: {
    width: "var(--size-rail, 48px)",
    itemSize: "36px",
    iconSize: "16px",
    indicatorWidth: "2px",
  },
  toolbar: {
    iconSize: "16px", // Consistent icon size across all panels
    buttonSize: "24px", // Consistent button size across all panels
    buttonPadding: "4px", // Padding inside button
    separatorSize: "16px", // Separator height (horizontal) or width (vertical)
    separatorMargin: "6px", // Margin around separator
  },
  input: {
    height: "1.375rem", // 22px - Compact (was 1.625rem/26px)
    fontSize: "var(--viser-typography-fontSize-sm)",
    padding: "0 0.375rem", // Tighter padding
    numberMinWidth: "4.5rem", // Minimum width for number inputs
    vectorPaddingLeft: "0.5em", // Left padding for vector inputs
    vectorPaddingRight: "1.75em", // Right padding for vector inputs (space for spinner)
  },
  textarea: {
    minHeight: "3.25rem", // ~3 lines
    maxHeight: "9.75rem", // ~9 lines
  },
  button: {
    height: "1.375rem", // 22px - Compact (was 1.625rem/26px)
    fontSize: "var(--viser-typography-fontSize-sm)",
    padding: "0 0.75rem", // Comfortable horizontal padding
  },
  // Slider component sizing
  slider: {
    trackHeight: "4px",
    thumbWidth: "8px",
    thumbHeight: "14px",
    thumbSize: "12px", // For circular thumbs
    thumbRadius: "2px",
    inlineInputWidth: "3.5rem",
    inlineInputHeight: "1.25rem",
    inlineInputFontSize: "0.7rem",
    markFontSize: "0.65rem",
    containerPaddingVertical: "0.35em", // Vertical padding for slider container
    marksMargin: "1.1em", // Margin when marks are shown (must fit mark text height)
  },
  checkbox: {
    size: "13px", // Slightly smaller (was 14px)
    checkSize: "0.75rem", // Check mark icon size
  },
  // Toggle switch (oval-with-circle) sizing — slightly shorter than the
  // input row so it sits comfortably next to text inputs without dominating.
  toggle: {
    height: "1.125rem", // 18px — track height; thumb diameter = height - 6px
  },
  radio: {
    size: "13px", // Slightly smaller (was 14px)
    dotSize: "5px", // Smaller (was 6px)
  },
  // Table sizing
  table: {
    cellPadding: "0.25em 0.375em", // Tighter (was 0.35em 0.5em)
    radioColumnWidth: "36px", // Narrower (was 40px)
    maxHeight: "300px",
    letterSpacing: "0.5px",
  },
  icon: {
    xs: "12px", // Smaller (was 14px)
    sm: "14px", // Smaller (was 18px)
    md: "18px", // Smaller (was 22px)
    lg: "22px", // Smaller (was 26px)
    xl: "26px", // Smaller (was 30px)
    inline: "1.1em", // Icon size when inline with text
  },
  // Panel header sizing for compact UI
  panelHeader: {
    height: "1.5rem", // 24px - compact panel headers
    padding: "0.25rem 0.5rem",
  },
  // Tree component sizing (used by GUI Tree and Scene Tree)
  tree: {
    rowPadding: "var(--viser-spacing-xxs)",
    rowGap: "var(--viser-spacing-xxs)",
    indentWidth: "var(--viser-spacing-md)",
    expansionIconSize: "0.8em",
    actionIconSize: "1em",
    checkboxSize: "0.85em",
  },
  // Color picker sizing
  colorPicker: {
    width: "200px",
    widthRgba: "224px",
    saturationHeight: "120px",
    barWidth: "14px",
    thumbSize: "10px",
    thumbBorder: "2px",
    inputWidth: "4.5rem",
    inputWidthRgba: "5.5rem",
  },
  // Progress bar sizing
  progressBar: {
    height: "0.5rem",
    borderRadius: "0.25rem",
  },
  // List sizing
  list: {
    maxHeight: "200px",
    buttonHeight: "1.5rem",
  },
  // Status bar sizing
  statusBar: {
    height: "1.85em",
    iconSize: "1.25em",
    dotSize: "0.5em",
  },
  // Titlebar sizing
  titlebar: {
    height: "3.2em",
  },
  // Playback controls sizing
  playback: {
    controlsWidth: "25em",
    progressHeight: "4px",
    numberInputWidth: "3.1em",
    speedSelectorWidth: "3.25em",
    thumbSize: "12px",
  },
  // Typography adjustments
  typography: {
    letterSpacingTight: "-0.5px",
    letterSpacingCompact: "-0.3px",
  },
  // Props editor popover (scene tree node properties)
  propsEditor: {
    width: "17em",
    labelWidth: "6em",
    maxHeight: "30vh",
  },
  // Top panel / titlebar sizing
  topPanel: {
    height: "2.2em",
    imageHeight: "1.8em",
    imageMargin: "0 0.5em",
  },
  // Toolbar panel (full-width bar below top panel)
  toolbarPanel: {
    height: "1.75rem", // Compact like professional app toolbars
    padding: "0 0.5rem",
  },
  // Titlebar button sizing
  titlebarButton: {
    padding: "0.375rem 0.75rem",
    mobileMargin: "0.875rem",
  },
  // Left panel sizing
  leftPanel: {
    collapsedWidth: "2.5em",
  },
  // Sidebar sizing
  sidebar: {
    expandButtonOffset: "3em",
  },
  // Date picker sizing
  datePicker: {
    calendarWidth: "260px",
    popoverPadding: "0.75rem",
    dayGridGap: "2px",
    inputPaddingRight: "2rem",
    iconRight: "0.5rem",
    clearButtonRight: "1.75rem",
  },
  // GUI container spacing
  guiContainer: {
    paddingTop: "0.375em",
  },
  // Context menu sizing
  contextMenu: {
    minWidth: "240px",
  },
} as const;

export type ComponentTokens = typeof componentTokens;
