/**
 * Style Constants for SolidJS Components
 *
 * CSS variable aliases for VS Code theme tokens (--vscode-*) and base CSS custom properties (--viser-*).
 */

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

export const PLAYBACK = {
  thumbSize: "var(--viser-component-playback-thumbSize)",
} as const;

export const TYPOGRAPHY = {
  letterSpacingTight: "var(--viser-component-typography-letterSpacingTight)",
} as const;
