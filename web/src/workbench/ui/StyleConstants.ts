/**
 * Style Constants for SolidJS Components
 *
 * CSS variable aliases for VS Code theme tokens (--vscode-*) and generated design tokens.
 */

export const COLORS = {
  primary: "var(--vscode-button-background)",
  white: "var(--vscode-input-background)",
  text: "var(--vscode-foreground)",
  textDimmed: "var(--vscode-descriptionForeground)",
  border:
    "var(--vscode-editorWidget-border, var(--vscode-panel-border, transparent))",
  gray3: "var(--vscode-editorWidget-border)",
  dark6: "var(--vscode-editor-background)",
} as const;

export const SIZES = {
  radiusXs: "var(--radius-s)",
  radiusSm: "var(--radius)",
  radiusFull: "9999px",
  fontXs: "var(--font-small)",
  fontSm: "var(--font-small)",
  spacingXxs: "0.125rem", // 2px
  spacingXs: "0.25rem", // 4px
  spacingSm: "0.5rem", // 8px
  iconSizeTiny: "14px",
  iconSizeMd: "1.125rem",
} as const;

export const PLAYBACK = {
  thumbSize: "var(--size-check)",
} as const;

export const TYPOGRAPHY = {
  letterSpacingTight: "normal",
} as const;
