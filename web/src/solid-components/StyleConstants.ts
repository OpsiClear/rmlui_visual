/**
 * Style Constants for SolidJS Components
 *
 * This file provides CSS variable aliases for VS Code theme tokens.
 * Colors come from VS Code theme (--vscode-*), layout from viser tokens (--viser-*).
 *
 * IMPORTANT: This file should NOT duplicate values from layoutTokens.ts or componentTokens.ts.
 * Those are applied as CSS variables by ThemeProvider.tsx.
 */

// Color tokens - aliases for VS Code CSS variables
export const COLORS = {
  primary: "var(--vscode-button-background)",
  white: "var(--vscode-input-background)",
  text: "var(--vscode-foreground)",
  textDimmed: "var(--vscode-descriptionForeground)",
  border:
    "var(--vscode-contrastBorder, var(--vscode-editorWidget-border, transparent))",
  gray3: "var(--vscode-editorWidget-border)",
  dark6: "var(--vscode-editor-background)",
} as const;

// Size tokens - references to CSS variables from layoutTokens/componentTokens
export const SIZES = {
  radiusXs: "var(--viser-radius-xs)",
  radiusSm: "var(--viser-radius-sm)",
  radiusFull: "9999px",
  fontXs: "var(--viser-typography-fontSize-sm)",
  fontSm: "var(--viser-typography-fontSize-sm)",
  spacingXxs: "0.125rem", // 2px
  spacingXs: "0.25rem", // 4px
  spacingSm: "0.5rem", // 8px
  iconSizeTiny: "14px",
  iconSizeMd: "1.125rem",
} as const;

// Shared label font style for menus, toolbar buttons, and panel headers
export const LABEL_FONT_STYLE = {
  "font-size": "var(--viser-typography-fontSize-sm)",
  "font-weight": "var(--viser-typography-fontWeight-medium)",
  "letter-spacing": "var(--viser-component-typography-letterSpacingTight)",
} as const;

// Shadow tokens - references to CSS variables from layoutTokens
export const SHADOWS = {
  sm: "var(--viser-shadow-sm)",
  slider: "var(--viser-shadow-slider)",
  sliderPopover: "var(--viser-shadow-sliderPopover)",
} as const;

// Tree component tokens - references to CSS variables from componentTokens
// Uses expanderSize/indentWidth from tokens with reasonable fallbacks
export const TREE = {
  rowPadding: "var(--viser-spacing-xs, 4px)",
  rowGap: "var(--viser-spacing-xxs, 2px)",
  indentWidth: "var(--viser-component-tree-indentWidth, 1rem)",
  expansionIconSize: "var(--viser-component-tree-expanderSize, 1rem)",
  actionIconSize: "var(--viser-component-tree-expanderSize, 1rem)",
  checkboxSize: "14px",
} as const;

// Slider component tokens
export const SLIDER = {
  trackHeight: "var(--viser-component-slider-trackHeight)",
  thumbWidth: "var(--viser-component-slider-thumbWidth)",
  thumbHeight: "var(--viser-component-slider-thumbHeight)",
  thumbRadius: "var(--viser-component-slider-thumbRadius)",
  inlineInputWidth: "var(--viser-component-slider-inlineInputWidth)",
  inlineInputHeight: "var(--viser-component-slider-inlineInputHeight)",
  inlineInputFontSize: "var(--viser-component-slider-inlineInputFontSize)",
  markFontSize: "var(--viser-component-slider-markFontSize)",
} as const;

// Color picker tokens
export const COLOR_PICKER = {
  width: "var(--viser-component-colorPicker-width)",
  widthRgba: "var(--viser-component-colorPicker-widthRgba)",
  saturationHeight: "var(--viser-component-colorPicker-saturationHeight)",
  barWidth: "var(--viser-component-colorPicker-barWidth)",
  thumbSize: "var(--viser-component-colorPicker-thumbSize)",
  thumbBorder: "var(--viser-component-colorPicker-thumbBorder)",
} as const;

// Progress bar tokens
export const PROGRESS_BAR = {
  height: "var(--viser-component-progressBar-height)",
  borderRadius: "var(--viser-component-progressBar-borderRadius)",
} as const;

// Table tokens
export const TABLE = {
  maxHeight: "var(--viser-component-table-maxHeight)",
  letterSpacing: "var(--viser-component-table-letterSpacing)",
} as const;

// List tokens
export const LIST = {
  maxHeight: "var(--viser-component-list-maxHeight)",
  buttonHeight: "var(--viser-component-list-buttonHeight)",
} as const;

// Toolbar panel tokens (full-width bar below top panel)
export const TOOLBAR_PANEL = {
  height: "var(--viser-component-toolbarPanel-height)",
  padding: "var(--viser-component-toolbarPanel-padding)",
} as const;

// Playback controls tokens
export const PLAYBACK = {
  controlsWidth: "var(--viser-component-playback-controlsWidth)",
  progressHeight: "var(--viser-component-playback-progressHeight)",
  numberInputWidth: "var(--viser-component-playback-numberInputWidth)",
  speedSelectorWidth: "var(--viser-component-playback-speedSelectorWidth)",
  thumbSize: "var(--viser-component-playback-thumbSize)",
} as const;

// Typography tokens
export const TYPOGRAPHY = {
  letterSpacingTight: "var(--viser-component-typography-letterSpacingTight)",
  letterSpacingCompact:
    "var(--viser-component-typography-letterSpacingCompact)",
} as const;

// Props editor tokens (scene tree node properties popover)
export const PROPS_EDITOR = {
  width: "var(--viser-component-propsEditor-width)",
  labelWidth: "var(--viser-component-propsEditor-labelWidth)",
  maxHeight: "var(--viser-component-propsEditor-maxHeight)",
} as const;
